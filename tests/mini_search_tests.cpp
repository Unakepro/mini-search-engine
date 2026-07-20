#include "document_loader.hpp"
#include "inverted_index.hpp"
#include "search_engine.hpp"
#include "tokenizer.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

bool contains(const std::vector<std::string>& values, const std::string& target) {
    return std::find(values.begin(), values.end(), target) != values.end();
}

const Posting* find_posting(const std::vector<Posting>& postings, DocumentId doc_id) {
    for (const auto& posting : postings) {
        if (posting.doc_id == doc_id) {
            return &posting;
        }
    }

    return nullptr;
}

std::vector<Document> make_test_documents() {
    return {{"cache.md", "cache.md",
             "distributed cache systems use cache consistency, replication, invalidation, and "
             "eviction policies."},
            {"algorithms.md", "algorithms.md",
             "graph algorithm examples include graph traversal, shortest path search, nodes, and "
             "edges."}};
}

void write_file(const std::filesystem::path& path, const std::string& content) {
    std::ofstream file(path);
    REQUIRE(file.good());

    file << content;
    REQUIRE(file.good());
}

std::filesystem::path reset_test_directory(std::string_view name) {
    const auto path = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
    return path;
}

const Document* find_document_by_title(const std::vector<Document>& documents,
                                       const std::string& title) {
    for (const auto& document : documents) {
        if (document.title == title) {
            return &document;
        }
    }

    return nullptr;
}

} // namespace

TEST_CASE("Tokenizer normalizes technical text", "[tokenizer]") {
    auto tokens = tokenize("Graph algorithms, C++ and C# are quite useful.");

    CHECK(contains(tokens, "graph"));
    CHECK(contains(tokens, "algorithms"));
    CHECK(contains(tokens, "c++"));
    CHECK(contains(tokens, "c#"));
    CHECK(contains(tokens, "quite"));
    CHECK(contains(tokens, "useful"));

    CHECK_FALSE(contains(tokens, "and"));
    CHECK_FALSE(contains(tokens, "are"));
}

TEST_CASE("Tokenizer ignores empty input, punctuation, and short words", "[tokenizer]") {
    CHECK(tokenize("").empty());
    CHECK(tokenize("! , . --").empty());
    CHECK(tokenize("a I the and or").empty());
}

TEST_CASE("Tokenizer preserves repeated and technical terms", "[tokenizer]") {
    const auto tokens = tokenize("Cache cache node_id C++ C#");

    CHECK(std::count(tokens.begin(), tokens.end(), "cache") == 2);
    CHECK(contains(tokens, "node_id"));
    CHECK(contains(tokens, "c++"));
    CHECK(contains(tokens, "c#"));
}

TEST_CASE("Inverted index stores postings and frequencies", "[index]") {
    InvertedIndex index;

    index.add_document(0, {"cache", "cache", "systems"});
    index.add_document(1, {"graph", "systems"});

    const auto* cache_postings = index.find("cache");
    REQUIRE(cache_postings != nullptr);
    REQUIRE(cache_postings->size() == 1);

    const Posting* cache_doc0 = find_posting(*cache_postings, 0);
    REQUIRE(cache_doc0 != nullptr);
    CHECK(cache_doc0->term_frequency == 2);

    const auto* systems_postings = index.find("systems");
    REQUIRE(systems_postings != nullptr);
    REQUIRE(systems_postings->size() == 2);

    const Posting* systems_doc0 = find_posting(*systems_postings, 0);
    const Posting* systems_doc1 = find_posting(*systems_postings, 1);

    REQUIRE(systems_doc0 != nullptr);
    REQUIRE(systems_doc1 != nullptr);
    CHECK(systems_doc0->term_frequency == 1);
    CHECK(systems_doc1->term_frequency == 1);

    const auto* graph_postings = index.find("graph");
    REQUIRE(graph_postings != nullptr);
    REQUIRE(graph_postings->size() == 1);

    const Posting* graph_doc0 = find_posting(*graph_postings, 0);
    CHECK(graph_doc0 == nullptr);

    const Posting* graph_doc1 = find_posting(*graph_postings, 1);
    REQUIRE(graph_doc1 != nullptr);
    CHECK(graph_doc1->term_frequency == 1);

    const auto* banana_postings = index.find("banana");
    CHECK(banana_postings == nullptr);
}

TEST_CASE("Inverted index reports vocabulary size", "[index]") {
    InvertedIndex index;

    CHECK(index.vocabulary_size() == 0);

    index.add_document(0, {"cache", "cache", "systems"});
    CHECK(index.vocabulary_size() == 2);

    index.add_document(1, {"systems", "graph"});
    CHECK(index.vocabulary_size() == 3);

    index.add_document(2, {});
    CHECK(index.vocabulary_size() == 3);
}

TEST_CASE("Search engine ranks matching documents", "[search]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto cache_results = engine.search("cache consistency", 5);

    REQUIRE_FALSE(cache_results.empty());
    CHECK(cache_results[0].doc_id == 0);
    CHECK(cache_results[0].score > 0.0);

    auto graph_results = engine.search("graph algorithm", 5);

    REQUIRE_FALSE(graph_results.empty());
    CHECK(graph_results[0].doc_id == 1);
    CHECK(graph_results[0].score > 0.0);
}

TEST_CASE("Search engine returns no unmatched documents", "[search]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto results = engine.search("banana airplane", 5);

    CHECK(results.empty());
}

TEST_CASE("Search engine handles an empty collection", "[search]") {
    SearchEngine engine;
    engine.build({});

    CHECK(engine.search("cache", 5).empty());
    CHECK_THROWS_AS(engine.get_document(0), std::out_of_range);
}

TEST_CASE("Search engine handles documents without searchable terms", "[search]") {
    SearchEngine engine;
    engine.build({{"empty.md", "empty.md", ""}, {"stop-words.md", "stop-words.md", "the and or"}});

    CHECK(engine.search("cache", 5).empty());
    CHECK(engine.search("the", 5).empty());
}

TEST_CASE("Search engine limits results to top k", "[search]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto all_results = engine.search("cache graph", 10);
    REQUIRE(all_results.size() >= 2);

    auto top_one = engine.search("cache graph", 1);
    REQUIRE(top_one.size() == 1);

    CHECK(top_one[0].doc_id == all_results[0].doc_id);
    CHECK(top_one[0].score > 0.0);
}

TEST_CASE("Top-k results equal the prefix of the complete ranking", "[search]") {
    SearchEngine engine;
    engine.build({{"first.md", "first.md", "cache cache cache systems"},
                  {"second.md", "second.md", "cache cache storage"},
                  {"third.md", "third.md", "cache consistency"},
                  {"fourth.md", "fourth.md", "cache cache cache cache eviction"},
                  {"fifth.md", "fifth.md", "cache invalidation replication"}});

    const auto all_results = engine.search("cache", 100);
    REQUIRE(all_results.size() == 5);

    for (std::size_t top_k = 1; top_k < all_results.size(); ++top_k) {
        const auto limited_results = engine.search("cache", top_k);
        REQUIRE(limited_results.size() == top_k);

        for (std::size_t position = 0; position < top_k; ++position) {
            CHECK(limited_results[position].doc_id == all_results[position].doc_id);
            CHECK(limited_results[position].score == all_results[position].score);
            CHECK(limited_results[position].snippet == all_results[position].snippet);
        }
    }
}

TEST_CASE("Top-k selection preserves document ID ordering across a score tie", "[search]") {
    SearchEngine engine;
    engine.build({{"first.md", "first.md", "cache systems"},
                  {"second.md", "second.md", "cache systems"},
                  {"third.md", "third.md", "cache systems"},
                  {"fourth.md", "fourth.md", "cache systems"}});

    const auto results = engine.search("cache", 2);

    REQUIRE(results.size() == 2);
    CHECK(results[0].doc_id == 0);
    CHECK(results[1].doc_id == 1);
}

TEST_CASE("Search engine handles zero and oversized top-k limits", "[search]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    CHECK(engine.search("cache graph", 0).empty());
    CHECK(engine.search("cache graph", 100).size() == 2);
}

TEST_CASE("Search engine rebuild replaces previous state", "[search]") {
    SearchEngine engine;
    engine.build({{"cache.md", "cache.md", "cache systems"}});
    REQUIRE_FALSE(engine.search("cache", 5).empty());

    engine.build({{"graph.md", "graph.md", "graph algorithms"}});

    CHECK(engine.search("cache", 5).empty());
    const auto graph_results = engine.search("graph", 5);
    REQUIRE(graph_results.size() == 1);
    CHECK(graph_results[0].doc_id == 0);
}

TEST_CASE("Search engine breaks equal-score ties by document ID", "[search]") {
    SearchEngine engine;
    engine.build({{"first.md", "first.md", "cache"},
                  {"second.md", "second.md", "cache"},
                  {"third.md", "third.md", "cache"}});

    const auto results = engine.search("cache", 10);

    REQUIRE(results.size() == 3);
    CHECK(results[0].doc_id == 0);
    CHECK(results[1].doc_id == 1);
    CHECK(results[2].doc_id == 2);
}

TEST_CASE("Repeated query terms preserve result ordering", "[search]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    const auto single_term = engine.search("cache", 10);
    const auto repeated_term = engine.search("cache cache", 10);

    REQUIRE(single_term.size() == repeated_term.size());
    for (std::size_t position = 0; position < single_term.size(); ++position) {
        CHECK(single_term[position].doc_id == repeated_term[position].doc_id);
    }
}

TEST_CASE("Search engine ignores queries containing only stop words", "[search]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto results = engine.search("the and or", 5);

    CHECK(results.empty());
}

TEST_CASE("Search before build is safe", "[search]") {
    SearchEngine engine;

    auto results = engine.search("cache", 5);

    CHECK(results.empty());
}

TEST_CASE("Search engine assigns document IDs internally", "[search]") {
    SearchEngine engine;

    engine.build({{"first.md", "first.md", "cache systems"},
                  {"second.md", "second.md", "graph algorithms"}});

    auto results = engine.search("graph", 5);

    REQUIRE(results.size() == 1);
    CHECK(results[0].doc_id == 1);
    CHECK(engine.get_document(results[0].doc_id).title == "second.md");
}

TEST_CASE("Document lookup rejects an invalid ID", "[search]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    CHECK_THROWS_AS(engine.get_document(2), std::out_of_range);
}

TEST_CASE("Search results include a matching snippet", "[search][snippet]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto results = engine.search("cache consistency", 5);

    REQUIRE_FALSE(results.empty());
    REQUIRE_FALSE(results[0].snippet.empty());

    CHECK((results[0].snippet.find("cache") != std::string::npos ||
           results[0].snippet.find("consistency") != std::string::npos));
}

TEST_CASE("Search snippets normalize whitespace and mark omitted text", "[search][snippet]") {
    SearchEngine engine;
    engine.build({{"long.md", "long.md",
                   "prefix words that make the document long enough to omit its beginning and "
                   "then\n\tcache consistency appears with useful context followed by enough "
                   "additional words to omit the ending of this document from the snippet"}});

    const auto results = engine.search("cache consistency", 1);

    REQUIRE(results.size() == 1);
    CHECK(results[0].snippet.starts_with("... "));
    CHECK(results[0].snippet.ends_with(" ..."));
    CHECK(results[0].snippet.find('\n') == std::string::npos);
    CHECK(results[0].snippet.find('\t') == std::string::npos);
}

TEST_CASE("Document loader reads supported files recursively", "[loader]") {
    namespace fs = std::filesystem;

    const fs::path test_dir = reset_test_directory("mini_search_engine_loader_test");
    fs::create_directories(test_dir / "nested");

    write_file(test_dir / "a.txt", "alpha cache document");
    write_file(test_dir / "b.md", "beta graph document");
    write_file(test_dir / "ignore.json", "this file should be ignored");
    write_file(test_dir / "nested" / "c.txt", "nested systems document");

    auto documents = load_documents(test_dir.string());

    REQUIRE(documents.size() == 3);

    for (const auto& document : documents) {
        CHECK_FALSE(document.path.empty());
        CHECK_FALSE(document.title.empty());
        CHECK_FALSE(document.body.empty());
    }

    const Document* txt_doc = find_document_by_title(documents, "a.txt");
    REQUIRE(txt_doc != nullptr);
    CHECK(txt_doc->body.find("alpha cache") != std::string::npos);

    const Document* md_doc = find_document_by_title(documents, "b.md");
    REQUIRE(md_doc != nullptr);
    CHECK(md_doc->body.find("beta graph") != std::string::npos);

    const Document* nested_doc = find_document_by_title(documents, "c.txt");
    REQUIRE(nested_doc != nullptr);
    CHECK(nested_doc->body.find("nested systems") != std::string::npos);

    const Document* ignored_doc = find_document_by_title(documents, "ignore.json");
    CHECK(ignored_doc == nullptr);

    fs::remove_all(test_dir);
}

TEST_CASE("Document loader returns an empty collection for an empty directory", "[loader]") {
    namespace fs = std::filesystem;

    const fs::path test_dir = reset_test_directory("mini_search_engine_empty_loader_test");

    CHECK(load_documents(test_dir.string()).empty());

    fs::remove_all(test_dir);
}

TEST_CASE("Document loader rejects missing directories and regular files", "[loader]") {
    namespace fs = std::filesystem;

    const fs::path test_dir = reset_test_directory("mini_search_engine_invalid_loader_test");
    const fs::path regular_file = test_dir / "document.txt";
    write_file(regular_file, "cache");

    CHECK_THROWS_AS(load_documents((test_dir / "missing").string()), std::runtime_error);
    CHECK_THROWS_AS(load_documents(regular_file.string()), std::runtime_error);

    fs::remove_all(test_dir);
}

TEST_CASE("Document loader preserves empty files and deterministic ordering", "[loader]") {
    namespace fs = std::filesystem;

    const fs::path test_dir = reset_test_directory("mini_search_engine_order_loader_test");
    write_file(test_dir / "b.txt", "beta");
    write_file(test_dir / "a.md", "alpha");
    write_file(test_dir / "empty.txt", "");
    write_file(test_dir / "ignored.MD", "uppercase extensions are unsupported");

    const auto documents = load_documents(test_dir.string());

    REQUIRE(documents.size() == 3);
    CHECK(documents[0].title == "a.md");
    CHECK(documents[1].title == "b.txt");
    CHECK(documents[2].title == "empty.txt");
    CHECK(documents[2].body.empty());

    fs::remove_all(test_dir);
}
