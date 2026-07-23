#pragma once

#include <array>
#include <cstdint>

namespace index_format {
inline constexpr std::array<char, 8> magic{
    'M', 'S', 'E', 'I', 'N', 'D', 'E', 'X',
};

inline constexpr std::uint32_t version_without_checksum = 1;
inline constexpr std::uint32_t version = 2;
inline constexpr std::uint64_t checksum_size = 4;
inline constexpr std::uint64_t max_document_count = 1'000'000;
inline constexpr std::uint64_t max_vocabulary_count = 1'000'000;

inline constexpr std::uint64_t max_total_posting_count = 10'000'000;

inline constexpr std::uint64_t max_path_length = 1024ULL * 1024ULL;
inline constexpr std::uint64_t max_title_length = 1024ULL * 1024ULL;
inline constexpr std::uint64_t max_body_length = 256ULL * 1024ULL * 1024ULL;
inline constexpr std::uint64_t max_term_length = 1024ULL * 1024ULL;
} // namespace index_format
