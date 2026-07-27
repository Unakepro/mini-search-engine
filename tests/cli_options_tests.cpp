#include "cli_options.hpp"

#include <catch2/catch_test_macros.hpp>
#include <stdexcept>

TEST_CASE("CLI parser applies defaults", "[cli]") {
    const auto options = parse_cli_options({"--docs", "docs", "--query", "cache"});

    CHECK(options.docs_dir == "docs");
    CHECK(options.index_path.empty());
    CHECK(options.save_index_path.empty());
    CHECK(options.query == "cache");
    CHECK(options.top_k == default_top_k);
    CHECK_FALSE(options.benchmark_enabled);
    CHECK_FALSE(options.help_requested);
}

TEST_CASE("CLI parser accepts all search options", "[cli]") {
    const auto options =
        parse_cli_options({"--query", "graph search", "--benchmark", "--top", "25", "--docs",
                           "data/docs", "--save-index", "data/search.mse"});

    CHECK(options.docs_dir == "data/docs");
    CHECK(options.save_index_path == "data/search.mse");
    CHECK(options.query == "graph search");
    CHECK(options.top_k == 25);
    CHECK(options.benchmark_enabled);
}

TEST_CASE("CLI parser accepts index loading and save-only modes", "[cli]") {
    const auto load =
        parse_cli_options({"--index", "data/search.mse", "--query", "cache", "--top", "5"});
    const auto save = parse_cli_options({"--docs", "data/docs", "--save-index", "data/search.mse"});

    CHECK(load.docs_dir.empty());
    CHECK(load.index_path == "data/search.mse");
    CHECK(load.query == "cache");
    CHECK(load.top_k == 5);

    CHECK(save.docs_dir == "data/docs");
    CHECK(save.index_path.empty());
    CHECK(save.save_index_path == "data/search.mse");
    CHECK(save.query.empty());
}

TEST_CASE("CLI help does not require search options", "[cli]") {
    const auto options = parse_cli_options({"--help"});

    CHECK(options.help_requested);
}

TEST_CASE("CLI parser rejects missing and unknown options", "[cli]") {
    CHECK_THROWS_AS(parse_cli_options({}), std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--docs", "docs"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--query", "cache"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--unknown"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--docs", "--query", "cache"}), std::invalid_argument);
}

TEST_CASE("CLI parser rejects conflicting persistence modes", "[cli]") {
    CHECK_THROWS_AS(
        parse_cli_options({"--docs", "docs", "--index", "index.mse", "--query", "cache"}),
        std::invalid_argument);
    CHECK_THROWS_AS(
        parse_cli_options({"--index", "index.mse", "--save-index", "copy.mse", "--query", "cache"}),
        std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--index", "index.mse"}), std::invalid_argument);
    CHECK_THROWS_AS(
        parse_cli_options({"--docs", "docs", "--save-index", "index.mse", "--top", "5"}),
        std::invalid_argument);
}

TEST_CASE("CLI parser rejects duplicate options", "[cli]") {
    CHECK_THROWS_AS(parse_cli_options({"--docs", "first", "--docs", "second", "--query", "cache"}),
                    std::invalid_argument);
    CHECK_THROWS_AS(
        parse_cli_options({"--docs", "docs", "--query", "cache", "--benchmark", "--benchmark"}),
        std::invalid_argument);
}

TEST_CASE("CLI parser validates top-k values", "[cli]") {
    CHECK_THROWS_AS(parse_cli_options({"--docs", "docs", "--query", "cache", "--top", "0"}),
                    std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--docs", "docs", "--query", "cache", "--top", "-1"}),
                    std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--docs", "docs", "--query", "cache", "--top", "many"}),
                    std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--docs", "docs", "--query", "cache", "--top", "1001"}),
                    std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--docs", "docs", "--query", "cache", "--top", "+1"}),
                    std::invalid_argument);
    CHECK_THROWS_AS(
        parse_cli_options({"--docs", "docs", "--query", "cache", "--top", "999999999999999999999"}),
        std::invalid_argument);
}

TEST_CASE("CLI parser accepts top-k boundary values", "[cli]") {
    const auto minimum = parse_cli_options({"--docs", "docs", "--query", "cache", "--top", "1"});
    const auto maximum = parse_cli_options({"--docs", "docs", "--query", "cache", "--top", "1000"});

    CHECK(minimum.top_k == 1);
    CHECK(maximum.top_k == maximum_top_k);
}

TEST_CASE("CLI parser rejects missing and empty option values", "[cli]") {
    CHECK_THROWS_AS(parse_cli_options({"--docs"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--index"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--save-index"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--query"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--top"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--docs", "", "--query", "cache"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--index", "", "--query", "cache"}), std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--docs", "docs", "--save-index", "", "--query", "cache"}),
                    std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--docs", "docs", "--query", ""}), std::invalid_argument);
}

TEST_CASE("CLI parser rejects every duplicated value option", "[cli]") {
    CHECK_THROWS_AS(parse_cli_options({"--docs", "docs", "--query", "first", "--query", "second"}),
                    std::invalid_argument);
    CHECK_THROWS_AS(
        parse_cli_options({"--docs", "docs", "--query", "cache", "--top", "1", "--top", "2"}),
        std::invalid_argument);
    CHECK_THROWS_AS(
        parse_cli_options({"--index", "first.mse", "--index", "second.mse", "--query", "cache"}),
        std::invalid_argument);
    CHECK_THROWS_AS(parse_cli_options({"--docs", "docs", "--save-index", "first.mse",
                                       "--save-index", "second.mse"}),
                    std::invalid_argument);
}
