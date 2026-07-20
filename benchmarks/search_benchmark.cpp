#include "benchmark_options.hpp"
#include "benchmark_statistics.hpp"
#include "corpus_generator.hpp"
#include "search_engine.hpp"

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
constexpr std::string_view benchmark_query = "database index query";
constexpr std::size_t benchmark_top_k = 10U;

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

void verify_result_checksum(std::uint64_t actual_checksum, std::uint64_t& expected_checksum,
                            bool& checksum_initialized, std::string_view phase) {
    if (!checksum_initialized) {
        expected_checksum = actual_checksum;
        checksum_initialized = true;
    } else if (actual_checksum != expected_checksum) {
        throw std::runtime_error(std::string(phase) + " results changed between benchmark runs");
    }
}

std::vector<double> measure_indexing(const std::vector<Document>& documents,
                                     const BenchmarkOptions& options,
                                     std::uint64_t& validation_checksum) {
    const std::string query(benchmark_query);
    bool checksum_initialized = false;

    for (std::size_t run = 0; run < options.warmup_count; ++run) {
        SearchEngine engine;
        engine.build(documents);
        verify_result_checksum(result_checksum(engine.search(query, benchmark_top_k)),
                               validation_checksum, checksum_initialized, "Indexing");
    }

    std::vector<double> samples;
    samples.reserve(options.iteration_count);

    for (std::size_t run = 0; run < options.iteration_count; ++run) {
        SearchEngine engine;
        const auto start = std::chrono::steady_clock::now();
        engine.build(documents);
        const auto end = std::chrono::steady_clock::now();

        samples.push_back(elapsed_milliseconds(start, end));
        verify_result_checksum(result_checksum(engine.search(query, benchmark_top_k)),
                               validation_checksum, checksum_initialized, "Indexing");
    }

    return samples;
}

std::vector<double> measure_queries(const SearchEngine& engine, const BenchmarkOptions& options,
                                    std::uint64_t& expected_checksum) {
    const std::string query(benchmark_query);
    bool checksum_initialized = false;

    for (std::size_t run = 0; run < options.warmup_count; ++run) {
        verify_result_checksum(result_checksum(engine.search(query, benchmark_top_k)),
                               expected_checksum, checksum_initialized, "Query");
    }

    std::vector<double> samples;
    samples.reserve(options.iteration_count);

    for (std::size_t run = 0; run < options.iteration_count; ++run) {
        const auto start = std::chrono::steady_clock::now();
        const auto results = engine.search(query, benchmark_top_k);
        const auto end = std::chrono::steady_clock::now();
        verify_result_checksum(result_checksum(results), expected_checksum, checksum_initialized,
                               "Query");

        samples.push_back(elapsed_milliseconds(start, end));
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

    std::uint64_t indexing_validation_checksum = 14695981039346656037ULL;
    const auto indexing_samples =
        measure_indexing(documents, options, indexing_validation_checksum);

    SearchEngine query_engine;
    query_engine.build(documents);

    std::uint64_t expected_result_checksum = 0;
    const auto query_samples = measure_queries(query_engine, options, expected_result_checksum);

    const auto indexing_summary = summarize_benchmark_samples(indexing_samples);
    const auto query_summary = summarize_benchmark_samples(query_samples);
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
    std::cout << "Iterations: " << options.iteration_count << '\n';
    std::cout << "Query: " << benchmark_query << '\n';
    std::cout << "Top k: " << benchmark_top_k << "\n\n";
    print_summary("Indexing", indexing_summary);
    std::cout << '\n';
    print_summary("Query", query_summary);
    std::cout << '\n';
    std::cout << "Index result checksum: " << indexing_validation_checksum << '\n';
    std::cout << "Result checksum: " << expected_result_checksum << '\n';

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
