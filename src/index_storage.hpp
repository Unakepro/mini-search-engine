#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>
#include <string_view>

namespace index_storage {
class Crc32 {
  private:
    std::uint32_t state_{0xFFFFFFFFU};

  public:
    void update(std::string_view bytes);
    void update_uint32(std::uint32_t value);
    void update_uint64(std::uint64_t value);

    [[nodiscard]] std::uint32_t value() const;
};

class BoundedReader {
  private:
    std::istream& input_;
    std::uint64_t remaining_bytes_;
    Crc32* checksum_;

    void consume(std::uint64_t byte_count);

  public:
    BoundedReader(std::istream& input, std::uint64_t byte_count, Crc32* checksum = nullptr);

    std::uint32_t read_uint32();
    std::uint64_t read_uint64();
    std::string read_string(std::uint64_t max_length);
    std::string read_string_bytes(std::uint64_t length);
    void skip_bytes(std::uint64_t length);

    [[nodiscard]] std::uint64_t remaining_bytes() const;
};

void write_uint32(std::ostream& output, std::uint32_t value);
void write_uint64(std::ostream& output, std::uint64_t value);

void write_string(std::ostream& output, std::string_view value);

std::uint32_t read_uint32(std::istream& input);
std::uint64_t read_uint64(std::istream& input);

std::string read_string(std::istream& input, std::uint64_t max_length);
std::uint32_t calculate_crc32(std::istream& input, std::uint64_t byte_count);

} // namespace index_storage
