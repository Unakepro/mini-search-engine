#pragma once

#include "document.hpp"
#include "index_persistence.hpp"
#include "resource_limits.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

inline constexpr std::size_t maximum_snippet_length = 160U;

struct IndexPersistenceTestHooks;
struct IndexLoadTestHooks;

struct SearchResult {
    std::size_t doc_id;
    double score;
    std::string snippet;
};

struct Posting {
    DocumentId doc_id;
    std::size_t term_frequency;
};

class SearchEngine {
  private:
    std::vector<Document> documents_;
    std::vector<std::size_t> document_lengths_;
    double average_document_length_{0.0};

    std::unordered_map<std::string, std::vector<Posting>> postings_by_term_;
    ResourceLimits resource_limits_{default_resource_limits};

    IndexSaveState save_impl(const std::filesystem::path& path, const ResourceLimits& limits,
                             const IndexPersistenceTestHooks* test_hooks,
                             IndexSaveState& operation_state) const;
    [[nodiscard]] static SearchEngine load_impl(const std::filesystem::path& path,
                                                const ResourceLimits& limits,
                                                const IndexLoadTestHooks* test_hooks);

  public:
    void build(std::vector<Document> documents);
    void build(std::vector<Document> documents, const ResourceLimits& limits);

    // A normal return is committed_and_durable. IndexSaveError::state() distinguishes a failure
    // before commit from an uncertain rename result and a visible commit lacking directory
    // durability; callers must not treat the latter two as "nothing changed".
    IndexSaveState save(const std::filesystem::path& path) const;
    IndexSaveState save(const std::filesystem::path& path, const ResourceLimits& limits) const;
    IndexSaveState save_for_testing(const std::filesystem::path& path, const ResourceLimits& limits,
                                    const IndexPersistenceTestHooks& test_hooks) const;
    [[nodiscard]] static SearchEngine load(const std::filesystem::path& path);
    [[nodiscard]] static SearchEngine load(const std::filesystem::path& path,
                                           const ResourceLimits& limits);
    [[nodiscard]] static SearchEngine load_for_testing(const std::filesystem::path& path,
                                                       const ResourceLimits& limits,
                                                       const IndexLoadTestHooks& test_hooks);

    std::vector<SearchResult> search(const std::string& query, std::size_t top_k) const;

    const Document& get_document(std::size_t doc_id) const;
};
