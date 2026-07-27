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

TEST_CASE("CRC32 can be calculated incrementally") {
    index_storage::Crc32 checksum;

    checksum.update("123");
    checksum.update("456");
    checksum.update("789");

    CHECK(checksum.value() == 0xCBF43926U);
}

TEST_CASE("bounded reader rejects fields larger than the remaining data") {
    SECTION("integer") {
        std::istringstream input{std::string(4, '\0')};
        index_storage::BoundedReader reader(input, 3);

        CHECK_THROWS_AS(reader.read_uint32(), std::runtime_error);
    }

    SECTION("string contents") {
        std::ostringstream output;
        index_storage::write_uint64(output, 1024);
        std::istringstream input{output.str()};
        index_storage::BoundedReader reader(input, 8);

        CHECK_THROWS_AS(reader.read_string(1024), std::runtime_error);
    }
}

TEST_CASE("bounded reader tracks consumed bytes") {
    std::ostringstream output;
    index_storage::write_uint32(output, 7);
    index_storage::write_uint64(output, 9);
    std::istringstream input{output.str()};
    index_storage::BoundedReader reader(input, 12);

    CHECK(reader.read_uint32() == 7);
    CHECK(reader.remaining_bytes() == 8);
    CHECK(reader.read_uint64() == 9);
    CHECK(reader.remaining_bytes() == 0);
}

TEST_CASE("bounded reader updates CRC32 while parsing fields") {
    std::ostringstream output;
    index_storage::write_uint32(output, 7);
    index_storage::write_uint64(output, 9);
    index_storage::write_string(output, "cat");

    const auto serialized = output.str();
    std::istringstream expected_input{serialized};
    const auto expected = index_storage::calculate_crc32(
        expected_input, static_cast<std::uint64_t>(serialized.size()));

    std::istringstream input{serialized};
    index_storage::Crc32 checksum;
    index_storage::BoundedReader reader(input, static_cast<std::uint64_t>(serialized.size()),
                                        &checksum);

    CHECK(reader.read_uint32() == 7);
    CHECK(reader.read_uint64() == 9);
    CHECK(reader.read_string(3) == "cat");
    CHECK(reader.remaining_bytes() == 0);
    CHECK(checksum.value() == expected);
}

TEST_CASE("bounded split-string reads include payload bytes in CRC32") {
    std::ostringstream output;
    index_storage::write_string(output, "cat");

    const auto serialized = output.str();
    std::istringstream expected_input{serialized};
    const auto expected = index_storage::calculate_crc32(
        expected_input, static_cast<std::uint64_t>(serialized.size()));

    std::istringstream input{serialized};
    index_storage::Crc32 checksum;
    index_storage::BoundedReader reader(input, static_cast<std::uint64_t>(serialized.size()),
                                        &checksum);

    const auto length = reader.read_uint64();
    CHECK(length == 3);
    CHECK(reader.read_string_bytes(length) == "cat");
    CHECK(reader.remaining_bytes() == 0);
    CHECK(checksum.value() == expected);
}
