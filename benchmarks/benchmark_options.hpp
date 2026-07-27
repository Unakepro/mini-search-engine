#pragma once

#include "corpus_generator.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

inline constexpr std::size_t default_benchmark_warmup_count = 5U;
inline constexpr std::size_t default_benchmark_iteration_count = 30U;
inline constexpr std::size_t maximum_benchmark_warmup_count = 100U;
inline constexpr std::size_t maximum_benchmark_iteration_count = 1'000U;

struct BenchmarkOptions {
    BenchmarkCorpusSize corpus_size{BenchmarkCorpusSize::small};
    std::size_t warmup_count{default_benchmark_warmup_count};
    std::size_t iteration_count{default_benchmark_iteration_count};
    bool cold_load_requested{false};
    bool help_requested{false};
};

BenchmarkOptions parse_benchmark_options(const std::vector<std::string>& arguments);

std::string benchmark_usage(std::string_view program_name);
