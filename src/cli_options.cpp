#include "cli_options.hpp"

#include <charconv>
#include <stdexcept>
#include <system_error>

namespace {
const std::string& option_value(const std::vector<std::string>& arguments, std::size_t& position,
                                const std::string& option) {
    if (position + 1 >= arguments.size() || arguments[position + 1].starts_with("--")) {
        throw std::invalid_argument("Missing value for " + option);
    }

    const auto& value = arguments[++position];

    if (value.empty()) {
        throw std::invalid_argument("Value for " + option + " cannot be empty");
    }

    return value;
}

void ensure_not_seen(bool already_seen, const std::string& option) {
    if (already_seen) {
        throw std::invalid_argument("Option used more than once: " + option);
    }
}

std::size_t parse_top_k(const std::string& value) {
    std::size_t parsed_value = 0;
    const char* begin = value.data();
    const char* end = begin + value.size();
    const auto [parsed_end, error] = std::from_chars(begin, end, parsed_value);

    if (value.empty() || error != std::errc{} || parsed_end != end || parsed_value == 0 ||
        parsed_value > maximum_top_k) {
        throw std::invalid_argument("Invalid value for --top: " + value +
                                    " (expected an integer from 1 to " +
                                    std::to_string(maximum_top_k) + ")");
    }

    return parsed_value;
}
} // namespace

CliOptions parse_cli_options(const std::vector<std::string>& arguments) {
    CliOptions options;

    bool docs_seen = false;
    bool index_seen = false;
    bool save_index_seen = false;
    bool query_seen = false;
    bool top_seen = false;
    bool benchmark_seen = false;

    for (std::size_t position = 0; position < arguments.size(); ++position) {
        const auto& argument = arguments[position];

        if (argument == "--help") {
            options.help_requested = true;
        } else if (argument == "--docs") {
            ensure_not_seen(docs_seen, argument);
            options.docs_dir = option_value(arguments, position, argument);
            docs_seen = true;
        } else if (argument == "--index") {
            ensure_not_seen(index_seen, argument);
            options.index_path = option_value(arguments, position, argument);
            index_seen = true;
        } else if (argument == "--save-index") {
            ensure_not_seen(save_index_seen, argument);
            options.save_index_path = option_value(arguments, position, argument);
            save_index_seen = true;
        } else if (argument == "--query") {
            ensure_not_seen(query_seen, argument);
            options.query = option_value(arguments, position, argument);
            query_seen = true;
        } else if (argument == "--top") {
            ensure_not_seen(top_seen, argument);
            options.top_k = parse_top_k(option_value(arguments, position, argument));
            top_seen = true;
        } else if (argument == "--benchmark") {
            ensure_not_seen(benchmark_seen, argument);
            options.benchmark_enabled = true;
            benchmark_seen = true;
        } else {
            throw std::invalid_argument("Unknown argument: " + argument);
        }
    }

    if (options.help_requested) {
        return options;
    }

    if (docs_seen == index_seen) {
        throw std::invalid_argument("Exactly one of --docs or --index is required");
    }

    if (save_index_seen && !docs_seen) {
        throw std::invalid_argument("--save-index requires --docs");
    }

    if (!query_seen && !save_index_seen) {
        throw std::invalid_argument("Missing required option: --query");
    }

    if (top_seen && !query_seen) {
        throw std::invalid_argument("--top requires --query");
    }

    return options;
}

std::string cli_usage(std::string_view program_name) {
    const auto program = std::string(program_name);

    return "Usage:\n"
           "  " +
           program +
           " --docs <directory> --query <text> [--save-index <file>]"
           " [--top <1-1000>] [--benchmark]\n"
           "  " +
           program +
           " --docs <directory> --save-index <file> [--benchmark]\n"
           "  " +
           program +
           " --index <file> --query <text> [--top <1-1000>] [--benchmark]\n"
           "\n"
           "Options:\n"
           "  --docs <directory>  Directory containing .md and .txt documents\n"
           "  --index <file>       Load an existing index without rebuilding it\n"
           "  --save-index <file>  Save the index built from --docs\n"
           "  --query <text>       Search query\n"
           "  --top <number>       Maximum results to return (default: 10)\n"
           "  --benchmark          Print loading, indexing, and query timings\n"
           "  --help               Show this help message\n";
}
