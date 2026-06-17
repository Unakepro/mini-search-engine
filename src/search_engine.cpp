#include "search_engine.hpp"
#include "tokenizer.hpp"

#include <algorithm>
#include <unordered_map>


void SearchEngine::build(const std::vector<Document>& documents) {
    index_ = InvertedIndex{};
    documents_ = documents;

    for(const auto& document: documents_) {
        index_.add_document(document, tokenize(document.body));
    }
}


std::vector<SearchResult> SearchEngine::search(const std::string& query, std::size_t top_k) const {
    auto tokens = tokenize(query);

    std::unordered_map<std::size_t, double> scores;

    for (const auto& word: tokens) {
        const auto* postings = index_.find(word);

        if(postings != nullptr) {
            for(const auto& posting: *postings) {
                scores[posting.doc_id] += posting.term_frequency;
            }
        }
    }


    std::vector<SearchResult> results;

    results.reserve(scores.size());

    for(const auto& [id, score]: scores) {
        results.push_back({id, score});
    }

    std::sort(results.begin(), results.end(), [](const SearchResult& lhs, const SearchResult& rhs) {
        if (lhs.score == rhs.score) {
            return lhs.doc_id < rhs.doc_id;
        }
        return lhs.score > rhs.score;
    });

    if (results.size() > top_k) {
        results.resize(top_k);
    }

    return results;
}


const Document& SearchEngine::get_document(std::size_t doc_id) const {
    return documents_.at(doc_id);
}