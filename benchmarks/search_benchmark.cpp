#include "benchmark_options.hpp"
#include "benchmark_statistics.hpp"
#include "corpus_generator.hpp"
#include "search_engine.hpp"

#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
constexpr std::size_t indexing_validation_top_k = 10U;

struct QueryScenario {
    std::string_view name;
    std::string_view query;
};

struct QuerySamples {
    std::vector<double> durations;
    std::size_t result_count{0};
    std::uint64_t checksum{0};
};

struct QueryMeasurement {
    std::string_view scenario;
    std::size_t top_k;
    std::size_t result_count;
    BenchmarkSummary summary;
    std::uint64_t checksum;
};

constexpr std::array<QueryScenario, 5> query_scenarios{{
    {"rare", benchmark_rare_term},
    {"medium", benchmark_medium_term},
    {"common", benchmark_common_term},
    {"multi-term", "database index query"},
    {"no-match", benchmark_missing_term},
}};

constexpr std::array<std::size_t, 3> top_k_values{1U, 10U, 100U};

std::vector<std::string> collect_arguments(int argc, char* argv[]) {
    std::vector<std::string> arguments;
    arguments.reserve(argc > 1 ? static_cast<std::size_t>(argc - 1) : 0U);

    for (int position = 1; position < argc; ++position) {
        arguments.emplace_back(argv[position]);
    }

    return arguments;
}

double elapsed_milliseconds(std::chrono::steady_clock::time_point start,
                            std::chrono::steady_clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

std::uint64_t result_checksum(std::span<const SearchResult> results) {
    static_assert(sizeof(double) == sizeof(std::uint64_t));

    std::uint64_t checksum = 14695981039346656037ULL;

    for (const auto& result : results) {
        checksum ^= static_cast<std::uint64_t>(result.doc_id);
        checksum *= 1099511628211ULL;
        checksum ^= std::bit_cast<std::uint64_t>(result.score);
        checksum *= 1099511628211ULL;
    }

    return checksum;
}

void verify_results(std::span<const SearchResult> results, std::uint64_t& expected_checksum,
                    std::size_t& expected_result_count, bool& initialized, std::string_view phase) {
    const auto actual_checksum = result_checksum(results);

    if (!initialized) {
        expected_checksum = actual_checksum;
        expected_result_count = results.size();
        initialized = true;
    } else if (actual_checksum != expected_checksum || results.size() != expected_result_count) {
        throw std::runtime_error(std::string(phase) + " results changed between benchmark runs");
    }
}

std::vector<double> measure_indexing(const std::vector<Document>& documents,
                                     const BenchmarkOptions& options,
                                     std::uint64_t& validation_checksum,
                                     std::size_t& validation_result_count) {
    const std::string query(benchmark_common_term);
    bool results_initialized = false;

    for (std::size_t run = 0; run < options.warmup_count; ++run) {
        SearchEngine engine;
        engine.build(documents);
        const auto results = engine.search(query, indexing_validation_top_k);
        verify_results(results, validation_checksum, validation_result_count, results_initialized,
                       "Indexing");
    }

    std::vector<double> samples;
    samples.reserve(options.iteration_count);

    for (std::size_t run = 0; run < options.iteration_count; ++run) {
        SearchEngine engine;
        const auto start = std::chrono::steady_clock::now();
        engine.build(documents);
        const auto end = std::chrono::steady_clock::now();

        samples.push_back(elapsed_milliseconds(start, end));
        const auto results = engine.search(query, indexing_validation_top_k);
        verify_results(results, validation_checksum, validation_result_count, results_initialized,
                       "Indexing");
    }

    return samples;
}

QuerySamples measure_queries(const SearchEngine& engine, const BenchmarkOptions& options,
                             std::string_view query_text, std::size_t top_k) {
    const std::string query(query_text);
    QuerySamples samples;
    samples.durations.reserve(options.iteration_count);
    bool results_initialized = false;

    for (std::size_t run = 0; run < options.warmup_count; ++run) {
        const auto results = engine.search(query, top_k);
        verify_results(results, samples.checksum, samples.result_count, results_initialized,
                       "Query");
    }

    for (std::size_t run = 0; run < options.iteration_count; ++run) {
        const auto start = std::chrono::steady_clock::now();
        const auto results = engine.search(query, top_k);
        const auto end = std::chrono::steady_clock::now();
        verify_results(results, samples.checksum, samples.result_count, results_initialized,
                       "Query");

        samples.durations.push_back(elapsed_milliseconds(start, end));
    }

    return samples;
}

void print_summary(std::string_view label, const BenchmarkSummary& summary) {
    std::cout << label << ":\n";
    std::cout << "  Minimum: " << summary.minimum << " ms\n";
    std::cout << "  Median:  " << summary.median << " ms\n";
    std::cout << "  p95:     " << summary.percentile_95 << " ms\n";
    std::cout << "  Maximum: " << summary.maximum << " ms\n";
}

void print_query_measurements(std::span<const QueryMeasurement> measurements) {
    std::cout << std::left << std::setw(13) << "Scenario" << std::right << std::setw(7) << "Top-k"
              << std::setw(9) << "Results" << std::setw(11) << "Min ms" << std::setw(11)
              << "Median ms" << std::setw(11) << "p95 ms" << std::setw(11) << "Max ms"
              << std::setw(22) << "Checksum" << '\n';

    for (const auto& measurement : measurements) {
        std::cout << std::left << std::setw(13) << measurement.scenario << std::right
                  << std::setw(7) << measurement.top_k << std::setw(9) << measurement.result_count
                  << std::setw(11) << measurement.summary.minimum << std::setw(11)
                  << measurement.summary.median << std::setw(11)
                  << measurement.summary.percentile_95 << std::setw(11)
                  << measurement.summary.maximum << std::setw(22) << measurement.checksum << '\n';
    }
}

int run_benchmark(const BenchmarkOptions& options) {
    const auto profile = benchmark_corpus_profile(options.corpus_size);

    const auto generation_start = std::chrono::steady_clock::now();
    const auto documents = generate_benchmark_corpus(options.corpus_size);
    const auto generation_end = std::chrono::steady_clock::now();

    const auto corpus_bytes = benchmark_corpus_bytes(documents);
    const auto corpus_checksum = benchmark_corpus_checksum(documents);

    if (documents.size() != profile.document_count || corpus_bytes != profile.target_bytes) {
        throw std::runtime_error("Generated corpus does not match its selected profile");
    }

    std::uint64_t indexing_validation_checksum = 0;
    std::size_t indexing_validation_result_count = 0;
    const auto indexing_samples = measure_indexing(documents, options, indexing_validation_checksum,
                                                   indexing_validation_result_count);

    SearchEngine query_engine;
    query_engine.build(documents);

    std::vector<QueryMeasurement> query_measurements;
    query_measurements.reserve(query_scenarios.size() * top_k_values.size());

    for (const auto& scenario : query_scenarios) {
        for (const auto top_k : top_k_values) {
            const auto samples = measure_queries(query_engine, options, scenario.query, top_k);
            query_measurements.push_back({scenario.name, top_k, samples.result_count,
                                          summarize_benchmark_samples(samples.durations),
                                          samples.checksum});
        }
    }

    const auto indexing_summary = summarize_benchmark_samples(indexing_samples);
    const auto generation_ms = elapsed_milliseconds(generation_start, generation_end);

    std::cout << std::fixed << std::setprecision(3);
    std::cout << "Mini Search Engine benchmark\n\n";
    std::cout << "Profile: " << profile.name << '\n';
    std::cout << "Seed: " << benchmark_corpus_seed << '\n';
    std::cout << "Documents: " << documents.size() << '\n';
    std::cout << "Corpus bytes: " << corpus_bytes << '\n';
    std::cout << "Corpus checksum: " << corpus_checksum << '\n';
    std::cout << "Generation time: " << generation_ms << " ms\n";
    std::cout << "Warmups: " << options.warmup_count << '\n';
    std::cout << "Iterations: " << options.iteration_count << "\n\n";
    print_summary("Indexing", indexing_summary);
    std::cout << "  Validation results: " << indexing_validation_result_count << '\n';
    std::cout << "  Result checksum: " << indexing_validation_checksum << "\n\n";
    print_query_measurements(query_measurements);

    return 0;
}
} // namespace

int main(int argc, char* argv[]) {
    const std::string_view program_name =
        argc > 0 && argv[0] != nullptr ? argv[0] : "search_benchmarks";

    try {
        const auto options = parse_benchmark_options(collect_arguments(argc, argv));

        if (options.help_requested) {
            std::cout << benchmark_usage(program_name);
            return 0;
        }

        return run_benchmark(options);
    } catch (const std::invalid_argument& error) {
        std::cerr << "Error: " << error.what() << "\n\n";
        std::cerr << benchmark_usage(program_name);
        return 2;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    } catch (...) {
        std::cerr << "Error: unknown failure\n";
        return 1;
    }
}
