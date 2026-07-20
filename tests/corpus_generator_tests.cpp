#include "corpus_generator.hpp"
#include "search_engine.hpp"

#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include <string>

TEST_CASE("Benchmark corpus profiles define increasing deterministic workloads") {
    const auto small = benchmark_corpus_profile(BenchmarkCorpusSize::small);
    const auto medium = benchmark_corpus_profile(BenchmarkCorpusSize::medium);
    const auto large = benchmark_corpus_profile(BenchmarkCorpusSize::large);

    CHECK(std::string(small.name) == "small");
    CHECK(small.document_count == 100);
    CHECK(small.target_bytes == std::size_t{1024} * 1024U);
    CHECK(medium.document_count == 1'000);
    CHECK(medium.target_bytes == std::size_t{10} * 1024U * 1024U);
    CHECK(large.document_count == 10'000);
    CHECK(large.target_bytes == std::size_t{100} * 1024U * 1024U);

    CHECK(parse_benchmark_corpus_size("small") == BenchmarkCorpusSize::small);
    CHECK(parse_benchmark_corpus_size("medium") == BenchmarkCorpusSize::medium);
    CHECK(parse_benchmark_corpus_size("large") == BenchmarkCorpusSize::large);
    CHECK_THROWS_AS(parse_benchmark_corpus_size("unknown"), std::invalid_argument);
}

TEST_CASE("Benchmark corpus generation is deterministic and matches its profile") {
    const auto profile = benchmark_corpus_profile(BenchmarkCorpusSize::small);
    const auto first = generate_benchmark_corpus(BenchmarkCorpusSize::small);
    const auto second = generate_benchmark_corpus(BenchmarkCorpusSize::small);

    REQUIRE(first.size() == profile.document_count);
    REQUIRE(second.size() == first.size());
    CHECK(benchmark_corpus_bytes(first) == profile.target_bytes);
    CHECK(benchmark_corpus_checksum(first) == benchmark_corpus_checksum(second));
    CHECK(first.front().path == "synthetic/databases/synthetic_0_databases.md");
    CHECK(first.front().title == "synthetic_0_databases.md");
    CHECK(first.front().body == second.front().body);
    CHECK(first.front().body.find("database") != std::string::npos);
}

TEST_CASE("Benchmark corpus provides controlled query frequencies") {
    const auto documents = generate_benchmark_corpus(BenchmarkCorpusSize::small);
    SearchEngine engine;
    engine.build(documents);

    CHECK(engine.search(std::string(benchmark_common_term), 1'000U).size() == 100U);
    CHECK(engine.search(std::string(benchmark_medium_term), 1'000U).size() == 10U);
    CHECK(engine.search(std::string(benchmark_rare_term), 1'000U).size() == 1U);
    CHECK(engine.search(std::string(benchmark_missing_term), 1'000U).empty());
}
