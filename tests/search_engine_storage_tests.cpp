#include "index_format.hpp"
#include "index_persistence_test.hpp"
#include "index_storage.hpp"
#include "search_engine.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <mutex>
#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace {
class TestDirectory {
  public:
    explicit TestDirectory(std::string_view name)
        : path_(std::filesystem::temp_directory_path() / name) {
        std::filesystem::remove_all(path_);
        std::filesystem::create_directories(path_);
    }

    TestDirectory(const TestDirectory&) = delete;
    TestDirectory& operator=(const TestDirectory&) = delete;

    ~TestDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }

    [[nodiscard]] const std::filesystem::path& path() const noexcept {
        return path_;
    }

  private:
    std::filesystem::path path_;
};

class UmaskGuard {
  public:
    explicit UmaskGuard(mode_t replacement) : original_(::umask(replacement)) {}

    UmaskGuard(const UmaskGuard&) = delete;
    UmaskGuard& operator=(const UmaskGuard&) = delete;

    ~UmaskGuard() {
        static_cast<void>(::umask(original_));
    }

  private:
    mode_t original_;
};

std::string read_file_bytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);

    if (!input) {
        throw std::runtime_error("Test file cannot be opened");
    }

    return {
        std::istreambuf_iterator<char>{input},
        std::istreambuf_iterator<char>{},
    };
}

std::string bytes_to_hex(std::string_view bytes) {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string result;
    result.reserve(bytes.size() * 2U);

    for (const auto value : bytes) {
        const auto byte = static_cast<unsigned char>(value);
        result.push_back(digits[static_cast<std::size_t>(byte >> 4U)]);
        result.push_back(digits[static_cast<std::size_t>(byte & 0x0FU)]);
    }

    return result;
}

mode_t file_permissions(const std::filesystem::path& path) {
    struct stat status{};

    if (::lstat(path.c_str(), &status) == -1) {
        throw std::runtime_error("Test file cannot be inspected");
    }

    return static_cast<mode_t>(status.st_mode & 0777);
}

bool directory_entry_is_missing(const std::filesystem::path& path) {
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    return status.type() == std::filesystem::file_type::not_found ||
           error == std::make_error_code(std::errc::no_such_file_or_directory);
}

void write_index_header(std::ostream& output, std::uint64_t document_count,
                        std::uint64_t vocabulary_count,
                        std::uint32_t analyzer_version = index_format::analyzer_version) {
    output.write(index_format::magic.data(),
                 static_cast<std::streamsize>(index_format::magic.size()));
    index_storage::write_uint32(output, index_format::format_version);
    index_storage::write_uint32(output, analyzer_version);
    index_storage::write_uint64(output, document_count);
    index_storage::write_uint64(output, vocabulary_count);
}

void append_index_checksum(const std::filesystem::path& path) {
    const auto file_size = std::filesystem::file_size(path);

    if (file_size > std::numeric_limits<std::uint64_t>::max()) {
        throw std::runtime_error("Test index is too large");
    }

    std::ifstream input(path, std::ios::binary);

    if (!input) {
        throw std::runtime_error("Test index cannot be opened");
    }

    const auto checksum =
        index_storage::calculate_crc32(input, static_cast<std::uint64_t>(file_size));

    input.close();

    std::ofstream output(path, std::ios::binary | std::ios::app);

    if (!output) {
        throw std::runtime_error("Test index cannot be opened");
    }

    index_storage::write_uint32(output, checksum);
}

void check_checksum_mismatch(const std::filesystem::path& path) {
    try {
        const auto loaded = SearchEngine::load(path);
        static_cast<void>(loaded);
        FAIL("Expected index checksum mismatch");
    } catch (const std::runtime_error& error) {
        CHECK(std::string(error.what()) == "Index checksum mismatch");
    }
}

void check_unsupported_format_version(const std::filesystem::path& path, std::uint32_t version) {
    try {
        const auto loaded = SearchEngine::load(path);
        static_cast<void>(loaded);
        FAIL("Expected unsupported index format version");
    } catch (const std::runtime_error& error) {
        CHECK(std::string(error.what()) ==
              "Unsupported index format version: " + std::to_string(version) + " (expected " +
                  std::to_string(index_format::format_version) +
                  "); rebuild the index with this version of Mini Search Engine");
    }
}

void check_unsupported_analyzer_version(const std::filesystem::path& path,
                                        std::uint32_t analyzer_version) {
    try {
        const auto loaded = SearchEngine::load(path);
        static_cast<void>(loaded);
        FAIL("Expected unsupported index analyzer version");
    } catch (const std::runtime_error& error) {
        CHECK(std::string(error.what()) ==
              "Unsupported index analyzer version: " + std::to_string(analyzer_version) +
                  " (expected " + std::to_string(index_format::analyzer_version) +
                  "); rebuild the index with this version of Mini Search Engine");
    }
}
} // namespace

TEST_CASE("saved version three index loads with identical search results") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_round_trip.mse";

    std::filesystem::remove(index_path);

    SearchEngine original;
    original.build({
        {"first.txt", "First", "cache cache distributed systems"},
        {"second.txt", "Second", "distributed database cache"},
    });

    const auto expected = original.search("cache distributed", 10);

    original.save(index_path);
    const auto loaded = SearchEngine::load(index_path);

    const auto actual = loaded.search("cache distributed", 10);

    REQUIRE(actual.size() == expected.size());

    for (std::size_t index = 0; index < expected.size(); ++index) {
        CHECK(actual[index].doc_id == expected[index].doc_id);
        CHECK(actual[index].score == expected[index].score);
        CHECK(actual[index].snippet == expected[index].snippet);
    }

    std::filesystem::remove(index_path);
}

TEST_CASE("token-aware bounded snippets survive save and load unchanged") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_snippet_round_trip.mse";
    std::filesystem::remove(index_path);

    std::string body = "cachet misleading context ";
    body.append(maximum_snippet_length * 2U, 'x');
    body.append(" exact CACHE ");
    body.append(maximum_snippet_length * 20U, 'A');

    SearchEngine original;
    original.build({{"snippet.txt", "snippet.txt", body}});

    const auto expected = original.search("cache", 10);
    REQUIRE(expected.size() == 1U);
    REQUIRE(expected[0].snippet.size() <= maximum_snippet_length);

    original.save(index_path);
    const auto loaded = SearchEngine::load(index_path);
    const auto actual = loaded.search("cache", 10);

    REQUIRE(actual.size() == expected.size());
    CHECK(actual[0].doc_id == expected[0].doc_id);
    CHECK(actual[0].score == expected[0].score);
    CHECK(actual[0].snippet == expected[0].snippet);
    CHECK(loaded.get_document(0).body == body);

    std::filesystem::remove(index_path);
}

TEST_CASE("empty index survives save and load") {
    const auto index_path = std::filesystem::temp_directory_path() / "mini_search_engine_empty.mse";

    std::filesystem::remove(index_path);

    SearchEngine original;
    original.build({});
    original.save(index_path);

    const auto loaded = SearchEngine::load(index_path);

    CHECK(loaded.search("cache", 10).empty());

    std::filesystem::remove(index_path);
}

TEST_CASE("empty version three index keeps its golden wire representation") {
    TestDirectory directory{"mini_search_engine_v3_golden"};
    const auto index_path = directory.path() / "empty.mse";

    SearchEngine engine;
    engine.build({});
    REQUIRE(engine.save(index_path) == IndexSaveState::committed_and_durable);

    constexpr std::string_view expected_hex =
        "4d5345494e444558030000000100000000000000000000000000000000000000de79b8ce";

    CHECK(bytes_to_hex(read_file_bytes(index_path)) == std::string(expected_hex));
}

TEST_CASE("non-empty version three index keeps document term and posting wire order") {
    TestDirectory directory{"mini_search_engine_v3_nonempty_golden"};
    const auto index_path = directory.path() / "fixture.mse";

    SearchEngine engine;
    engine.build({
        {"a", "A", "alpha beta"},
        {"b", "B", "alpha gamma"},
    });
    REQUIRE(engine.save(index_path) == IndexSaveState::committed_and_durable);

    constexpr std::string_view expected_hex =
        "4d5345494e444558030000000100000002000000000000000300000000000000010000000000"
        "0000610100000000000000410a00000000000000616c70686120626574610200000000000000"
        "0100000000000000620100000000000000420b00000000000000616c7068612067616d6d6102"
        "000000000000000500000000000000616c706861020000000000000000000000000000000100"
        "0000000000000100000000000000010000000000000004000000000000006265746101000000"
        "0000000000000000000000000100000000000000050000000000000067616d6d610100000000"
        "00000001000000000000000100000000000000ecacb1d3";

    CHECK(bytes_to_hex(read_file_bytes(index_path)) == std::string(expected_hex));
}

TEST_CASE("saving the same index is deterministic") {
    const auto directory = std::filesystem::temp_directory_path();
    const auto first_path = directory / "mini_search_engine_first.mse";
    const auto second_path = directory / "mini_search_engine_second.mse";

    SearchEngine engine;
    engine.build({
        {"first.txt", "First", "zebra cache distributed"},
        {"second.txt", "Second", "alpha cache systems"},
    });

    engine.save(first_path);
    engine.save(second_path);

    std::ifstream first_input(first_path, std::ios::binary);
    std::ifstream second_input(second_path, std::ios::binary);

    REQUIRE(first_input);
    REQUIRE(second_input);

    const std::string first_bytes{
        std::istreambuf_iterator<char>{first_input},
        std::istreambuf_iterator<char>{},
    };
    const std::string second_bytes{
        std::istreambuf_iterator<char>{second_input},
        std::istreambuf_iterator<char>{},
    };

    CHECK(first_bytes == second_bytes);

    std::filesystem::remove(first_path);
    std::filesystem::remove(second_path);
}

TEST_CASE("load rejects a version three index with corrupted contents") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_bad_checksum_data.mse";

    SearchEngine engine;
    engine.build({
        {"document.txt", "Document", "cache cache distributed systems"},
    });
    engine.save(index_path);

    std::fstream index_file(index_path, std::ios::binary | std::ios::in | std::ios::out);
    REQUIRE(index_file);

    const std::string bytes{
        std::istreambuf_iterator<char>{index_file},
        std::istreambuf_iterator<char>{},
    };
    const auto body_position = bytes.find("cache cache");

    REQUIRE(body_position != std::string::npos);

    index_file.clear();
    index_file.seekp(static_cast<std::streamoff>(body_position), std::ios::beg);
    index_file.put('C');
    index_file.close();

    check_checksum_mismatch(index_path);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects a corrupted version three checksum") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_bad_checksum_value.mse";

    SearchEngine engine;
    engine.build({
        {"document.txt", "Document", "distributed cache"},
    });
    engine.save(index_path);

    std::fstream index_file(index_path, std::ios::binary | std::ios::in | std::ios::out);
    REQUIRE(index_file);

    index_file.seekg(-1, std::ios::end);

    char last_byte = 0;
    index_file.get(last_byte);
    REQUIRE(index_file);

    index_file.seekp(-1, std::ios::end);
    index_file.put(static_cast<char>(static_cast<unsigned char>(last_byte) ^ 0xFFU));
    index_file.close();

    check_checksum_mismatch(index_path);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects version one index headers") {
    constexpr std::uint32_t unsupported_version = 1U;
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_version_one.mse";

    SearchEngine engine;
    engine.build({
        {"document.txt", "Document", "distributed cache"},
    });
    engine.save(index_path);

    std::fstream index_file(index_path, std::ios::binary | std::ios::in | std::ios::out);
    REQUIRE(index_file);

    index_file.seekp(static_cast<std::streamoff>(index_format::magic.size()), std::ios::beg);
    index_storage::write_uint32(index_file, unsupported_version);
    index_file.close();

    check_unsupported_format_version(index_path, unsupported_version);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects legacy version two indexes with rebuild guidance") {
    constexpr std::uint32_t legacy_format_version = 2U;
    TestDirectory directory{"mini_search_engine_legacy_v2"};
    const auto index_path = directory.path() / "legacy-v2.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output.write(index_format::magic.data(),
                     static_cast<std::streamsize>(index_format::magic.size()));
        index_storage::write_uint32(output, legacy_format_version);
        index_storage::write_uint64(output, 0);
        index_storage::write_uint64(output, 0);
    }

    append_index_checksum(index_path);
    check_unsupported_format_version(index_path, legacy_format_version);
}

TEST_CASE("load rejects a checksum-valid incompatible analyzer with rebuild guidance") {
    const auto incompatible_analyzer_version = index_format::analyzer_version + 1U;
    TestDirectory directory{"mini_search_engine_incompatible_analyzer"};
    const auto index_path = directory.path() / "incompatible-analyzer.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        write_index_header(output, 0, 0, incompatible_analyzer_version);
    }

    append_index_checksum(index_path);
    check_unsupported_analyzer_version(index_path, incompatible_analyzer_version);
}

TEST_CASE("load checks the checksum before analyzer compatibility") {
    TestDirectory directory{"mini_search_engine_corrupt_analyzer"};
    const auto index_path = directory.path() / "corrupt-analyzer.mse";

    SearchEngine engine;
    engine.build({});
    engine.save(index_path);

    std::fstream index_file(index_path, std::ios::binary | std::ios::in | std::ios::out);
    REQUIRE(index_file);
    const auto analyzer_offset = static_cast<std::streamoff>(index_format::magic.size()) +
                                 static_cast<std::streamoff>(sizeof(std::uint32_t));
    index_file.seekp(analyzer_offset, std::ios::beg);
    index_storage::write_uint32(index_file, index_format::analyzer_version + 1U);
    index_file.close();

    check_checksum_mismatch(index_path);
}

TEST_CASE("load rejects invalid UTF-8 in persisted document bodies") {
    TestDirectory directory{"mini_search_engine_invalid_utf8_body"};
    const auto index_path = directory.path() / "invalid-body.mse";
    const std::string invalid_utf8("\xC3\x28", 2);

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        write_index_header(output, 1, 0);
        index_storage::write_string(output, "document.txt");
        index_storage::write_string(output, "Document");
        index_storage::write_string(output, invalid_utf8);
        index_storage::write_uint64(output, 0);
    }

    append_index_checksum(index_path);

    CHECK_THROWS_WITH(
        SearchEngine::load(index_path),
        Catch::Matchers::ContainsSubstring("Invalid UTF-8 in persisted document body"));
}

TEST_CASE("load rejects invalid UTF-8 in persisted index terms") {
    TestDirectory directory{"mini_search_engine_invalid_utf8_term"};
    const auto index_path = directory.path() / "invalid-term.mse";
    const std::string invalid_utf8("\xC3\x28", 2);

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        write_index_header(output, 1, 1);
        index_storage::write_string(output, "document.txt");
        index_storage::write_string(output, "Document");
        index_storage::write_string(output, "alpha");
        index_storage::write_uint64(output, 1);
        index_storage::write_string(output, invalid_utf8);
        index_storage::write_uint64(output, 1);
        index_storage::write_uint64(output, 0);
        index_storage::write_uint64(output, 1);
    }

    append_index_checksum(index_path);

    CHECK_THROWS_WITH(SearchEngine::load(index_path),
                      Catch::Matchers::ContainsSubstring("Invalid UTF-8 in persisted index term"));
}

TEST_CASE("load rejects invalid index magic") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_invalid_magic.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        output.write("NOTINDEX", 8);
        REQUIRE(output);
    }

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects unsupported index format versions with rebuild guidance") {
    const auto unsupported_version = index_format::format_version + 1U;
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_unsupported_version.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        output.write(index_format::magic.data(),
                     static_cast<std::streamsize>(index_format::magic.size()));

        index_storage::write_uint32(output, unsupported_version);
    }

    check_unsupported_format_version(index_path, unsupported_version);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects a truncated index file") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_truncated.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        output.write(index_format::magic.data(),
                     static_cast<std::streamsize>(index_format::magic.size()));
    }

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects a document count above the limit") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_too_many_documents.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        write_index_header(output, index_format::max_document_count + 1U, 0);
    }

    append_index_checksum(index_path);

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects a permitted document count that cannot fit in the file") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_impossible_doc_count.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        write_index_header(output, index_format::max_document_count, 0);
    }

    append_index_checksum(index_path);

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects a permitted vocabulary count that cannot fit in the file") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_impossible_vocab_count.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        write_index_header(output, 0, index_format::max_vocabulary_count);
    }

    append_index_checksum(index_path);

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects an oversized declared string length") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_oversized_string.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        write_index_header(output, 1, 0);
        index_storage::write_uint64(output, index_format::max_path_length + 1U);
        index_storage::write_uint64(output, 0);
        index_storage::write_uint64(output, 0);
        index_storage::write_uint64(output, 0);
    }

    append_index_checksum(index_path);

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects an allowed string length that exceeds the remaining file data") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_impossible_body_length.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        write_index_header(output, 1, 0);
        index_storage::write_string(output, "");
        index_storage::write_string(output, "");
        index_storage::write_uint64(output, index_format::max_body_length);
        index_storage::write_uint64(output, 0);
    }

    append_index_checksum(index_path);

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects a permitted posting count that cannot fit in the file") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_impossible_postings.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        write_index_header(output, 1, 1);
        index_storage::write_string(output, "");
        index_storage::write_string(output, "");
        index_storage::write_string(output, "");
        index_storage::write_uint64(output, 0);
        index_storage::write_string(output, "x");
        index_storage::write_uint64(output, 1);

        const std::string insufficient_posting_data(15, '\0');
        output.write(insufficient_posting_data.data(),
                     static_cast<std::streamsize>(insufficient_posting_data.size()));
    }

    append_index_checksum(index_path);

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects a posting with an invalid document ID") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_invalid_doc_id.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        write_index_header(output, 1, 1);

        index_storage::write_string(output, "doc.txt");
        index_storage::write_string(output, "Document");
        index_storage::write_string(output, "cache");
        index_storage::write_uint64(output, 1);

        index_storage::write_string(output, "cache");
        index_storage::write_uint64(output, 1);
        index_storage::write_uint64(output, 1);
        index_storage::write_uint64(output, 1);
    }

    append_index_checksum(index_path);

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects trailing data") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_trailing_data.mse";

    SearchEngine engine;
    engine.build({});
    engine.save(index_path);

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::app);
        REQUIRE(output);

        output.put('x');
        REQUIRE(output);
    }

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

    std::filesystem::remove(index_path);
}

TEST_CASE("save validates limits before replacing an existing file") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_save_limit.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output << "existing-index";
    }

    SearchEngine engine;
    auto relaxed_limits = default_resource_limits;
    relaxed_limits.max_path_bytes = index_format::max_path_length + 1U;
    engine.build(
        {
            {std::string(static_cast<std::size_t>(index_format::max_path_length) + 1U, 'p'),
             "Document", "cache"},
        },
        relaxed_limits);

    CHECK_THROWS_AS(engine.save(index_path, default_resource_limits), std::runtime_error);

    std::ifstream input(index_path, std::ios::binary);
    REQUIRE(input);

    const std::string contents{
        std::istreambuf_iterator<char>{input},
        std::istreambuf_iterator<char>{},
    };

    CHECK(contents == "existing-index");

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects a zero posting frequency") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_zero_frequency.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        write_index_header(output, 1, 1);
        index_storage::write_string(output, "doc.txt");
        index_storage::write_string(output, "Document");
        index_storage::write_string(output, "cache");
        index_storage::write_uint64(output, 1);
        index_storage::write_string(output, "cache");
        index_storage::write_uint64(output, 1);
        index_storage::write_uint64(output, 0);
        index_storage::write_uint64(output, 0);
    }

    append_index_checksum(index_path);

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects posting document IDs that are not sorted") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_unsorted_postings.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        write_index_header(output, 2, 1);

        index_storage::write_string(output, "first.txt");
        index_storage::write_string(output, "First");
        index_storage::write_string(output, "cache");
        index_storage::write_uint64(output, 1);

        index_storage::write_string(output, "second.txt");
        index_storage::write_string(output, "Second");
        index_storage::write_string(output, "cache");
        index_storage::write_uint64(output, 1);

        index_storage::write_string(output, "cache");
        index_storage::write_uint64(output, 2);
        index_storage::write_uint64(output, 1);
        index_storage::write_uint64(output, 1);
        index_storage::write_uint64(output, 0);
        index_storage::write_uint64(output, 1);
    }

    append_index_checksum(index_path);

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects terms that are not sorted") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_unsorted_terms.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        write_index_header(output, 1, 2);
        index_storage::write_string(output, "doc.txt");
        index_storage::write_string(output, "Document");
        index_storage::write_string(output, "cache alpha");
        index_storage::write_uint64(output, 2);

        index_storage::write_string(output, "cache");
        index_storage::write_uint64(output, 1);
        index_storage::write_uint64(output, 0);
        index_storage::write_uint64(output, 1);

        index_storage::write_string(output, "alpha");
        index_storage::write_uint64(output, 1);
        index_storage::write_uint64(output, 0);
        index_storage::write_uint64(output, 1);
    }

    append_index_checksum(index_path);

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

    std::filesystem::remove(index_path);
}

TEST_CASE("load rejects document lengths that do not match posting frequencies") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_length_mismatch.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        write_index_header(output, 1, 1);
        index_storage::write_string(output, "doc.txt");
        index_storage::write_string(output, "Document");
        index_storage::write_string(output, "cache");
        index_storage::write_uint64(output, 2);
        index_storage::write_string(output, "cache");
        index_storage::write_uint64(output, 1);
        index_storage::write_uint64(output, 0);
        index_storage::write_uint64(output, 1);
    }

    append_index_checksum(index_path);

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

    std::filesystem::remove(index_path);
}

TEST_CASE("save atomically replaces an existing index") {
    const auto directory =
        std::filesystem::temp_directory_path() / "mini_search_engine_atomic_replace";
    const auto index_path = directory / "search.mse";

    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);

    SearchEngine first;
    first.build({
        {"first.txt", "First", "distributed cache"},
    });
    first.save(index_path);

    SearchEngine second;
    second.build({
        {"second.txt", "Second", "distributed database"},
    });
    second.save(index_path);

    const auto loaded = SearchEngine::load(index_path);
    const auto results = loaded.search("database", 10);

    REQUIRE(results.size() == 1);
    CHECK(loaded.get_document(results.front().doc_id).title == "Second");
    CHECK(loaded.search("cache", 10).empty());

    std::size_t entry_count = 0;

    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        CHECK(entry.path() == index_path);
        ++entry_count;
    }

    CHECK(entry_count == 1);

    std::filesystem::remove_all(directory);
}

TEST_CASE("save requires the mse file extension") {
    const auto directory =
        std::filesystem::temp_directory_path() / "mini_search_engine_save_extension";
    const auto text_path = directory / "search.txt";
    const auto markdown_path = directory / "search.md";

    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(directory);

    SearchEngine engine;
    engine.build({
        {"document.txt", "Document", "distributed cache"},
    });

    CHECK_THROWS_WITH(engine.save(text_path),
                      Catch::Matchers::Equals("Index output path must use the .mse extension: " +
                                              text_path.string()));
    CHECK_THROWS_WITH(engine.save(markdown_path),
                      Catch::Matchers::Equals("Index output path must use the .mse extension: " +
                                              markdown_path.string()));
    CHECK_FALSE(std::filesystem::exists(text_path));
    CHECK_FALSE(std::filesystem::exists(markdown_path));

    std::filesystem::remove_all(directory);
}

TEST_CASE("save rejects replacement of an existing non-index file") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_non_index_output.mse";
    const std::string original_contents = "not-an-index";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output << original_contents;
        REQUIRE(output);
    }

    SearchEngine engine;
    engine.build({
        {"document.txt", "Document", "distributed cache"},
    });

    CHECK_THROWS_WITH(
        engine.save(index_path),
        Catch::Matchers::Equals("Refusing to replace an existing file that is not a valid index: " +
                                index_path.string() + " (Invalid index magic)"));

    std::ifstream input(index_path, std::ios::binary);
    REQUIRE(input);

    const std::string actual_contents{
        std::istreambuf_iterator<char>{input},
        std::istreambuf_iterator<char>{},
    };

    CHECK(actual_contents == original_contents);

    std::filesystem::remove(index_path);
}

TEST_CASE("save rejects replacement of a corrupted index") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_corrupt_output.mse";

    std::filesystem::remove(index_path);

    SearchEngine original;
    original.build({
        {"original.txt", "Original", "distributed cache"},
    });
    original.save(index_path);

    {
        std::fstream index_file(index_path, std::ios::binary | std::ios::in | std::ios::out);
        REQUIRE(index_file);

        index_file.seekg(-1, std::ios::end);

        char last_byte = 0;
        index_file.get(last_byte);
        REQUIRE(index_file);

        index_file.seekp(-1, std::ios::end);
        index_file.put(static_cast<char>(static_cast<unsigned char>(last_byte) ^ 0xFFU));
        REQUIRE(index_file);
    }

    std::ifstream corrupted_input(index_path, std::ios::binary);
    REQUIRE(corrupted_input);

    const std::string corrupted_contents{
        std::istreambuf_iterator<char>{corrupted_input},
        std::istreambuf_iterator<char>{},
    };

    SearchEngine replacement;
    replacement.build({
        {"replacement.txt", "Replacement", "distributed database"},
    });

    CHECK_THROWS_WITH(
        replacement.save(index_path),
        Catch::Matchers::Equals("Refusing to replace an existing file that is not a valid index: " +
                                index_path.string() + " (Index checksum mismatch)"));

    std::ifstream actual_input(index_path, std::ios::binary);
    REQUIRE(actual_input);

    const std::string actual_contents{
        std::istreambuf_iterator<char>{actual_input},
        std::istreambuf_iterator<char>{},
    };

    CHECK(actual_contents == corrupted_contents);

    std::filesystem::remove(index_path);
}

TEST_CASE("save rejects an existing non-index directory without creating temporary files") {
    const auto directory =
        std::filesystem::temp_directory_path() / "mini_search_engine_atomic_failure";
    const auto index_path = directory / "search.mse";

    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(index_path);

    SearchEngine engine;
    engine.build({
        {"document.txt", "Document", "distributed cache"},
    });

    CHECK_THROWS_WITH(
        engine.save(index_path),
        Catch::Matchers::Equals("Refusing to replace an existing path that is not a valid index: " +
                                index_path.string()));

    std::size_t entry_count = 0;

    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        CHECK(entry.path() == index_path);
        ++entry_count;
    }

    CHECK(entry_count == 1);
    CHECK(std::filesystem::is_directory(index_path));

    std::filesystem::remove_all(directory);
}

TEST_CASE("descriptor save retries exclusive temporary-name collisions without touching victims",
          "[storage][persistence]") {
    TestDirectory directory{"mini_search_engine_descriptor_collision"};
    const auto index_path = directory.path() / "search.mse";
    const auto victim_path = directory.path() / "victim.txt";
    const auto symlink_collision = directory.path() / ".mse-tmp-collision-link";
    const auto file_collision = directory.path() / ".mse-tmp-collision-file";
    const auto owned_temporary = directory.path() / ".mse-tmp-owned";
    const std::string victim_contents = "victim must remain unchanged";
    const std::string collision_contents = "pre-existing collision";

    {
        std::ofstream victim(victim_path, std::ios::binary);
        victim << victim_contents;
        std::ofstream collision(file_collision, std::ios::binary);
        collision << collision_contents;
    }

    std::filesystem::create_symlink(victim_path, symlink_collision);

    SearchEngine engine;
    engine.build({{"document.txt", "Document", "distributed cache"}});

    IndexPersistenceTestHooks hooks;
    hooks.temporary_name_candidates = {
        symlink_collision.filename().string(),
        file_collision.filename().string(),
        owned_temporary.filename().string(),
    };
    std::string created_temporary_name;
    hooks.checkpoint = [&](IndexSaveCheckpoint checkpoint, const std::filesystem::path&,
                           std::string_view temporary_name) {
        if (checkpoint == IndexSaveCheckpoint::temporary_file_created) {
            created_temporary_name = temporary_name;
        }
    };

    CHECK(engine.save_for_testing(index_path, default_resource_limits, hooks) ==
          IndexSaveState::committed_and_durable);
    CHECK(created_temporary_name == owned_temporary.filename().string());
    CHECK(std::filesystem::is_symlink(std::filesystem::symlink_status(symlink_collision)));
    CHECK(read_file_bytes(victim_path) == victim_contents);
    CHECK(read_file_bytes(file_collision) == collision_contents);
    CHECK(directory_entry_is_missing(owned_temporary));
    CHECK(std::filesystem::is_regular_file(std::filesystem::symlink_status(index_path)));
    CHECK(SearchEngine::load(index_path).search("cache", 10).size() == 1);
}

TEST_CASE("save rejects embedded NUL without targeting the truncated POSIX pathname",
          "[storage][persistence]") {
    TestDirectory directory{"mini_search_engine_descriptor_nul_path"};
    std::string malicious_filename = "victim";
    malicious_filename.push_back('\0');
    malicious_filename += ".mse";
    const auto malicious_path = directory.path() / malicious_filename;
    // NOLINTNEXTLINE(clang-analyzer-deadcode.DeadStores)
    const auto truncated_victim = directory.path() / "victim";

    SearchEngine engine;
    engine.build({{"document.txt", "Document", "cache"}});

    try {
        static_cast<void>(engine.save(malicious_path));
        FAIL("Expected embedded-NUL rejection");
    } catch (const IndexSaveError& error) {
        CHECK(error.state() == IndexSaveState::not_committed);
        CHECK(std::string(error.what()) == "Index output path must not contain NUL bytes");
    }

    CHECK(directory_entry_is_missing(truncated_victim));
}

TEST_CASE("temporary symlink replacement fails closed and never modifies the victim",
          "[storage][persistence]") {
    TestDirectory directory{"mini_search_engine_descriptor_symlink_swap"};
    const auto index_path = directory.path() / "search.mse";
    const auto victim_path = directory.path() / "victim.txt";
    const auto temporary_path = directory.path() / ".mse-tmp-owned";
    const std::string victim_contents = "do not overwrite";

    {
        std::ofstream victim(victim_path, std::ios::binary);
        victim << victim_contents;
    }

    SearchEngine original;
    original.build({{"old.txt", "Old", "old cache"}});
    original.save(index_path);
    // NOLINTNEXTLINE(clang-analyzer-deadcode.DeadStores)
    const auto old_index_bytes = read_file_bytes(index_path);

    SearchEngine replacement;
    replacement.build({{"new.txt", "New", "new database"}});

    IndexPersistenceTestHooks hooks;
    hooks.temporary_name_candidates = {temporary_path.filename().string()};
    hooks.checkpoint = [&](IndexSaveCheckpoint checkpoint, const std::filesystem::path&,
                           std::string_view temporary_name) {
        if (checkpoint == IndexSaveCheckpoint::temporary_file_created) {
            const auto entry = directory.path() / temporary_name;
            REQUIRE(std::filesystem::remove(entry));
            std::filesystem::create_symlink(victim_path, entry);
        }
    };

    try {
        static_cast<void>(replacement.save_for_testing(index_path, default_resource_limits, hooks));
        FAIL("Expected temporary-entry identity failure");
    } catch (const IndexSaveError& error) {
        CHECK(error.state() == IndexSaveState::not_committed);
        CHECK_THAT(error.what(), Catch::Matchers::ContainsSubstring(
                                     "Temporary index entry changed before it could be committed"));
    }

    CHECK(read_file_bytes(victim_path) == victim_contents);

    if (read_file_bytes(index_path) != old_index_bytes) {
        FAIL("The existing index changed after a rejected temporary-entry replacement");
    }

    CHECK(std::filesystem::is_symlink(std::filesystem::symlink_status(temporary_path)));
}

TEST_CASE("new indexes are private and replacement never widens a private mode",
          "[storage][persistence]") {
    TestDirectory directory{"mini_search_engine_descriptor_permissions"};
    const auto index_path = directory.path() / "search.mse";
    UmaskGuard umask{0022};

    SearchEngine original;
    original.build({{"old.txt", "Old", "cache"}});
    CHECK(original.save(index_path) == IndexSaveState::committed_and_durable);
    CHECK(file_permissions(index_path) == 0600);

    REQUIRE(::chmod(index_path.c_str(), 0400) == 0);

    SearchEngine replacement;
    replacement.build({{"new.txt", "New", "database"}});
    CHECK(replacement.save(index_path) == IndexSaveState::committed_and_durable);
    CHECK(file_permissions(index_path) == 0400);
    CHECK(SearchEngine::load(index_path).search("database", 10).size() == 1);
}

TEST_CASE("permission changes during replacement fail before commit without widening the target",
          "[storage][persistence]") {
    TestDirectory directory{"mini_search_engine_descriptor_permission_race"};
    const auto index_path = directory.path() / "search.mse";
    const auto temporary_path = directory.path() / ".mse-tmp-owned";

    SearchEngine original;
    original.build({{"old.txt", "Old", "cache"}});
    REQUIRE(original.save(index_path) == IndexSaveState::committed_and_durable);
    // NOLINTNEXTLINE(clang-analyzer-deadcode.DeadStores)
    const auto old_index_bytes = read_file_bytes(index_path);

    SearchEngine replacement;
    replacement.build({{"new.txt", "New", "database"}});

    IndexPersistenceTestHooks hooks;
    hooks.temporary_name_candidates = {temporary_path.filename().string()};
    hooks.checkpoint = [&](IndexSaveCheckpoint checkpoint, const std::filesystem::path&,
                           std::string_view) {
        if (checkpoint == IndexSaveCheckpoint::before_rename) {
            REQUIRE(::chmod(index_path.c_str(), 0400) == 0);
        }
    };

    try {
        static_cast<void>(replacement.save_for_testing(index_path, default_resource_limits, hooks));
        FAIL("Expected destination permission-change failure");
    } catch (const IndexSaveError& error) {
        CHECK(error.state() == IndexSaveState::not_committed);
        CHECK_THAT(error.what(),
                   Catch::Matchers::ContainsSubstring("Index output path changed before commit"));
    }

    CHECK(file_permissions(index_path) == 0400);
    CHECK(read_file_bytes(index_path) == old_index_bytes);
    CHECK(directory_entry_is_missing(temporary_path));
}

TEST_CASE("failure before rename preserves the old index and removes the owned temporary entry",
          "[storage][persistence]") {
    TestDirectory directory{"mini_search_engine_descriptor_precommit_failure"};
    const auto index_path = directory.path() / "search.mse";
    const auto temporary_path = directory.path() / ".mse-tmp-owned";

    SearchEngine original;
    original.build({{"old.txt", "Old", "cache"}});
    original.save(index_path);
    // NOLINTNEXTLINE(clang-analyzer-deadcode.DeadStores)
    const auto old_index_bytes = read_file_bytes(index_path);

    SearchEngine replacement;
    replacement.build({{"new.txt", "New", "database"}});

    IndexPersistenceTestHooks hooks;
    hooks.temporary_name_candidates = {temporary_path.filename().string()};
    hooks.fail_at = IndexSaveCheckpoint::before_rename;

    try {
        static_cast<void>(replacement.save_for_testing(index_path, default_resource_limits, hooks));
        FAIL("Expected injected pre-commit failure");
    } catch (const IndexSaveError& error) {
        CHECK(error.state() == IndexSaveState::not_committed);
        CHECK(std::string(error.what()) == "Injected index persistence failure");
    }

    if (read_file_bytes(index_path) != old_index_bytes) {
        FAIL("The existing index changed after a pre-commit failure");
    }

    CHECK(SearchEngine::load(index_path).search("cache", 10).size() == 1);
    CHECK(directory_entry_is_missing(temporary_path));
}

TEST_CASE("rename failure reports an unknown commit outcome and cleans its remaining temp",
          "[storage][persistence]") {
    TestDirectory directory{"mini_search_engine_descriptor_rename_failure"};
    const auto index_path = directory.path() / "search.mse";
    const auto temporary_path = directory.path() / ".mse-tmp-owned";

    SearchEngine original;
    original.build({{"old.txt", "Old", "cache"}});
    original.save(index_path);
    // NOLINTNEXTLINE(clang-analyzer-deadcode.DeadStores)
    const auto old_index_bytes = read_file_bytes(index_path);

    SearchEngine replacement;
    replacement.build({{"new.txt", "New", "database"}});

    IndexPersistenceTestHooks hooks;
    hooks.temporary_name_candidates = {temporary_path.filename().string()};
    hooks.fail_operation = IndexSaveOperation::rename_commit;

    try {
        static_cast<void>(replacement.save_for_testing(index_path, default_resource_limits, hooks));
        FAIL("Expected injected rename failure");
    } catch (const IndexSaveError& error) {
        CHECK(error.state() == IndexSaveState::commit_unknown);
        CHECK_THAT(error.what(), Catch::Matchers::ContainsSubstring("commit outcome is unknown"));
    }

    if (read_file_bytes(index_path) != old_index_bytes) {
        FAIL("The local injected rename failure changed the existing index");
    }

    CHECK(directory_entry_is_missing(temporary_path));
}

TEST_CASE("destination replacement after validation is rejected without following its symlink",
          "[storage][persistence]") {
    TestDirectory directory{"mini_search_engine_descriptor_destination_swap"};
    const auto index_path = directory.path() / "search.mse";
    const auto temporary_path = directory.path() / ".mse-tmp-owned";
    const auto victim_path = directory.path() / "victim.txt";
    const std::string victim_contents = "destination-swap victim";

    {
        std::ofstream victim(victim_path, std::ios::binary);
        victim << victim_contents;
    }

    SearchEngine original;
    original.build({{"old.txt", "Old", "cache"}});
    original.save(index_path);

    SearchEngine replacement;
    replacement.build({{"new.txt", "New", "database"}});

    IndexPersistenceTestHooks hooks;
    hooks.temporary_name_candidates = {temporary_path.filename().string()};
    hooks.checkpoint = [&](IndexSaveCheckpoint checkpoint, const std::filesystem::path&,
                           std::string_view) {
        if (checkpoint == IndexSaveCheckpoint::before_rename) {
            REQUIRE(std::filesystem::remove(index_path));
            std::filesystem::create_symlink(victim_path, index_path);
        }
    };

    try {
        static_cast<void>(replacement.save_for_testing(index_path, default_resource_limits, hooks));
        FAIL("Expected destination identity-change failure");
    } catch (const IndexSaveError& error) {
        CHECK(error.state() == IndexSaveState::not_committed);
        CHECK_THAT(error.what(),
                   Catch::Matchers::ContainsSubstring("Index output path changed before commit"));
    }

    CHECK(read_file_bytes(victim_path) == victim_contents);
    CHECK(std::filesystem::is_symlink(std::filesystem::symlink_status(index_path)));
    CHECK(directory_entry_is_missing(temporary_path));
}

TEST_CASE("failure after rename reports a committed index with unconfirmed durability",
          "[storage][persistence]") {
    TestDirectory directory{"mini_search_engine_descriptor_postcommit_failure"};
    const auto index_path = directory.path() / "search.mse";
    const auto temporary_path = directory.path() / ".mse-tmp-owned";

    SearchEngine original;
    original.build({{"old.txt", "Old", "cache"}});
    original.save(index_path);

    SearchEngine replacement;
    replacement.build({{"new.txt", "New", "database"}});

    IndexPersistenceTestHooks hooks;
    hooks.temporary_name_candidates = {temporary_path.filename().string()};
    hooks.fail_operation = IndexSaveOperation::synchronize_directory;

    try {
        static_cast<void>(replacement.save_for_testing(index_path, default_resource_limits, hooks));
        FAIL("Expected injected post-commit durability failure");
    } catch (const IndexSaveError& error) {
        CHECK(error.state() == IndexSaveState::committed_not_durable);
        CHECK_THAT(error.what(), Catch::Matchers::ContainsSubstring(
                                     "Index was committed, but durability was not confirmed"));
    }

    const auto loaded = SearchEngine::load(index_path);
    CHECK(loaded.search("database", 10).size() == 1);
    CHECK(loaded.search("cache", 10).empty());
    CHECK(directory_entry_is_missing(temporary_path));
}

TEST_CASE("close failure after rename still reports the visible committed index",
          "[storage][persistence]") {
    TestDirectory directory{"mini_search_engine_descriptor_close_failure"};
    const auto index_path = directory.path() / "search.mse";
    const auto temporary_path = directory.path() / ".mse-tmp-owned";

    SearchEngine original;
    original.build({{"old.txt", "Old", "cache"}});
    original.save(index_path);

    SearchEngine replacement;
    replacement.build({{"new.txt", "New", "database"}});

    IndexPersistenceTestHooks hooks;
    hooks.temporary_name_candidates = {temporary_path.filename().string()};
    hooks.fail_operation = IndexSaveOperation::close_temporary;
    bool directory_sync_was_attempted = false;
    hooks.checkpoint = [&](IndexSaveCheckpoint checkpoint, const std::filesystem::path&,
                           std::string_view) {
        if (checkpoint == IndexSaveCheckpoint::before_directory_sync) {
            directory_sync_was_attempted = true;
        }
    };

    try {
        static_cast<void>(replacement.save_for_testing(index_path, default_resource_limits, hooks));
        FAIL("Expected injected post-commit close failure");
    } catch (const IndexSaveError& error) {
        CHECK(error.state() == IndexSaveState::committed_not_durable);
        CHECK_THAT(error.what(), Catch::Matchers::ContainsSubstring("closing the committed index"));
    }

    const auto loaded = SearchEngine::load(index_path);
    CHECK(loaded.search("database", 10).size() == 1);
    CHECK(loaded.search("cache", 10).empty());
    CHECK(directory_entry_is_missing(temporary_path));
    CHECK(directory_sync_was_attempted);
}

TEST_CASE("allocation failure after rename retains the committed outcome",
          "[storage][persistence]") {
    TestDirectory directory{"mini_search_engine_descriptor_allocation_failure"};
    const auto index_path = directory.path() / "search.mse";
    const auto temporary_path = directory.path() / ".mse-tmp-owned";

    SearchEngine original;
    original.build({{"old.txt", "Old", "cache"}});
    original.save(index_path);

    SearchEngine replacement;
    replacement.build({{"new.txt", "New", "database"}});

    IndexPersistenceTestHooks hooks;
    hooks.temporary_name_candidates = {temporary_path.filename().string()};
    hooks.fail_operation = IndexSaveOperation::allocation_after_rename;

    try {
        static_cast<void>(replacement.save_for_testing(index_path, default_resource_limits, hooks));
        FAIL("Expected injected post-commit allocation failure");
    } catch (const IndexSaveError& error) {
        CHECK(error.state() == IndexSaveState::committed_not_durable);
        CHECK(std::string(error.what()) ==
              "Index was committed, but durability was not confirmed because memory allocation "
              "failed");
    }

    const auto loaded = SearchEngine::load(index_path);
    CHECK(loaded.search("database", 10).size() == 1);
    CHECK(loaded.search("cache", 10).empty());
    CHECK(directory_entry_is_missing(temporary_path));
}

TEST_CASE("concurrent loads observe complete old or new indexes during replacement",
          "[storage][persistence]") {
    TestDirectory directory{"mini_search_engine_descriptor_concurrent_load"};
    const auto index_path = directory.path() / "search.mse";

    SearchEngine original;
    original.build({{"old.txt", "Old", "cache cache with old metadata"}});
    original.save(index_path);
    const auto expected_old_results = original.search("cache", 10);
    const auto expected_old_document = original.get_document(0);

    SearchEngine replacement;
    replacement.build({{"new.txt", "New", "database database with new metadata"}});
    const auto expected_new_results = replacement.search("database", 10);
    const auto expected_new_document = replacement.get_document(0);

    std::mutex gate_mutex;
    std::condition_variable gate_changed;
    bool old_descriptor_opened = false;
    bool allow_old_load_to_continue = false;
    std::optional<SearchEngine> pinned_old_load;
    std::exception_ptr load_failure;
    std::exception_ptr save_failure;

    IndexLoadTestHooks load_hooks;
    load_hooks.checkpoint = [&](IndexLoadCheckpoint checkpoint, const std::filesystem::path&) {
        if (checkpoint != IndexLoadCheckpoint::file_opened) {
            return;
        }

        std::unique_lock lock(gate_mutex);
        old_descriptor_opened = true;
        gate_changed.notify_all();

        if (!gate_changed.wait_for(lock, std::chrono::seconds(5),
                                   [&] { return allow_old_load_to_continue; })) {
            throw std::runtime_error("Timed out waiting to continue the pinned index load");
        }
    };

    std::thread loader([&] {
        try {
            pinned_old_load.emplace(
                SearchEngine::load_for_testing(index_path, default_resource_limits, load_hooks));
        } catch (...) {
            load_failure = std::current_exception();
        }
    });

    bool descriptor_opened_in_time = false;

    {
        std::unique_lock lock(gate_mutex);
        descriptor_opened_in_time = gate_changed.wait_for(lock, std::chrono::seconds(5),
                                                          [&] { return old_descriptor_opened; });
    }

    try {
        if (descriptor_opened_in_time) {
            static_cast<void>(replacement.save(index_path));
        }
    } catch (...) {
        save_failure = std::current_exception();
    }

    {
        std::lock_guard lock(gate_mutex);
        allow_old_load_to_continue = true;
    }

    gate_changed.notify_all();
    loader.join();

    REQUIRE(descriptor_opened_in_time);

    if (save_failure != nullptr) {
        std::rethrow_exception(save_failure);
    }

    if (load_failure != nullptr) {
        std::rethrow_exception(load_failure);
    }

    REQUIRE(pinned_old_load.has_value());
    // Catch2 REQUIRE aborts this test when empty, but clang-tidy cannot infer that through the
    // assertion macro.
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
    const auto& loaded_old = pinned_old_load.value();
    const auto old_results = loaded_old.search("cache", 10);
    REQUIRE(old_results.size() == expected_old_results.size());
    CHECK(old_results.front().doc_id == expected_old_results.front().doc_id);
    CHECK(old_results.front().score == expected_old_results.front().score);
    CHECK(old_results.front().snippet == expected_old_results.front().snippet);
    CHECK(loaded_old.get_document(0).path == expected_old_document.path);
    CHECK(loaded_old.get_document(0).title == expected_old_document.title);
    CHECK(loaded_old.get_document(0).body == expected_old_document.body);
    CHECK(loaded_old.search("database", 10).empty());

    const auto loaded_new = SearchEngine::load(index_path);
    const auto new_results = loaded_new.search("database", 10);
    REQUIRE(new_results.size() == expected_new_results.size());
    CHECK(new_results.front().doc_id == expected_new_results.front().doc_id);
    CHECK(new_results.front().score == expected_new_results.front().score);
    CHECK(new_results.front().snippet == expected_new_results.front().snippet);
    CHECK(loaded_new.get_document(0).path == expected_new_document.path);
    CHECK(loaded_new.get_document(0).title == expected_new_document.title);
    CHECK(loaded_new.get_document(0).body == expected_new_document.body);
    CHECK(loaded_new.search("cache", 10).empty());

    std::size_t directory_entries = 0;

    for (const auto& entry : std::filesystem::directory_iterator(directory.path())) {
        CHECK(entry.path() == index_path);
        ++directory_entries;
    }

    CHECK(directory_entries == 1);
}
