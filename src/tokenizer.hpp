#pragma once

#include "resource_limits.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Increase this when token rules change so old indexes are rejected.
inline constexpr std::uint32_t text_analyzer_version = 1U;

struct AnalyzedToken {
    std::string term;
    std::size_t begin;
    std::size_t end;
};

// v1 accepts valid UTF-8, normalizes with NFKC_Casefold, and keeps original byte offsets.
void validate_utf8(std::string_view input);

std::vector<AnalyzedToken>
analyze_tokens(std::string_view input, std::uint64_t maximum_term_bytes = default_max_term_bytes,
               std::uint64_t maximum_token_count = default_max_tokens_per_text);
std::vector<std::string> tokenize(std::string_view input,
                                  std::uint64_t maximum_term_bytes = default_max_term_bytes,
                                  std::uint64_t maximum_token_count = default_max_tokens_per_text);
