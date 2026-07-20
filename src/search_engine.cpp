#include "search_engine.hpp"
#include "tokenizer.hpp"

#include <algorithm>
#include <unordered_map>
#include <cctype>
#include <cmath>



namespace {
    bool is_whitespace(char c) {
        return std::isspace(static_cast<unsigned char>(c));
    }

    std::string normalize_whitespace(const std::string& text) {
        std::string result;
        bool previous_was_space = false;

        for (char c: text) {
            if (is_whitespace(c)) {
                if (!result.empty() && !previous_was_space) {
                    result.push_back(' ');
                    previous_was_space = true;
                }
            } 
            else {
                result.push_back(c);
                previous_was_space = false;
            }
        }

        if (!result.empty() && result.back() == ' ') {
            result.pop_back();
        }

        return result;
    }

    std::size_t move_start_to_word_boundary(const std::string& text, std::size_t start) {
        while (start > 0 && !is_whitespace(text[start - 1])) {
            --start;
        }

        return start;
    }

    std::size_t move_end_to_word_boundary(const std::string& text, std::size_t end) {
        while (end < text.size() && !is_whitespace(text[end])) {
            ++end;
        }

        return end;
    }


    std::string make_snippet(const std::string& document_body, const std::vector<std::string>& tokens) {
        if(document_body.empty()) {
            return std::string{};
        }

        std::string lower_text = document_body;


        if(tokens.empty()) {
            std::size_t start = 0;
            std::size_t end = std::min(static_cast<std::size_t>(120), document_body.size());
            return std::string(document_body.begin() + start, document_body.begin() + end);
        }


        std::transform(lower_text.begin(), lower_text.end(), lower_text.begin(),
            [](unsigned char c){ return static_cast<char>(std::tolower(c)); });


        std::string candidate;
        std::size_t max_count = 0;

        std::size_t best_start = 0; 
        std::size_t best_end = 0; 

        for(std::size_t i = 0; i < tokens.size(); i++) {
            std::size_t found = lower_text.find(tokens[i]);
            
            if(found != std::string::npos) { 
                std::size_t start;
                
                if(found > 40) {
                    start = found - 40;
                }
                else {
                    start = 0;
                }


                std::size_t end = std::min(found + tokens[i].size() + static_cast<std::size_t>(80), document_body.size());

                start = move_start_to_word_boundary(document_body, start);
                end = move_end_to_word_boundary(document_body, end);

                std::string tmp = std::string(lower_text.begin() + start, lower_text.begin() + end);
                std::size_t count = 0;

                for(std::size_t j = 0; j < tokens.size(); j++) {
                    if(tmp.find(tokens[j]) != std::string::npos) {
                        ++count;
                    }
                }

                if(count > max_count) {
                    max_count = count;
                    candidate = normalize_whitespace(std::string(document_body.begin() + start, document_body.begin() + end));
                    
                    best_start = start;
                    best_end = end;
                }
            }
        }

        if(max_count == 0) {
            std::size_t start = 0;
            std::size_t end = std::min(static_cast<std::size_t>(120), document_body.size());
            candidate = normalize_whitespace(std::string(document_body.begin() + start, document_body.begin() + end));

            best_start = start;
            best_end = end;
        }


        if(best_start > 0) {
            candidate = "... " + candidate;
        }
        if(best_end < document_body.size()) {
            candidate = candidate + " ...";
        }


        return candidate;
    }
}



void SearchEngine::build(const std::vector<Document>& documents) {
    index_ = InvertedIndex{};
    documents_ = documents;
    document_lengths_.assign(documents_.size(), 0);

    std::size_t total_document_length = 0;

    for (DocumentId doc_id = 0; doc_id < documents_.size(); ++doc_id) {
        const auto& document = documents_[doc_id];
        auto tokens = tokenize(document.body);

        document_lengths_[doc_id] = tokens.size();
        total_document_length += tokens.size();

        index_.add_document(doc_id, tokens);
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

    if(tokens.empty()) {
        return std::vector<SearchResult>{};
    }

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
        results.push_back({id, score, make_snippet(documents_[id].body, tokens)});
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