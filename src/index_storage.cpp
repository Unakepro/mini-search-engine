#include "index_storage.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <istream>
#include <ostream>
#include <stdexcept>
#include <string>
#include <utility>

namespace {
constexpr std::array<std::uint32_t, 256> make_crc32_table() {
    constexpr std::uint32_t polynomial = 0xEDB88320U;
    std::array<std::uint32_t, 256> table{};

    for (std::size_t index = 0; index < table.size(); ++index) {
        auto value = static_cast<std::uint32_t>(index);

        for (std::size_t bit = 0; bit < 8; ++bit) {
            const auto mask = static_cast<std::uint32_t>(0U - (value & 1U));
            value = (value >> 1U) ^ (polynomial & mask);
        }

        table[index] = value;
    }

    return table;
}

inline constexpr auto crc32_table = make_crc32_table();
} // namespace

void index_storage::write_uint32(std::ostream& output, std::uint32_t value) {
    for (std::size_t i = 0; i < 4; ++i) {
        output.put(static_cast<char>(value & 0xFFU));
        value >>= 8U;
    }

    if (!output) {
        throw std::runtime_error("Failed to write uint32");
    }
}

void index_storage::write_uint64(std::ostream& output, std::uint64_t value) {
    for (std::size_t i = 0; i < 8; ++i) {
        output.put(static_cast<char>(value & 0xFFU));
        value >>= 8U;
    }

    if (!output) {
        throw std::runtime_error("Failed to write uint64");
    }
}

void index_storage::write_string(std::ostream& output, std::string_view value) {
    if (!std::in_range<std::uint64_t>(value.size()) ||
        !std::in_range<std::streamsize>(value.size())) {
        throw std::runtime_error("String is too large to write");
    }

    write_uint64(output, static_cast<std::uint64_t>(value.size()));

    if (!value.empty()) {
        output.write(value.data(), static_cast<std::streamsize>(value.size()));
    }

    if (!output) {
        throw std::runtime_error("Failed to write string");
    }
}

std::uint32_t index_storage::read_uint32(std::istream& input) {
    std::uint32_t value = 0;

    for (std::size_t i = 0; i < 4; ++i) {
        const auto byte = input.get();

        if (byte == std::istream::traits_type::eof()) {
            throw std::runtime_error("Unexpected end while reading uint32");
        }

        value |= static_cast<std::uint32_t>(static_cast<unsigned char>(byte)) << (8U * i);
    }

    return value;
}

std::uint64_t index_storage::read_uint64(std::istream& input) {
    std::uint64_t value = 0;

    for (std::size_t i = 0; i < 8; ++i) {
        const auto byte = input.get();

        if (byte == std::istream::traits_type::eof()) {
            throw std::runtime_error("Unexpected end while reading uint64");
        }

        value |= static_cast<std::uint64_t>(static_cast<unsigned char>(byte)) << (8U * i);
    }

    return value;
}

std::string index_storage::read_string(std::istream& input, std::uint64_t max_length) {
    const auto length = read_uint64(input);

    if (length > max_length) {
        throw std::runtime_error("String length exceeds limit");
    }

    if (!std::in_range<std::size_t>(length) || !std::in_range<std::streamsize>(length)) {
        throw std::runtime_error("String is too large to read");
    }

    const auto size = static_cast<std::size_t>(length);
    std::string result;

    if (size > result.max_size()) {
        throw std::runtime_error("String is too large to read");
    }

    result.resize(size);

    if (!result.empty()) {
        input.read(result.data(), static_cast<std::streamsize>(size));

        if (!input) {
            throw std::runtime_error("Unexpected end while reading string");
        }
    }

    return result;
}

std::uint32_t index_storage::calculate_crc32(std::istream& input, std::uint64_t byte_count) {
    constexpr std::size_t buffer_size = std::size_t{64} * std::size_t{1024};

    std::array<char, buffer_size> buffer{};
    std::uint32_t checksum = 0xFFFFFFFFU;
    std::uint64_t remaining = byte_count;

    while (remaining > 0) {
        const auto chunk_size =
            static_cast<std::size_t>(std::min<std::uint64_t>(remaining, buffer.size()));
        const auto stream_size = static_cast<std::streamsize>(chunk_size);

        input.read(buffer.data(), stream_size);

        if (input.gcount() != stream_size) {
            throw std::runtime_error("Unexpected end while calculating index checksum");
        }

        for (std::size_t index = 0; index < chunk_size; ++index) {
            const auto byte = static_cast<std::uint32_t>(static_cast<unsigned char>(buffer[index]));
            const auto table_index = static_cast<std::size_t>((checksum ^ byte) & 0xFFU);
            checksum = (checksum >> 8U) ^ crc32_table[table_index];
        }

        remaining -= static_cast<std::uint64_t>(chunk_size);
    }

    return checksum ^ 0xFFFFFFFFU;
}
