#include "search_engine.hpp"

#include "tokenizer.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace {
constexpr std::size_t preferred_context_before_match = 40U;
constexpr std::size_t preferred_context_after_match = 80U;
constexpr std::string_view leading_omission_marker = "... ";
constexpr std::string_view trailing_omission_marker = " ...";
constexpr std::size_t maximum_snippet_content_length =
    maximum_snippet_length - leading_omission_marker.size() - trailing_omission_marker.size();

static_assert(maximum_snippet_length >
              leading_omission_marker.size() + trailing_omission_marker.size());

struct SnippetWindow {
    std::size_t start;
    std::size_t end;
};

std::uint64_t size_as_resource_value(std::size_t value, std::string_view counter_name) {
    if (!std::in_range<std::uint64_t>(value)) {
        throw std::runtime_error("Resource accounting overflow: " + std::string(counter_name) +
                                 " (observed value cannot be represented)");
    }

    return static_cast<std::uint64_t>(value);
}

std::uint64_t validate_document_resources(const std::vector<Document>& documents,
                                          const ResourceLimits& limits) {
    const auto document_count = size_as_resource_value(documents.size(), "max_document_count");
    enforce_resource_limit("max_document_count", document_count, limits.max_document_count);

    ResourceCounter corpus_bytes{"max_corpus_bytes", limits.max_corpus_bytes};
    ResourceCounter metadata_bytes{"max_metadata_bytes", limits.max_metadata_bytes};

    for (const auto& document : documents) {
        const auto path_bytes = size_as_resource_value(document.path.size(), "max_path_bytes");
        const auto title_bytes = size_as_resource_value(document.title.size(), "max_title_bytes");
        const auto body_bytes = size_as_resource_value(document.body.size(), "max_document_bytes");

        enforce_resource_limit("max_path_bytes", path_bytes, limits.max_path_bytes);
        enforce_resource_limit("max_title_bytes", title_bytes, limits.max_title_bytes);
        enforce_resource_limit("max_document_bytes", body_bytes, limits.max_document_bytes);

        metadata_bytes.add(path_bytes);
        metadata_bytes.add(title_bytes);
        corpus_bytes.add(body_bytes);
    }

    return metadata_bytes.value();
}

bool is_whitespace(char c) {
    return std::isspace(static_cast<unsigned char>(c));
}

bool is_utf8_continuation_byte(char c) {
    return (static_cast<unsigned char>(c) & 0xC0U) == 0x80U;
}

std::string normalize_whitespace(const std::string& text) {
    std::string result;
    bool previous_was_space = false;

    for (char c : text) {
        if (is_whitespace(c)) {
            if (!result.empty() && !previous_was_space) {
                result.push_back(' ');
                previous_was_space = true;
            }
        } else {
            result.push_back(c);
            previous_was_space = false;
        }
    }

    if (!result.empty() && result.back() == ' ') {
        result.pop_back();
    }

    return result;
}

SnippetWindow make_snippet_window(const std::string& text, const AnalyzedToken& match) {
    const auto match_length = match.end - match.begin;
    std::size_t start = match.begin;
    std::size_t end = match.end;

    if (match_length >= maximum_snippet_content_length) {
        end = std::min(text.size(), start + maximum_snippet_content_length);
    } else {
        const auto available_context = maximum_snippet_content_length - match_length;
        const auto desired_before = std::min(preferred_context_before_match, match.begin);
        const auto desired_after = std::min(preferred_context_after_match, text.size() - match.end);

        std::size_t before = desired_before;
        std::size_t after = desired_after;

        if (before + after > available_context) {
            before = std::min(desired_before, available_context / 3U);
            after = std::min(desired_after, available_context - before);

            auto remaining = available_context - before - after;
            const auto extra_before = std::min(desired_before - before, remaining);
            before += extra_before;
            remaining -= extra_before;
            after += std::min(desired_after - after, remaining);
        }

        start -= before;
        end += after;

        while (start > 0 && end - start < maximum_snippet_content_length &&
               !is_whitespace(text[start - 1U])) {
            --start;
        }

        while (end < text.size() && end - start < maximum_snippet_content_length &&
               !is_whitespace(text[end])) {
            ++end;
        }
    }

    while (start < end && is_utf8_continuation_byte(text[start])) {
        ++start;
    }

    while (end > start && end < text.size() && is_utf8_continuation_byte(text[end])) {
        --end;
    }

    return {start, end};
}

std::size_t count_query_terms_in_window(const std::vector<AnalyzedToken>& document_tokens,
                                        const std::unordered_set<std::string_view>& query_terms,
                                        const SnippetWindow& window) {
    std::vector<std::string_view> matched_terms;

    const auto first_token = std::lower_bound(
        document_tokens.begin(), document_tokens.end(), window.start,
        [](const AnalyzedToken& token, std::size_t start) { return token.end <= start; });

    for (auto token = first_token; token != document_tokens.end() && token->begin < window.end;
         ++token) {
        if (token->begin >= window.start && token->end <= window.end &&
            query_terms.contains(token->term) &&
            std::find(matched_terms.begin(), matched_terms.end(), token->term) ==
                matched_terms.end()) {
            matched_terms.emplace_back(token->term);
        }
    }

    return matched_terms.size();
}

std::string format_snippet(const std::string& document_body, const SnippetWindow& window) {
    auto snippet =
        normalize_whitespace(document_body.substr(window.start, window.end - window.start));

    if (window.start > 0) {
        snippet.insert(0, leading_omission_marker);
    }
    if (window.end < document_body.size()) {
        snippet.append(trailing_omission_marker);
    }

    return snippet;
}

std::string make_snippet(const std::string& document_body, const std::vector<std::string>& tokens,
                         std::uint64_t maximum_term_bytes, std::uint64_t maximum_token_count) {
    if (document_body.empty()) {
        return std::string{};
    }

    if (tokens.empty()) {
        const auto content_length = std::min(
            document_body.size(), maximum_snippet_length - trailing_omission_marker.size());
        auto end = content_length;

        while (end > 0 && end < document_body.size() &&
               is_utf8_continuation_byte(document_body[end])) {
            --end;
        }

        return format_snippet(document_body, {0, end});
    }

    const auto document_tokens =
        analyze_tokens(document_body, maximum_term_bytes, maximum_token_count);
    std::vector<std::string_view> unique_query_terms;
    unique_query_terms.reserve(tokens.size());
    std::unordered_set<std::string_view> query_terms;
    query_terms.reserve(tokens.size());

    for (const auto& token : tokens) {
        if (query_terms.emplace(token).second) {
            unique_query_terms.emplace_back(token);
        }
    }

    std::unordered_map<std::string_view, const AnalyzedToken*> first_occurrences;
    first_occurrences.reserve(unique_query_terms.size());

    for (const auto& token : document_tokens) {
        if (query_terms.contains(token.term)) {
            first_occurrences.try_emplace(token.term, &token);
        }
    }

    std::size_t max_count = 0;
    SnippetWindow best_window{0, 0};

    for (const auto query_token : unique_query_terms) {
        const auto occurrence = first_occurrences.find(query_token);

        if (occurrence == first_occurrences.end()) {
            continue;
        }

        const auto window = make_snippet_window(document_body, *occurrence->second);
        const auto visible_term_count =
            count_query_terms_in_window(document_tokens, query_terms, window);
        const auto count = std::max<std::size_t>(visible_term_count, 1U);

        if (count > max_count) {
            max_count = count;
            best_window = window;
        }
    }

    if (max_count == 0) {
        const auto end = std::min(document_body.size(),
                                  maximum_snippet_length - trailing_omission_marker.size());
        best_window = {0, end};
    }

    return format_snippet(document_body, best_window);
}
} // namespace

void SearchEngine::build(std::vector<Document> documents) {
    build(std::move(documents), default_resource_limits);
}

void SearchEngine::build(std::vector<Document> documents, const ResourceLimits& limits) {
    const auto initial_metadata_bytes = validate_document_resources(documents, limits);

    SearchEngine candidate;
    candidate.documents_ = std::move(documents);
    candidate.document_lengths_.assign(candidate.documents_.size(), 0);
    candidate.resource_limits_ = limits;

    ResourceCounter unique_terms{"max_unique_terms", limits.max_unique_terms};
    ResourceCounter total_postings{"max_total_postings", limits.max_total_postings};
    ResourceCounter total_tokens{"max_total_tokens", limits.max_total_tokens};
    ResourceCounter metadata_bytes{"max_metadata_bytes", limits.max_metadata_bytes};
    metadata_bytes.add(initial_metadata_bytes);

    std::uint64_t total_document_length = 0;

    for (DocumentId doc_id = 0; doc_id < candidate.documents_.size(); ++doc_id) {
        const auto& document = candidate.documents_[doc_id];
        auto tokens = tokenize(document.body, limits.max_term_bytes, limits.max_tokens_per_text);

        candidate.document_lengths_[doc_id] = tokens.size();
        total_tokens.add(size_as_resource_value(tokens.size(), "max_total_tokens"));
        total_document_length = checked_resource_sum(
            "total_document_token_count", total_document_length,
            size_as_resource_value(tokens.size(), "total_document_token_count"));

        for (const auto& token : tokens) {
            const auto term_bytes = size_as_resource_value(token.size(), "max_term_bytes");
            enforce_resource_limit("max_term_bytes", term_bytes, limits.max_term_bytes);
            auto existing = candidate.postings_by_term_.find(token);

            if (existing == candidate.postings_by_term_.end()) {
                unique_terms.add(1);
                metadata_bytes.add(term_bytes);

                total_postings.add(1);

                existing = candidate.postings_by_term_
                               .emplace(token, std::vector<Posting>{{doc_id, std::size_t{1}}})
                               .first;
            } else if (!existing->second.empty() && existing->second.back().doc_id == doc_id) {
                auto& frequency = existing->second.back().term_frequency;

                if (frequency == std::numeric_limits<std::size_t>::max()) {
                    throw std::runtime_error(
                        "Resource accounting overflow: document term frequency "
                        "(observed value cannot be represented)");
                }

                ++frequency;
            } else {
                total_postings.add(1);
                existing->second.push_back({doc_id, 1});
            }
        }
    }

    if (!candidate.document_lengths_.empty()) {
        candidate.average_document_length_ =
            static_cast<double>(total_document_length) /
            static_cast<double>(candidate.document_lengths_.size());
    }

    *this = std::move(candidate);
}

std::vector<SearchResult> SearchEngine::search(const std::string& query, std::size_t top_k) const {
    auto tokens =
        tokenize(query, resource_limits_.max_term_bytes, resource_limits_.max_tokens_per_text);

    if (top_k == 0) {
        return {};
    }

    if (tokens.empty()) {
        return std::vector<SearchResult>{};
    }

    std::unordered_map<std::size_t, double> scores;

    const double document_count = static_cast<double>(documents_.size());
    const double k1 = 1.5;
    const double b = 0.75;

    if (average_document_length_ <= 0) {
        return std::vector<SearchResult>{};
    }

    for (const auto& word : tokens) {
        const auto postings = postings_by_term_.find(word);

        if (postings != postings_by_term_.end()) {
            const double document_frequency = static_cast<double>(postings->second.size());
            double idf = std::log(1 + (document_count - document_frequency + 0.5) /
                                          (document_frequency + 0.5));

            for (const auto& posting : postings->second) {
                const double term_frequency = static_cast<double>(posting.term_frequency);
                const double document_length =
                    static_cast<double>(document_lengths_[posting.doc_id]);

                scores[posting.doc_id] +=
                    idf * (term_frequency * (k1 + 1.0)) /
                    (term_frequency +
                     k1 * (1.0 - b + b * document_length / average_document_length_));
            }
        }
    }

    std::vector<SearchResult> results;

    results.reserve(scores.size());

    for (const auto& [id, score] : scores) {
        results.push_back({id, score, {}});
    }

    const auto ranks_before = [](const SearchResult& lhs, const SearchResult& rhs) {
        if (lhs.score == rhs.score) {
            return lhs.doc_id < rhs.doc_id;
        }
        return lhs.score > rhs.score;
    };

    if (results.size() > top_k) {
        const auto middle =
            results.begin() + static_cast<std::vector<SearchResult>::difference_type>(top_k);

        std::partial_sort(results.begin(), middle, results.end(), ranks_before);
        results.resize(top_k);
    } else {
        std::sort(results.begin(), results.end(), ranks_before);
    }

    for (auto& result : results) {
        result.snippet =
            make_snippet(documents_[result.doc_id].body, tokens, resource_limits_.max_term_bytes,
                         resource_limits_.max_tokens_per_text);
    }

    return results;
}

const Document& SearchEngine::get_document(std::size_t doc_id) const {
    return documents_.at(doc_id);
}
