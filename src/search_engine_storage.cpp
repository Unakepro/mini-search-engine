#include "index_format.hpp"
#include "index_persistence_test.hpp"
#include "index_storage.hpp"
#include "search_engine.hpp"
#include "tokenizer.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <fcntl.h>
#include <istream>
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <sys/types.h>
#include <system_error>
#if defined(__linux__)
#include <sys/random.h>
#endif
#include <unistd.h>
#include <utility>
#include <vector>

namespace {
constexpr std::uint64_t fixed_index_file_bytes = index_format::fixed_index_file_bytes;
constexpr std::uint64_t header_prefix_bytes = index_format::header_prefix_bytes;
constexpr std::uint64_t minimum_document_bytes = 32;
constexpr std::uint64_t minimum_term_bytes = 33;
constexpr std::uint64_t posting_bytes = 16;

void reject_embedded_nul(const std::filesystem::path& path, std::string_view description) {
    const auto& native_path = path.native();

    if (native_path.find(std::filesystem::path::value_type{}) !=
        std::filesystem::path::string_type::npos) {
        throw std::runtime_error(std::string(description) + " path must not contain NUL bytes");
    }
}

void validate_persisted_utf8(std::string_view input, std::string_view field_name) {
    try {
        validate_utf8(input);
    } catch (const std::invalid_argument& error) {
        throw std::runtime_error("Invalid UTF-8 in persisted " + std::string(field_name) + ": " +
                                 error.what());
    }
}

class FileDescriptor {
  public:
    explicit FileDescriptor(int value) noexcept : value_(value) {}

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

    void close_checked(std::string_view description, bool inject_failure = false) {
        const auto descriptor = std::exchange(value_, -1);
        const auto result = ::close(descriptor);
        const auto close_error = errno;

        if (inject_failure) {
            throw std::system_error(std::make_error_code(std::errc::io_error),
                                    "Injected failure while closing " + std::string(description));
        }

        if (result == -1) {
            throw std::system_error(std::error_code(close_error, std::generic_category()),
                                    "Failed to close " + std::string(description));
        }
    }

  private:
    int value_;
};

struct FileIdentity {
    dev_t device;
    ino_t inode;
};

[[nodiscard]] FileIdentity identity_of(const struct stat& status) noexcept {
    return {status.st_dev, status.st_ino};
}

[[nodiscard]] bool same_identity(const struct stat& status, const FileIdentity& expected) noexcept {
    return status.st_dev == expected.device && status.st_ino == expected.inode;
}

[[nodiscard]] struct stat descriptor_status(int descriptor, std::string_view description) {
    struct stat status{};

    if (::fstat(descriptor, &status) == -1) {
        throw std::system_error(std::error_code(errno, std::generic_category()),
                                "Failed to inspect " + std::string(description));
    }

    return status;
}

[[nodiscard]] std::uint64_t regular_file_size(const struct stat& status,
                                              std::string_view description) {
    if (!S_ISREG(status.st_mode)) {
        throw std::runtime_error(std::string(description) + " is not a regular file");
    }

    if (status.st_size < 0 ||
        !std::in_range<std::uint64_t>(static_cast<std::uintmax_t>(status.st_size))) {
        throw std::runtime_error("Resource accounting overflow: max_serialized_index_bytes "
                                 "(observed value cannot be represented)");
    }

    return static_cast<std::uint64_t>(status.st_size);
}

[[nodiscard]] FileDescriptor open_parent_directory(const std::filesystem::path& directory) {
    auto flags = O_RDONLY | O_CLOEXEC;

#ifdef O_DIRECTORY
    flags |= O_DIRECTORY;
#endif

    const auto descriptor = ::open(directory.c_str(), flags);

    if (descriptor == -1) {
        throw std::system_error(std::error_code(errno, std::generic_category()),
                                "Failed to open index output directory: " + directory.string());
    }

    FileDescriptor owned_descriptor(descriptor);
    const auto status = descriptor_status(owned_descriptor.get(), "index output directory");

    if (!S_ISDIR(status.st_mode)) {
        throw std::runtime_error("Index output parent is not a directory: " + directory.string());
    }

    return owned_descriptor;
}

void synchronize_index_file(int descriptor, const std::filesystem::path& path) {

#if defined(__APPLE__)
    const auto result = ::fcntl(descriptor, F_FULLFSYNC);
#else
    const auto result = ::fsync(descriptor);
#endif

    if (result == -1) {
        throw std::system_error(std::error_code(errno, std::generic_category()),
                                "Failed to synchronize index file: " + path.string());
    }
}

void synchronize_parent_directory(int descriptor, const std::filesystem::path& directory) {
    if (::fsync(descriptor) == -1) {
        throw std::system_error(std::error_code(errno, std::generic_category()),
                                "Failed to synchronize index directory: " + directory.string());
    }
}

std::string make_unpredictable_temporary_name() {
    std::array<unsigned char, 16> random_bytes{};

#if defined(__APPLE__)
    ::arc4random_buf(random_bytes.data(), random_bytes.size());
#elif defined(__linux__)
    std::size_t generated = 0;

    while (generated < random_bytes.size()) {
        const auto result =
            ::getrandom(random_bytes.data() + generated, random_bytes.size() - generated, 0);

        if (result == -1 && errno == EINTR) {
            continue;
        }

        if (result == -1) {
            throw std::system_error(std::error_code(errno, std::generic_category()),
                                    "Failed to generate a temporary index name");
        }

        if (result == 0) {
            throw std::runtime_error("Failed to generate a temporary index name: zero-byte read");
        }

        generated += static_cast<std::size_t>(result);
    }
#else
#error "Secure temporary index names require arc4random_buf or getrandom"
#endif

    constexpr std::string_view hexadecimal = "0123456789abcdef";
    std::string name = ".mse-tmp-";
    name.reserve(name.size() + random_bytes.size() * 2U);

    for (const auto byte : random_bytes) {
        name.push_back(hexadecimal[static_cast<std::size_t>(byte >> 4U)]);
        name.push_back(hexadecimal[static_cast<std::size_t>(byte & 0x0FU)]);
    }

    return name;
}

void validate_temporary_name(std::string_view name) {
    if (name.empty() || name == "." || name == ".." || name.find('/') != std::string_view::npos ||
        name.find('\0') != std::string_view::npos) {
        throw std::runtime_error("Invalid temporary index filename supplied by test hook");
    }
}

class OwnedTemporaryFile {
  public:
    OwnedTemporaryFile(int directory_descriptor, std::string name, FileDescriptor descriptor)
        : directory_descriptor_(directory_descriptor), name_(std::move(name)),
          descriptor_(std::move(descriptor)) {}

    OwnedTemporaryFile(const OwnedTemporaryFile&) = delete;
    OwnedTemporaryFile& operator=(const OwnedTemporaryFile&) = delete;

    OwnedTemporaryFile(OwnedTemporaryFile&& other) noexcept
        : directory_descriptor_(other.directory_descriptor_), name_(std::move(other.name_)),
          descriptor_(std::move(other.descriptor_)), identity_(other.identity_),
          identity_is_known_(other.identity_is_known_),
          owns_entry_(std::exchange(other.owns_entry_, false)) {}

    ~OwnedTemporaryFile() {
        cleanup_owned_entry();
    }

    [[nodiscard]] int descriptor() const noexcept {
        return descriptor_.get();
    }

    [[nodiscard]] const std::string& name() const noexcept {
        return name_;
    }

    [[nodiscard]] const FileIdentity& identity() const noexcept {
        return identity_;
    }

    void record_identity(FileIdentity identity) noexcept {
        identity_ = identity;
        identity_is_known_ = true;
    }

    void require_owned_entry() const {
        struct stat status{};

        if (!identity_is_known_ ||
            ::fstatat(directory_descriptor_, name_.c_str(), &status, AT_SYMLINK_NOFOLLOW) == -1 ||
            !S_ISREG(status.st_mode) || !same_identity(status, identity_)) {
            throw std::runtime_error("Temporary index entry changed before it could be committed");
        }
    }

    void close_descriptor(bool inject_failure = false) {
        descriptor_.close_checked("the committed index", inject_failure);
    }

    void release_after_commit() noexcept {
        owns_entry_ = false;
    }

  private:
    void cleanup_owned_entry() noexcept {
        if (!owns_entry_ || !identity_is_known_) {
            return;
        }

        struct stat status{};

        if (::fstatat(directory_descriptor_, name_.c_str(), &status, AT_SYMLINK_NOFOLLOW) == 0 &&
            S_ISREG(status.st_mode) && same_identity(status, identity_)) {
            static_cast<void>(::unlinkat(directory_descriptor_, name_.c_str(), 0));
        }
    }

    int directory_descriptor_;
    std::string name_;
    FileDescriptor descriptor_;
    FileIdentity identity_{};
    bool identity_is_known_{false};
    bool owns_entry_{true};
};

OwnedTemporaryFile create_temporary_file(int directory_descriptor,
                                         const IndexPersistenceTestHooks* test_hooks) {
    constexpr std::size_t maximum_random_attempts = 128;
    std::size_t candidate_index = 0;
    std::size_t random_attempts = 0;

    while (random_attempts < maximum_random_attempts) {
        std::string name;

        if (test_hooks != nullptr &&
            candidate_index < test_hooks->temporary_name_candidates.size()) {
            name = test_hooks->temporary_name_candidates[candidate_index];
            ++candidate_index;
        } else {
            name = make_unpredictable_temporary_name();
            ++random_attempts;
        }

        validate_temporary_name(name);
        const auto descriptor =
            ::openat(directory_descriptor, name.c_str(),
                     O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, S_IRUSR | S_IWUSR);

        if (descriptor == -1) {
            if (errno == EEXIST) {
                continue;
            }

            throw std::system_error(std::error_code(errno, std::generic_category()),
                                    "Failed to create temporary index file");
        }

        OwnedTemporaryFile temporary(directory_descriptor, std::move(name),
                                     FileDescriptor(descriptor));
        const auto status = descriptor_status(temporary.descriptor(), "temporary index file");
        temporary.record_identity(identity_of(status));

        if (!S_ISREG(status.st_mode)) {
            throw std::runtime_error("Temporary index is not a regular file");
        }

        return temporary;
    }

    throw std::runtime_error("Unable to create a unique temporary index file");
}

class DescriptorInputBuffer final : public std::streambuf {
  public:
    DescriptorInputBuffer(int descriptor, std::uint64_t file_size)
        : descriptor_(descriptor), file_size_(file_size) {
        setg(buffer_.data(), buffer_.data(), buffer_.data());
    }

  protected:
    int_type underflow() override {
        if (gptr() < egptr()) {
            return traits_type::to_int_type(*gptr());
        }

        while (true) {
            const auto bytes_read = ::pread(descriptor_, buffer_.data(), buffer_.size(),
                                            static_cast<off_t>(next_read_offset_));

            if (bytes_read == -1 && errno == EINTR) {
                continue;
            }

            if (bytes_read == -1) {
                throw std::system_error(std::error_code(errno, std::generic_category()),
                                        "Failed to read index file");
            }

            if (bytes_read == 0) {
                return traits_type::eof();
            }

            const auto size = static_cast<std::size_t>(bytes_read);
            next_read_offset_ += static_cast<std::uint64_t>(size);
            setg(buffer_.data(), buffer_.data(), buffer_.data() + size);
            return traits_type::to_int_type(*gptr());
        }
    }

    pos_type seekoff(off_type offset, std::ios_base::seekdir direction,
                     std::ios_base::openmode mode) override {
        if ((mode & std::ios_base::in) == std::ios_base::openmode{}) {
            return pos_type(off_type(-1));
        }

        std::uint64_t base = 0;

        if (direction == std::ios_base::beg) {
            base = 0;
        } else if (direction == std::ios_base::cur) {
            base = current_offset();
        } else if (direction == std::ios_base::end) {
            base = file_size_;
        } else {
            return pos_type(off_type(-1));
        }

        const auto target = adjusted_offset(base, offset);

        if (!target.has_value()) {
            return pos_type(off_type(-1));
        }

        next_read_offset_ = *target;
        setg(buffer_.data(), buffer_.data(), buffer_.data());
        return pos_type(static_cast<off_type>(*target));
    }

    pos_type seekpos(pos_type position, std::ios_base::openmode mode) override {
        return seekoff(static_cast<off_type>(position), std::ios_base::beg, mode);
    }

  private:
    [[nodiscard]] std::uint64_t current_offset() const noexcept {
        const auto unread = static_cast<std::uint64_t>(egptr() - gptr());
        return next_read_offset_ - unread;
    }

    [[nodiscard]] static std::optional<std::uint64_t> adjusted_offset(std::uint64_t base,
                                                                      off_type offset) {
        if (offset >= 0) {
            const auto increment = static_cast<std::uint64_t>(offset);

            if (increment > std::numeric_limits<std::uint64_t>::max() - base) {
                return std::nullopt;
            }

            return base + increment;
        }

        const auto magnitude =
            static_cast<std::uint64_t>(-(offset + 1)) + static_cast<std::uint64_t>(1);

        if (magnitude > base) {
            return std::nullopt;
        }

        return base - magnitude;
    }

    int descriptor_;
    std::uint64_t file_size_;
    std::uint64_t next_read_offset_{0};
    std::array<char, std::size_t{64} * std::size_t{1024}> buffer_{};
};

class ChecksummedDescriptorWriter {
  public:
    explicit ChecksummedDescriptorWriter(int descriptor) : descriptor_(descriptor) {}

    void write_bytes(std::string_view bytes) {
        while (!bytes.empty()) {
            const auto available = buffer_.size() - buffered_bytes_;
            const auto chunk_size = std::min(available, bytes.size());
            std::copy_n(bytes.begin(), chunk_size, buffer_.data() + buffered_bytes_);
            buffered_bytes_ += chunk_size;
            bytes.remove_prefix(chunk_size);

            if (buffered_bytes_ == buffer_.size()) {
                flush();
            }
        }
    }

    void write_uint32(std::uint32_t value) {
        std::array<char, 4> bytes{};

        for (auto& byte : bytes) {
            byte = static_cast<char>(value & 0xFFU);
            value >>= 8U;
        }

        write_bytes(std::string_view(bytes.data(), bytes.size()));
    }

    void write_uint64(std::uint64_t value) {
        std::array<char, 8> bytes{};

        for (auto& byte : bytes) {
            byte = static_cast<char>(value & 0xFFU);
            value >>= 8U;
        }

        write_bytes(std::string_view(bytes.data(), bytes.size()));
    }

    void write_string(std::string_view value) {
        if (!std::in_range<std::uint64_t>(value.size())) {
            throw std::runtime_error("String is too large to write");
        }

        write_uint64(static_cast<std::uint64_t>(value.size()));
        write_bytes(value);
    }

    void flush() {
        std::size_t written = 0;

        while (written < buffered_bytes_) {
            const auto result =
                ::write(descriptor_, buffer_.data() + written, buffered_bytes_ - written);

            if (result == -1 && errno == EINTR) {
                continue;
            }

            if (result == -1) {
                throw std::system_error(std::error_code(errno, std::generic_category()),
                                        "Failed to write temporary index file");
            }

            if (result == 0) {
                throw std::runtime_error("Failed to write temporary index file: zero-byte write");
            }

            written += static_cast<std::size_t>(result);
        }

        const std::string_view flushed_bytes(buffer_.data(), buffered_bytes_);

        if (checksum_enabled_) {
            checksum_.update(flushed_bytes);
        }

        byte_count_ += static_cast<std::uint64_t>(buffered_bytes_);
        buffered_bytes_ = 0;
    }

    [[nodiscard]] std::uint32_t checksum() const noexcept {
        return checksum_.value();
    }

    [[nodiscard]] std::uint64_t byte_count() const noexcept {
        return byte_count_ + static_cast<std::uint64_t>(buffered_bytes_);
    }

    void finish_checksummed_payload() {
        flush();
        checksum_enabled_ = false;
    }

  private:
    int descriptor_;
    std::array<char, std::size_t{64} * std::size_t{1024}> buffer_{};
    std::size_t buffered_bytes_{0};
    std::uint64_t byte_count_{0};
    index_storage::Crc32 checksum_;
    bool checksum_enabled_{true};
};

std::uint64_t size_as_resource_value(std::size_t value, std::string_view counter_name) {
    if (!std::in_range<std::uint64_t>(value)) {
        throw std::runtime_error("Resource accounting overflow: " + std::string(counter_name) +
                                 " (observed value cannot be represented)");
    }

    return static_cast<std::uint64_t>(value);
}

void add_serialized_string_size(ResourceCounter& serialized_bytes, std::uint64_t string_bytes) {
    serialized_bytes.add(8);
    serialized_bytes.add(string_bytes);
}

std::string read_resource_string(index_storage::BoundedReader& reader,
                                 std::string_view field_limit_name, std::uint64_t field_limit,
                                 ResourceCounter& aggregate_bytes) {
    const auto length = reader.read_uint64();
    enforce_resource_limit(field_limit_name, length, field_limit);

    if (length > reader.remaining_bytes()) {
        throw std::runtime_error("Index string length exceeds remaining file data");
    }

    aggregate_bytes.add(length);
    return reader.read_string_bytes(length);
}

std::uint64_t read_resource_string_length(index_storage::BoundedReader& reader,
                                          std::string_view field_limit_name,
                                          std::uint64_t field_limit,
                                          ResourceCounter& aggregate_bytes) {
    const auto length = reader.read_uint64();
    enforce_resource_limit(field_limit_name, length, field_limit);

    if (length > reader.remaining_bytes()) {
        throw std::runtime_error("Index string length exceeds remaining file data");
    }

    aggregate_bytes.add(length);
    return length;
}

struct VerifiedIndexFile {
    VerifiedIndexFile(FileDescriptor owned_descriptor, std::uint64_t file_size)
        : descriptor(std::move(owned_descriptor)), buffer(this->descriptor.get(), file_size),
          input(&buffer) {}

    FileDescriptor descriptor;
    DescriptorInputBuffer buffer;
    std::istream input;
    std::uint64_t serialized_size{0};
};

std::unique_ptr<VerifiedIndexFile> verify_open_index(FileDescriptor descriptor,
                                                     const ResourceLimits& limits) {
    const auto status = descriptor_status(descriptor.get(), "index file");
    const auto index_file_size = regular_file_size(status, "Index file");
    auto verified = std::make_unique<VerifiedIndexFile>(std::move(descriptor), index_file_size);
    auto& input = verified->input;

    std::array<char, 8> magic{};
    input.read(magic.data(), static_cast<std::streamsize>(magic.size()));

    if (!input) {
        throw std::runtime_error("Index file is truncated");
    }

    if (magic != index_format::magic) {
        throw std::runtime_error("Invalid index magic");
    }

    const auto format_version = index_storage::read_uint32(input);

    if (format_version != index_format::format_version) {
        throw std::runtime_error(
            "Unsupported index format version: " + std::to_string(format_version) + " (expected " +
            std::to_string(index_format::format_version) +
            "); rebuild the index with this version of Mini Search Engine");
    }

    enforce_resource_limit("max_serialized_index_bytes", index_file_size,
                           limits.max_serialized_index_bytes);

    if (index_file_size < fixed_index_file_bytes) {
        throw std::runtime_error("Index file is truncated");
    }

    const auto analyzer_version = index_storage::read_uint32(input);
    const auto serialized_size = index_file_size - index_format::checksum_size;

    input.clear();
    input.seekg(0, std::ios::beg);

    if (!input) {
        throw std::runtime_error("Failed to rewind index for checksum validation");
    }

    const auto calculated_checksum = index_storage::calculate_crc32(input, serialized_size);
    const auto stored_checksum = index_storage::read_uint32(input);

    if (stored_checksum != calculated_checksum) {
        throw std::runtime_error("Index checksum mismatch");
    }

    if (input.peek() != std::istream::traits_type::eof()) {
        throw std::runtime_error("Index file contains trailing data");
    }

    if (input.bad()) {
        throw std::runtime_error("Failed while checking end of index file");
    }

    // The analyzer field is protected by the checksum. Check compatibility only after validating
    // that checksum so a damaged header is reported as corruption rather than as a migration case.
    if (analyzer_version != index_format::analyzer_version) {
        throw std::runtime_error(
            "Unsupported index analyzer version: " + std::to_string(analyzer_version) +
            " (expected " + std::to_string(index_format::analyzer_version) +
            "); rebuild the index with this version of Mini Search Engine");
    }

    input.clear();
    input.seekg(static_cast<std::streamoff>(header_prefix_bytes), std::ios::beg);

    if (!input) {
        throw std::runtime_error("Failed to rewind index for semantic parsing");
    }

    verified->serialized_size = serialized_size;
    return verified;
}

std::unique_ptr<VerifiedIndexFile> open_verified_index(const std::filesystem::path& path,
                                                       const ResourceLimits& limits,
                                                       const IndexLoadTestHooks* test_hooks) {
    reject_embedded_nul(path, "Index input");
    const auto descriptor = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);

    if (descriptor == -1) {
        throw std::runtime_error("Index file cannot be opened for reading: " + path.string());
    }

    FileDescriptor owned_descriptor(descriptor);

    if (test_hooks != nullptr && test_hooks->checkpoint) {
        test_hooks->checkpoint(IndexLoadCheckpoint::file_opened, path);
    }

    return verify_open_index(std::move(owned_descriptor), limits);
}

std::unique_ptr<VerifiedIndexFile> open_verified_index_at(int directory_descriptor,
                                                          std::string_view filename,
                                                          const std::filesystem::path& display_path,
                                                          const ResourceLimits& limits) {
    const std::string owned_filename(filename);
    const auto descriptor = ::openat(directory_descriptor, owned_filename.c_str(),
                                     O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);

    if (descriptor == -1) {
        throw std::runtime_error("Index file cannot be opened for reading: " +
                                 display_path.string());
    }

    return verify_open_index(FileDescriptor(descriptor), limits);
}

struct ValidatedIndexCounts {
    std::uint64_t document_count;
    std::uint64_t vocabulary_count;
    std::size_t document_count_size;
    std::size_t vocabulary_count_size;
};

ResourceLimits replacement_validation_limits(const ResourceLimits& requested_limits) {
    constexpr auto unlimited = std::numeric_limits<std::uint64_t>::max();
    ResourceLimits limits;
    limits.max_document_count = unlimited;
    limits.max_document_bytes = unlimited;
    limits.max_corpus_bytes = unlimited;
    limits.max_serialized_index_bytes =
        std::max(limits.max_serialized_index_bytes, requested_limits.max_serialized_index_bytes);
    limits.max_unique_terms = unlimited;
    limits.max_total_postings = unlimited;
    limits.max_tokens_per_text = unlimited;
    limits.max_total_tokens = unlimited;
    limits.max_metadata_bytes = unlimited;
    limits.max_path_bytes = unlimited;
    limits.max_title_bytes = unlimited;
    limits.max_term_bytes = unlimited;
    return limits;
}

ValidatedIndexCounts read_validated_index_counts(index_storage::BoundedReader& reader,
                                                 const ResourceLimits& limits) {
    const auto document_count = reader.read_uint64();
    const auto vocabulary_count = reader.read_uint64();

    enforce_resource_limit("max_document_count", document_count, limits.max_document_count);
    enforce_resource_limit("max_unique_terms", vocabulary_count, limits.max_unique_terms);
    enforce_resource_limit("max_total_postings", vocabulary_count, limits.max_total_postings);

    if (document_count == 0 && vocabulary_count != 0) {
        throw std::runtime_error("Index with no documents cannot contain terms");
    }

    if (!std::in_range<std::size_t>(document_count) ||
        !std::in_range<std::size_t>(vocabulary_count)) {
        throw std::runtime_error("Index counts cannot be represented");
    }

    if (document_count > reader.remaining_bytes() / minimum_document_bytes) {
        throw std::runtime_error("Document count exceeds remaining file data");
    }

    const auto bytes_after_minimum_documents =
        reader.remaining_bytes() -
        checked_resource_product("document record bytes", document_count, minimum_document_bytes);

    if (vocabulary_count > bytes_after_minimum_documents / minimum_term_bytes) {
        throw std::runtime_error("Vocabulary count exceeds remaining file data");
    }

    return {document_count, vocabulary_count, static_cast<std::size_t>(document_count),
            static_cast<std::size_t>(vocabulary_count)};
}

void validate_verified_index(VerifiedIndexFile& verified, const ResourceLimits& limits) {
    index_storage::BoundedReader reader(verified.input,
                                        verified.serialized_size - header_prefix_bytes);
    const auto counts = read_validated_index_counts(reader, limits);

    ResourceCounter corpus_bytes{"max_corpus_bytes", limits.max_corpus_bytes};
    ResourceCounter metadata_bytes{"max_metadata_bytes", limits.max_metadata_bytes};
    ResourceCounter total_postings{"max_total_postings", limits.max_total_postings};
    ResourceCounter total_tokens{"max_total_tokens", limits.max_total_tokens};

    std::vector<std::size_t> document_lengths(counts.document_count_size, 0);
    std::vector<std::size_t> indexed_document_lengths(counts.document_count_size, 0);
    std::uint64_t total_document_length = 0;

    for (std::size_t index = 0; index < counts.document_count_size; ++index) {
        const auto path_bytes = read_resource_string_length(reader, "max_path_bytes",
                                                            limits.max_path_bytes, metadata_bytes);
        reader.skip_bytes(path_bytes);
        const auto title_bytes = read_resource_string_length(
            reader, "max_title_bytes", limits.max_title_bytes, metadata_bytes);
        reader.skip_bytes(title_bytes);
        const auto body_bytes = read_resource_string_length(
            reader, "max_document_bytes", limits.max_document_bytes, corpus_bytes);
        reader.skip_bytes(body_bytes);

        const auto stored_length = reader.read_uint64();
        enforce_resource_limit("max_tokens_per_text", stored_length, limits.max_tokens_per_text);
        total_tokens.add(stored_length);

        if (!std::in_range<std::size_t>(stored_length)) {
            throw std::runtime_error("Document length cannot be represented");
        }

        total_document_length = checked_resource_sum("total_document_token_count",
                                                     total_document_length, stored_length);
        document_lengths[index] = static_cast<std::size_t>(stored_length);
    }

    std::string previous_term;

    for (std::size_t index = 0; index < counts.vocabulary_count_size; ++index) {
        const auto term_bytes = read_resource_string_length(reader, "max_term_bytes",
                                                            limits.max_term_bytes, metadata_bytes);
        auto term = reader.read_string_bytes(term_bytes);

        if (term.empty()) {
            throw std::runtime_error("Index contains an empty term");
        }

        validate_persisted_utf8(term, "index term");

        if (index != 0 && term <= previous_term) {
            throw std::runtime_error("Index terms are not strictly sorted");
        }

        const auto posting_count = reader.read_uint64();

        if (posting_count == 0) {
            throw std::runtime_error("Invalid posting count");
        }

        total_postings.add(posting_count);

        if (posting_count > counts.document_count) {
            throw std::runtime_error("Invalid posting count");
        }

        if (posting_count > reader.remaining_bytes() / posting_bytes) {
            throw std::runtime_error("Posting count exceeds remaining file data");
        }

        bool first_posting = true;
        std::size_t previous_doc_id = 0;

        for (std::uint64_t position = 0; position < posting_count; ++position) {
            const auto stored_doc_id = reader.read_uint64();
            const auto stored_frequency = reader.read_uint64();

            if (stored_doc_id >= counts.document_count) {
                throw std::runtime_error("Posting contains invalid document ID");
            }

            if (stored_frequency == 0 || !std::in_range<std::size_t>(stored_frequency)) {
                throw std::runtime_error("Posting contains invalid term frequency");
            }

            const auto doc_id = static_cast<std::size_t>(stored_doc_id);
            const auto frequency = static_cast<std::size_t>(stored_frequency);

            if (!first_posting && doc_id <= previous_doc_id) {
                throw std::runtime_error("Posting document IDs are not strictly sorted");
            }

            const auto document_length = document_lengths[doc_id];
            const auto indexed_length = indexed_document_lengths[doc_id];

            if (indexed_length > document_length || frequency > document_length - indexed_length) {
                throw std::runtime_error("Posting frequencies exceed document length");
            }

            indexed_document_lengths[doc_id] += frequency;
            first_posting = false;
            previous_doc_id = doc_id;
        }

        previous_term = std::move(term);
    }

    if (indexed_document_lengths != document_lengths) {
        throw std::runtime_error("Posting frequencies do not match document lengths");
    }

    if (reader.remaining_bytes() != 0) {
        throw std::runtime_error("Index file contains trailing data");
    }
}

struct DestinationSnapshot {
    bool exists{false};
    FileIdentity identity{};
    mode_t permissions{S_IRUSR | S_IWUSR};
    // Keep the descriptor used for validation open until after renameat(). Besides avoiding a
    // pathname reopen, this pins the validated inode so its device/inode pair cannot be recycled
    // while the replacement is being prepared.
    FileDescriptor pinned_descriptor{-1};
};

DestinationSnapshot validate_existing_index_output(int directory_descriptor,
                                                   std::string_view filename,
                                                   const std::filesystem::path& path,
                                                   const ResourceLimits& requested_limits) {
    const std::string owned_filename(filename);
    struct stat directory_entry_status{};

    if (::fstatat(directory_descriptor, owned_filename.c_str(), &directory_entry_status,
                  AT_SYMLINK_NOFOLLOW) == -1) {
        if (errno == ENOENT) {
            return {};
        }

        throw std::system_error(std::error_code(errno, std::generic_category()),
                                "Cannot inspect index output path: " + path.string());
    }

    if (S_ISLNK(directory_entry_status.st_mode)) {
        throw std::runtime_error("Index output path must not be a symbolic link: " + path.string());
    }

    if (!S_ISREG(directory_entry_status.st_mode)) {
        throw std::runtime_error(
            "Refusing to replace an existing path that is not a valid index: " + path.string());
    }

    std::unique_ptr<VerifiedIndexFile> verified;

    try {
        verified = open_verified_index_at(directory_descriptor, filename, path,
                                          replacement_validation_limits(requested_limits));
        const auto opened_status = descriptor_status(verified->descriptor.get(), "index file");

        if (!same_identity(opened_status, identity_of(directory_entry_status))) {
            throw std::runtime_error("Index output path changed during validation");
        }

        validate_verified_index(*verified, replacement_validation_limits(requested_limits));
    } catch (const std::exception& error) {
        const std::string_view message{error.what()};

        if (message.starts_with("Resource limit exceeded:") ||
            message.starts_with("Resource accounting overflow:")) {
            throw;
        }

        throw std::runtime_error(
            "Refusing to replace an existing file that is not a valid index: " + path.string() +
            " (" + error.what() + ")");
    }

    return {true, identity_of(directory_entry_status),
            static_cast<mode_t>(directory_entry_status.st_mode & 0777),
            std::move(verified->descriptor)};
}

void require_destination_unchanged(int directory_descriptor, std::string_view filename,
                                   const std::filesystem::path& path,
                                   const DestinationSnapshot& expected) {
    const std::string owned_filename(filename);
    struct stat status{};

    if (::fstatat(directory_descriptor, owned_filename.c_str(), &status, AT_SYMLINK_NOFOLLOW) ==
        -1) {
        if (!expected.exists && errno == ENOENT) {
            return;
        }

        throw std::runtime_error("Index output path changed before commit: " + path.string());
    }

    const auto current_permissions = static_cast<mode_t>(status.st_mode & 0777);

    if (!expected.exists || !S_ISREG(status.st_mode) || !same_identity(status, expected.identity) ||
        current_permissions != expected.permissions) {
        throw std::runtime_error("Index output path changed before commit: " + path.string());
    }
}

mode_t replacement_permissions(const DestinationSnapshot& destination) noexcept {
    constexpr mode_t private_permissions = S_IRUSR | S_IWUSR;

    if (!destination.exists || (destination.permissions & (S_IRWXG | S_IRWXO)) != 0) {
        return private_permissions;
    }

    return static_cast<mode_t>(destination.permissions & private_permissions);
}

void invoke_test_checkpoint(const IndexPersistenceTestHooks* test_hooks,
                            IndexSaveCheckpoint checkpoint, const std::filesystem::path& directory,
                            std::string_view temporary_name) {
    if (test_hooks == nullptr) {
        return;
    }

    if (test_hooks->checkpoint) {
        test_hooks->checkpoint(checkpoint, directory, temporary_name);
    }

    if (test_hooks->fail_at == checkpoint) {
        throw std::runtime_error("Injected index persistence failure");
    }
}

[[nodiscard]] bool test_operation_failure_is_injected(const IndexPersistenceTestHooks* test_hooks,
                                                      IndexSaveOperation operation) noexcept {
    return test_hooks != nullptr && test_hooks->fail_operation == operation;
}

void inject_test_operation_failure(const IndexPersistenceTestHooks* test_hooks,
                                   IndexSaveOperation operation,
                                   std::string_view operation_description) {
    if (test_operation_failure_is_injected(test_hooks, operation)) {
        throw std::system_error(std::make_error_code(std::errc::io_error),
                                "Injected failure while " + std::string(operation_description));
    }
}

struct AllocationFailureErrors {
    IndexSaveError not_committed{"Index was not committed because memory allocation failed",
                                 IndexSaveState::not_committed};
    IndexSaveError commit_unknown{
        "Index commit outcome is unknown because memory allocation failed",
        IndexSaveState::commit_unknown};
    IndexSaveError committed_not_durable{
        "Index was committed, but durability was not confirmed because memory allocation failed",
        IndexSaveState::committed_not_durable};
    IndexSaveError committed_and_durable{
        "Index was committed and durable before memory allocation failed",
        IndexSaveState::committed_and_durable};

    [[nodiscard]] const IndexSaveError& for_state(IndexSaveState state) const noexcept {
        switch (state) {
        case IndexSaveState::not_committed:
            return not_committed;
        case IndexSaveState::commit_unknown:
            return commit_unknown;
        case IndexSaveState::committed_not_durable:
            return committed_not_durable;
        case IndexSaveState::committed_and_durable:
            return committed_and_durable;
        }

        return commit_unknown;
    }
};

const AllocationFailureErrors& allocation_failure_errors() {
    // Force construction before save_impl performs filesystem changes. std::runtime_error's copy
    // constructor is noexcept, so a later persistent allocation failure can still throw a
    // state-bearing preallocated error.
    static const AllocationFailureErrors errors;
    return errors;
}
} // namespace

IndexSaveState SearchEngine::save(const std::filesystem::path& path) const {
    return save(path, resource_limits_);
}

IndexSaveState SearchEngine::save(const std::filesystem::path& path,
                                  const ResourceLimits& limits) const {
    const auto& allocation_errors = allocation_failure_errors();
    auto operation_state = IndexSaveState::not_committed;

    try {
        return save_impl(path, limits, nullptr, operation_state);
    } catch (const IndexSaveError&) {
        throw;
    } catch (const std::bad_alloc&) {
        throw allocation_errors.for_state(operation_state);
    } catch (const std::exception& error) {
        throw IndexSaveError(error.what(), operation_state);
    } catch (...) {
        throw IndexSaveError("Unknown failure while saving index", operation_state);
    }
}

IndexSaveState SearchEngine::save_for_testing(const std::filesystem::path& path,
                                              const ResourceLimits& limits,
                                              const IndexPersistenceTestHooks& test_hooks) const {
    const auto& allocation_errors = allocation_failure_errors();
    auto operation_state = IndexSaveState::not_committed;

    try {
        return save_impl(path, limits, &test_hooks, operation_state);
    } catch (const IndexSaveError&) {
        throw;
    } catch (const std::bad_alloc&) {
        throw allocation_errors.for_state(operation_state);
    } catch (const std::exception& error) {
        throw IndexSaveError(error.what(), operation_state);
    } catch (...) {
        throw IndexSaveError("Unknown failure while saving index", operation_state);
    }
}

IndexSaveState SearchEngine::save_impl(const std::filesystem::path& path,
                                       const ResourceLimits& limits,
                                       const IndexPersistenceTestHooks* test_hooks,
                                       IndexSaveState& operation_state) const {
    reject_embedded_nul(path, "Index output");

    if (path.extension() != ".mse") {
        throw std::runtime_error("Index output path must use the .mse extension: " + path.string());
    }

    if (documents_.size() != document_lengths_.size()) {
        throw std::runtime_error("Search engine state is inconsistent");
    }

    const auto document_count = size_as_resource_value(documents_.size(), "max_document_count");
    const auto unique_term_count =
        size_as_resource_value(postings_by_term_.size(), "max_unique_terms");
    enforce_resource_limit("max_document_count", document_count, limits.max_document_count);
    enforce_resource_limit("max_unique_terms", unique_term_count, limits.max_unique_terms);

    ResourceCounter corpus_bytes{"max_corpus_bytes", limits.max_corpus_bytes};
    ResourceCounter metadata_bytes{"max_metadata_bytes", limits.max_metadata_bytes};
    ResourceCounter total_postings{"max_total_postings", limits.max_total_postings};
    ResourceCounter total_tokens{"max_total_tokens", limits.max_total_tokens};
    ResourceCounter serialized_bytes{"max_serialized_index_bytes",
                                     limits.max_serialized_index_bytes};

    serialized_bytes.add(fixed_index_file_bytes);

    for (std::size_t doc_id = 0; doc_id < documents_.size(); ++doc_id) {
        const auto& document = documents_[doc_id];
        const auto path_bytes = size_as_resource_value(document.path.size(), "max_path_bytes");
        const auto title_bytes = size_as_resource_value(document.title.size(), "max_title_bytes");
        const auto body_bytes = size_as_resource_value(document.body.size(), "max_document_bytes");

        enforce_resource_limit("max_path_bytes", path_bytes, limits.max_path_bytes);
        enforce_resource_limit("max_title_bytes", title_bytes, limits.max_title_bytes);
        enforce_resource_limit("max_document_bytes", body_bytes, limits.max_document_bytes);
        validate_persisted_utf8(document.body, "document body");
        metadata_bytes.add(path_bytes);
        metadata_bytes.add(title_bytes);
        corpus_bytes.add(body_bytes);

        add_serialized_string_size(serialized_bytes, path_bytes);
        add_serialized_string_size(serialized_bytes, title_bytes);
        add_serialized_string_size(serialized_bytes, body_bytes);
        serialized_bytes.add(8);

        if (!std::in_range<std::uint64_t>(document_lengths_[doc_id])) {
            throw std::runtime_error("Document length is too large to save");
        }

        const auto document_token_count = static_cast<std::uint64_t>(document_lengths_[doc_id]);
        enforce_resource_limit("max_tokens_per_text", document_token_count,
                               limits.max_tokens_per_text);
        total_tokens.add(document_token_count);
    }

    std::vector<std::size_t> indexed_document_lengths(documents_.size(), 0);

    for (const auto& [term, postings] : postings_by_term_) {
        if (term.empty()) {
            throw std::runtime_error("Index contains an empty term");
        }

        validate_persisted_utf8(term, "index term");

        const auto term_bytes = size_as_resource_value(term.size(), "max_term_bytes");
        enforce_resource_limit("max_term_bytes", term_bytes, limits.max_term_bytes);
        metadata_bytes.add(term_bytes);
        add_serialized_string_size(serialized_bytes, term_bytes);
        serialized_bytes.add(8);

        if (postings.empty() || postings.size() > documents_.size()) {
            throw std::runtime_error("Invalid posting count");
        }

        const auto posting_count = size_as_resource_value(postings.size(), "max_total_postings");
        total_postings.add(posting_count);
        serialized_bytes.add_product(posting_count, posting_bytes);

        bool first_posting = true;
        DocumentId previous_doc_id = 0;

        for (const auto& posting : postings) {
            if (posting.doc_id >= documents_.size()) {
                throw std::runtime_error("Posting contains invalid document ID");
            }

            if (posting.term_frequency == 0 ||
                !std::in_range<std::uint64_t>(posting.term_frequency)) {
                throw std::runtime_error("Posting contains invalid term frequency");
            }

            if (!std::in_range<std::uint64_t>(posting.doc_id)) {
                throw std::runtime_error("Posting document ID is too large to save");
            }

            if (!first_posting && posting.doc_id <= previous_doc_id) {
                throw std::runtime_error("Posting document IDs are not strictly sorted");
            }

            first_posting = false;
            previous_doc_id = posting.doc_id;

            const auto document_length = document_lengths_[posting.doc_id];
            const auto indexed_length = indexed_document_lengths[posting.doc_id];

            if (indexed_length > document_length ||
                posting.term_frequency > document_length - indexed_length) {
                throw std::runtime_error("Posting frequencies do not match document lengths");
            }

            indexed_document_lengths[posting.doc_id] += posting.term_frequency;
        }
    }

    if (indexed_document_lengths != document_lengths_) {
        throw std::runtime_error("Posting frequencies do not match document lengths");
    }

    auto directory_path = path.parent_path();

    if (directory_path.empty()) {
        directory_path = ".";
    }

    const auto filename = path.filename().string();

    if (filename.empty() || filename == "." || filename == "..") {
        throw std::runtime_error("Index output path must name a file: " + path.string());
    }

    auto directory_descriptor = open_parent_directory(directory_path);
    const auto destination =
        validate_existing_index_output(directory_descriptor.get(), filename, path, limits);

    using TermEntry = std::pair<const std::string, std::vector<Posting>>;
    std::vector<const TermEntry*> terms;
    terms.reserve(postings_by_term_.size());

    for (const auto& entry : postings_by_term_) {
        terms.push_back(&entry);
    }

    // The comparator orders by term bytes, never by pointer value; serialization is deterministic.
    // NOLINTNEXTLINE(bugprone-nondeterministic-pointer-iteration-order)
    std::sort(terms.begin(), terms.end(),
              [](const auto* left, const auto* right) { return left->first < right->first; });

    auto temporary = create_temporary_file(directory_descriptor.get(), test_hooks);
    invoke_test_checkpoint(test_hooks, IndexSaveCheckpoint::temporary_file_created, directory_path,
                           temporary.name());

    ChecksummedDescriptorWriter writer(temporary.descriptor());
    writer.write_bytes(std::string_view(index_format::magic.data(), index_format::magic.size()));
    writer.write_uint32(index_format::format_version);
    writer.write_uint32(index_format::analyzer_version);
    writer.write_uint64(static_cast<std::uint64_t>(documents_.size()));
    writer.write_uint64(static_cast<std::uint64_t>(postings_by_term_.size()));

    for (std::size_t doc_id = 0; doc_id < documents_.size(); ++doc_id) {
        const auto& document = documents_[doc_id];

        writer.write_string(document.path);
        writer.write_string(document.title);
        writer.write_string(document.body);
        writer.write_uint64(static_cast<std::uint64_t>(document_lengths_[doc_id]));
    }

    for (const auto* entry : terms) {
        const auto& term = entry->first;
        const auto& postings = entry->second;

        writer.write_string(term);
        writer.write_uint64(static_cast<std::uint64_t>(postings.size()));

        for (const auto& posting : postings) {
            writer.write_uint64(static_cast<std::uint64_t>(posting.doc_id));
            writer.write_uint64(static_cast<std::uint64_t>(posting.term_frequency));
        }
    }

    writer.finish_checksummed_payload();
    const auto expected_payload_bytes = serialized_bytes.value() - index_format::checksum_size;
    const auto payload_status = descriptor_status(temporary.descriptor(), "temporary index file");
    const auto payload_size = regular_file_size(payload_status, "Temporary index file");

    if (!same_identity(payload_status, temporary.identity()) ||
        payload_size != expected_payload_bytes || writer.byte_count() != expected_payload_bytes) {
        throw std::runtime_error("Serialized index size or identity does not match its "
                                 "validated state");
    }

    writer.write_uint32(writer.checksum());
    writer.flush();

    const auto final_status = descriptor_status(temporary.descriptor(), "temporary index file");
    const auto final_size = regular_file_size(final_status, "Temporary index file");

    if (!same_identity(final_status, temporary.identity()) ||
        final_size != serialized_bytes.value() || writer.byte_count() != serialized_bytes.value()) {
        throw std::runtime_error("Final index size or identity does not match its validated state");
    }

    if (::fchmod(temporary.descriptor(), replacement_permissions(destination)) == -1) {
        throw std::system_error(std::error_code(errno, std::generic_category()),
                                "Failed to set private index permissions");
    }

    invoke_test_checkpoint(test_hooks, IndexSaveCheckpoint::before_file_sync, directory_path,
                           temporary.name());
    inject_test_operation_failure(test_hooks, IndexSaveOperation::synchronize_file,
                                  "synchronizing the temporary index");
    synchronize_index_file(temporary.descriptor(), path);
    invoke_test_checkpoint(test_hooks, IndexSaveCheckpoint::before_rename, directory_path,
                           temporary.name());
    temporary.require_owned_entry();
    require_destination_unchanged(directory_descriptor.get(), filename, path, destination);

    operation_state = IndexSaveState::commit_unknown;
    std::error_code rename_error;

    if (test_operation_failure_is_injected(test_hooks, IndexSaveOperation::rename_commit)) {
        rename_error = std::make_error_code(std::errc::io_error);
    } else if (::renameat(directory_descriptor.get(), temporary.name().c_str(),
                          directory_descriptor.get(), filename.c_str()) == -1) {
        rename_error = std::error_code(errno, std::generic_category());
    }

    if (rename_error) {
        throw IndexSaveError("Index commit outcome is unknown after renameat failed: " +
                                 rename_error.message(),
                             IndexSaveState::commit_unknown);
    }

    temporary.release_after_commit();
    operation_state = IndexSaveState::committed_not_durable;

    if (test_operation_failure_is_injected(test_hooks,
                                           IndexSaveOperation::allocation_after_rename)) {
        throw std::bad_alloc{};
    }

    // Keep the synchronized inode pinned through renameat(). Once the namespace commit succeeds,
    // attempt every remaining durability step even if an earlier one reports an error: a close
    // failure must not prevent synchronization of the retained directory descriptor.
    std::exception_ptr durability_failure;

    try {
        invoke_test_checkpoint(test_hooks, IndexSaveCheckpoint::after_rename, directory_path,
                               temporary.name());
    } catch (...) {
        durability_failure = std::current_exception();
    }

    try {
        temporary.close_descriptor(
            test_operation_failure_is_injected(test_hooks, IndexSaveOperation::close_temporary));
    } catch (...) {
        if (durability_failure == nullptr) {
            durability_failure = std::current_exception();
        }
    }

    try {
        invoke_test_checkpoint(test_hooks, IndexSaveCheckpoint::before_directory_sync,
                               directory_path, temporary.name());
        inject_test_operation_failure(test_hooks, IndexSaveOperation::synchronize_directory,
                                      "synchronizing the index directory");
        synchronize_parent_directory(directory_descriptor.get(), directory_path);
    } catch (...) {
        if (durability_failure == nullptr) {
            durability_failure = std::current_exception();
        }
    }

    if (durability_failure != nullptr) {
        try {
            std::rethrow_exception(durability_failure);
        } catch (const std::exception& error) {
            throw IndexSaveError("Index was committed, but durability was not confirmed: " +
                                     std::string(error.what()),
                                 IndexSaveState::committed_not_durable);
        } catch (...) {
            throw IndexSaveError(
                "Index was committed, but durability was not confirmed: unknown failure",
                IndexSaveState::committed_not_durable);
        }
    }

    operation_state = IndexSaveState::committed_and_durable;
    return operation_state;
}

SearchEngine SearchEngine::load(const std::filesystem::path& path) {
    return load_impl(path, default_resource_limits, nullptr);
}

SearchEngine SearchEngine::load(const std::filesystem::path& path, const ResourceLimits& limits) {
    return load_impl(path, limits, nullptr);
}

SearchEngine SearchEngine::load_for_testing(const std::filesystem::path& path,
                                            const ResourceLimits& limits,
                                            const IndexLoadTestHooks& test_hooks) {
    return load_impl(path, limits, &test_hooks);
}

SearchEngine SearchEngine::load_impl(const std::filesystem::path& path,
                                     const ResourceLimits& limits,
                                     const IndexLoadTestHooks* test_hooks) {
    auto verified = open_verified_index(path, limits, test_hooks);
    index_storage::BoundedReader reader(verified->input,
                                        verified->serialized_size - header_prefix_bytes);
    const auto counts = read_validated_index_counts(reader, limits);
    const auto document_count = counts.document_count;
    const auto document_count_size = counts.document_count_size;

    ResourceCounter corpus_bytes{"max_corpus_bytes", limits.max_corpus_bytes};
    ResourceCounter metadata_bytes{"max_metadata_bytes", limits.max_metadata_bytes};
    ResourceCounter total_postings{"max_total_postings", limits.max_total_postings};
    ResourceCounter total_tokens{"max_total_tokens", limits.max_total_tokens};

    SearchEngine engine;
    engine.resource_limits_ = limits;
    engine.documents_.reserve(document_count_size);
    engine.document_lengths_.reserve(document_count_size);

    std::uint64_t total_document_length = 0;

    for (std::size_t index = 0; index < document_count_size; ++index) {
        Document document;

        document.path =
            read_resource_string(reader, "max_path_bytes", limits.max_path_bytes, metadata_bytes);
        document.title =
            read_resource_string(reader, "max_title_bytes", limits.max_title_bytes, metadata_bytes);
        document.body = read_resource_string(reader, "max_document_bytes",
                                             limits.max_document_bytes, corpus_bytes);
        validate_persisted_utf8(document.body, "document body");

        const auto stored_length = reader.read_uint64();
        enforce_resource_limit("max_tokens_per_text", stored_length, limits.max_tokens_per_text);
        total_tokens.add(stored_length);

        if (!std::in_range<std::size_t>(stored_length)) {
            throw std::runtime_error("Document length cannot be represented");
        }

        const auto document_length = static_cast<std::size_t>(stored_length);
        total_document_length = checked_resource_sum("total_document_token_count",
                                                     total_document_length, stored_length);

        engine.documents_.push_back(std::move(document));
        engine.document_lengths_.push_back(document_length);
    }

    if (!engine.documents_.empty()) {
        engine.average_document_length_ = static_cast<double>(total_document_length) /
                                          static_cast<double>(engine.documents_.size());
    }

    const auto vocabulary_count_size = counts.vocabulary_count_size;

    engine.postings_by_term_.reserve(vocabulary_count_size);

    std::vector<std::size_t> indexed_document_lengths(document_count_size, 0);
    const std::string* previous_term = nullptr;

    for (std::size_t index = 0; index < vocabulary_count_size; ++index) {
        auto term =
            read_resource_string(reader, "max_term_bytes", limits.max_term_bytes, metadata_bytes);

        if (term.empty()) {
            throw std::runtime_error("Index contains an empty term");
        }

        validate_persisted_utf8(term, "index term");

        if (previous_term != nullptr && term <= *previous_term) {
            throw std::runtime_error("Index terms are not strictly sorted");
        }

        const auto posting_count = reader.read_uint64();

        if (posting_count == 0) {
            throw std::runtime_error("Invalid posting count");
        }

        total_postings.add(posting_count);

        if (posting_count > document_count) {
            throw std::runtime_error("Invalid posting count");
        }

        if (!std::in_range<std::size_t>(posting_count)) {
            throw std::runtime_error("Posting count cannot be represented");
        }

        if (posting_count > reader.remaining_bytes() / posting_bytes) {
            throw std::runtime_error("Posting count exceeds remaining file data");
        }

        std::vector<Posting> postings;
        postings.reserve(static_cast<std::size_t>(posting_count));

        for (std::uint64_t position = 0; position < posting_count; ++position) {
            const auto stored_doc_id = reader.read_uint64();
            const auto stored_frequency = reader.read_uint64();

            if (stored_doc_id >= document_count) {
                throw std::runtime_error("Posting contains invalid document ID");
            }

            if (stored_frequency == 0 || !std::in_range<std::size_t>(stored_frequency)) {
                throw std::runtime_error("Posting contains invalid term frequency");
            }

            const auto doc_id = static_cast<std::size_t>(stored_doc_id);
            const auto frequency = static_cast<std::size_t>(stored_frequency);

            if (!postings.empty() && doc_id <= postings.back().doc_id) {
                throw std::runtime_error("Posting document IDs are not strictly sorted");
            }

            const auto document_length = engine.document_lengths_[doc_id];
            const auto indexed_length = indexed_document_lengths[doc_id];

            if (indexed_length > document_length || frequency > document_length - indexed_length) {
                throw std::runtime_error("Posting frequencies exceed document length");
            }

            indexed_document_lengths[doc_id] += frequency;
            postings.push_back({doc_id, frequency});
        }

        const auto insertion =
            engine.postings_by_term_.emplace(std::move(term), std::move(postings));

        if (!insertion.second) {
            throw std::runtime_error("Index contains a duplicate term");
        }

        previous_term = &insertion.first->first;
    }

    if (indexed_document_lengths != engine.document_lengths_) {
        throw std::runtime_error("Posting frequencies do not match document lengths");
    }

    if (reader.remaining_bytes() != 0) {
        throw std::runtime_error("Index file contains trailing data");
    }

    return engine;
}
