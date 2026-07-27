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

std::size_t checked_string_size(std::uint64_t length, std::uint64_t max_length) {
    if (length > max_length) {
        throw std::runtime_error("String length exceeds limit");
    }

    if (!std::in_range<std::size_t>(length) || !std::in_range<std::streamsize>(length)) {
        throw std::runtime_error("String is too large to read");
    }

    return static_cast<std::size_t>(length);
}

std::string read_string_data(std::istream& input, std::size_t size) {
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
} // namespace

void index_storage::Crc32::update(std::string_view bytes) {
    for (const auto character : bytes) {
        const auto byte = static_cast<std::uint32_t>(static_cast<unsigned char>(character));
        const auto table_index = static_cast<std::size_t>((state_ ^ byte) & 0xFFU);
        state_ = (state_ >> 8U) ^ crc32_table[table_index];
    }
}

void index_storage::Crc32::update_uint32(std::uint32_t value) {
    std::array<char, 4> bytes{};

    for (auto& byte : bytes) {
        byte = static_cast<char>(value & 0xFFU);
        value >>= 8U;
    }

    update(std::string_view(bytes.data(), bytes.size()));
}

void index_storage::Crc32::update_uint64(std::uint64_t value) {
    std::array<char, 8> bytes{};

    for (auto& byte : bytes) {
        byte = static_cast<char>(value & 0xFFU);
        value >>= 8U;
    }

    update(std::string_view(bytes.data(), bytes.size()));
}

std::uint32_t index_storage::Crc32::value() const {
    return state_ ^ 0xFFFFFFFFU;
}

index_storage::BoundedReader::BoundedReader(std::istream& input, std::uint64_t byte_count,
                                            Crc32* checksum)
    : input_(input), remaining_bytes_(byte_count), checksum_(checksum) {}

void index_storage::BoundedReader::consume(std::uint64_t byte_count) {
    if (byte_count > remaining_bytes_) {
        throw std::runtime_error("Index field exceeds remaining file data");
    }

    remaining_bytes_ -= byte_count;
}

std::uint32_t index_storage::BoundedReader::read_uint32() {
    consume(4);
    const auto value = index_storage::read_uint32(input_);

    if (checksum_ != nullptr) {
        checksum_->update_uint32(value);
    }

    return value;
}

std::uint64_t index_storage::BoundedReader::read_uint64() {
    consume(8);
    const auto value = index_storage::read_uint64(input_);

    if (checksum_ != nullptr) {
        checksum_->update_uint64(value);
    }

    return value;
}

std::string index_storage::BoundedReader::read_string(std::uint64_t max_length) {
    const auto length = read_uint64();
    const auto size = checked_string_size(length, max_length);

    consume(length);
    auto result = read_string_data(input_, size);

    if (checksum_ != nullptr) {
        checksum_->update(result);
    }

    return result;
}

std::string index_storage::BoundedReader::read_string_bytes(std::uint64_t length) {
    const auto size = checked_string_size(length, length);

    consume(length);
    auto result = read_string_data(input_, size);

    if (checksum_ != nullptr) {
        checksum_->update(result);
    }

    return result;
}

void index_storage::BoundedReader::skip_bytes(std::uint64_t length) {
    consume(length);

    if (checksum_ == nullptr) {
        if (!std::in_range<std::streamoff>(length)) {
            throw std::runtime_error("Index field is too large to skip");
        }

        input_.seekg(static_cast<std::streamoff>(length), std::ios::cur);

        if (!input_) {
            throw std::runtime_error("Unexpected end while skipping index field");
        }

        return;
    }

    constexpr std::size_t buffer_size = std::size_t{64} * std::size_t{1024};
    std::array<char, buffer_size> buffer{};
    auto remaining = length;

    while (remaining > 0) {
        const auto chunk_size =
            static_cast<std::size_t>(std::min<std::uint64_t>(remaining, buffer.size()));
        const auto stream_size = static_cast<std::streamsize>(chunk_size);
        input_.read(buffer.data(), stream_size);

        if (input_.gcount() != stream_size) {
            throw std::runtime_error("Unexpected end while skipping index field");
        }

        checksum_->update(std::string_view(buffer.data(), chunk_size));
        remaining -= static_cast<std::uint64_t>(chunk_size);
    }
}

std::uint64_t index_storage::BoundedReader::remaining_bytes() const {
    return remaining_bytes_;
}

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
    return read_string_data(input, checked_string_size(length, max_length));
}

std::uint32_t index_storage::calculate_crc32(std::istream& input, std::uint64_t byte_count) {
    constexpr std::size_t buffer_size = std::size_t{64} * std::size_t{1024};

    std::array<char, buffer_size> buffer{};
    Crc32 checksum;
    std::uint64_t remaining = byte_count;

    while (remaining > 0) {
        const auto chunk_size =
            static_cast<std::size_t>(std::min<std::uint64_t>(remaining, buffer.size()));
        const auto stream_size = static_cast<std::streamsize>(chunk_size);

        input.read(buffer.data(), stream_size);

        if (input.gcount() != stream_size) {
            throw std::runtime_error("Unexpected end while calculating index checksum");
        }

        checksum.update(std::string_view(buffer.data(), chunk_size));

        remaining -= static_cast<std::uint64_t>(chunk_size);
    }

    return checksum.value();
}
