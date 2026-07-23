#include "index_storage.hpp"

#include <catch2/catch_test_macros.hpp>
#include <sstream>
#include <stdexcept>
#include <string>

TEST_CASE("uint32 is written in little-endian order") {
    std::ostringstream output;

    index_storage::write_uint32(output, 0x12345678U);

    const std::string expected{
        static_cast<char>(0x78),
        static_cast<char>(0x56),
        static_cast<char>(0x34),
        static_cast<char>(0x12),
    };

    CHECK(output.str() == expected);
}

TEST_CASE("uint64 is written in little-endian order") {
    std::ostringstream output;

    index_storage::write_uint64(output, 0x0102030405060708ULL);

    const std::string expected{
        static_cast<char>(0x08), static_cast<char>(0x07), static_cast<char>(0x06),
        static_cast<char>(0x05), static_cast<char>(0x04), static_cast<char>(0x03),
        static_cast<char>(0x02), static_cast<char>(0x01),
    };

    CHECK(output.str() == expected);
}

TEST_CASE("uint32 is read in little-endian order") {
    const std::string bytes{
        static_cast<char>(0x78),
        static_cast<char>(0x56),
        static_cast<char>(0x34),
        static_cast<char>(0x12),
    };
    std::istringstream input{bytes};

    CHECK(index_storage::read_uint32(input) == 0x12345678U);
}

TEST_CASE("uint64 is read in little-endian order") {
    const std::string bytes{
        static_cast<char>(0x08), static_cast<char>(0x07), static_cast<char>(0x06),
        static_cast<char>(0x05), static_cast<char>(0x04), static_cast<char>(0x03),
        static_cast<char>(0x02), static_cast<char>(0x01),
    };
    std::istringstream input{bytes};

    CHECK(index_storage::read_uint64(input) == 0x0102030405060708ULL);
}

TEST_CASE("integer readers reject truncated input") {
    SECTION("uint32") {
        std::istringstream input{std::string(3, '\0')};

        CHECK_THROWS_AS(index_storage::read_uint32(input), std::runtime_error);
    }

    SECTION("uint64") {
        std::istringstream input{std::string(7, '\0')};

        CHECK_THROWS_AS(index_storage::read_uint64(input), std::runtime_error);
    }
}

TEST_CASE("string is written with a uint64 length prefix") {
    std::ostringstream output;

    index_storage::write_string(output, "cat");

    std::string expected(8, '\0');
    expected[0] = static_cast<char>(3);
    expected += "cat";

    CHECK(output.str() == expected);
}

TEST_CASE("empty string is written with a zero length prefix") {
    std::ostringstream output;

    index_storage::write_string(output, "");

    CHECK(output.str() == std::string(8, '\0'));
}

TEST_CASE("string is read after its uint64 length prefix") {
    std::string data(8, '\0');
    data[0] = static_cast<char>(3);
    data += "cat";

    std::istringstream input{data};

    CHECK(index_storage::read_string(input, 100) == "cat");
}

TEST_CASE("empty string is read from a zero length prefix") {
    std::istringstream input{std::string(8, '\0')};

    CHECK(index_storage::read_string(input, 100).empty());
}

TEST_CASE("string reader rejects truncated content") {
    std::string data(8, '\0');
    data[0] = static_cast<char>(3);
    data += "ca";

    std::istringstream input{data};

    CHECK_THROWS_AS(index_storage::read_string(input, 100), std::runtime_error);
}

TEST_CASE("string reader rejects lengths above the limit") {
    std::string data(8, '\0');
    data[0] = static_cast<char>(5);

    std::istringstream input{data};

    CHECK_THROWS_AS(index_storage::read_string(input, 4), std::runtime_error);
}

TEST_CASE("CRC32 matches standard values") {
    SECTION("known text") {
        std::istringstream input{"123456789"};

        CHECK(index_storage::calculate_crc32(input, 9) == 0xCBF43926U);
    }

    SECTION("empty input") {
        std::istringstream input;

        CHECK(index_storage::calculate_crc32(input, 0) == 0U);
    }
}

TEST_CASE("CRC32 rejects truncated input") {
    std::istringstream input{"short"};

    CHECK_THROWS_AS(index_storage::calculate_crc32(input, 10), std::runtime_error);
}
