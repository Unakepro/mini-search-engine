#include "tokenizer.hpp"
#include "inverted_index.hpp"
#include "search_engine.hpp"
#include "document_loader.hpp"


#include <algorithm>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>
#include <cstddef>
#include <filesystem>
#include <fstream>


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


void test_tokenizer_basic() {
    auto tokens = tokenize("Graph algorithms, C++ and C# are quite useful.");
    
    assert(contains(tokens, "graph"));
    assert(contains(tokens, "algorithms"));
    assert(contains(tokens, "c++"));
    assert(contains(tokens, "c#"));
    assert(contains(tokens, "quite"));
    assert(contains(tokens, "useful"));

    assert(!contains(tokens, "and"));
    assert(!contains(tokens, "are"));
}


void test_inverted_index_basic() {
    InvertedIndex index;

    Document doc0{
        "doc0.txt",
        "doc0.txt",
        "cache cache systems"
    };

    Document doc1{
        "doc1.txt",
        "doc1.txt",
        "graph systems"
    };

    index.add_document(0, {"cache", "cache", "systems"});
    index.add_document(1, {"graph", "systems"});

    const auto* cache_postings = index.find("cache");
    assert(cache_postings != nullptr);
    assert(cache_postings->size() == 1);

    const Posting* cache_doc0 = find_posting(*cache_postings, 0);
    assert(cache_doc0 != nullptr);
    assert(cache_doc0->term_frequency == 2);

    const auto* systems_postings = index.find("systems");
    assert(systems_postings != nullptr);
    assert(systems_postings->size() == 2);

    const Posting* systems_doc0 = find_posting(*systems_postings, 0);
    const Posting* systems_doc1 = find_posting(*systems_postings, 1);

    assert(systems_doc0 != nullptr);
    assert(systems_doc1 != nullptr);
    assert(systems_doc0->term_frequency == 1);
    assert(systems_doc1->term_frequency == 1);

    const auto* graph_postings = index.find("graph");
    assert(graph_postings != nullptr);
    assert(graph_postings->size() == 1);

    const Posting* graph_doc0 = find_posting(*graph_postings, 0);
    assert(graph_doc0 == nullptr);

    const Posting* graph_doc1 = find_posting(*graph_postings, 1);
    assert(graph_doc1 != nullptr);
    assert(graph_doc1->term_frequency == 1);

    const auto* banana_postings = index.find("banana");
    assert(banana_postings == nullptr);
}


void test_search_engine_basic_ranking() {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto cache_results = engine.search("cache consistency", 5);

    assert(!cache_results.empty());
    assert(cache_results[0].doc_id == 0);
    assert(cache_results[0].score > 0.0);

    auto graph_results = engine.search("graph algorithm", 5);

    assert(!graph_results.empty());
    assert(graph_results[0].doc_id == 1);
    assert(graph_results[0].score > 0.0);
}


void test_search_engine_no_results() {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto results = engine.search("banana airplane", 5);

    assert(results.empty());
}


void test_search_engine_top_k() {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto all_results = engine.search("cache graph", 10);
    assert(all_results.size() >= 2);

    auto top_one = engine.search("cache graph", 1);
    assert(top_one.size() == 1);

    assert(top_one[0].doc_id == all_results[0].doc_id);
    assert(top_one[0].score > 0.0);
}


void test_search_engine_empty_query() {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto results = engine.search("the and or", 5);

    assert(results.empty());
}


void test_search_before_build() {
    SearchEngine engine;

    auto results = engine.search("cache", 5);

    assert(results.empty());
}


void test_document_ids_are_assigned_internally() {
    SearchEngine engine;

    engine.build({
        {"first.md", "first.md", "cache systems"},
        {"second.md", "second.md", "graph algorithms"}
    });

    auto results = engine.search("graph", 5);

    assert(results.size() == 1);
    assert(results[0].doc_id == 1);
    assert(engine.get_document(results[0].doc_id).title == "second.md");
}


void test_search_result_snippet() {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto results = engine.search("cache consistency", 5);

    assert(!results.empty());
    assert(!results[0].snippet.empty());

    assert(
        results[0].snippet.find("cache") != std::string::npos ||
        results[0].snippet.find("consistency") != std::string::npos
    );
}


void write_file(const std::filesystem::path& path, const std::string& content) {
    std::ofstream file(path);
    assert(file);
    file << content;
}


const Document* find_document_by_title(const std::vector<Document>& documents, const std::string& title) {
    for (const auto& document: documents) {
        if (document.title == title) {
            return &document;
        }
    }

    return nullptr;
}


void test_document_loader_basic() {
    namespace fs = std::filesystem;

    const fs::path test_dir = fs::temp_directory_path() / "mini_search_engine_loader_test";

    fs::remove_all(test_dir);
    fs::create_directories(test_dir / "nested");

    write_file(test_dir / "a.txt", "alpha cache document");
    write_file(test_dir / "b.md", "beta graph document");
    write_file(test_dir / "ignore.json", "this file should be ignored");
    write_file(test_dir / "nested" / "c.txt", "nested systems document");

    auto documents = load_documents(test_dir.string());

    assert(documents.size() == 3);

    for (const auto& document: documents) {
        assert(!document.path.empty());
        assert(!document.title.empty());
        assert(!document.body.empty());
    }

    const Document* txt_doc = find_document_by_title(documents, "a.txt");
    assert(txt_doc != nullptr);
    assert(txt_doc->body.find("alpha cache") != std::string::npos);

    const Document* md_doc = find_document_by_title(documents, "b.md");
    assert(md_doc != nullptr);
    assert(md_doc->body.find("beta graph") != std::string::npos);

    const Document* nested_doc = find_document_by_title(documents, "c.txt");
    assert(nested_doc != nullptr);
    assert(nested_doc->body.find("nested systems") != std::string::npos);

    const Document* ignored_doc = find_document_by_title(documents, "ignore.json");
    assert(ignored_doc == nullptr);

    fs::remove_all(test_dir);
}


}


int main() {
    test_tokenizer_basic();
    test_inverted_index_basic();
    test_search_engine_basic_ranking();
    test_search_engine_no_results();
    test_search_engine_top_k();
    test_search_engine_empty_query();
    test_search_before_build();
    test_document_ids_are_assigned_internally();
    test_search_result_snippet();
    test_document_loader_basic();
    
    std::cout << "All tests passed\n";

    return 0;
}
