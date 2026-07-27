#include "terminal_output.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <string>

namespace {
constexpr std::array<char, 16> uppercase_hex_digits{'0', '1', '2', '3', '4', '5', '6', '7',
                                                    '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'};

std::string byte_escape(std::uint8_t byte) {
    std::string escaped = "\\x";
    escaped.push_back(uppercase_hex_digits[byte >> 4U]);
    escaped.push_back(uppercase_hex_digits[byte & 0x0FU]);
    return escaped;
}

std::string c1_code_point_escape(std::uint8_t trailing_byte) {
    std::string escaped = "\\u{00";
    escaped.push_back(uppercase_hex_digits[trailing_byte >> 4U]);
    escaped.push_back(uppercase_hex_digits[trailing_byte & 0x0FU]);
    escaped.push_back('}');
    return escaped;
}
} // namespace

TEST_CASE("Terminal escaping preserves ordinary ASCII and safe UTF-8", "[terminal]") {
    const std::string ascii = "cache.txt /tmp/search.mse: ordinary output";
    const std::string utf8 = "Zażółć gęślą jaźń — 東京";

    CHECK(escape_for_terminal(ascii) == ascii);
    CHECK(escape_for_terminal(utf8) == utf8);
}

TEST_CASE("Terminal escaping replaces raw C0 and C1 bytes", "[terminal]") {
    for (std::uint16_t value = 0U; value <= 0x1FU; ++value) {
        const auto byte = static_cast<std::uint8_t>(value);
        const std::string input(1U, static_cast<char>(byte));
        CHECK(escape_for_terminal(input) == byte_escape(byte));
    }

    for (std::uint16_t value = 0x7FU; value <= 0x9FU; ++value) {
        const auto byte = static_cast<std::uint8_t>(value);
        const std::string input(1U, static_cast<char>(byte));
        CHECK(escape_for_terminal(input) == byte_escape(byte));
    }
}

TEST_CASE("Terminal escaping neutralizes CSI and OSC sequences", "[terminal]") {
    std::string attack;
    attack.push_back('\x1B');
    attack.append("[31mred");
    attack.push_back('\x1B');
    attack.append("]0;owned");
    attack.push_back('\x07');

    CHECK(escape_for_terminal(attack) == "\\x1B[31mred\\x1B]0;owned\\x07");
}

TEST_CASE("Terminal escaping handles encoded C1 and Unicode line controls", "[terminal]") {
    for (std::uint16_t value = 0x80U; value <= 0x9FU; ++value) {
        const auto trailing_byte = static_cast<std::uint8_t>(value);
        std::string input;
        input.push_back(static_cast<char>(0xC2U));
        input.push_back(static_cast<char>(trailing_byte));

        CHECK(escape_for_terminal(input) == c1_code_point_escape(trailing_byte));
    }

    const std::string line_controls = "\xE2\x80\xA8\xE2\x80\xA9";
    CHECK(escape_for_terminal(line_controls) == "\\u{2028}\\u{2029}");
}

TEST_CASE("Terminal escaping neutralizes OSC and DCS string terminators", "[terminal]") {
    const std::string attack = "\x1B]0;title\xC2\x9C\x1BPpayload\x1B\\";

    CHECK(escape_for_terminal(attack) == "\\x1B]0;title\\u{009C}\\x1BPpayload\\x1B\\");
}

TEST_CASE("Terminal escaping replaces invalid UTF-8 bytes", "[terminal]") {
    const std::string invalid = "\xF0\x28\x8C\x28";

    CHECK(escape_for_terminal(invalid) == "\\xF0(\\x8C(");
}
