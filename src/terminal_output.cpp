#include "terminal_output.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace {
constexpr std::array<char, 16> uppercase_hex_digits{'0', '1', '2', '3', '4', '5', '6', '7',
                                                    '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'};

bool is_utf8_continuation(std::uint8_t byte) {
    return (byte & 0xC0U) == 0x80U;
}

void append_byte_escape(std::string& output, std::uint8_t byte) {
    output.append("\\x");
    output.push_back(uppercase_hex_digits[byte >> 4U]);
    output.push_back(uppercase_hex_digits[byte & 0x0FU]);
}

void append_code_point_escape(std::string& output, std::uint32_t code_point) {
    std::array<char, 6> reversed_digits{};
    std::size_t digit_count = 0;

    do {
        reversed_digits[digit_count] = uppercase_hex_digits[code_point & 0x0FU];
        ++digit_count;
        code_point >>= 4U;
    } while (code_point != 0U);

    output.append("\\u{");
    output.append(4U - std::min<std::size_t>(digit_count, 4U), '0');

    while (digit_count > 0U) {
        --digit_count;
        output.push_back(reversed_digits[digit_count]);
    }

    output.push_back('}');
}

bool decode_utf8(std::string_view text, std::size_t position, std::uint32_t& code_point,
                 std::size_t& length) {
    const auto leading_byte = static_cast<std::uint8_t>(text[position]);

    if (leading_byte >= 0xC2U && leading_byte <= 0xDFU) {
        length = 2U;
    } else if (leading_byte >= 0xE0U && leading_byte <= 0xEFU) {
        length = 3U;
    } else if (leading_byte >= 0xF0U && leading_byte <= 0xF4U) {
        length = 4U;
    } else {
        return false;
    }

    if (length > text.size() - position) {
        return false;
    }

    code_point = leading_byte & (length == 2U ? 0x1FU : (length == 3U ? 0x0FU : 0x07U));

    for (std::size_t offset = 1U; offset < length; ++offset) {
        const auto continuation_byte = static_cast<std::uint8_t>(text[position + offset]);

        if (!is_utf8_continuation(continuation_byte)) {
            return false;
        }

        code_point = (code_point << 6U) | (continuation_byte & 0x3FU);
    }

    if ((length == 2U && code_point < 0x80U) || (length == 3U && code_point < 0x800U) ||
        (length == 4U && code_point < 0x10000U) ||
        (code_point >= 0xD800U && code_point <= 0xDFFFU) || code_point > 0x10FFFFU) {
        return false;
    }

    return true;
}

bool is_unsafe_code_point(std::uint32_t code_point) {
    const bool is_c0_or_c1 = code_point <= 0x1FU || (code_point >= 0x7FU && code_point <= 0x9FU);
    const bool is_bidirectional_control = code_point == 0x061CU || code_point == 0x200EU ||
                                          code_point == 0x200FU ||
                                          (code_point >= 0x202AU && code_point <= 0x202EU) ||
                                          (code_point >= 0x2066U && code_point <= 0x2069U);
    const bool is_unicode_line_control = code_point == 0x2028U || code_point == 0x2029U;
    return is_c0_or_c1 || is_bidirectional_control || is_unicode_line_control;
}
} // namespace

std::string escape_for_terminal(std::string_view text) {
    std::string escaped;
    escaped.reserve(text.size());

    std::size_t position = 0;

    while (position < text.size()) {
        const auto leading_byte = static_cast<std::uint8_t>(text[position]);

        if (leading_byte <= 0x7FU) {
            if (is_unsafe_code_point(leading_byte)) {
                append_byte_escape(escaped, leading_byte);
            } else {
                escaped.push_back(text[position]);
            }

            ++position;
            continue;
        }

        std::uint32_t code_point = 0;
        std::size_t length = 0;

        if (!decode_utf8(text, position, code_point, length)) {
            append_byte_escape(escaped, leading_byte);
            ++position;
            continue;
        }

        if (is_unsafe_code_point(code_point)) {
            append_code_point_escape(escaped, code_point);
        } else {
            escaped.append(text.substr(position, length));
        }

        position += length;
    }

    return escaped;
}
