#include "document_loader.hpp"
#include "document_loader_test.hpp"
#include "search_engine.hpp"
#include "terminal_output.hpp"
#include "tokenizer.hpp"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

bool contains(const std::vector<std::string>& values, const std::string& target) {
    return std::find(values.begin(), values.end(), target) != values.end();
}

std::vector<Document> make_test_documents() {
    return {{"cache.md", "cache.md",
             "distributed cache systems use cache consistency, replication, invalidation, and "
             "eviction policies."},
            {"algorithms.md", "algorithms.md",
             "graph algorithm examples include graph traversal, shortest path search, nodes, and "
             "edges."}};
}

void write_file(const std::filesystem::path& path, const std::string& content) {
    std::ofstream file(path);
    REQUIRE(file.good());

    file << content;
    REQUIRE(file.good());
}

std::filesystem::path reset_test_directory(std::string_view name) {
    const auto path = std::filesystem::temp_directory_path() / name;
    std::filesystem::remove_all(path);
    std::filesystem::create_directories(path);
    return path;
}

const Document* find_document_by_title(const std::vector<Document>& documents,
                                       const std::string& title) {
    for (const auto& document : documents) {
        if (document.title == title) {
            return &document;
        }
    }

    return nullptr;
}

template <typename Action> void require_invalid_utf8_error(Action&& action) {
    try {
        action();
    } catch (const std::exception& error) {
        INFO("Actual error: " << error.what());
        CHECK(std::string_view(error.what()).find("UTF-8") != std::string_view::npos);
        return;
    }

    FAIL("Expected invalid UTF-8 to be rejected");
}

} // namespace

TEST_CASE("Tokenizer normalizes technical text", "[tokenizer]") {
    auto tokens = tokenize("Graph algorithms, C++ and C# are quite useful.");

    CHECK(contains(tokens, "graph"));
    CHECK(contains(tokens, "algorithms"));
    CHECK(contains(tokens, "c++"));
    CHECK(contains(tokens, "c#"));
    CHECK(contains(tokens, "quite"));
    CHECK(contains(tokens, "useful"));

    CHECK_FALSE(contains(tokens, "and"));
    CHECK_FALSE(contains(tokens, "are"));
}

TEST_CASE("Tokenizer ignores empty input, punctuation, and short words", "[tokenizer]") {
    CHECK(tokenize("").empty());
    CHECK(tokenize("! , . --").empty());
    CHECK(tokenize("a I the and or").empty());
}

TEST_CASE("Tokenizer preserves repeated and technical terms", "[tokenizer]") {
    const auto tokens = tokenize("Cache cache node_id C++ C#");

    CHECK(std::count(tokens.begin(), tokens.end(), "cache") == 2);
    CHECK(contains(tokens, "node_id"));
    CHECK(contains(tokens, "c++"));
    CHECK(contains(tokens, "c#"));
}

TEST_CASE("Tokenizer enforces the token count before growing its result", "[tokenizer][limits]") {
    CHECK(tokenize("alpha beta", default_max_term_bytes, 2) ==
          std::vector<std::string>{"alpha", "beta"});
    CHECK_THROWS_WITH(tokenize("alpha beta gamma", default_max_term_bytes, 2),
                      Catch::Matchers::Equals(
                          "Resource limit exceeded: max_tokens_per_text (observed 3, limit 2)"));
}

TEST_CASE("Token analysis preserves normalized terms and original byte offsets", "[tokenizer]") {
    const std::string input = "Cachet,CACHE c++";
    const auto analyzed = analyze_tokens(input);

    REQUIRE(analyzed.size() == 3U);

    CHECK(analyzed[0].term == "cachet");
    CHECK(analyzed[0].begin == 0U);
    CHECK(analyzed[0].end == 6U);
    CHECK(input.substr(analyzed[0].begin, analyzed[0].end - analyzed[0].begin) == "Cachet");

    CHECK(analyzed[1].term == "cache");
    CHECK(analyzed[1].begin == 7U);
    CHECK(analyzed[1].end == 12U);
    CHECK(input.substr(analyzed[1].begin, analyzed[1].end - analyzed[1].begin) == "CACHE");

    CHECK(analyzed[2].term == "c++");
    CHECK(analyzed[2].begin == 13U);
    CHECK(analyzed[2].end == 16U);
    CHECK(input.substr(analyzed[2].begin, analyzed[2].end - analyzed[2].begin) == "c++");

    CHECK(tokenize(input) == std::vector<std::string>{"cachet", "cache", "c++"});
}

TEST_CASE("Tokenizer applies Unicode NFKC case folding without conflating diacritics",
          "[tokenizer][unicode]") {
    CHECK(tokenize("café cafè cafe\u0301") == std::vector<std::string>{"café", "cafè", "café"});
    CHECK(tokenize("ＯＦＦＩＣＥ oﬃce") == std::vector<std::string>{"office", "office"});
    CHECK(tokenize("№42") == std::vector<std::string>{"no42"});
}

TEST_CASE("Tokenizer case folds German Polish Ukrainian and Cyrillic text",
          "[tokenizer][unicode]") {
    CHECK(tokenize("Straße STRASSE") == std::vector<std::string>{"strasse", "strasse"});
    CHECK(tokenize("ŻÓŁĆ żółć") == std::vector<std::string>{"żółć", "żółć"});
    CHECK(tokenize("КИЇВ київ Привет МИР") ==
          std::vector<std::string>{"київ", "київ", "привет", "мир"});
}

TEST_CASE("Tokenizer handles mixed scripts and emits CJK character unigrams",
          "[tokenizer][unicode][cjk]") {
    CHECK(tokenize("Cache/КЕШ/東京/42") ==
          std::vector<std::string>{"cache", "кеш", "東", "京", "42"});
    CHECK(tokenize("数据库缓存") == std::vector<std::string>{"数", "据", "库", "缓", "存"});
    CHECK(tokenize("가 가") == std::vector<std::string>{"가", "가"});
}

TEST_CASE("Unicode token analysis retains original composed and decomposed byte spans",
          "[tokenizer][unicode][offsets]") {
    const std::string input = "xx café cafe\u0301";
    const auto analyzed = analyze_tokens(input);

    REQUIRE(analyzed.size() == 3U);
    CHECK(analyzed[1].term == "café");
    CHECK(analyzed[1].begin == 3U);
    CHECK(analyzed[1].end == 8U);
    CHECK(input.substr(analyzed[1].begin, analyzed[1].end - analyzed[1].begin) == "café");

    CHECK(analyzed[2].term == "café");
    CHECK(analyzed[2].begin == 9U);
    CHECK(analyzed[2].end == 15U);
    CHECK(input.substr(analyzed[2].begin, analyzed[2].end - analyzed[2].begin) == "cafe\u0301");
}

TEST_CASE("Tokenizer strictly rejects malformed UTF-8", "[tokenizer][unicode]") {
    SECTION("isolated continuation byte") {
        const std::string invalid("\x80", 1);
        require_invalid_utf8_error([&] { static_cast<void>(analyze_tokens(invalid)); });
    }

    SECTION("truncated sequence") {
        const std::string invalid("\xE2\x82", 2);
        require_invalid_utf8_error([&] { static_cast<void>(analyze_tokens(invalid)); });
    }

    SECTION("overlong sequence") {
        const std::string invalid("\xC0\xAF", 2);
        require_invalid_utf8_error([&] { static_cast<void>(analyze_tokens(invalid)); });
    }
}

TEST_CASE("Search engine ranks matching documents", "[search]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto cache_results = engine.search("cache consistency", 5);

    REQUIRE_FALSE(cache_results.empty());
    CHECK(cache_results[0].doc_id == 0);
    CHECK(cache_results[0].score > 0.0);

    auto graph_results = engine.search("graph algorithm", 5);

    REQUIRE_FALSE(graph_results.empty());
    CHECK(graph_results[0].doc_id == 1);
    CHECK(graph_results[0].score > 0.0);
}

TEST_CASE("Search uses the same Unicode analyzer for documents and queries", "[search][unicode]") {
    SearchEngine engine;
    engine.build({
        {"acute.txt", "Acute", "café Straße ŻÓŁĆ КИЇВ"},
        {"grave.txt", "Grave", "cafè"},
        {"cyrillic.txt", "Cyrillic", "Привет мир"},
    });

    const auto acute = engine.search("CAFE\u0301", 10);
    REQUIRE(acute.size() == 1U);
    CHECK(engine.get_document(acute[0].doc_id).title == "Acute");

    const auto grave = engine.search("CAFÈ", 10);
    REQUIRE(grave.size() == 1U);
    CHECK(engine.get_document(grave[0].doc_id).title == "Grave");

    for (const std::string query : {"STRASSE", "żółć", "київ"}) {
        const auto results = engine.search(query, 10);
        REQUIRE(results.size() == 1U);
        CHECK(engine.get_document(results[0].doc_id).title == "Acute");
    }

    const auto cyrillic = engine.search("ПРИВЕТ", 10);
    REQUIRE(cyrillic.size() == 1U);
    CHECK(engine.get_document(cyrillic[0].doc_id).title == "Cyrillic");
}

TEST_CASE("Search applies the documented CJK unigram policy", "[search][unicode][cjk]") {
    SearchEngine engine;
    engine.build({
        {"database.txt", "Database", "数据库缓存"},
        {"network.txt", "Network", "网络协议"},
    });

    const auto results = engine.search("缓存", 10);

    REQUIRE(results.size() == 1U);
    CHECK(engine.get_document(results[0].doc_id).title == "Database");
}

TEST_CASE("Search rejects invalid UTF-8 without replacing prior state", "[search][unicode]") {
    SearchEngine engine;
    engine.build({{"stable.txt", "Stable", "stable café"}});
    const std::string invalid("\xF0\x9F\x92", 3);

    require_invalid_utf8_error([&] { static_cast<void>(engine.search(invalid, 10)); });
    require_invalid_utf8_error([&] { static_cast<void>(engine.search(invalid, 0)); });
    require_invalid_utf8_error(
        [&] { engine.build({{"invalid.txt", "Invalid", "prefix " + invalid}}); });

    const auto stable = engine.search("CAFÉ", 10);
    REQUIRE(stable.size() == 1U);
    CHECK(engine.get_document(stable[0].doc_id).title == "Stable");
}

TEST_CASE("Search engine returns no unmatched documents", "[search]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto results = engine.search("banana airplane", 5);

    CHECK(results.empty());
}

TEST_CASE("Search engine handles an empty collection", "[search]") {
    SearchEngine engine;
    engine.build({});

    CHECK(engine.search("cache", 5).empty());
    CHECK_THROWS_AS(engine.get_document(0), std::out_of_range);
}

TEST_CASE("Search engine handles documents without searchable terms", "[search]") {
    SearchEngine engine;
    engine.build({{"empty.md", "empty.md", ""}, {"stop-words.md", "stop-words.md", "the and or"}});

    CHECK(engine.search("cache", 5).empty());
    CHECK(engine.search("the", 5).empty());
}

TEST_CASE("Search engine limits results to top k", "[search]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto all_results = engine.search("cache graph", 10);
    REQUIRE(all_results.size() >= 2);

    auto top_one = engine.search("cache graph", 1);
    REQUIRE(top_one.size() == 1);

    CHECK(top_one[0].doc_id == all_results[0].doc_id);
    CHECK(top_one[0].score > 0.0);
}

TEST_CASE("Top-k results equal the prefix of the complete ranking", "[search]") {
    SearchEngine engine;
    engine.build({{"first.md", "first.md", "cache cache cache systems"},
                  {"second.md", "second.md", "cache cache storage"},
                  {"third.md", "third.md", "cache consistency"},
                  {"fourth.md", "fourth.md", "cache cache cache cache eviction"},
                  {"fifth.md", "fifth.md", "cache invalidation replication"}});

    const auto all_results = engine.search("cache", 100);
    REQUIRE(all_results.size() == 5);

    for (std::size_t top_k = 1; top_k < all_results.size(); ++top_k) {
        const auto limited_results = engine.search("cache", top_k);
        REQUIRE(limited_results.size() == top_k);

        for (std::size_t position = 0; position < top_k; ++position) {
            CHECK(limited_results[position].doc_id == all_results[position].doc_id);
            CHECK(limited_results[position].score == all_results[position].score);
            CHECK(limited_results[position].snippet == all_results[position].snippet);
        }
    }
}

TEST_CASE("Top-k selection preserves document ID ordering across a score tie", "[search]") {
    SearchEngine engine;
    engine.build({{"first.md", "first.md", "cache systems"},
                  {"second.md", "second.md", "cache systems"},
                  {"third.md", "third.md", "cache systems"},
                  {"fourth.md", "fourth.md", "cache systems"}});

    const auto results = engine.search("cache", 2);

    REQUIRE(results.size() == 2);
    CHECK(results[0].doc_id == 0);
    CHECK(results[1].doc_id == 1);
}

TEST_CASE("Search engine handles zero and oversized top-k limits", "[search]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    CHECK(engine.search("cache graph", 0).empty());
    CHECK(engine.search("cache graph", 100).size() == 2);
}

TEST_CASE("Search engine rebuild replaces previous state", "[search]") {
    SearchEngine engine;
    engine.build({{"cache.md", "cache.md", "cache systems"}});
    REQUIRE_FALSE(engine.search("cache", 5).empty());

    engine.build({{"graph.md", "graph.md", "graph algorithms"}});

    CHECK(engine.search("cache", 5).empty());
    const auto graph_results = engine.search("graph", 5);
    REQUIRE(graph_results.size() == 1);
    CHECK(graph_results[0].doc_id == 0);
}

TEST_CASE("Search engine breaks equal-score ties by document ID", "[search]") {
    SearchEngine engine;
    engine.build({{"first.md", "first.md", "cache"},
                  {"second.md", "second.md", "cache"},
                  {"third.md", "third.md", "cache"}});

    const auto results = engine.search("cache", 10);

    REQUIRE(results.size() == 3);
    CHECK(results[0].doc_id == 0);
    CHECK(results[1].doc_id == 1);
    CHECK(results[2].doc_id == 2);
}

TEST_CASE("Repeated query terms preserve result ordering", "[search]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    const auto single_term = engine.search("cache", 10);
    const auto repeated_term = engine.search("cache cache", 10);

    REQUIRE(single_term.size() == repeated_term.size());
    for (std::size_t position = 0; position < single_term.size(); ++position) {
        CHECK(single_term[position].doc_id == repeated_term[position].doc_id);
        CHECK(single_term[position].snippet == repeated_term[position].snippet);
    }
}

TEST_CASE("Search engine ignores queries containing only stop words", "[search]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto results = engine.search("the and or", 5);

    CHECK(results.empty());
}

TEST_CASE("Search before build is safe", "[search]") {
    SearchEngine engine;

    auto results = engine.search("cache", 5);

    CHECK(results.empty());
}

TEST_CASE("Search engine assigns document IDs internally", "[search]") {
    SearchEngine engine;

    engine.build({{"first.md", "first.md", "cache systems"},
                  {"second.md", "second.md", "graph algorithms"}});

    auto results = engine.search("graph", 5);

    REQUIRE(results.size() == 1);
    CHECK(results[0].doc_id == 1);
    CHECK(engine.get_document(results[0].doc_id).title == "second.md");
}

TEST_CASE("Document lookup rejects an invalid ID", "[search]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    CHECK_THROWS_AS(engine.get_document(2), std::out_of_range);
}

TEST_CASE("Search results include a matching snippet", "[search][snippet]") {
    SearchEngine engine;
    engine.build(make_test_documents());

    auto results = engine.search("cache consistency", 5);

    REQUIRE_FALSE(results.empty());
    REQUIRE_FALSE(results[0].snippet.empty());

    CHECK((results[0].snippet.find("cache") != std::string::npos ||
           results[0].snippet.find("consistency") != std::string::npos));
}

TEST_CASE("Search snippets normalize whitespace and mark omitted text", "[search][snippet]") {
    SearchEngine engine;
    engine.build({{"long.md", "long.md",
                   "prefix words that make the document long enough to omit its beginning and "
                   "then\n\tcache consistency appears with useful context followed by enough "
                   "additional words to omit the ending of this document from the snippet"}});

    const auto results = engine.search("cache consistency", 1);

    REQUIRE(results.size() == 1);
    CHECK(results[0].snippet.starts_with("... "));
    CHECK(results[0].snippet.ends_with(" ..."));
    CHECK(results[0].snippet.find('\n') == std::string::npos);
    CHECK(results[0].snippet.find('\t') == std::string::npos);
}

TEST_CASE("Search snippets select exact normalized token occurrences", "[search][snippet]") {
    std::string body = "cachet misleading context ";

    for (std::size_t index = 0; index < 30U; ++index) {
        body.append("padding ");
    }

    body.append("exact CaChE target");

    SearchEngine engine;
    engine.build({{"exact.md", "exact.md", body}});

    const auto results = engine.search("CACHE!!!", 1);

    REQUIRE(results.size() == 1U);
    CHECK(results[0].snippet.find("exact CaChE target") != std::string::npos);
    CHECK(results[0].snippet.find("cachet") == std::string::npos);
    CHECK(results[0].snippet.size() <= maximum_snippet_length);
}

TEST_CASE("Unicode snippets select the exact normalized token using original byte offsets",
          "[search][snippet][unicode]") {
    std::string body = "cafè misleading context ";

    for (std::size_t index = 0; index < 30U; ++index) {
        body.append("padding ");
    }

    body.append("exact cafe\u0301 target");

    SearchEngine engine;
    engine.build({{"unicode.txt", "Unicode", body}});

    const auto results = engine.search("CAFÉ", 1);

    REQUIRE(results.size() == 1U);
    CHECK(results[0].snippet.find("exact cafe\u0301 target") != std::string::npos);
    CHECK(results[0].snippet.find("cafè") == std::string::npos);
    CHECK(results[0].snippet.size() <= maximum_snippet_length);
}

TEST_CASE("Search snippets bound long whitespace-free context", "[search][snippet]") {
    const std::string body =
        "cache https://example.invalid/" + std::string(maximum_snippet_length * 20U, 'a');

    SearchEngine engine;
    engine.build({{"url.md", "url.md", body}});

    const auto results = engine.search("cache", 1);

    REQUIRE(results.size() == 1U);
    CHECK(results[0].snippet.size() <= maximum_snippet_length);
    CHECK(results[0].snippet.ends_with(" ..."));
}

TEST_CASE("Search snippets bound long whitespace-free prefixes", "[search][snippet]") {
    const std::string body = std::string(maximum_snippet_length * 20U, 'a') + " cache";

    SearchEngine engine;
    engine.build({{"prefix.txt", "prefix.txt", body}});

    const auto results = engine.search("cache", 1);

    REQUIRE(results.size() == 1U);
    CHECK(results[0].snippet.size() <= maximum_snippet_length);
    CHECK(results[0].snippet.starts_with("... "));
}

TEST_CASE("Search snippets bound an oversized matching token", "[search][snippet]") {
    const std::string long_token(maximum_snippet_length * 20U, 'A');

    SearchEngine engine;
    engine.build({{"base64.txt", "base64.txt", "prefix " + long_token + " suffix"}});

    const auto results = engine.search(long_token, 1);

    REQUIRE(results.size() == 1U);
    CHECK(results[0].snippet.size() <= maximum_snippet_length);
    CHECK(results[0].snippet.find(std::string(20U, 'A')) != std::string::npos);
    CHECK(results[0].snippet.starts_with("... "));
    CHECK(results[0].snippet.ends_with(" ..."));
}

TEST_CASE("Search snippet truncation preserves safe UTF-8", "[search][snippet]") {
    std::string body;

    for (std::size_t index = 0; index < 100U; ++index) {
        body.append("é");
    }

    body.append(" cache ");
    body.append(maximum_snippet_length * 2U, 'z');

    SearchEngine engine;
    engine.build({{"utf8.txt", "utf8.txt", body}});

    const auto results = engine.search("cache", 1);

    REQUIRE(results.size() == 1U);
    CHECK(results[0].snippet.size() <= maximum_snippet_length);
    CHECK(escape_for_terminal(results[0].snippet) == results[0].snippet);
}

TEST_CASE("Snippet construction leaves stored document bytes unchanged", "[search][snippet]") {
    const std::string body = "cache \x1B]0;stored\x07 content";
    SearchEngine engine;
    engine.build({{"control.txt", "control.txt", body}});

    const auto results = engine.search("cache", 1);

    REQUIRE(results.size() == 1U);
    CHECK(engine.get_document(0).body == body);
    CHECK(results[0].snippet.find('\x1B') != std::string::npos);
    CHECK(results[0].snippet.find('\x07') != std::string::npos);
}

TEST_CASE("Escaped snippet presentation remains strictly bounded", "[search][snippet][terminal]") {
    std::string body = "cache ";
    body.append(maximum_snippet_length * 20U, '\x1B');

    SearchEngine engine;
    engine.build({{"controls.txt", "controls.txt", body}});

    const auto results = engine.search("cache", 1);

    REQUIRE(results.size() == 1U);
    REQUIRE(results[0].snippet.size() <= maximum_snippet_length);

    const auto rendered = escape_for_terminal(results[0].snippet);
    CHECK(rendered.size() <= maximum_snippet_length * maximum_terminal_escape_expansion);
    CHECK(rendered.find('\x1B') == std::string::npos);
}

TEST_CASE("Unicode search results survive index save and load unchanged",
          "[search][unicode][storage]") {
    namespace fs = std::filesystem;

    const fs::path test_dir = reset_test_directory("mini_search_engine_unicode_round_trip");
    const fs::path index_path = test_dir / "unicode.mse";
    SearchEngine original;
    original.build({
        {"unicode.txt", "Unicode", "Straße café cafe\u0301 Київ 数据库"},
        {"other.txt", "Other", "cafè мережа 网络"},
    });

    const auto expected = original.search("STRASSE CAFÉ 京", 10);
    original.save(index_path);
    const auto loaded = SearchEngine::load(index_path);
    const auto actual = loaded.search("STRASSE CAFE\u0301 京", 10);

    REQUIRE(actual.size() == expected.size());

    for (std::size_t index = 0; index < expected.size(); ++index) {
        CHECK(actual[index].doc_id == expected[index].doc_id);
        CHECK(actual[index].score == expected[index].score);
        CHECK(actual[index].snippet == expected[index].snippet);
    }

    fs::remove_all(test_dir);
}

TEST_CASE("Document loader reads supported files recursively", "[loader]") {
    namespace fs = std::filesystem;

    const fs::path test_dir = reset_test_directory("mini_search_engine_loader_test");
    fs::create_directories(test_dir / "nested");

    write_file(test_dir / "a.txt", "alpha cache document");
    write_file(test_dir / "b.md", "beta graph document");
    write_file(test_dir / "ignore.json", "this file should be ignored");
    write_file(test_dir / "nested" / "c.txt", "nested systems document");

    auto documents = load_documents(test_dir.string());

    REQUIRE(documents.size() == 3);

    for (const auto& document : documents) {
        CHECK_FALSE(document.path.empty());
        CHECK_FALSE(document.title.empty());
        CHECK_FALSE(document.body.empty());
    }

    const Document* txt_doc = find_document_by_title(documents, "a.txt");
    REQUIRE(txt_doc != nullptr);
    CHECK(txt_doc->body.find("alpha cache") != std::string::npos);

    const Document* md_doc = find_document_by_title(documents, "b.md");
    REQUIRE(md_doc != nullptr);
    CHECK(md_doc->body.find("beta graph") != std::string::npos);

    const Document* nested_doc = find_document_by_title(documents, "c.txt");
    REQUIRE(nested_doc != nullptr);
    CHECK(nested_doc->body.find("nested systems") != std::string::npos);

    const Document* ignored_doc = find_document_by_title(documents, "ignore.json");
    CHECK(ignored_doc == nullptr);

    fs::remove_all(test_dir);
}

TEST_CASE("Document loader returns an empty collection for an empty directory", "[loader]") {
    namespace fs = std::filesystem;

    const fs::path test_dir = reset_test_directory("mini_search_engine_empty_loader_test");

    CHECK(load_documents(test_dir.string()).empty());

    fs::remove_all(test_dir);
}

TEST_CASE("Document loader rejects missing directories and regular files", "[loader]") {
    namespace fs = std::filesystem;

    const fs::path test_dir = reset_test_directory("mini_search_engine_invalid_loader_test");
    const fs::path regular_file = test_dir / "document.txt";
    write_file(regular_file, "cache");

    CHECK_THROWS_AS(load_documents((test_dir / "missing").string()), std::runtime_error);
    CHECK_THROWS_AS(load_documents(regular_file.string()), std::runtime_error);

    fs::remove_all(test_dir);
}

TEST_CASE("Document loader rejects file symlinks", "[loader]") {
    namespace fs = std::filesystem;

    const fs::path test_dir = reset_test_directory("mini_search_engine_file_symlink_loader_test");
    const fs::path corpus_dir = test_dir / "corpus";
    const fs::path outside_file = test_dir / "outside.txt";
    const fs::path linked_file = corpus_dir / "linked.txt";
    fs::create_directories(corpus_dir);
    write_file(outside_file, "outside document");
    fs::create_symlink(outside_file, linked_file);

    CHECK_THROWS_WITH(
        load_documents(corpus_dir.string()),
        Catch::Matchers::Equals("Symbolic links are not allowed in the document corpus: " +
                                linked_file.string()));

    fs::remove_all(test_dir);
}

TEST_CASE("Document loader rejects directory symlinks", "[loader]") {
    namespace fs = std::filesystem;

    const fs::path test_dir =
        reset_test_directory("mini_search_engine_directory_symlink_loader_test");
    const fs::path corpus_dir = test_dir / "corpus";
    const fs::path outside_dir = test_dir / "outside";
    const fs::path linked_dir = corpus_dir / "linked";
    fs::create_directories(corpus_dir);
    fs::create_directories(outside_dir);
    write_file(outside_dir / "outside.txt", "outside document");
    fs::create_directory_symlink(outside_dir, linked_dir);

    CHECK_THROWS_WITH(
        load_documents(corpus_dir.string()),
        Catch::Matchers::Equals("Symbolic links are not allowed in the document corpus: " +
                                linked_dir.string()));

    fs::remove_all(test_dir);
}

TEST_CASE("Document loader pins an opened file against pathname replacement", "[loader]") {
    namespace fs = std::filesystem;

    const fs::path test_dir = reset_test_directory("mini_search_engine_pinned_file_loader_test");
    const fs::path corpus_dir = test_dir / "corpus";
    const fs::path document_path = corpus_dir / "document.txt";
    const fs::path outside_file = test_dir / "outside.txt";
    fs::create_directories(corpus_dir);
    write_file(document_path, "original document");
    write_file(outside_file, "outside secret");

    bool checkpoint_reached = false;
    DocumentLoadTestHooks hooks;
    hooks.checkpoint = [&](DocumentLoadCheckpoint checkpoint, const fs::path& opened_path) {
        REQUIRE(checkpoint == DocumentLoadCheckpoint::file_opened);
        REQUIRE(opened_path == document_path);
        fs::remove(opened_path);
        fs::create_symlink(outside_file, opened_path);
        checkpoint_reached = true;
    };

    const auto documents =
        load_documents_for_testing(corpus_dir.string(), default_resource_limits, hooks);

    REQUIRE(checkpoint_reached);
    REQUIRE(documents.size() == 1U);
    CHECK(documents.front().body == "original document");

    fs::remove_all(test_dir);
}

TEST_CASE("Document loader rejects symlinked corpus roots through every path component",
          "[loader]") {
    namespace fs = std::filesystem;

    const fs::path test_dir = reset_test_directory("mini_search_engine_symlink_root_loader_test");
    const fs::path target_dir = test_dir / "target";
    const fs::path linked_root = test_dir / "linked";
    fs::create_directories(target_dir / "nested");
    write_file(target_dir / "outside.txt", "outside document");
    write_file(target_dir / "nested" / "outside.txt", "nested outside document");
    fs::create_directory_symlink(target_dir, linked_root);

    const auto trailing_separator = linked_root.string() + "/";
    const auto trailing_dot = (linked_root / ".").string();
    const auto descendant = (linked_root / "nested").string();

    CHECK_THROWS_WITH(
        load_documents(trailing_separator),
        Catch::Matchers::Equals("Symbolic links are not allowed in the document corpus: " +
                                trailing_separator));
    CHECK_THROWS_WITH(
        load_documents(trailing_dot),
        Catch::Matchers::Equals("Symbolic links are not allowed in the document corpus: " +
                                trailing_dot));
    CHECK_THROWS_WITH(load_documents(descendant),
                      Catch::Matchers::Equals(
                          "Symbolic links are not allowed in the document corpus: " + descendant));

    fs::remove_all(test_dir);
}

TEST_CASE("Document loader rejects invalid UTF-8 document bodies", "[loader][unicode]") {
    namespace fs = std::filesystem;

    const fs::path test_dir = reset_test_directory("mini_search_engine_loader_invalid_utf8");
    write_file(test_dir / "invalid.txt", std::string("prefix \xF0\x9F\x92", 10));

    require_invalid_utf8_error([&] { static_cast<void>(load_documents(test_dir.string())); });

    fs::remove_all(test_dir);
}

TEST_CASE("Document loader preserves empty files and deterministic ordering", "[loader]") {
    namespace fs = std::filesystem;

    const fs::path test_dir = reset_test_directory("mini_search_engine_order_loader_test");
    write_file(test_dir / "b.txt", "beta");
    write_file(test_dir / "a.md", "alpha");
    write_file(test_dir / "empty.txt", "");
    write_file(test_dir / "ignored.MD", "uppercase extensions are unsupported");

    const auto documents = load_documents(test_dir.string());

    REQUIRE(documents.size() == 3);
    CHECK(documents[0].title == "a.md");
    CHECK(documents[1].title == "b.txt");
    CHECK(documents[2].title == "empty.txt");
    CHECK(documents[2].body.empty());

    fs::remove_all(test_dir);
}
