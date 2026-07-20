#include "tokenizer.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <unordered_set>

std::vector<std::string> tokenize(const std::string& input) {
    std::string text = input;

    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    for (std::size_t i = 0; i < text.size(); ++i) {
        if (!std::isalnum(static_cast<unsigned char>(text[i])) && text[i] != '+' &&
            text[i] != '#' && text[i] != '_') {
            text[i] = ' ';
        }
    }

    std::vector<std::string> tokens;
    static const std::unordered_set<std::string> stop_words = {
        "the", "and", "or",   "of",     "to",   "in",    "on",   "a",    "an", "is",
        "are", "was", "were", "be",     "been", "being", "that", "this", "it", "as",
        "but", "can", "also", "should", "for",  "with",  "by",   "from"};

    std::stringstream ss(text);
    std::string word;

    while (ss >> word) {
        if (!stop_words.contains(word) && word.size() > 1) {
            tokens.push_back(word);
        }
    }

    return tokens;
}