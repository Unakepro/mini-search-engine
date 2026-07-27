#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

inline constexpr std::size_t default_top_k = 10;
inline constexpr std::size_t maximum_top_k = 1000;

struct CliOptions {
    std::string docs_dir;
    std::string index_path;
    std::string save_index_path;
    std::string query;
    std::size_t top_k{default_top_k};
    bool benchmark_enabled{false};
    bool help_requested{false};
};

CliOptions parse_cli_options(const std::vector<std::string>& arguments);

std::string cli_usage(std::string_view program_name);
