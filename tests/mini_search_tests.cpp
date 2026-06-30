#include "tokenizer.hpp"
#include "inverted_index.hpp"
#include "search_engine.hpp"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <string>
#include <vector>
#include <cstddef>


namespace {

bool contains(const std::vector<std::string>& values, const std::string& target) {
    return std::find(values.begin(), values.end(), target) != values.end();
}


const Posting* find_posting(const std::vector<Posting>& postings, std::size_t doc_id) {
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
            0,
            "cache.md",
            "cache.md",
            "distributed cache systems use cache consistency, replication, invalidation, and eviction policies."
        },
        {
            1,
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
        0,
        "doc0.txt",
        "doc0.txt",
        "cache cache systems"
    };

    Document doc1{
        1,
        "doc1.txt",
        "doc1.txt",
        "graph systems"
    };

    index.add_document(doc0, {"cache", "cache", "systems"});
    index.add_document(doc1, {"graph", "systems"});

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

}

int main() {
    test_tokenizer_basic();
    test_inverted_index_basic();
    test_search_engine_basic_ranking();
    test_search_engine_no_results();
    test_search_engine_top_k();
    test_search_engine_empty_query();
    test_search_result_snippet();

    
    std::cout << "All tests passed\n";

    return 0;
}