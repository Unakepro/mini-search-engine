#include "benchmark_options.hpp"
#include "benchmark_statistics.hpp"
#include "corpus_generator.hpp"
#include "index_format.hpp"
#include "index_storage.hpp"
#include "search_engine.hpp"

#include <array>
#include <bit>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <exception>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {
constexpr std::size_t indexing_validation_top_k = 10U;

class TemporaryIndexFile {
  private:
    std::filesystem::path path_;

  public:
    explicit TemporaryIndexFile(std::string_view label)
        : path_(std::filesystem::temp_directory_path() /
                ("mini_search_engine_benchmark_" + std::string(label) + "_" +
                 std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
                 ".mse")) {}

    ~TemporaryIndexFile() {
        std::error_code ignored_error;
        std::filesystem::remove(path_, ignored_error);
    }

    TemporaryIndexFile(const TemporaryIndexFile&) = delete;
    TemporaryIndexFile& operator=(const TemporaryIndexFile&) = delete;
    TemporaryIndexFile(TemporaryIndexFile&&) = delete;
    TemporaryIndexFile& operator=(TemporaryIndexFile&&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const {
        return path_;
    }
};

class ColdLoadScope {
  public:
    explicit ColdLoadScope(const std::filesystem::path& path) {
#if defined(__APPLE__)
        descriptor_ = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);

        if (descriptor_ == -1) {
            throw std::system_error(std::error_code(errno, std::generic_category()),
                                    "Cold-load index cannot be opened");
        }

        if (::fcntl(descriptor_, F_GLOBAL_NOCACHE, 1) == -1) {
            const auto error = std::error_code(errno, std::generic_category());
            static_cast<void>(::close(descriptor_));
            descriptor_ = -1;
            throw std::system_error(error, "Cold-load cache bypass cannot be enabled");
        }
#elif defined(__linux__)
        const auto descriptor = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);

        if (descriptor == -1) {
            throw std::system_error(std::error_code(errno, std::generic_category()),
                                    "Cold-load index cannot be opened");
        }

        const auto advice_error = ::posix_fadvise(descriptor, 0, 0, POSIX_FADV_DONTNEED);
        const auto close_result = ::close(descriptor);

        if (advice_error != 0) {
            throw std::system_error(advice_error, std::generic_category(),
                                    "Cold-load cache eviction failed");
        }

        if (close_result == -1) {
            throw std::system_error(std::error_code(errno, std::generic_category()),
                                    "Cold-load index cannot be closed");
        }
#else
        static_cast<void>(path);
        throw std::runtime_error("Cold-load benchmark is unsupported on this platform");
#endif
    }

    ColdLoadScope(const ColdLoadScope&) = delete;
    ColdLoadScope& operator=(const ColdLoadScope&) = delete;

    ~ColdLoadScope() {
#if defined(__APPLE__)
        if (descriptor_ != -1) {
            static_cast<void>(::fcntl(descriptor_, F_GLOBAL_NOCACHE, 0));
            static_cast<void>(::close(descriptor_));
        }
#endif
    }

    void finish() {
#if defined(__APPLE__)
        if (::fcntl(descriptor_, F_GLOBAL_NOCACHE, 0) == -1) {
            throw std::system_error(std::error_code(errno, std::generic_category()),
                                    "Cold-load cache bypass cannot be disabled");
        }

        const auto descriptor = std::exchange(descriptor_, -1);

        if (::close(descriptor) == -1) {
            throw std::system_error(std::error_code(errno, std::generic_category()),
                                    "Cold-load index cannot be closed");
        }
#endif
    }

  private:
#if defined(__APPLE__)
    int descriptor_{-1};
#endif
};

std::string_view cold_load_method() {
#if defined(__APPLE__)
    return "macOS F_GLOBAL_NOCACHE";
#elif defined(__linux__)
    return "Linux POSIX_FADV_DONTNEED";
#else
    return "unsupported";
#endif
}

void make_version_one_index(const std::filesystem::path& source,
                            const std::filesystem::path& destination) {
    std::filesystem::copy_file(source, destination,
                               std::filesystem::copy_options::overwrite_existing);

    const auto file_size = std::filesystem::file_size(destination);

    if (file_size < index_format::checksum_size) {
        throw std::runtime_error("Saved index is too small");
    }

    std::filesystem::resize_file(destination, file_size - index_format::checksum_size);

    std::fstream index_file(destination, std::ios::binary | std::ios::in | std::ios::out);

    if (!index_file) {
        throw std::runtime_error("Version one benchmark index cannot be opened");
    }

    index_file.seekp(static_cast<std::streamoff>(index_format::magic.size()), std::ios::beg);
    index_storage::write_uint32(index_file, index_format::version_without_checksum);
    index_file.close();

    if (!index_file) {
        throw std::runtime_error("Version one benchmark index cannot be finalized");
    }
}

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

std::vector<double> measure_saving(const SearchEngine& engine, const BenchmarkOptions& options,
                                   const std::filesystem::path& index_path) {
    for (std::size_t run = 0; run < options.warmup_count; ++run) {
        engine.save(index_path);
    }

    std::vector<double> samples;
    samples.reserve(options.iteration_count);

    for (std::size_t run = 0; run < options.iteration_count; ++run) {
        const auto start = std::chrono::steady_clock::now();
        engine.save(index_path);
        const auto end = std::chrono::steady_clock::now();

        samples.push_back(elapsed_milliseconds(start, end));
    }

    return samples;
}

void verify_loaded_results(std::span<const SearchResult> actual,
                           std::span<const SearchResult> expected) {
    if (actual.size() != expected.size()) {
        throw std::runtime_error("Loaded index returned a different result count");
    }

    for (std::size_t index = 0; index < expected.size(); ++index) {
        if (actual[index].doc_id != expected[index].doc_id ||
            actual[index].score != expected[index].score ||
            actual[index].snippet != expected[index].snippet) {
            throw std::runtime_error("Loaded index returned different search results");
        }
    }
}

std::vector<double> measure_loading(const BenchmarkOptions& options,
                                    const std::filesystem::path& index_path,
                                    std::span<const SearchResult> expected_results) {
    const std::string query(benchmark_common_term);

    for (std::size_t run = 0; run < options.warmup_count; ++run) {
        const auto engine = SearchEngine::load(index_path);
        verify_loaded_results(engine.search(query, indexing_validation_top_k), expected_results);
    }

    std::vector<double> samples;
    samples.reserve(options.iteration_count);

    for (std::size_t run = 0; run < options.iteration_count; ++run) {
        const auto start = std::chrono::steady_clock::now();
        const auto engine = SearchEngine::load(index_path);
        const auto end = std::chrono::steady_clock::now();

        samples.push_back(elapsed_milliseconds(start, end));
        verify_loaded_results(engine.search(query, indexing_validation_top_k), expected_results);
    }

    return samples;
}

std::vector<double> measure_cold_loading(const BenchmarkOptions& options,
                                         const std::filesystem::path& index_path,
                                         std::span<const SearchResult> expected_results) {
    const std::string query(benchmark_common_term);

    for (std::size_t run = 0; run < options.warmup_count; ++run) {
        ColdLoadScope cold_load(index_path);
        const auto engine = SearchEngine::load(index_path);
        cold_load.finish();
        verify_loaded_results(engine.search(query, indexing_validation_top_k), expected_results);
    }

    std::vector<double> samples;
    samples.reserve(options.iteration_count);

    for (std::size_t run = 0; run < options.iteration_count; ++run) {
        ColdLoadScope cold_load(index_path);
        const auto start = std::chrono::steady_clock::now();
        const auto engine = SearchEngine::load(index_path);
        const auto end = std::chrono::steady_clock::now();
        cold_load.finish();

        samples.push_back(elapsed_milliseconds(start, end));
        verify_loaded_results(engine.search(query, indexing_validation_top_k), expected_results);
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

    const auto persistence_validation_results =
        query_engine.search(std::string(benchmark_common_term), indexing_validation_top_k);

    TemporaryIndexFile index_file{"v2"};
    TemporaryIndexFile version_one_index_file{"v1"};
    const auto saving_samples = measure_saving(query_engine, options, index_file.path());
    const auto index_file_bytes = std::filesystem::file_size(index_file.path());
    make_version_one_index(index_file.path(), version_one_index_file.path());
    const auto version_one_file_bytes = std::filesystem::file_size(version_one_index_file.path());
    const auto version_one_loading_samples =
        measure_loading(options, version_one_index_file.path(), persistence_validation_results);
    const auto loading_samples =
        measure_loading(options, index_file.path(), persistence_validation_results);
    std::vector<double> cold_loading_samples;

    if (options.cold_load_requested) {
        cold_loading_samples =
            measure_cold_loading(options, index_file.path(), persistence_validation_results);
    }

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
    const auto saving_summary = summarize_benchmark_samples(saving_samples);
    const auto version_one_loading_summary =
        summarize_benchmark_samples(version_one_loading_samples);
    const auto loading_summary = summarize_benchmark_samples(loading_samples);
    const auto generation_ms = elapsed_milliseconds(generation_start, generation_end);
    const auto rebuild_to_load_ratio = indexing_summary.median / loading_summary.median;
    const auto checksum_load_overhead = loading_summary.median / version_one_loading_summary.median;
    const auto checksum_extra_ms = loading_summary.median - version_one_loading_summary.median;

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
    print_summary("Index save", saving_summary);
    std::cout << "  Index file bytes: " << index_file_bytes << "\n\n";
    print_summary("Index load v1 (no checksum)", version_one_loading_summary);
    std::cout << "  Index file bytes: " << version_one_file_bytes << "\n\n";
    print_summary("Index load v2 (CRC32)", loading_summary);
    std::cout << "  Index file bytes: " << index_file_bytes << '\n';
    std::cout << "  Validation results: " << persistence_validation_results.size() << '\n';
    std::cout << "  Result checksum: " << result_checksum(persistence_validation_results) << '\n';
    std::cout << "  Checksum median overhead: " << checksum_extra_ms << " ms ("
              << checksum_load_overhead << "x total load time)\n";
    std::cout << "  Rebuild/load median ratio: " << rebuild_to_load_ratio << "x\n\n";

    if (options.cold_load_requested) {
        const auto cold_loading_summary = summarize_benchmark_samples(cold_loading_samples);
        print_summary("Index cold load v2 (CRC32)", cold_loading_summary);
        std::cout << "  Cache method: " << cold_load_method() << '\n';
        std::cout << "  Rebuild/cold-load median ratio: "
                  << indexing_summary.median / cold_loading_summary.median << "x\n\n";
    }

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
