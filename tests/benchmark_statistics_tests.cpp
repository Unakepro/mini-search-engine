#include "benchmark_statistics.hpp"

#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <vector>

TEST_CASE("Benchmark statistics summarize odd and even sample counts") {
    const std::vector<double> odd_samples{5.0, 1.0, 3.0};
    const auto odd = summarize_benchmark_samples(odd_samples);

    CHECK(odd.minimum == 1.0);
    CHECK(odd.median == 3.0);
    CHECK(odd.percentile_95 == 5.0);
    CHECK(odd.maximum == 5.0);

    const std::vector<double> even_samples{4.0, 1.0, 3.0, 2.0};
    const auto even = summarize_benchmark_samples(even_samples);

    CHECK(even.minimum == 1.0);
    CHECK(even.median == 2.5);
    CHECK(even.percentile_95 == 4.0);
    CHECK(even.maximum == 4.0);
}

TEST_CASE("Benchmark statistics use the nearest-rank p95") {
    std::vector<double> twenty_samples;

    for (int value = 1; value <= 20; ++value) {
        twenty_samples.push_back(static_cast<double>(value));
    }

    CHECK(summarize_benchmark_samples(twenty_samples).percentile_95 == 19.0);

    twenty_samples.push_back(21.0);
    CHECK(summarize_benchmark_samples(twenty_samples).percentile_95 == 20.0);
}

TEST_CASE("Benchmark statistics reject an empty sample") {
    const std::vector<double> empty_samples;
    CHECK_THROWS_AS(summarize_benchmark_samples(empty_samples), std::invalid_argument);
}
