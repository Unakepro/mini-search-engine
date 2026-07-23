#include "index_format.hpp"
#include "index_storage.hpp"
#include "search_engine.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <ostream>
#include <stdexcept>
#include <string>

namespace {
void write_index_header(std::ostream& output, std::uint64_t document_count,
                        std::uint64_t vocabulary_count) {
    output.write(index_format::magic.data(),
                 static_cast<std::streamsize>(index_format::magic.size()));
    index_storage::write_uint32(output, index_format::version);
    index_storage::write_uint64(output, document_count);
    index_storage::write_uint64(output, vocabulary_count);
}
} // namespace

TEST_CASE("saved index loads with identical search results") {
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

TEST_CASE("load rejects unsupported index version") {
    const auto index_path =
        std::filesystem::temp_directory_path() / "mini_search_engine_unsupported_version.mse";

    {
        std::ofstream output(index_path, std::ios::binary | std::ios::trunc);
        REQUIRE(output);

        output.write(index_format::magic.data(),
                     static_cast<std::streamsize>(index_format::magic.size()));

        index_storage::write_uint32(output, index_format::version + 1U);
    }

    CHECK_THROWS_AS(SearchEngine::load(index_path), std::runtime_error);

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
    }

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
    engine.build({
        {std::string(static_cast<std::size_t>(index_format::max_path_length) + 1U, 'p'), "Document",
         "cache"},
    });

    CHECK_THROWS_AS(engine.save(index_path), std::runtime_error);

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

TEST_CASE("save removes its temporary file when replacement fails") {
    const auto directory =
        std::filesystem::temp_directory_path() / "mini_search_engine_atomic_failure";
    const auto index_path = directory / "search.mse";

    std::filesystem::remove_all(directory);
    std::filesystem::create_directories(index_path);

    SearchEngine engine;
    engine.build({
        {"document.txt", "Document", "distributed cache"},
    });

    CHECK_THROWS_AS(engine.save(index_path), std::filesystem::filesystem_error);

    std::size_t entry_count = 0;

    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        CHECK(entry.path() == index_path);
        ++entry_count;
    }

    CHECK(entry_count == 1);
    CHECK(std::filesystem::is_directory(index_path));

    std::filesystem::remove_all(directory);
}
