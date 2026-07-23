#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>
#include <string_view>

namespace index_storage {
void write_uint32(std::ostream& output, std::uint32_t value);
void write_uint64(std::ostream& output, std::uint64_t value);

void write_string(std::ostream& output, std::string_view value);

std::uint32_t read_uint32(std::istream& input);
std::uint64_t read_uint64(std::istream& input);

std::string read_string(std::istream& input, std::uint64_t max_length);
std::uint32_t calculate_crc32(std::istream& input, std::uint64_t byte_count);

} // namespace index_storage
