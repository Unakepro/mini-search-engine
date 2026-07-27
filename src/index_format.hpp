#pragma once

#include "resource_limits.hpp"
#include "tokenizer.hpp"

#include <array>
#include <cstdint>

namespace index_format {
inline constexpr std::array<char, 8> magic{
    'M', 'S', 'E', 'I', 'N', 'D', 'E', 'X',
};

// The format version identifies the binary layout. The analyzer version independently identifies
// the token semantics used to build the persisted postings. A change to normalization, case
// folding, token boundaries, or invalid-input policy must increment analyzer_version even when the
// surrounding binary layout is unchanged.
inline constexpr std::uint32_t format_version = 3U;
inline constexpr std::uint32_t analyzer_version = text_analyzer_version;

// Kept as a source-compatibility alias for existing format helpers and resource-limit fixtures.
inline constexpr std::uint32_t version = format_version;
inline constexpr std::uint64_t checksum_size = 4;
inline constexpr std::uint64_t header_prefix_bytes =
    static_cast<std::uint64_t>(magic.size()) + std::uint64_t{4} + std::uint64_t{4};
inline constexpr std::uint64_t fixed_index_file_bytes =
    header_prefix_bytes + std::uint64_t{8} + std::uint64_t{8} + checksum_size;

// Compatibility aliases for code that needs the default wire-policy bounds. Runtime operations use
// an injected ResourceLimits value rather than these aliases.
inline constexpr std::uint64_t max_document_count = default_max_document_count;
inline constexpr std::uint64_t max_vocabulary_count = default_max_unique_terms;
inline constexpr std::uint64_t max_total_posting_count = default_max_total_postings;
inline constexpr std::uint64_t max_tokens_per_text = default_max_tokens_per_text;
inline constexpr std::uint64_t max_total_token_count = default_max_total_tokens;
inline constexpr std::uint64_t max_path_length = default_max_path_bytes;
inline constexpr std::uint64_t max_title_length = default_max_title_bytes;
inline constexpr std::uint64_t max_body_length = default_max_document_bytes;
inline constexpr std::uint64_t max_term_length = default_max_term_bytes;
} // namespace index_format
