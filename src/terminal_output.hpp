#pragma once

#include <cstddef>
#include <string>
#include <string_view>

inline constexpr std::size_t maximum_terminal_escape_expansion = 4U;

std::string escape_for_terminal(std::string_view text);
