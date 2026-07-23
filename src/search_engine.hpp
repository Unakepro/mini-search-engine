#pragma once

#include "inverted_index.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

struct SearchResult {
    std::size_t doc_id;
    double score;
    std::string snippet;
};

class SearchEngine {
  private:
    std::vector<Document> documents_;
    std::vector<std::size_t> document_lengths_;
    double average_document_length_{0.0};

    InvertedIndex index_;

  public:
    void build(const std::vector<Document>& documents);

    void save(const std::filesystem::path& path) const;
    [[nodiscard]] static SearchEngine load(const std::filesystem::path& path);

    std::vector<SearchResult> search(const std::string& query, std::size_t top_k) const;

    const Document& get_document(std::size_t doc_id) const;
};
