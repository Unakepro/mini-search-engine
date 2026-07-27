#include "benchmark_options.hpp"

#include <charconv>
#include <stdexcept>
#include <string>
#include <system_error>

namespace {
const std::string& option_value(const std::vector<std::string>& arguments, std::size_t& position,
                                const std::string& option) {
    if (position + 1U >= arguments.size()) {
        throw std::invalid_argument("Missing value for " + option);
    }

    ++position;

    if (arguments[position].empty()) {
        throw std::invalid_argument("Empty value for " + option);
    }

    return arguments[position];
}

void ensure_not_seen(bool seen, const std::string& option) {
    if (seen) {
        throw std::invalid_argument("Duplicate option: " + option);
    }
}

std::size_t parse_count(const std::string& value, const std::string& option, std::size_t maximum) {
    std::size_t parsed_value = 0;
    const auto [end, error] =
        std::from_chars(value.data(), value.data() + value.size(), parsed_value);

    if (error != std::errc{} || end != value.data() + value.size() || parsed_value == 0U ||
        parsed_value > maximum) {
        throw std::invalid_argument(option + " must be an integer between 1 and " +
                                    std::to_string(maximum));
    }

    return parsed_value;
}
} // namespace

BenchmarkOptions parse_benchmark_options(const std::vector<std::string>& arguments) {
    BenchmarkOptions options;
    bool corpus_seen = false;
    bool warmup_seen = false;
    bool iterations_seen = false;
    bool cold_load_seen = false;
    bool help_seen = false;

    for (std::size_t position = 0; position < arguments.size(); ++position) {
        const auto& argument = arguments[position];

        if (argument == "--warmup") {
            ensure_not_seen(warmup_seen, argument);
            options.warmup_count = parse_count(option_value(arguments, position, argument),
                                               argument, maximum_benchmark_warmup_count);
            warmup_seen = true;
        } else if (argument == "--iterations") {
            ensure_not_seen(iterations_seen, argument);
            options.iteration_count = parse_count(option_value(arguments, position, argument),
                                                  argument, maximum_benchmark_iteration_count);
            iterations_seen = true;
        } else if (argument == "--cold-load") {
            ensure_not_seen(cold_load_seen, argument);
            options.cold_load_requested = true;
            cold_load_seen = true;
        } else if (argument == "--help") {
            ensure_not_seen(help_seen, argument);
            options.help_requested = true;
            help_seen = true;
        } else if (argument.starts_with("--")) {
            throw std::invalid_argument("Unknown option: " + argument);
        } else {
            ensure_not_seen(corpus_seen, "corpus profile");
            options.corpus_size = parse_benchmark_corpus_size(argument);
            corpus_seen = true;
        }
    }

    return options;
}

std::string benchmark_usage(std::string_view program_name) {
    return "Usage: " + std::string(program_name) +
           " [small|medium|large] [--warmup <1-100>] [--iterations <1-1000>]\n"
           "\n"
           "Options:\n"
           "  --warmup <count>     Unmeasured runs before each benchmark (default: 5)\n"
           "  --iterations <count> Measured runs used for statistics (default: 30)\n"
           "  --cold-load          Measure v3 loads with the filesystem cache bypassed\n"
           "  --help               Show this help message\n";
}
