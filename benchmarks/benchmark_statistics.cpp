#include "benchmark_statistics.hpp"

#include <algorithm>
#include <stdexcept>
#include <vector>

BenchmarkSummary summarize_benchmark_samples(std::span<const double> samples) {
    if (samples.empty()) {
        throw std::invalid_argument("Cannot summarize an empty benchmark sample");
    }

    std::vector<double> sorted_samples(samples.begin(), samples.end());
    std::sort(sorted_samples.begin(), sorted_samples.end());

    const auto sample_count = sorted_samples.size();
    const auto middle = sample_count / 2U;
    const double median = sample_count % 2U == 0U
                              ? (sorted_samples[middle - 1U] + sorted_samples[middle]) / 2.0
                              : sorted_samples[middle];

    const auto percentile_95_rank = sample_count - sample_count / 20U;
    const auto percentile_95_index = percentile_95_rank - 1U;

    return {sorted_samples.front(), median, sorted_samples[percentile_95_index],
            sorted_samples.back()};
}
