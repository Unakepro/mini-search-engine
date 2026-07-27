#pragma once

#include <cstdint>
#include <string>
#include <string_view>

inline constexpr std::uint64_t resource_limit_kibibyte = 1024ULL;
inline constexpr std::uint64_t resource_limit_mebibyte = 1024ULL * resource_limit_kibibyte;
inline constexpr std::uint64_t resource_limit_gibibyte = 1024ULL * resource_limit_mebibyte;

inline constexpr std::uint64_t default_max_document_count = 1'000'000ULL;
inline constexpr std::uint64_t default_max_document_bytes = 256ULL * resource_limit_mebibyte;
inline constexpr std::uint64_t default_max_corpus_bytes = resource_limit_gibibyte;
inline constexpr std::uint64_t default_max_serialized_index_bytes = 2ULL * resource_limit_gibibyte;
inline constexpr std::uint64_t default_max_unique_terms = 1'000'000ULL;
inline constexpr std::uint64_t default_max_total_postings = 10'000'000ULL;
inline constexpr std::uint64_t default_max_tokens_per_text = 1'000'000ULL;
inline constexpr std::uint64_t default_max_total_tokens = 25'000'000ULL;
inline constexpr std::uint64_t default_max_metadata_bytes = 256ULL * resource_limit_mebibyte;
inline constexpr std::uint64_t default_max_path_bytes = resource_limit_mebibyte;
inline constexpr std::uint64_t default_max_title_bytes = resource_limit_mebibyte;
inline constexpr std::uint64_t default_max_term_bytes = resource_limit_mebibyte;

struct ResourceLimits {
    std::uint64_t max_document_count{default_max_document_count};
    std::uint64_t max_document_bytes{default_max_document_bytes};
    std::uint64_t max_corpus_bytes{default_max_corpus_bytes};
    std::uint64_t max_serialized_index_bytes{default_max_serialized_index_bytes};
    std::uint64_t max_unique_terms{default_max_unique_terms};
    std::uint64_t max_total_postings{default_max_total_postings};
    std::uint64_t max_tokens_per_text{default_max_tokens_per_text};
    std::uint64_t max_total_tokens{default_max_total_tokens};
    std::uint64_t max_metadata_bytes{default_max_metadata_bytes};
    std::uint64_t max_path_bytes{default_max_path_bytes};
    std::uint64_t max_title_bytes{default_max_title_bytes};
    std::uint64_t max_term_bytes{default_max_term_bytes};
};

inline constexpr ResourceLimits default_resource_limits{};

void enforce_resource_limit(std::string_view limit_name, std::uint64_t observed,
                            std::uint64_t limit);

[[nodiscard]] std::uint64_t checked_resource_sum(std::string_view counter_name, std::uint64_t left,
                                                 std::uint64_t right);
[[nodiscard]] std::uint64_t checked_resource_product(std::string_view counter_name,
                                                     std::uint64_t left, std::uint64_t right);

class ResourceCounter {
  public:
    ResourceCounter(std::string_view limit_name, std::uint64_t limit);

    void add(std::uint64_t amount);
    void add_product(std::uint64_t count, std::uint64_t bytes_per_item);

    [[nodiscard]] std::uint64_t value() const noexcept;

  private:
    std::string limit_name_;
    std::uint64_t limit_;
    std::uint64_t value_{0};
};
