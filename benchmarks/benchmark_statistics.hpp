#pragma once

#include <span>

struct BenchmarkSummary {
    double minimum;
    double median;
    double percentile_95;
    double maximum;
};

BenchmarkSummary summarize_benchmark_samples(std::span<const double> samples);
