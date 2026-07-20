#pragma once

#include "document.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

enum class BenchmarkCorpusSize { small, medium, large };

struct BenchmarkCorpusProfile {
    std::string_view name;
    std::size_t document_count;
    std::size_t target_bytes;
};

inline constexpr std::uint32_t benchmark_corpus_seed = 0x5EED2026U;

BenchmarkCorpusSize parse_benchmark_corpus_size(std::string_view value);

BenchmarkCorpusProfile benchmark_corpus_profile(BenchmarkCorpusSize size);

std::vector<Document> generate_benchmark_corpus(BenchmarkCorpusSize size,
                                                std::uint32_t seed = benchmark_corpus_seed);

std::size_t benchmark_corpus_bytes(std::span<const Document> documents);

std::uint64_t benchmark_corpus_checksum(std::span<const Document> documents);
