#pragma once

#include "document.hpp"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

class SearchEngine;

struct Posting {
    DocumentId doc_id;
    std::size_t term_frequency;
};

class InvertedIndex {
  private:
    friend class SearchEngine;

    std::unordered_map<std::string, std::vector<Posting>> postings_by_term_;

  public:
    void add_document(DocumentId doc_id, const std::vector<std::string>& tokens);

    const std::vector<Posting>* find(const std::string& word) const;

    std::size_t vocabulary_size() const;
};
