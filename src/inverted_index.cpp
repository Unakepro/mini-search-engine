#include "inverted_index.hpp"


void InvertedIndex::add_document(const Document& document, const std::vector<std::string>& tokens) {
    std::unordered_map<std::string, std::size_t> frequencies;

    for (const auto& token: tokens) {
        frequencies[token]++;
    }

    for(const auto& [word, frequency]: frequencies) {
        postings_by_term_[word].push_back({document.id, frequency});
    }
}


const std::vector<Posting>* InvertedIndex::find(const std::string& word) const {
    auto it = postings_by_term_.find(word);
    
    if(it != postings_by_term_.end()) {
        return &it->second;
    }
    return nullptr;
}


std::size_t InvertedIndex::vocabulary_size() const {
    return postings_by_term_.size();
}