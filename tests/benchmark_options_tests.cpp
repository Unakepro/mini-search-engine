#include "benchmark_options.hpp"

#include <catch2/catch_test_macros.hpp>
#include <stdexcept>

TEST_CASE("Benchmark options use reproducible defaults") {
    const auto options = parse_benchmark_options({});

    CHECK(options.corpus_size == BenchmarkCorpusSize::small);
    CHECK(options.warmup_count == default_benchmark_warmup_count);
    CHECK(options.iteration_count == default_benchmark_iteration_count);
    CHECK_FALSE(options.cold_load_requested);
    CHECK_FALSE(options.help_requested);
}

TEST_CASE("Benchmark options accept a profile and measurement counts") {
    const auto options =
        parse_benchmark_options({"--iterations", "40", "medium", "--cold-load", "--warmup", "7"});

    CHECK(options.corpus_size == BenchmarkCorpusSize::medium);
    CHECK(options.warmup_count == 7);
    CHECK(options.iteration_count == 40);
    CHECK(options.cold_load_requested);
}

TEST_CASE("Benchmark options reject invalid measurement counts") {
    CHECK_THROWS_AS(parse_benchmark_options({"--warmup", "0"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_benchmark_options({"--warmup", "-1"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_benchmark_options({"--warmup", "101"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_benchmark_options({"--iterations", "0"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_benchmark_options({"--iterations", "invalid"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_benchmark_options({"--iterations", "1001"}), std::invalid_argument);
}

TEST_CASE("Benchmark options reject missing, duplicate, and unknown arguments") {
    CHECK_THROWS_AS(parse_benchmark_options({"--warmup"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_benchmark_options({"--iterations", "2", "--iterations", "3"}),
                    std::invalid_argument);
    CHECK_THROWS_AS(parse_benchmark_options({"--cold-load", "--cold-load"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_benchmark_options({"small", "medium"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_benchmark_options({"--unknown"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_benchmark_options({"unknown"}), std::invalid_argument);

    const auto help = parse_benchmark_options({"--help"});
    CHECK(help.help_requested);
}
