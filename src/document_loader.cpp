#include "document_loader.hpp"

#include "document_loader_test.hpp"
#include "tokenizer.hpp"

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <fcntl.h>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <sys/types.h>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {
struct DiscoveredDocument {
    fs::path file_path;
    fs::path relative_path;
};

fs::path corpus_root_for_symlink_check(fs::path path) {
    while (!path.empty() && (path.filename().empty() || path.filename() == ".")) {
        const auto parent = path.parent_path();

        if (parent.empty() || parent == path) {
            break;
        }

        path = parent;
    }

    return path;
}

void reject_embedded_nul(const fs::path& path, std::string_view description) {
    const auto& native_path = path.native();

    if (native_path.find(fs::path::value_type{}) != fs::path::string_type::npos) {
        throw std::runtime_error(std::string(description) + " path must not contain NUL bytes");
    }
}

fs::path resolve_allowed_root_symlinks(const fs::path& path, const fs::path& display_path) {
    if (path.empty()) {
        return path;
    }

    const auto absolute_path = fs::absolute(path).lexically_normal();
    fs::path current_path;

    for (const auto& component : absolute_path) {
        current_path /= component;

        if (fs::is_symlink(fs::symlink_status(current_path))) {
            // macOS exposes system paths such as /var and /tmp through root-level symlinks. Their
            // parent is the filesystem root rather than a caller-controlled corpus ancestor.
            if (current_path.parent_path() == absolute_path.root_path()) {
                current_path = fs::canonical(current_path);
                continue;
            }

            throw std::runtime_error("Symbolic links are not allowed in the document corpus: " +
                                     display_path.string());
        }
    }

    return current_path;
}

class FileDescriptor {
  public:
    explicit FileDescriptor(int value = -1) noexcept : value_(value) {}

    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;

    FileDescriptor(FileDescriptor&& other) noexcept : value_(std::exchange(other.value_, -1)) {}

    FileDescriptor& operator=(FileDescriptor&& other) noexcept {
        if (this != &other) {
            if (value_ != -1) {
                static_cast<void>(::close(value_));
            }

            value_ = std::exchange(other.value_, -1);
        }

        return *this;
    }

    ~FileDescriptor() {
        if (value_ != -1) {
            static_cast<void>(::close(value_));
        }
    }

    [[nodiscard]] int get() const noexcept {
        return value_;
    }

  private:
    int value_;
};

struct OpenDocument {
    FileDescriptor descriptor;
    std::uint64_t size;
};

[[nodiscard]] struct stat descriptor_status(int descriptor, const fs::path& display_path) {
    struct stat status{};

    if (::fstat(descriptor, &status) == -1) {
        throw std::system_error(std::error_code(errno, std::generic_category()),
                                "Failed to inspect document: " + display_path.string());
    }

    return status;
}

std::uint64_t file_size_for_resource_accounting(const struct stat& status,
                                                const fs::path& file_path) {
    if (!S_ISREG(status.st_mode)) {
        throw std::runtime_error("File does not exist or is not a file: " + file_path.string());
    }

    if (status.st_size < 0 ||
        !std::in_range<std::uint64_t>(static_cast<std::uintmax_t>(status.st_size))) {
        throw std::runtime_error(
            "Resource accounting overflow: max_document_bytes (observed value exceeds " +
            std::to_string(std::numeric_limits<std::uint64_t>::max()) + "): " + file_path.string());
    }

    return static_cast<std::uint64_t>(status.st_size);
}

std::uint64_t size_for_resource_accounting(std::size_t value, std::string_view counter_name) {
    if (!std::in_range<std::uint64_t>(value)) {
        throw std::runtime_error("Resource accounting overflow: " + std::string(counter_name) +
                                 " (observed value exceeds " +
                                 std::to_string(std::numeric_limits<std::uint64_t>::max()) + ")");
    }

    return static_cast<std::uint64_t>(value);
}

[[noreturn]] void throw_open_error(int error, int directory_descriptor,
                                   const std::string& component, const fs::path& display_path,
                                   std::string_view description) {
    struct stat status{};

    if (::fstatat(directory_descriptor, component.c_str(), &status, AT_SYMLINK_NOFOLLOW) == 0 &&
        S_ISLNK(status.st_mode)) {
        throw std::runtime_error("Symbolic links are not allowed in the document corpus: " +
                                 display_path.string());
    }

    throw std::system_error(std::error_code(error, std::generic_category()),
                            std::string(description) + ": " + display_path.string());
}

FileDescriptor open_corpus_root(const fs::path& absolute_root, const fs::path& display_path) {
    constexpr int directory_flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
    const auto root_path = absolute_root.root_path();
    const auto root_descriptor = ::open(root_path.c_str(), directory_flags);

    if (root_descriptor == -1) {
        throw std::system_error(std::error_code(errno, std::generic_category()),
                                "Failed to open filesystem root for document corpus");
    }

    FileDescriptor current(root_descriptor);

    for (const auto& component_path : absolute_root.relative_path()) {
        if (component_path.empty() || component_path == ".") {
            continue;
        }

        if (component_path == "..") {
            throw std::runtime_error("Document corpus path must not traverse a parent directory: " +
                                     display_path.string());
        }

        const auto component = component_path.string();
        const auto descriptor = ::openat(current.get(), component.c_str(), directory_flags);

        if (descriptor == -1) {
            const auto error = errno;
            throw_open_error(error, current.get(), component, display_path,
                             "Failed to open document corpus directory");
        }

        current = FileDescriptor(descriptor);
    }

    return current;
}

std::vector<std::string> validated_relative_components(const fs::path& relative_path,
                                                       const fs::path& display_path) {
    if (relative_path.empty() || relative_path.has_root_path()) {
        throw std::runtime_error("Document path is outside the corpus root: " +
                                 display_path.string());
    }

    std::vector<std::string> components;

    for (const auto& component_path : relative_path) {
        if (component_path.empty() || component_path == "." || component_path == "..") {
            throw std::runtime_error("Document path is outside the corpus root: " +
                                     display_path.string());
        }

        const auto component = component_path.string();

        if (component.find('\0') != std::string::npos) {
            throw std::runtime_error("Document path must not contain NUL bytes");
        }

        components.push_back(component);
    }

    if (components.empty()) {
        throw std::runtime_error("Document path is outside the corpus root: " +
                                 display_path.string());
    }

    return components;
}

OpenDocument open_document_at(int corpus_descriptor, const fs::path& relative_path,
                              const fs::path& display_path) {
    constexpr int directory_flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
    constexpr int file_flags = O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC;
    const auto components = validated_relative_components(relative_path, display_path);
    FileDescriptor current_directory;
    auto directory_descriptor = corpus_descriptor;

    for (std::size_t index = 0; index + 1U < components.size(); ++index) {
        const auto& component = components[index];
        const auto descriptor = ::openat(directory_descriptor, component.c_str(), directory_flags);

        if (descriptor == -1) {
            const auto error = errno;
            throw_open_error(error, directory_descriptor, component, display_path,
                             "Failed to open document directory");
        }

        current_directory = FileDescriptor(descriptor);
        directory_descriptor = current_directory.get();
    }

    const auto& filename = components.back();
    const auto descriptor = ::openat(directory_descriptor, filename.c_str(), file_flags);

    if (descriptor == -1) {
        const auto error = errno;
        throw_open_error(error, directory_descriptor, filename, display_path,
                         "File cannot be opened");
    }

    FileDescriptor owned_descriptor(descriptor);
    const auto status = descriptor_status(owned_descriptor.get(), display_path);
    const auto size = file_size_for_resource_accounting(status, display_path);
    return {std::move(owned_descriptor), size};
}

ssize_t read_retrying_interrupts(int descriptor, void* buffer, std::size_t byte_count,
                                 const fs::path& file_path) {
    while (true) {
        const auto result = ::read(descriptor, buffer, byte_count);

        if (result == -1 && errno == EINTR) {
            continue;
        }

        if (result == -1) {
            throw std::system_error(std::error_code(errno, std::generic_category()),
                                    "File could not be read: " + file_path.string());
        }

        return result;
    }
}

std::string read_file_content(int descriptor, const fs::path& file_path,
                              std::uint64_t expected_size) {
    if (!std::in_range<std::size_t>(expected_size)) {
        throw std::runtime_error("File is too large to read: " + file_path.string());
    }

    std::string body;
    const auto body_size = static_cast<std::size_t>(expected_size);

    if (body_size > body.max_size()) {
        throw std::runtime_error("File is too large to read: " + file_path.string());
    }

    body.resize(body_size);
    std::size_t consumed = 0;
    constexpr auto maximum_read_size =
        static_cast<std::size_t>(std::numeric_limits<ssize_t>::max());

    while (consumed < body.size()) {
        const auto chunk_size = std::min(body.size() - consumed, maximum_read_size);
        const auto result =
            read_retrying_interrupts(descriptor, body.data() + consumed, chunk_size, file_path);

        if (result == 0) {
            throw std::runtime_error("File could not be read completely: " + file_path.string());
        }

        consumed += static_cast<std::size_t>(result);
    }

    char extra_byte = 0;

    if (read_retrying_interrupts(descriptor, &extra_byte, 1U, file_path) != 0) {
        throw std::runtime_error("File size changed during document loading: " +
                                 file_path.string());
    }

    const auto final_status = descriptor_status(descriptor, file_path);
    const auto final_size = file_size_for_resource_accounting(final_status, file_path);

    if (final_size != expected_size) {
        throw std::runtime_error(
            "File size changed during document loading: " + file_path.string() + " (expected " +
            std::to_string(expected_size) + ", observed " + std::to_string(final_size) + ")");
    }

    try {
        validate_utf8(body);
    } catch (const std::invalid_argument& error) {
        throw std::runtime_error("Document is not valid UTF-8: " + file_path.string() + " (" +
                                 error.what() + ")");
    }

    return body;
}

std::vector<Document> load_documents_impl(const std::string& docs_dir, const ResourceLimits& limits,
                                          const DocumentLoadTestHooks* test_hooks) {
    std::vector<DiscoveredDocument> paths;
    const fs::path document_root{docs_dir};
    reject_embedded_nul(document_root, "Document corpus");
    const auto checked_document_root = corpus_root_for_symlink_check(document_root);
    const auto resolved_document_root =
        resolve_allowed_root_symlinks(checked_document_root, document_root);
    const auto root_status = fs::symlink_status(resolved_document_root);
    ResourceCounter document_count{"max_document_count", limits.max_document_count};
    ResourceCounter metadata_bytes{"max_metadata_bytes", limits.max_metadata_bytes};

    if (!fs::exists(root_status) || !fs::is_directory(root_status)) {
        throw std::runtime_error("Folder does not exist or is not a directory: " + docs_dir);
    }

    auto corpus_descriptor = open_corpus_root(resolved_document_root, document_root);

    for (const auto& entry : fs::recursive_directory_iterator(document_root)) {
        const auto entry_status = entry.symlink_status();

        if (fs::is_symlink(entry_status)) {
            throw std::runtime_error("Symbolic links are not allowed in the document corpus: " +
                                     entry.path().string());
        }

        if (fs::is_regular_file(entry_status) &&
            (entry.path().extension() == ".md" || entry.path().extension() == ".txt")) {
            const auto relative_path = entry.path().lexically_relative(document_root);
            static_cast<void>(validated_relative_components(relative_path, entry.path()));
            document_count.add(1);

            const auto stored_path = entry.path().string();
            const auto title = entry.path().filename().string();
            const auto stored_path_bytes =
                size_for_resource_accounting(stored_path.size(), "max_path_bytes");
            const auto title_bytes =
                size_for_resource_accounting(title.size(), "max_title_bytes");

            enforce_resource_limit("max_path_bytes", stored_path_bytes, limits.max_path_bytes);
            enforce_resource_limit("max_title_bytes", title_bytes, limits.max_title_bytes);
            metadata_bytes.add(stored_path_bytes);
            metadata_bytes.add(title_bytes);
            paths.push_back({entry.path(), relative_path});
        }
    }

    std::sort(paths.begin(), paths.end(),
              [](const auto& left, const auto& right) { return left.file_path < right.file_path; });

    ResourceCounter corpus_bytes{"max_corpus_bytes", limits.max_corpus_bytes};
    std::vector<Document> files;
    files.reserve(paths.size());

    for (const auto& discovered : paths) {
        auto stored_path = discovered.file_path.string();
        auto title = discovered.file_path.filename().string();

        auto opened = open_document_at(corpus_descriptor.get(), discovered.relative_path,
                                       discovered.file_path);
        enforce_resource_limit("max_document_bytes", opened.size, limits.max_document_bytes);
        corpus_bytes.add(opened.size);

        if (test_hooks != nullptr && test_hooks->checkpoint) {
            test_hooks->checkpoint(DocumentLoadCheckpoint::file_opened, discovered.file_path);
        }

        auto body = read_file_content(opened.descriptor.get(), discovered.file_path, opened.size);
        files.push_back({std::move(stored_path), std::move(title), std::move(body)});
    }

    return files;
}
} // namespace

std::vector<Document> load_documents(const std::string& docs_dir, const ResourceLimits& limits) {
    return load_documents_impl(docs_dir, limits, nullptr);
}

std::vector<Document> load_documents_for_testing(const std::string& docs_dir,
                                                 const ResourceLimits& limits,
                                                 const DocumentLoadTestHooks& test_hooks) {
    return load_documents_impl(docs_dir, limits, &test_hooks);
}
