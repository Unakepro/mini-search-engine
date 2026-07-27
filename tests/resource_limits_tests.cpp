#include "document_loader.hpp"
#include "document_loader_test.hpp"
#include "index_format.hpp"
#include "index_storage.hpp"
#include "resource_limits.hpp"
#include "search_engine.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {
class TemporaryDirectory {
  public:
    explicit TemporaryDirectory(std::string_view name) {
        const auto seed = std::chrono::steady_clock::now().time_since_epoch().count();

        for (std::size_t attempt = 0; attempt < 100U; ++attempt) {
            path_ =
                std::filesystem::temp_directory_path() /
                (std::string(name) + "_" + std::to_string(seed) + "_" + std::to_string(attempt));

            std::error_code error;

            if (std::filesystem::create_directory(path_, error)) {
                return;
            }

            if (error && error != std::make_error_code(std::errc::file_exists)) {
                throw std::filesystem::filesystem_error("Cannot create test directory", path_,
                                                        error);
            }
        }

        throw std::runtime_error("Cannot create a unique test directory");
    }

    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

    ~TemporaryDirectory() {
        std::error_code ignored_error;
        std::filesystem::remove_all(path_, ignored_error);
    }

    [[nodiscard]] const std::filesystem::path& path() const {
        return path_;
    }

  private:
    std::filesystem::path path_;
};

void write_file(const std::filesystem::path& path, std::string_view contents) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);

    if (!output) {
        throw std::runtime_error("Cannot create test file");
    }

    output.write(contents.data(), static_cast<std::streamsize>(contents.size()));

    if (!output) {
        throw std::runtime_error("Cannot write test file");
    }
}

void write_index_header(std::ostream& output, std::uint64_t document_count,
                        std::uint64_t vocabulary_count) {
    output.write(index_format::magic.data(),
                 static_cast<std::streamsize>(index_format::magic.size()));
    index_storage::write_uint32(output, index_format::version);
    index_storage::write_uint32(output, index_format::analyzer_version);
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
        throw std::runtime_error("Cannot open test index for checksumming");
    }

    const auto checksum =
        index_storage::calculate_crc32(input, static_cast<std::uint64_t>(file_size));

    input.close();

    std::ofstream output(path, std::ios::binary | std::ios::app);

    if (!output) {
        throw std::runtime_error("Cannot append test index checksum");
    }

    index_storage::write_uint32(output, checksum);
}

void corrupt_final_byte(const std::filesystem::path& path) {
    std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);

    if (!file) {
        throw std::runtime_error("Cannot open test index for corruption");
    }

    file.seekg(-1, std::ios::end);
    char byte = 0;
    file.get(byte);

    if (!file) {
        throw std::runtime_error("Cannot read test index checksum");
    }

    file.seekp(-1, std::ios::end);
    file.put(static_cast<char>(static_cast<unsigned char>(byte) ^ 0xFFU));

    if (!file) {
        throw std::runtime_error("Cannot corrupt test index checksum");
    }
}

std::string lowercase(std::string_view value) {
    std::string result(value);

    std::transform(result.begin(), result.end(), result.begin(), [](char character) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    });

    return result;
}

template <typename Action>
void require_limit_error(Action&& action, std::string_view limit_name, std::uint64_t observed,
                         std::uint64_t limit) {
    try {
        std::forward<Action>(action)();
    } catch (const std::runtime_error& error) {
        const auto message = lowercase(error.what());
        const auto observed_text = "observed " + std::to_string(observed) + ",";
        const auto limit_text = "limit " + std::to_string(limit) + ")";

        INFO("Actual error: " << error.what());
        CHECK(message.find(lowercase(limit_name)) != std::string::npos);
        CHECK(message.find(observed_text) != std::string::npos);
        CHECK(message.find(limit_text) != std::string::npos);
        return;
    }

    FAIL("Expected a resource-limit error");
}

std::vector<Document> aggregate_fixture() {
    return {
        {"p", "t", "alpha beta"},
        {"q", "u", "alpha"},
    };
}

ResourceLimits aggregate_fixture_limits() {
    auto limits = default_resource_limits;
    limits.max_document_count = 2;
    limits.max_document_bytes = 10;
    limits.max_corpus_bytes = 15;
    limits.max_unique_terms = 2;
    limits.max_total_postings = 3;
    limits.max_tokens_per_text = 2;
    limits.max_total_tokens = 3;
    limits.max_metadata_bytes = 13;
    limits.max_path_bytes = 1;
    limits.max_title_bytes = 1;
    limits.max_term_bytes = 5;
    return limits;
}

} // namespace

TEST_CASE("ResourceCounter accepts its exact limit and rejects one unit above it",
          "[resource-limits][counter]") {
    ResourceCounter counter("total corpus bytes", 7);

    counter.add(3);
    counter.add(4);

    CHECK(counter.value() == 7);
    require_limit_error([&] { counter.add(1); }, "total corpus bytes", 8, 7);
    CHECK(counter.value() == 7);
}

TEST_CASE("ResourceCounter detects aggregate overflow without wrapping",
          "[resource-limits][counter]") {
    constexpr auto maximum = std::numeric_limits<std::uint64_t>::max();

    SECTION("sum") {
        ResourceCounter counter("total bytes", maximum);
        counter.add(maximum);

        try {
            counter.add(1);
            FAIL("Expected aggregate overflow");
        } catch (const std::runtime_error& error) {
            const auto message = lowercase(error.what());

            INFO("Actual error: " << error.what());
            CHECK(message.find("total bytes") != std::string::npos);
            CHECK(message.find("overflow") != std::string::npos);
        }

        CHECK(counter.value() == maximum);
    }

    SECTION("product") {
        ResourceCounter counter("total bytes", maximum);

        try {
            counter.add_product(maximum, 2);
            FAIL("Expected aggregate overflow");
        } catch (const std::runtime_error& error) {
            const auto message = lowercase(error.what());

            INFO("Actual error: " << error.what());
            CHECK(message.find("total bytes") != std::string::npos);
            CHECK(message.find("overflow") != std::string::npos);
        }

        CHECK(counter.value() == 0);
    }
}

TEST_CASE("Document loading enforces exact and one-above document count limits",
          "[resource-limits][loader]") {
    TemporaryDirectory directory{"mini_search_resource_document_count"};
    write_file(directory.path() / "a.txt", "");
    write_file(directory.path() / "b.md", "");

    auto limits = default_resource_limits;
    limits.max_document_count = 2;
    CHECK(load_documents(directory.path().string(), limits).size() == 2);

    limits.max_document_count = 1;
    require_limit_error(
        [&] { static_cast<void>(load_documents(directory.path().string(), limits)); },
        "max_document_count", 2, 1);
}

TEST_CASE("Document loading enforces exact and one-above per-document byte limits",
          "[resource-limits][loader]") {
    TemporaryDirectory directory{"mini_search_resource_document_bytes"};
    const auto document_path = directory.path() / "document.txt";
    write_file(document_path, "12345678");

    auto limits = default_resource_limits;
    limits.max_document_bytes = 8;

    const auto exact = load_documents(directory.path().string(), limits);
    REQUIRE(exact.size() == 1);
    CHECK(exact.front().body == "12345678");

    write_file(document_path, "123456789");
    require_limit_error(
        [&] { static_cast<void>(load_documents(directory.path().string(), limits)); },
        "max_document_bytes", 9, 8);
}

TEST_CASE("Document loading enforces exact and one-above corpus byte limits",
          "[resource-limits][loader]") {
    TemporaryDirectory directory{"mini_search_resource_corpus_bytes"};
    write_file(directory.path() / "a.txt", "abc");
    write_file(directory.path() / "b.md", "defg");

    auto limits = default_resource_limits;
    limits.max_corpus_bytes = 7;

    const auto exact = load_documents(directory.path().string(), limits);
    REQUIRE(exact.size() == 2);
    CHECK(exact[0].body.size() + exact[1].body.size() == 7);

    write_file(directory.path() / "b.md", "defgh");
    require_limit_error(
        [&] { static_cast<void>(load_documents(directory.path().string(), limits)); },
        "max_corpus_bytes", 8, 7);
}

TEST_CASE("Document loading enforces aggregate metadata bytes", "[resource-limits][loader]") {
    TemporaryDirectory directory{"mini_search_resource_loader_metadata"};
    write_file(directory.path() / "a.txt", "alpha");

    const auto baseline = load_documents(directory.path().string(), default_resource_limits);
    REQUIRE(baseline.size() == 1);

    const auto metadata_bytes = static_cast<std::uint64_t>(baseline.front().path.size()) +
                                static_cast<std::uint64_t>(baseline.front().title.size());
    REQUIRE(metadata_bytes > 0);

    auto limits = default_resource_limits;
    limits.max_metadata_bytes = metadata_bytes;
    CHECK(load_documents(directory.path().string(), limits).size() == 1);

    limits.max_metadata_bytes = metadata_bytes - 1;
    require_limit_error(
        [&] { static_cast<void>(load_documents(directory.path().string(), limits)); },
        "max_metadata_bytes", metadata_bytes, metadata_bytes - 1);
}

TEST_CASE("Document discovery enforces metadata limits before opening document bodies",
          "[resource-limits][loader]") {
    TemporaryDirectory directory{"mini_search_resource_discovery_metadata"};
    const auto first_path = directory.path() / "a.txt";
    const auto second_path = directory.path() / "b.txt";
    write_file(first_path, "alpha");
    write_file(second_path, "beta");

    const auto metadata_per_file =
        static_cast<std::uint64_t>(first_path.string().size()) +
        static_cast<std::uint64_t>(first_path.filename().string().size());
    REQUIRE(metadata_per_file > 0);
    REQUIRE(first_path.string().size() == second_path.string().size());
    REQUIRE(first_path.filename().string().size() == second_path.filename().string().size());

    auto limits = default_resource_limits;
    limits.max_metadata_bytes = metadata_per_file;
    const auto first_exceeded_value =
        metadata_per_file + static_cast<std::uint64_t>(second_path.string().size());

    std::size_t opened_document_count = 0;
    DocumentLoadTestHooks hooks;
    hooks.checkpoint = [&](DocumentLoadCheckpoint checkpoint, const std::filesystem::path&) {
        if (checkpoint == DocumentLoadCheckpoint::file_opened) {
            ++opened_document_count;
        }
    };

    require_limit_error(
        [&] {
            static_cast<void>(
                load_documents_for_testing(directory.path().string(), limits, hooks));
        },
        "max_metadata_bytes", first_exceeded_value, metadata_per_file);
    CHECK(opened_document_count == 0);
}

TEST_CASE("Document loading enforces path and title byte boundaries", "[resource-limits][loader]") {
    TemporaryDirectory directory{"mini_search_resource_loader_strings"};
    const auto document_path = directory.path() / "title.txt";
    write_file(document_path, "alpha");

    const auto stored_path_bytes = static_cast<std::uint64_t>(document_path.string().size());
    const auto title_bytes = static_cast<std::uint64_t>(document_path.filename().string().size());
    REQUIRE(stored_path_bytes > 0);
    REQUIRE(title_bytes > 0);

    auto exact_limits = default_resource_limits;
    exact_limits.max_path_bytes = stored_path_bytes;
    exact_limits.max_title_bytes = title_bytes;
    CHECK(load_documents(directory.path().string(), exact_limits).size() == 1);

    auto path_limits = exact_limits;
    path_limits.max_path_bytes = stored_path_bytes - 1;
    require_limit_error(
        [&] { static_cast<void>(load_documents(directory.path().string(), path_limits)); },
        "max_path_bytes", stored_path_bytes, stored_path_bytes - 1);

    auto title_limits = exact_limits;
    title_limits.max_title_bytes = title_bytes - 1;
    require_limit_error(
        [&] { static_cast<void>(load_documents(directory.path().string(), title_limits)); },
        "max_title_bytes", title_bytes, title_bytes - 1);
}

TEST_CASE("Document loading rejects a sparse oversized file before reading its body",
          "[resource-limits][loader]") {
    constexpr std::uintmax_t sparse_size = std::uintmax_t{8} * 1024U * 1024U;
    TemporaryDirectory directory{"mini_search_resource_sparse_document"};
    const auto document_path = directory.path() / "sparse.txt";
    write_file(document_path, "");
    std::filesystem::resize_file(document_path, sparse_size);

    auto limits = default_resource_limits;
    limits.max_document_bytes = 4096;

    require_limit_error(
        [&] { static_cast<void>(load_documents(directory.path().string(), limits)); },
        "max_document_bytes", static_cast<std::uint64_t>(sparse_size), 4096);
}

TEST_CASE("Index construction enforces every semantic aggregate boundary",
          "[resource-limits][build]") {
    auto exact_limits = aggregate_fixture_limits();

    SearchEngine exact;
    exact.build(aggregate_fixture(), exact_limits);
    CHECK(exact.search("alpha", 10).size() == 2);

    SECTION("document count") {
        auto limits = exact_limits;
        limits.max_document_count = 1;
        require_limit_error(
            [&] {
                SearchEngine engine;
                engine.build(aggregate_fixture(), limits);
            },
            "max_document_count", 2, 1);
    }

    SECTION("document bytes") {
        auto limits = exact_limits;
        limits.max_document_bytes = 9;
        require_limit_error(
            [&] {
                SearchEngine engine;
                engine.build(aggregate_fixture(), limits);
            },
            "max_document_bytes", 10, 9);
    }

    SECTION("corpus bytes") {
        auto limits = exact_limits;
        limits.max_corpus_bytes = 14;
        require_limit_error(
            [&] {
                SearchEngine engine;
                engine.build(aggregate_fixture(), limits);
            },
            "max_corpus_bytes", 15, 14);
    }

    SECTION("tokens per text") {
        auto limits = exact_limits;
        limits.max_tokens_per_text = 1;
        require_limit_error(
            [&] {
                SearchEngine engine;
                engine.build(aggregate_fixture(), limits);
            },
            "max_tokens_per_text", 2, 1);
    }

    SECTION("total tokens") {
        auto limits = exact_limits;
        limits.max_total_tokens = 2;
        require_limit_error(
            [&] {
                SearchEngine engine;
                engine.build(aggregate_fixture(), limits);
            },
            "max_total_tokens", 3, 2);
    }

    SECTION("unique terms") {
        auto limits = exact_limits;
        limits.max_unique_terms = 1;
        require_limit_error(
            [&] {
                SearchEngine engine;
                engine.build(aggregate_fixture(), limits);
            },
            "max_unique_terms", 2, 1);
    }

    SECTION("total postings") {
        auto limits = exact_limits;
        limits.max_total_postings = 2;
        require_limit_error(
            [&] {
                SearchEngine engine;
                engine.build(aggregate_fixture(), limits);
            },
            "max_total_postings", 3, 2);
    }

    SECTION("metadata bytes") {
        auto limits = exact_limits;
        limits.max_metadata_bytes = 12;
        require_limit_error(
            [&] {
                SearchEngine engine;
                engine.build(aggregate_fixture(), limits);
            },
            "max_metadata_bytes", 13, 12);
    }

    SECTION("path bytes") {
        auto limits = exact_limits;
        limits.max_path_bytes = 0;
        require_limit_error(
            [&] {
                SearchEngine engine;
                engine.build(aggregate_fixture(), limits);
            },
            "max_path_bytes", 1, 0);
    }

    SECTION("title bytes") {
        auto limits = exact_limits;
        limits.max_title_bytes = 0;
        require_limit_error(
            [&] {
                SearchEngine engine;
                engine.build(aggregate_fixture(), limits);
            },
            "max_title_bytes", 1, 0);
    }

    SECTION("term bytes") {
        auto limits = exact_limits;
        limits.max_term_bytes = 4;
        require_limit_error(
            [&] {
                SearchEngine engine;
                engine.build(aggregate_fixture(), limits);
            },
            "max_term_bytes", 5, 4);
    }
}

TEST_CASE("Index construction bounds repeated tokens independently of posting count",
          "[resource-limits][build]") {
    auto limits = default_resource_limits;
    limits.max_tokens_per_text = 2;
    limits.max_total_postings = 1;

    require_limit_error(
        [&] {
            SearchEngine engine;
            engine.build({{"p", "t", "alpha alpha alpha"}}, limits);
        },
        "max_tokens_per_text", 3, 2);
}

TEST_CASE("Index construction accounts for NFKC case-fold expansion in term limits",
          "[resource-limits][build][unicode]") {
    const std::vector<Document> documents{{"p", "t", "\u0130x"}};

    auto exact_limits = default_resource_limits;
    exact_limits.max_term_bytes = 4;
    exact_limits.max_metadata_bytes = 6;

    SearchEngine exact;
    exact.build(documents, exact_limits);
    CHECK(exact.search("i\u0307x", 10).size() == 1U);

    SECTION("normalized term bytes") {
        auto limits = exact_limits;
        limits.max_term_bytes = 3;
        require_limit_error(
            [&] {
                SearchEngine engine;
                engine.build(documents, limits);
            },
            "max_term_bytes", 4, 3);
    }

    SECTION("normalized metadata bytes") {
        auto limits = exact_limits;
        limits.max_metadata_bytes = 5;
        require_limit_error(
            [&] {
                SearchEngine engine;
                engine.build(documents, limits);
            },
            "max_metadata_bytes", 6, 5);
    }
}

TEST_CASE("Moving documents into SearchEngine does not copy the complete corpus",
          "[resource-limits][build]") {
    std::vector<Document> documents{
        {"large.txt", "large.txt", std::string(4096, 'x')},
    };
    const auto* original_body_data = documents.front().body.data();

    SearchEngine engine;
    engine.build(std::move(documents), default_resource_limits);

    CHECK(engine.get_document(0).body.data() == original_body_data);
    CHECK(engine.get_document(0).body.size() == 4096);
}

TEST_CASE("A rejected rebuild preserves the previous searchable state",
          "[resource-limits][build]") {
    SearchEngine engine;
    engine.build({{"old.txt", "Old", "stable cache"}});

    auto limits = default_resource_limits;
    limits.max_unique_terms = 1;

    CHECK_THROWS_AS(engine.build({{"new.txt", "New", "alpha beta gamma"}}, limits),
                    std::runtime_error);

    const auto old_results = engine.search("cache", 10);
    REQUIRE(old_results.size() == 1);
    CHECK(engine.get_document(old_results.front().doc_id).title == "Old");
    CHECK(engine.search("gamma", 10).empty());
}

TEST_CASE("Serialized index size accepts the exact size and rejects one byte below",
          "[resource-limits][storage]") {
    TemporaryDirectory directory{"mini_search_resource_serialized_size"};
    const auto probe_path = directory.path() / "probe.mse";
    const auto exact_path = directory.path() / "exact.mse";
    const auto rejected_path = directory.path() / "rejected.mse";

    SearchEngine engine;
    engine.build({}, default_resource_limits);
    engine.save(probe_path, default_resource_limits);

    const auto serialized_size = std::filesystem::file_size(probe_path);
    REQUIRE(serialized_size == index_format::fixed_index_file_bytes);

    auto exact_limits = default_resource_limits;
    exact_limits.max_serialized_index_bytes = static_cast<std::uint64_t>(serialized_size);
    engine.save(exact_path, exact_limits);
    CHECK(std::filesystem::file_size(exact_path) == serialized_size);
    CHECK(SearchEngine::load(probe_path, exact_limits).search("anything", 1).empty());

    auto below_limits = exact_limits;
    below_limits.max_serialized_index_bytes = static_cast<std::uint64_t>(serialized_size - 1U);
    require_limit_error([&] { static_cast<void>(SearchEngine::load(probe_path, below_limits)); },
                        "max_serialized_index_bytes", static_cast<std::uint64_t>(serialized_size),
                        static_cast<std::uint64_t>(serialized_size - 1U));
    require_limit_error([&] { engine.save(rejected_path, below_limits); },
                        "max_serialized_index_bytes", static_cast<std::uint64_t>(serialized_size),
                        static_cast<std::uint64_t>(serialized_size - 1U));
    CHECK_FALSE(std::filesystem::exists(rejected_path));
}

TEST_CASE("Index saving enforces every semantic aggregate boundary", "[resource-limits][storage]") {
    TemporaryDirectory directory{"mini_search_resource_save_boundaries"};
    const auto exact_path = directory.path() / "exact.mse";
    const auto rejected_path = directory.path() / "rejected.mse";

    SearchEngine source;
    source.build(aggregate_fixture(), default_resource_limits);

    const auto exact_limits = aggregate_fixture_limits();
    source.save(exact_path, exact_limits);
    CHECK(SearchEngine::load(exact_path, exact_limits).search("alpha", 10).size() == 2);

    const auto require_rejected_save = [&](const ResourceLimits& limits,
                                           std::string_view limit_name, std::uint64_t observed,
                                           std::uint64_t limit) {
        require_limit_error([&] { source.save(rejected_path, limits); }, limit_name, observed,
                            limit);
        CHECK_FALSE(std::filesystem::exists(rejected_path));
    };

    SECTION("document count") {
        auto limits = exact_limits;
        limits.max_document_count = 1;
        require_rejected_save(limits, "max_document_count", 2, 1);
    }

    SECTION("document bytes") {
        auto limits = exact_limits;
        limits.max_document_bytes = 9;
        require_rejected_save(limits, "max_document_bytes", 10, 9);
    }

    SECTION("corpus bytes") {
        auto limits = exact_limits;
        limits.max_corpus_bytes = 14;
        require_rejected_save(limits, "max_corpus_bytes", 15, 14);
    }

    SECTION("unique terms") {
        auto limits = exact_limits;
        limits.max_unique_terms = 1;
        require_rejected_save(limits, "max_unique_terms", 2, 1);
    }

    SECTION("total postings") {
        auto limits = exact_limits;
        limits.max_total_postings = 2;
        require_rejected_save(limits, "max_total_postings", 3, 2);
    }

    SECTION("tokens per text") {
        auto limits = exact_limits;
        limits.max_tokens_per_text = 1;
        require_rejected_save(limits, "max_tokens_per_text", 2, 1);
    }

    SECTION("total tokens") {
        auto limits = exact_limits;
        limits.max_total_tokens = 2;
        require_rejected_save(limits, "max_total_tokens", 3, 2);
    }

    SECTION("metadata bytes") {
        auto limits = exact_limits;
        limits.max_metadata_bytes = 12;
        require_rejected_save(limits, "max_metadata_bytes", 13, 12);
    }

    SECTION("path bytes") {
        auto limits = exact_limits;
        limits.max_path_bytes = 0;
        require_rejected_save(limits, "max_path_bytes", 1, 0);
    }

    SECTION("title bytes") {
        auto limits = exact_limits;
        limits.max_title_bytes = 0;
        require_rejected_save(limits, "max_title_bytes", 1, 0);
    }

    SECTION("term bytes") {
        auto limits = exact_limits;
        limits.max_term_bytes = 4;
        require_rejected_save(limits, "max_term_bytes", 5, 4);
    }
}

TEST_CASE("A small custom output limit can replace a larger valid index",
          "[resource-limits][storage]") {
    TemporaryDirectory directory{"mini_search_resource_custom_replace"};
    const auto index_path = directory.path() / "replace.mse";

    SearchEngine original;
    original.build({{"document.txt", "Document", "alpha beta"}});
    original.save(index_path);
    REQUIRE(std::filesystem::file_size(index_path) > index_format::fixed_index_file_bytes);

    SearchEngine replacement;
    replacement.build({});

    auto limits = default_resource_limits;
    limits.max_serialized_index_bytes = index_format::fixed_index_file_bytes;
    replacement.save(index_path, limits);

    CHECK(std::filesystem::file_size(index_path) == index_format::fixed_index_file_bytes);
    CHECK(SearchEngine::load(index_path).search("alpha", 10).empty());
}

TEST_CASE("A valid index written with relaxed field limits can be replaced under defaults",
          "[resource-limits][storage]") {
    TemporaryDirectory directory{"mini_search_resource_relaxed_replace"};
    const auto index_path = directory.path() / "relaxed.mse";
    const auto relaxed_path_bytes = default_resource_limits.max_path_bytes + 1U;
    REQUIRE(std::in_range<std::size_t>(relaxed_path_bytes));

    auto limits = default_resource_limits;
    limits.max_path_bytes = relaxed_path_bytes;

    SearchEngine engine;
    engine.build(
        {{std::string(static_cast<std::size_t>(relaxed_path_bytes), 'p'), "Document", "alpha"}},
        limits);
    engine.save(index_path, limits);
    engine.save(index_path, limits);

    SearchEngine replacement;
    replacement.build({});
    replacement.save(index_path);

    CHECK(std::filesystem::file_size(index_path) == index_format::fixed_index_file_bytes);
    CHECK(SearchEngine::load(index_path).search("alpha", 10).empty());
}

TEST_CASE("Index loading enforces every semantic aggregate boundary",
          "[resource-limits][storage]") {
    TemporaryDirectory directory{"mini_search_resource_load_boundaries"};
    const auto index_path = directory.path() / "fixture.mse";

    SearchEngine source;
    source.build(aggregate_fixture(), default_resource_limits);
    source.save(index_path, default_resource_limits);

    auto exact_limits = aggregate_fixture_limits();
    exact_limits.max_serialized_index_bytes =
        static_cast<std::uint64_t>(std::filesystem::file_size(index_path));

    const auto exact = SearchEngine::load(index_path, exact_limits);
    CHECK(exact.search("alpha", 10).size() == 2);

    SECTION("document count") {
        auto limits = exact_limits;
        limits.max_document_count = 1;
        require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                            "max_document_count", 2, 1);
    }

    SECTION("document bytes") {
        auto limits = exact_limits;
        limits.max_document_bytes = 9;
        require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                            "max_document_bytes", 10, 9);
    }

    SECTION("corpus bytes") {
        auto limits = exact_limits;
        limits.max_corpus_bytes = 14;
        require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                            "max_corpus_bytes", 15, 14);
    }

    SECTION("unique terms") {
        auto limits = exact_limits;
        limits.max_unique_terms = 1;
        require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                            "max_unique_terms", 2, 1);
    }

    SECTION("total postings") {
        auto limits = exact_limits;
        limits.max_total_postings = 2;
        require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                            "max_total_postings", 3, 2);
    }

    SECTION("tokens per text") {
        auto limits = exact_limits;
        limits.max_tokens_per_text = 1;
        require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                            "max_tokens_per_text", 2, 1);
    }

    SECTION("total tokens") {
        auto limits = exact_limits;
        limits.max_total_tokens = 2;
        require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                            "max_total_tokens", 3, 2);
    }

    SECTION("metadata bytes") {
        auto limits = exact_limits;
        limits.max_metadata_bytes = 12;
        require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                            "max_metadata_bytes", 13, 12);
    }

    SECTION("path bytes") {
        auto limits = exact_limits;
        limits.max_path_bytes = 0;
        require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                            "max_path_bytes", 1, 0);
    }

    SECTION("title bytes") {
        auto limits = exact_limits;
        limits.max_title_bytes = 0;
        require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                            "max_title_bytes", 1, 0);
    }

    SECTION("term bytes") {
        auto limits = exact_limits;
        limits.max_term_bytes = 4;
        require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                            "max_term_bytes", 5, 4);
    }
}

TEST_CASE("Index loading rejects sparse oversized files before checksumming",
          "[resource-limits][storage]") {
    constexpr std::uintmax_t sparse_size = std::uintmax_t{8} * 1024U * 1024U;
    TemporaryDirectory directory{"mini_search_resource_sparse_index"};
    const auto index_path = directory.path() / "sparse.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        output.write(index_format::magic.data(),
                     static_cast<std::streamsize>(index_format::magic.size()));
        index_storage::write_uint32(output, index_format::version);
    }

    std::filesystem::resize_file(index_path, sparse_size);

    auto limits = default_resource_limits;
    limits.max_serialized_index_bytes = 4096;
    require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                        "max_serialized_index_bytes", static_cast<std::uint64_t>(sparse_size),
                        4096);
}

TEST_CASE("Index checksum is validated before a malicious declared document length",
          "[resource-limits][storage]") {
    TemporaryDirectory directory{"mini_search_resource_crc_preflight"};
    const auto index_path = directory.path() / "malicious-length.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        write_index_header(output, 1, 0);
        index_storage::write_uint64(output, 0);
        index_storage::write_uint64(output, 0);
        index_storage::write_uint64(output, std::numeric_limits<std::uint64_t>::max());
        index_storage::write_uint64(output, 0);
    }

    append_index_checksum(index_path);
    corrupt_final_byte(index_path);

    CHECK_THROWS_WITH(SearchEngine::load(index_path, default_resource_limits),
                      Catch::Matchers::Equals("Index checksum mismatch"));
}

TEST_CASE("Index loading rejects malicious string lengths before allocation",
          "[resource-limits][storage]") {
    TemporaryDirectory directory{"mini_search_resource_malicious_length"};
    const auto index_path = directory.path() / "malicious-length.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        write_index_header(output, 1, 0);
        index_storage::write_uint64(output, 0);
        index_storage::write_uint64(output, 0);
        index_storage::write_uint64(output, std::numeric_limits<std::uint64_t>::max());
        index_storage::write_uint64(output, 0);
    }

    append_index_checksum(index_path);

    auto limits = default_resource_limits;
    limits.max_document_bytes = 8;
    require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                        "max_document_bytes", std::numeric_limits<std::uint64_t>::max(), 8);
}

TEST_CASE("Index loading rejects malicious path and term lengths before allocation",
          "[resource-limits][storage]") {
    constexpr auto malicious_length = std::numeric_limits<std::uint64_t>::max();
    TemporaryDirectory directory{"mini_search_resource_malicious_field_lengths"};

    SECTION("path") {
        const auto index_path = directory.path() / "malicious-path.mse";

        {
            std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
            REQUIRE(output);
            write_index_header(output, 1, 0);
            index_storage::write_uint64(output, malicious_length);
            index_storage::write_uint64(output, 0);
            index_storage::write_uint64(output, 0);
            index_storage::write_uint64(output, 0);
        }

        append_index_checksum(index_path);

        auto limits = default_resource_limits;
        limits.max_path_bytes = 8;
        require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                            "max_path_bytes", malicious_length, 8);
    }

    SECTION("term") {
        const auto index_path = directory.path() / "malicious-term.mse";

        {
            std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
            REQUIRE(output);
            write_index_header(output, 1, 1);
            index_storage::write_string(output, "");
            index_storage::write_string(output, "");
            index_storage::write_string(output, "");
            index_storage::write_uint64(output, 1);
            index_storage::write_uint64(output, malicious_length);

            for (std::size_t index = 0; index < 4; ++index) {
                index_storage::write_uint64(output, 0);
            }
        }

        append_index_checksum(index_path);

        auto limits = default_resource_limits;
        limits.max_term_bytes = 8;
        require_limit_error([&] { static_cast<void>(SearchEngine::load(index_path, limits)); },
                            "max_term_bytes", malicious_length, 8);
    }
}

TEST_CASE("Index loading rejects a malicious posting count before reserve",
          "[resource-limits][storage]") {
    TemporaryDirectory directory{"mini_search_resource_malicious_postings"};
    const auto index_path = directory.path() / "malicious-postings.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);
        write_index_header(output, 1, 1);
        index_storage::write_string(output, "p");
        index_storage::write_string(output, "t");
        index_storage::write_string(output, "alpha");
        index_storage::write_uint64(output, 1);
        index_storage::write_string(output, "alpha");
        index_storage::write_uint64(output, std::numeric_limits<std::uint64_t>::max());
        index_storage::write_uint64(output, 0);
        index_storage::write_uint64(output, 1);
    }

    append_index_checksum(index_path);

    require_limit_error(
        [&] { static_cast<void>(SearchEngine::load(index_path, default_resource_limits)); },
        "max_total_postings", std::numeric_limits<std::uint64_t>::max(),
        default_resource_limits.max_total_postings);
}

TEST_CASE("Normal save and load preserve search results under explicit limits",
          "[resource-limits][storage][search]") {
    TemporaryDirectory directory{"mini_search_resource_round_trip"};
    const auto index_path = directory.path() / "round-trip.mse";
    auto limits = default_resource_limits;

    SearchEngine original;
    original.build(aggregate_fixture(), limits);
    const auto expected = original.search("alpha beta", 10);
    original.save(index_path, limits);

    limits.max_serialized_index_bytes =
        static_cast<std::uint64_t>(std::filesystem::file_size(index_path));
    const auto loaded = SearchEngine::load(index_path, limits);
    const auto actual = loaded.search("alpha beta", 10);

    REQUIRE(actual.size() == expected.size());

    for (std::size_t index = 0; index < expected.size(); ++index) {
        CHECK(actual[index].doc_id == expected[index].doc_id);
        CHECK(actual[index].score == expected[index].score);
        CHECK(actual[index].snippet == expected[index].snippet);
    }

    CHECK(loaded.get_document(0).path == "p");
    CHECK(loaded.get_document(0).title == "t");
    CHECK(loaded.get_document(0).body == "alpha beta");
    CHECK(loaded.get_document(1).path == "q");
    CHECK(loaded.get_document(1).title == "u");
    CHECK(loaded.get_document(1).body == "alpha");
}
