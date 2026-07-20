#include "tokenizer.hpp"
#include "inverted_index.hpp"
#include "search_engine.hpp"
#include "document_loader.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>


namespace {

bool contains(const std::vector<std::string>& values, const std::string& target) {
    return std::find(values.begin(), values.end(), target) != values.end();
}


const Posting* find_posting(const std::vector<Posting>& postings, DocumentId doc_id) {
    for (const auto& posting: postings) {
        if (posting.doc_id == doc_id) {
            return &posting;
        }
    }

    return nullptr;
}


std::vector<Document> make_test_documents() {
    return {
        {
            "cache.md",
            "cache.md",
            "distributed cache systems use cache consistency, replication, invalidation, and eviction policies."
        },
        {
            "algorithms.md",
            "algorithms.md",
            "graph algorithm examples include graph traversal, shortest path search, nodes, and edges."
        }
    };
}


void write_file(const std::filesystem::path& path, const std::string& content) {
    std::ofstream file(path);
    REQUIRE(file.good());

    file << content;
    REQUIRE(file.good());
}


const Document* find_document_by_title(const std::vector<Document>& documents, const std::string& title) {
    for (const auto& document: documents) {
        if (document.title == title) {
            return &document;
        }
    }

    return nullptr;
}

}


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

    engine.build({
        {"first.md", "first.md", "cache systems"},
        {"second.md", "second.md", "graph algorithms"}
    });

    auto results = engine.search("graph", 5);

    REQUIRE(results.size() == 1);
    CHECK(results[0].doc_id == 1);
    CHECK(engine.get_document(results[0].doc_id).title == "second.md");
}


TEST_CASE("Search results include a matching snippet", "[search][snippet]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto results = engine.search("cache consistency", 5);

    REQUIRE_FALSE(results.empty());
    REQUIRE_FALSE(results[0].snippet.empty());

    CHECK((
        results[0].snippet.find("cache") != std::string::npos ||
        results[0].snippet.find("consistency") != std::string::npos
    ));
}


TEST_CASE("Document loader reads supported files recursively", "[loader]") {
    namespace fs = std::filesystem;

    const fs::path test_dir = fs::temp_directory_path() / "mini_search_engine_loader_test";

    fs::remove_all(test_dir);
    fs::create_directories(test_dir / "nested");

    write_file(test_dir / "a.txt", "alpha cache document");
    write_file(test_dir / "b.md", "beta graph document");
    write_file(test_dir / "ignore.json", "this file should be ignored");
    write_file(test_dir / "nested" / "c.txt", "nested systems document");

    auto documents = load_documents(test_dir.string());

    REQUIRE(documents.size() == 3);

    for (const auto& document: documents) {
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
