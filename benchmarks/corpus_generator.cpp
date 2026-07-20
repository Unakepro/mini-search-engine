#include "corpus_generator.hpp"

#include <array>
#include <random>
#include <stdexcept>
#include <string>

namespace {
constexpr std::size_t mebibyte = std::size_t{1024} * 1024U;

constexpr std::array<std::string_view, 6> topic_names{"databases", "systems",  "networking",
                                                      "security",  "learning", "algorithms"};

constexpr std::array<std::string_view, 12> common_terms{
    "architecture", "component",   "data",       "design",  "implementation", "latency",
    "memory",       "performance", "processing", "request", "service",        "system"};

constexpr std::array<std::array<std::string_view, 12>, 6> topic_terms{{
    {{"database", "index", "query", "transaction", "replication", "storage", "consistency", "table",
      "record", "optimizer", "commit", "isolation"}},
    {{"cache", "kernel", "process", "thread", "scheduler", "filesystem", "virtual", "page",
      "concurrency", "runtime", "buffer", "allocation"}},
    {{"network", "protocol", "packet", "router", "connection", "bandwidth", "socket", "server",
      "client", "transport", "timeout", "congestion"}},
    {{"security", "encryption", "authentication", "authorization", "certificate", "token", "attack",
      "identity", "permission", "secret", "integrity", "privacy"}},
    {{"model", "vector", "embedding", "training", "inference", "feature", "gradient", "neural",
      "ranking", "similarity", "dataset", "prediction"}},
    {{"algorithm", "graph", "sorting", "search", "dynamic", "complexity", "vertex", "edge",
      "shortest", "priority", "sequence", "optimal"}},
}};

std::string_view select_word(std::mt19937& generator, std::size_t topic_index) {
    const auto random_value = static_cast<std::size_t>(generator());
    const auto selection = random_value % 100U;

    if (selection < 70U) {
        return topic_terms[topic_index][random_value % topic_terms[topic_index].size()];
    }

    if (selection < 90U) {
        return common_terms[random_value % common_terms.size()];
    }

    const auto other_topic =
        (topic_index + 1U + ((random_value / 100U) % (topic_terms.size() - 1U))) %
        topic_terms.size();
    return topic_terms[other_topic][random_value % topic_terms[other_topic].size()];
}

std::string make_document_body(std::size_t document_index, std::size_t target_bytes,
                               std::uint32_t seed) {
    const auto topic_index = document_index % topic_names.size();
    const auto document_seed = seed ^ (0x9E3779B9U + static_cast<std::uint32_t>(document_index));
    std::mt19937 generator(document_seed);

    std::string body = "# Synthetic " + std::string(topic_names[topic_index]) + " document " +
                       std::to_string(document_index) + "\n\n";
    body.append(benchmark_common_term);

    if (document_index % benchmark_medium_term_stride == 0U) {
        body.push_back(' ');
        body.append(benchmark_medium_term);
    }

    if (document_index % benchmark_rare_term_stride == 0U) {
        body.push_back(' ');
        body.append(benchmark_rare_term);
    }

    body.append("\n\n");
    body.reserve(target_bytes);

    std::size_t word_index = 0;

    while (body.size() < target_bytes) {
        const auto word = select_word(generator, topic_index);
        const std::string_view separator =
            word_index == 0 ? "" : (word_index % 80U == 0 ? "\n\n" : " ");
        const bool ends_sentence = (word_index + 1U) % 18U == 0;
        const auto required_bytes = separator.size() + word.size() + (ends_sentence ? 1U : 0U);

        if (required_bytes > target_bytes - body.size()) {
            body.append(target_bytes - body.size(), ' ');
            break;
        }

        body.append(separator);
        body.append(word);

        if (ends_sentence) {
            body.push_back('.');
        }

        ++word_index;
    }

    return body;
}

void add_to_checksum(std::uint64_t& checksum, std::string_view value) {
    constexpr std::uint64_t fnv_prime = 1099511628211ULL;

    for (const char character : value) {
        checksum ^= static_cast<unsigned char>(character);
        checksum *= fnv_prime;
    }

    checksum ^= 0xFFU;
    checksum *= fnv_prime;
}
} // namespace

BenchmarkCorpusSize parse_benchmark_corpus_size(std::string_view value) {
    if (value == "small") {
        return BenchmarkCorpusSize::small;
    }
    if (value == "medium") {
        return BenchmarkCorpusSize::medium;
    }
    if (value == "large") {
        return BenchmarkCorpusSize::large;
    }

    throw std::invalid_argument("Unknown corpus profile: " + std::string(value));
}

BenchmarkCorpusProfile benchmark_corpus_profile(BenchmarkCorpusSize size) {
    switch (size) {
    case BenchmarkCorpusSize::small:
        return {"small", 100U, mebibyte};
    case BenchmarkCorpusSize::medium:
        return {"medium", 1'000U, 10U * mebibyte};
    case BenchmarkCorpusSize::large:
        return {"large", 10'000U, 100U * mebibyte};
    }

    throw std::invalid_argument("Invalid benchmark corpus profile");
}

std::vector<Document> generate_benchmark_corpus(BenchmarkCorpusSize size, std::uint32_t seed) {
    const auto profile = benchmark_corpus_profile(size);
    const auto bytes_per_document = profile.target_bytes / profile.document_count;
    const auto remainder = profile.target_bytes % profile.document_count;

    std::vector<Document> documents;
    documents.reserve(profile.document_count);

    for (std::size_t document_index = 0; document_index < profile.document_count;
         ++document_index) {
        const auto topic_index = document_index % topic_names.size();
        const auto document_bytes = bytes_per_document + (document_index < remainder ? 1U : 0U);
        const std::string title = "synthetic_" + std::to_string(document_index) + "_" +
                                  std::string(topic_names[topic_index]) + ".md";
        const std::string path = "synthetic/" + std::string(topic_names[topic_index]) + "/" + title;

        documents.push_back(
            {path, title, make_document_body(document_index, document_bytes, seed)});
    }

    return documents;
}

std::size_t benchmark_corpus_bytes(std::span<const Document> documents) {
    std::size_t total_bytes = 0;

    for (const auto& document : documents) {
        total_bytes += document.body.size();
    }

    return total_bytes;
}

std::uint64_t benchmark_corpus_checksum(std::span<const Document> documents) {
    std::uint64_t checksum = 14695981039346656037ULL;

    for (const auto& document : documents) {
        add_to_checksum(checksum, document.path);
        add_to_checksum(checksum, document.title);
        add_to_checksum(checksum, document.body);
    }

    return checksum;
}
