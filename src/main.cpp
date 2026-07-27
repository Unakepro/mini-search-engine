#include "cli_options.hpp"
#include "document_loader.hpp"
#include "search_engine.hpp"
#include "terminal_output.hpp"

#include <chrono>
#include <exception>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
std::vector<std::string> collect_arguments(int argc, char* argv[]) {
    std::vector<std::string> arguments;

    for (int position = 1; position < argc; ++position) {
        arguments.emplace_back(argv[position]);
    }

    return arguments;
}

std::string path_for_terminal(const std::filesystem::path& path) {
    std::ostringstream rendered;
    rendered << path;
    return escape_for_terminal(rendered.str());
}

int run_search(const CliOptions& options) {
    std::cout << "Mini Search Engine started\n\n";

    SearchEngine engine;

    if (!options.docs_dir.empty()) {
        const auto load_start = std::chrono::steady_clock::now();
        auto files = load_documents(options.docs_dir);
        const auto load_end = std::chrono::steady_clock::now();

        const auto load_ms =
            std::chrono::duration<double, std::milli>(load_end - load_start).count();

        if (options.benchmark_enabled) {
            std::cout << "Loaded documents " << files.size() << " in " << load_ms << " ms\n\n";
        } else {
            std::cout << "Loaded documents " << files.size() << "\n\n";
        }

        const auto build_start = std::chrono::steady_clock::now();
        engine.build(std::move(files));
        const auto build_end = std::chrono::steady_clock::now();

        const auto build_ms =
            std::chrono::duration<double, std::milli>(build_end - build_start).count();

        if (options.benchmark_enabled) {
            std::cout << "Indexing time: " << build_ms << " ms\n\n";
        }

        if (!options.save_index_path.empty()) {
            const std::filesystem::path index_output_path{options.save_index_path};
            const auto save_start = std::chrono::steady_clock::now();
            engine.save(index_output_path);
            const auto save_end = std::chrono::steady_clock::now();

            const auto save_ms =
                std::chrono::duration<double, std::milli>(save_end - save_start).count();

            if (options.benchmark_enabled) {
                std::cout << "Saved index to " << path_for_terminal(index_output_path) << " in "
                          << save_ms << " ms\n\n";
            } else {
                std::cout << "Saved index to " << path_for_terminal(index_output_path) << "\n\n";
            }
        }
    } else {
        const auto load_start = std::chrono::steady_clock::now();
        engine = SearchEngine::load(options.index_path);
        const auto load_end = std::chrono::steady_clock::now();

        const auto load_ms =
            std::chrono::duration<double, std::milli>(load_end - load_start).count();

        if (options.benchmark_enabled) {
            std::cout << "Loaded index " << escape_for_terminal(options.index_path) << " in "
                      << load_ms << " ms\n\n";
        } else {
            std::cout << "Loaded index " << escape_for_terminal(options.index_path) << "\n\n";
        }
    }

    if (options.query.empty()) {
        return 0;
    }

    const auto search_start = std::chrono::steady_clock::now();
    const auto results = engine.search(options.query, options.top_k);
    const auto search_end = std::chrono::steady_clock::now();

    const auto search_ms =
        std::chrono::duration<double, std::milli>(search_end - search_start).count();

    if (options.benchmark_enabled) {
        std::cout << "Query time: " << search_ms << " ms\n";
        std::cout << "Results: " << results.size() << "\n\n";
    }

    if (results.empty()) {
        std::cout << "No results found\n";
    } else {
        for (const auto& result : results) {
            const auto& document = engine.get_document(result.doc_id);
            std::cout << escape_for_terminal(document.title) << ' ' << result.score << '\n';
            std::cout << escape_for_terminal(result.snippet) << '\n';
        }
    }

    return 0;
}
} // namespace

int main(int argc, char* argv[]) {
    try {
        const std::string_view raw_program_name =
            argc > 0 && argv[0] != nullptr ? argv[0] : "search_engine";
        const auto program_name = escape_for_terminal(raw_program_name);

        CliOptions options;

        try {
            options = parse_cli_options(collect_arguments(argc, argv));
        } catch (const std::invalid_argument& error) {
            std::cerr << "Error: " << escape_for_terminal(error.what()) << "\n\n";
            std::cerr << cli_usage(program_name);
            return 2;
        }

        if (options.help_requested) {
            std::cout << cli_usage(program_name);
            return 0;
        }

        return run_search(options);

    } catch (const std::exception& error) {
        std::cerr << "Error: " << escape_for_terminal(error.what()) << '\n';
        return 1;
    } catch (...) {
        std::cerr << "Error: unknown failure\n";
        return 1;
    }
}
