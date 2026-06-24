#include "search_engine.hpp"
#include "tokenizer.hpp"

#include <algorithm>
#include <unordered_map>
#include <cmath>



void SearchEngine::build(const std::vector<Document>& documents) {
    index_ = InvertedIndex{};
    documents_ = documents;
    document_lengths_.assign(documents_.size(), 0);

    std::size_t total_document_length = 0;

    for(const auto& document: documents_) {
        auto tokens = tokenize(document.body);
        
        document_lengths_[document.id] = tokens.size();
        total_document_length += tokens.size();

        index_.add_document(document, tokens);
    }
    
    if(!document_lengths_.empty()) {
        average_document_length_ = static_cast<double>(total_document_length) / document_lengths_.size();
    }
    else {
        average_document_length_ = 0.0;      
    } 
}


std::vector<SearchResult> SearchEngine::search(const std::string& query, std::size_t top_k) const {
    auto tokens = tokenize(query);

    std::unordered_map<std::size_t, double> scores;

    const double document_count = static_cast<double>(documents_.size());
    const double k1 = 1.5;
    const double b = 0.75;

    if(average_document_length_ <= 0) {
        return std::vector<SearchResult>{};
    }

    for (const auto& word: tokens) {
        const auto* postings = index_.find(word);

        if(postings != nullptr) {
            const double document_frequency = static_cast<double>(postings->size());
            double idf = std::log(1 + (document_count - document_frequency + 0.5) / (document_frequency + 0.5));

            for(const auto& posting: *postings) {
                std::size_t tf = posting.term_frequency;
                std::size_t dl = document_lengths_[posting.doc_id];
                
                scores[posting.doc_id] +=  idf * (tf * (k1 + 1)) / (tf + k1 * (1 - b + b * dl / average_document_length_));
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