#include "index_format.hpp"
#include "index_storage.hpp"
#include "search_engine.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {
class FileDescriptor {
  public:
    explicit FileDescriptor(int value) noexcept : value_(value) {}

    FileDescriptor(const FileDescriptor&) = delete;
    FileDescriptor& operator=(const FileDescriptor&) = delete;

    ~FileDescriptor() {
        if (value_ != -1) {
            static_cast<void>(::close(value_));
        }
    }

    [[nodiscard]] int get() const noexcept {
        return value_;
    }

    void close(const std::filesystem::path& path) {
        const auto value = std::exchange(value_, -1);

        if (::close(value) == -1) {
            throw std::system_error(std::error_code(errno, std::generic_category()),
                                    "Failed to close synchronized index path: " + path.string());
        }
    }

  private:
    int value_;
};

[[nodiscard]] int open_for_synchronization(const std::filesystem::path& path, int flags) {
#ifdef O_CLOEXEC
    flags |= O_CLOEXEC;
#endif

    const auto descriptor = ::open(path.c_str(), flags);

    if (descriptor == -1) {
        throw std::system_error(std::error_code(errno, std::generic_category()),
                                "Failed to open index path for synchronization: " + path.string());
    }

    return descriptor;
}

void synchronize_index_file(const std::filesystem::path& path) {
    FileDescriptor descriptor(open_for_synchronization(path, O_RDONLY));

#if defined(__APPLE__)
    const auto result = ::fcntl(descriptor.get(), F_FULLFSYNC);
#else
    const auto result = ::fsync(descriptor.get());
#endif

    if (result == -1) {
        throw std::system_error(std::error_code(errno, std::generic_category()),
                                "Failed to synchronize index file: " + path.string());
    }

    descriptor.close(path);
}

void synchronize_parent_directory(const std::filesystem::path& path) {
    auto directory = path.parent_path();

    if (directory.empty()) {
        directory = ".";
    }

    auto flags = O_RDONLY;

#ifdef O_DIRECTORY
    flags |= O_DIRECTORY;
#endif

    FileDescriptor descriptor(open_for_synchronization(directory, flags));

    if (::fsync(descriptor.get()) == -1) {
        throw std::system_error(std::error_code(errno, std::generic_category()),
                                "Failed to synchronize index directory: " + directory.string());
    }

    descriptor.close(directory);
}

std::filesystem::path make_temporary_index_path(const std::filesystem::path& path) {
    auto temporary_path = path;
    temporary_path +=
        ".tmp." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    return temporary_path;
}
} // namespace

void SearchEngine::save(const std::filesystem::path& path) const {
    if (documents_.size() != document_lengths_.size()) {
        throw std::runtime_error("Search engine state is inconsistent");
    }

    if (std::cmp_greater(documents_.size(), index_format::max_document_count)) {
        throw std::runtime_error("Document count exceeds limit");
    }

    if (std::cmp_greater(index_.postings_by_term_.size(), index_format::max_vocabulary_count)) {
        throw std::runtime_error("Vocabulary count exceeds limit");
    }

    for (std::size_t doc_id = 0; doc_id < documents_.size(); ++doc_id) {
        const auto& document = documents_[doc_id];

        if (std::cmp_greater(document.path.size(), index_format::max_path_length)) {
            throw std::runtime_error("Document path exceeds limit");
        }

        if (std::cmp_greater(document.title.size(), index_format::max_title_length)) {
            throw std::runtime_error("Document title exceeds limit");
        }

        if (std::cmp_greater(document.body.size(), index_format::max_body_length)) {
            throw std::runtime_error("Document body exceeds limit");
        }

        if (!std::in_range<std::uint64_t>(document_lengths_[doc_id])) {
            throw std::runtime_error("Document length is too large to save");
        }
    }

    std::vector<std::string> terms;
    terms.reserve(index_.postings_by_term_.size());

    std::vector<std::size_t> indexed_document_lengths(documents_.size(), 0);
    std::uint64_t total_posting_count = 0;

    for (const auto& [term, postings] : index_.postings_by_term_) {
        if (term.empty()) {
            throw std::runtime_error("Index contains an empty term");
        }

        if (std::cmp_greater(term.size(), index_format::max_term_length)) {
            throw std::runtime_error("Term length exceeds limit");
        }

        if (postings.empty() || postings.size() > documents_.size()) {
            throw std::runtime_error("Invalid posting count");
        }

        const auto remaining_posting_count =
            index_format::max_total_posting_count - total_posting_count;

        if (std::cmp_greater(postings.size(), remaining_posting_count)) {
            throw std::runtime_error("Total posting count exceeds limit");
        }

        total_posting_count += static_cast<std::uint64_t>(postings.size());
        terms.push_back(term);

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

    std::sort(terms.begin(), terms.end());

    const auto temporary_path = make_temporary_index_path(path);

    try {
        std::ofstream output(temporary_path, std::ios::binary | std::ios::trunc);

        if (!output) {
            throw std::runtime_error("Index file cannot be opened for writing: " + path.string());
        }

        output.write(index_format::magic.data(),
                     static_cast<std::streamsize>(index_format::magic.size()));

        if (!output) {
            throw std::runtime_error("Failed to write index magic");
        }

        index_storage::write_uint32(output, index_format::version);
        index_storage::write_uint64(output, static_cast<std::uint64_t>(documents_.size()));
        index_storage::write_uint64(output,
                                    static_cast<std::uint64_t>(index_.postings_by_term_.size()));

        for (std::size_t doc_id = 0; doc_id < documents_.size(); ++doc_id) {
            const auto& document = documents_[doc_id];

            index_storage::write_string(output, document.path);
            index_storage::write_string(output, document.title);
            index_storage::write_string(output, document.body);
            index_storage::write_uint64(output,
                                        static_cast<std::uint64_t>(document_lengths_[doc_id]));
        }

        for (const auto& term : terms) {
            const auto& postings = index_.postings_by_term_.at(term);

            index_storage::write_string(output, term);
            index_storage::write_uint64(output, static_cast<std::uint64_t>(postings.size()));

            for (const auto& posting : postings) {
                index_storage::write_uint64(output, static_cast<std::uint64_t>(posting.doc_id));
                index_storage::write_uint64(output,
                                            static_cast<std::uint64_t>(posting.term_frequency));
            }
        }

        output.close();

        if (!output) {
            throw std::runtime_error("Failed to finalize index file: " + path.string());
        }

        const auto serialized_size = std::filesystem::file_size(temporary_path);

        if (!std::in_range<std::uint64_t>(serialized_size)) {
            throw std::runtime_error("Index file is too large to checksum");
        }

        std::ifstream checksum_input(temporary_path, std::ios::binary);

        if (!checksum_input) {
            throw std::runtime_error("Failed to reopen temporary index file");
        }

        const auto checksum = index_storage::calculate_crc32(
            checksum_input, static_cast<std::uint64_t>(serialized_size));

        checksum_input.close();

        std::ofstream checksum_output(temporary_path, std::ios::binary | std::ios::app);

        if (!checksum_output) {
            throw std::runtime_error("Failed to reopen temporary index file");
        }

        index_storage::write_uint32(checksum_output, checksum);
        checksum_output.close();

        if (!checksum_output) {
            throw std::runtime_error("Failed to finalize index checksum: " + path.string());
        }

        synchronize_index_file(temporary_path);
        std::filesystem::rename(temporary_path, path);
        synchronize_parent_directory(path);
    } catch (...) {
        std::error_code ignored_error;
        std::filesystem::remove(temporary_path, ignored_error);
        throw;
    }
}

SearchEngine SearchEngine::load(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);

    if (!input) {
        throw std::runtime_error("Index file cannot be opened for reading: " + path.string());
    }

    std::array<char, 8> magic{};

    input.read(magic.data(), static_cast<std::streamsize>(magic.size()));

    if (!input) {
        throw std::runtime_error("Index file is truncated");
    }

    if (magic != index_format::magic) {
        throw std::runtime_error("Invalid index magic");
    }

    const auto version = index_storage::read_uint32(input);

    const bool has_checksum = version == index_format::version;

    if (!has_checksum && version != index_format::version_without_checksum) {
        throw std::runtime_error("Unsupported index version");
    }

    const auto file_size = std::filesystem::file_size(path);

    if (!std::in_range<std::uint64_t>(file_size)) {
        throw std::runtime_error("Index file is too large");
    }

    const auto index_file_size = static_cast<std::uint64_t>(file_size);

    if (has_checksum && index_file_size < index_format::checksum_size) {
        throw std::runtime_error("Index file is truncated");
    }

    const auto serialized_size =
        has_checksum ? index_file_size - index_format::checksum_size : index_file_size;
    const auto header_prefix_size =
        static_cast<std::uint64_t>(index_format::magic.size()) + std::uint64_t{4};

    if (serialized_size < header_prefix_size) {
        throw std::runtime_error("Index file is truncated");
    }

    index_storage::Crc32 checksum;

    if (has_checksum) {
        checksum.update(std::string_view(magic.data(), magic.size()));
        checksum.update_uint32(version);
    }

    index_storage::BoundedReader reader(input, serialized_size - header_prefix_size,
                                        has_checksum ? &checksum : nullptr);

    const auto document_count = reader.read_uint64();
    const auto vocabulary_count = reader.read_uint64();

    if (document_count > index_format::max_document_count) {
        throw std::runtime_error("Document count exceeds limit");
    }

    if (vocabulary_count > index_format::max_vocabulary_count) {
        throw std::runtime_error("Vocabulary count exceeds limit");
    }

    if (!std::in_range<std::size_t>(document_count) ||
        !std::in_range<std::size_t>(vocabulary_count)) {
        throw std::runtime_error("Index counts cannot be represented");
    }

    constexpr std::uint64_t minimum_document_bytes = 32;
    constexpr std::uint64_t minimum_term_bytes = 32;

    if (document_count > reader.remaining_bytes() / minimum_document_bytes) {
        throw std::runtime_error("Document count exceeds remaining file data");
    }

    const auto bytes_after_minimum_documents =
        reader.remaining_bytes() - document_count * minimum_document_bytes;

    if (vocabulary_count > bytes_after_minimum_documents / minimum_term_bytes) {
        throw std::runtime_error("Vocabulary count exceeds remaining file data");
    }

    const auto document_count_size = static_cast<std::size_t>(document_count);

    SearchEngine engine;
    engine.documents_.reserve(document_count_size);
    engine.document_lengths_.reserve(document_count_size);

    std::size_t total_document_length = 0;

    for (std::size_t index = 0; index < document_count_size; ++index) {
        Document document;

        document.path = reader.read_string(index_format::max_path_length);
        document.title = reader.read_string(index_format::max_title_length);
        document.body = reader.read_string(index_format::max_body_length);

        const auto stored_length = reader.read_uint64();

        if (!std::in_range<std::size_t>(stored_length)) {
            throw std::runtime_error("Document length cannot be represented");
        }

        const auto document_length = static_cast<std::size_t>(stored_length);

        if (document_length > std::numeric_limits<std::size_t>::max() - total_document_length) {
            throw std::runtime_error("Total document length is too large");
        }

        total_document_length += document_length;

        engine.documents_.push_back(std::move(document));
        engine.document_lengths_.push_back(document_length);
    }

    if (!engine.documents_.empty()) {
        engine.average_document_length_ = static_cast<double>(total_document_length) /
                                          static_cast<double>(engine.documents_.size());
    }

    const auto vocabulary_count_size = static_cast<std::size_t>(vocabulary_count);

    engine.index_.postings_by_term_.reserve(vocabulary_count_size);

    std::vector<std::size_t> indexed_document_lengths(document_count_size, 0);
    std::uint64_t total_posting_count = 0;
    std::string previous_term;

    for (std::size_t index = 0; index < vocabulary_count_size; ++index) {
        auto term = reader.read_string(index_format::max_term_length);

        if (term.empty()) {
            throw std::runtime_error("Index contains an empty term");
        }

        if (index > 0 && term <= previous_term) {
            throw std::runtime_error("Index terms are not strictly sorted");
        }

        const auto posting_count = reader.read_uint64();

        if (posting_count == 0 || posting_count > document_count) {
            throw std::runtime_error("Invalid posting count");
        }

        if (posting_count > index_format::max_total_posting_count - total_posting_count) {
            throw std::runtime_error("Total posting count exceeds limit");
        }

        if (!std::in_range<std::size_t>(posting_count)) {
            throw std::runtime_error("Posting count cannot be represented");
        }

        constexpr std::uint64_t posting_bytes = 16;

        if (posting_count > reader.remaining_bytes() / posting_bytes) {
            throw std::runtime_error("Posting count exceeds remaining file data");
        }

        total_posting_count += posting_count;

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

        previous_term = term;

        const auto insertion =
            engine.index_.postings_by_term_.emplace(std::move(term), std::move(postings));

        if (!insertion.second) {
            throw std::runtime_error("Index contains a duplicate term");
        }
    }

    if (indexed_document_lengths != engine.document_lengths_) {
        throw std::runtime_error("Posting frequencies do not match document lengths");
    }

    if (reader.remaining_bytes() != 0) {
        throw std::runtime_error("Index file contains trailing data");
    }

    if (has_checksum && index_storage::read_uint32(input) != checksum.value()) {
        throw std::runtime_error("Index checksum mismatch");
    }

    const auto trailing_byte = input.peek();

    if (trailing_byte != std::istream::traits_type::eof()) {
        throw std::runtime_error("Index file contains trailing data");
    }

    if (input.bad()) {
        throw std::runtime_error("Failed while checking end of index file");
    }

    return engine;
}
