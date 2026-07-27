#pragma once

#include "resource_limits.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Analyzer versions are persisted independently from the container format.
// Increment this whenever normalization, folding, classification, or boundary
// semantics change so an index cannot silently mix incompatible term rules.
inline constexpr std::uint32_t text_analyzer_version = 1U;

struct AnalyzedToken {
    std::string term;
    std::size_t begin;
    std::size_t end;
};

// Analyzer v1 accepts only valid UTF-8, uses Unicode NFKC_Casefold, and
// retains byte offsets into the original input. Invalid input is rejected
// with std::invalid_argument; it is never replaced or partially analyzed.
void validate_utf8(std::string_view input);

std::vector<AnalyzedToken>
analyze_tokens(std::string_view input, std::uint64_t maximum_term_bytes = default_max_term_bytes,
               std::uint64_t maximum_token_count = default_max_tokens_per_text);
std::vector<std::string> tokenize(std::string_view input,
                                  std::uint64_t maximum_term_bytes = default_max_term_bytes,
                                  std::uint64_t maximum_token_count = default_max_tokens_per_text);
