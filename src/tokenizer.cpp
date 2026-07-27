#include "tokenizer.hpp"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <utf8proc.h>
#include <utility>

namespace {
constexpr auto normalization_options = static_cast<utf8proc_option_t>(
    UTF8PROC_STABLE | UTF8PROC_COMPAT | UTF8PROC_COMPOSE | UTF8PROC_CASEFOLD | UTF8PROC_IGNORE);

struct TokenAccumulator {
    std::string term;
    std::size_t begin;
    std::size_t end;
    std::size_t meaningful_characters;
    bool is_cjk;
    bool active;
};

enum class SourceClusterKind : std::uint8_t {
    delimiter,
    general,
    cjk,
};

struct Utf8procBufferDeleter {
    void operator()(utf8proc_uint8_t* buffer) const noexcept {
        std::free(buffer);
    }
};

const std::unordered_set<std::string>& stop_words() {
    static const std::unordered_set<std::string> words = {
        "the", "and", "or",   "of",     "to",   "in",    "on",   "a",    "an", "is",
        "are", "was", "were", "be",     "been", "being", "that", "this", "it", "as",
        "but", "can", "also", "should", "for",  "with",  "by",   "from"};
    return words;
}

utf8proc_ssize_t checked_utf8proc_length(std::size_t length) {
    const auto maximum = static_cast<std::uintmax_t>(std::numeric_limits<utf8proc_ssize_t>::max());

    if (static_cast<std::uintmax_t>(length) > maximum) {
        throw std::length_error("Input is too large for Unicode analysis");
    }

    return static_cast<utf8proc_ssize_t>(length);
}

std::size_t decode_codepoint(std::string_view input, std::size_t position,
                             utf8proc_int32_t& codepoint) {
    const auto remaining = input.size() - position;
    const auto consumed =
        utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(input.data() + position),
                         checked_utf8proc_length(remaining), &codepoint);

    if (consumed <= 0) {
        throw std::invalid_argument("Invalid UTF-8 at byte offset " + std::to_string(position));
    }

    return static_cast<std::size_t>(consumed);
}

bool is_letter_or_number(utf8proc_int32_t codepoint) {
    switch (utf8proc_category(codepoint)) {
    case UTF8PROC_CATEGORY_LU:
    case UTF8PROC_CATEGORY_LL:
    case UTF8PROC_CATEGORY_LT:
    case UTF8PROC_CATEGORY_LM:
    case UTF8PROC_CATEGORY_LO:
    case UTF8PROC_CATEGORY_ND:
    case UTF8PROC_CATEGORY_NL:
    case UTF8PROC_CATEGORY_NO:
        return true;
    default:
        return false;
    }
}

bool is_combining_mark(utf8proc_int32_t codepoint) {
    switch (utf8proc_category(codepoint)) {
    case UTF8PROC_CATEGORY_MN:
    case UTF8PROC_CATEGORY_MC:
    case UTF8PROC_CATEGORY_ME:
        return true;
    default:
        return false;
    }
}

bool is_separator(utf8proc_int32_t codepoint) {
    switch (utf8proc_category(codepoint)) {
    case UTF8PROC_CATEGORY_ZS:
    case UTF8PROC_CATEGORY_ZL:
    case UTF8PROC_CATEGORY_ZP:
        return true;
    default:
        return false;
    }
}

bool is_symbol(utf8proc_int32_t codepoint) {
    switch (utf8proc_category(codepoint)) {
    case UTF8PROC_CATEGORY_SM:
    case UTF8PROC_CATEGORY_SC:
    case UTF8PROC_CATEGORY_SK:
    case UTF8PROC_CATEGORY_SO:
        return true;
    default:
        return false;
    }
}

bool is_technical_token_character(utf8proc_int32_t codepoint) {
    return codepoint == static_cast<utf8proc_int32_t>('+') ||
           codepoint == static_cast<utf8proc_int32_t>('#') ||
           codepoint == static_cast<utf8proc_int32_t>('_');
}

bool is_ascii(std::string_view input) {
    return std::all_of(input.begin(), input.end(), [](unsigned char byte) { return byte < 0x80U; });
}

// Analyzer v1 deliberately uses character unigrams for scripts that normally
// require language-specific segmentation. This gives deterministic CJK
// matching without pretending that category runs are dictionary words.
bool is_cjk_character(utf8proc_int32_t codepoint) {
    const auto in_range = [codepoint](utf8proc_int32_t first, utf8proc_int32_t last) {
        return codepoint >= first && codepoint <= last;
    };

    return codepoint == 0x3005 || codepoint == 0x3007 || in_range(0x3031, 0x3035) ||
           in_range(0x3040, 0x30FF) || in_range(0x3100, 0x312F) || in_range(0x31A0, 0x31BF) ||
           in_range(0x31F0, 0x31FF) || in_range(0x3400, 0x4DBF) || in_range(0x4E00, 0x9FFF) ||
           in_range(0xA960, 0xA97F) || in_range(0xAC00, 0xD7AF) || in_range(0xD7B0, 0xD7FF) ||
           in_range(0xF900, 0xFAFF) || in_range(0xFF66, 0xFF9D) || in_range(0x1100, 0x11FF) ||
           in_range(0x3130, 0x318F) || in_range(0x20000, 0x323AF);
}

[[noreturn]] void throw_normalization_error(utf8proc_ssize_t error) {
    if (error == UTF8PROC_ERROR_NOMEM) {
        throw std::bad_alloc{};
    }

    throw std::runtime_error("Unicode normalization failed: " +
                             std::string(utf8proc_errmsg(error)));
}

std::string normalize_span(std::string_view input, std::uint64_t maximum_term_bytes) {
    enforce_resource_limit("max_term_bytes", static_cast<std::uint64_t>(input.size()),
                           maximum_term_bytes);

    utf8proc_uint8_t* normalized_buffer = nullptr;
    const auto normalized_length = utf8proc_map(
        reinterpret_cast<const utf8proc_uint8_t*>(input.data()),
        checked_utf8proc_length(input.size()), &normalized_buffer, normalization_options);

    if (normalized_length < 0) {
        throw_normalization_error(normalized_length);
    }

    std::unique_ptr<utf8proc_uint8_t, Utf8procBufferDeleter> normalized{normalized_buffer};
    const auto normalized_size = static_cast<std::size_t>(normalized_length);

    return {reinterpret_cast<const char*>(normalized.get()), normalized_size};
}

SourceClusterKind classify_source_cluster(std::string_view cluster) {
    bool has_general_character = false;
    bool has_normalizable_symbol = false;
    bool has_ignorable = false;
    std::size_t position = 0;

    while (position < cluster.size()) {
        utf8proc_int32_t codepoint = 0;
        const auto consumed = decode_codepoint(cluster, position, codepoint);
        const auto* property = utf8proc_get_property(codepoint);

        if (is_letter_or_number(codepoint) && is_cjk_character(codepoint)) {
            return SourceClusterKind::cjk;
        }

        if (is_letter_or_number(codepoint) || is_combining_mark(codepoint) ||
            is_technical_token_character(codepoint)) {
            has_general_character = true;
        } else if (!is_separator(codepoint) && is_symbol(codepoint) &&
                   (property->decomp_seqindex != std::numeric_limits<utf8proc_uint16_t>::max() ||
                    property->casefold_seqindex != std::numeric_limits<utf8proc_uint16_t>::max())) {
            // Some compatibility symbols normalize into searchable letters
            // or numbers (for example, U+2116 NUMERO SIGN). Keep them in the
            // surrounding normalization span, then classify the normalized
            // output using the same token rules.
            has_normalizable_symbol = true;
        }

        has_ignorable = has_ignorable || property->ignorable != 0U;
        position += consumed;
    }

    if (has_general_character || has_normalizable_symbol || has_ignorable) {
        return SourceClusterKind::general;
    }

    return SourceClusterKind::delimiter;
}

void flush_token(TokenAccumulator& active, std::vector<AnalyzedToken>& tokens,
                 ResourceCounter& token_count) {
    if (!active.active) {
        return;
    }

    // Preserve the original analyzer's one-character filtering in terms of
    // Unicode characters rather than UTF-8 bytes. CJK unigrams are the
    // explicit analyzer-v1 exception.
    if ((active.is_cjk || active.meaningful_characters > 1U) &&
        !stop_words().contains(active.term)) {
        token_count.add(1);
        tokens.push_back({std::move(active.term), active.begin, active.end});
    }

    active = {};
}

void start_token(TokenAccumulator& active, std::size_t source_begin, std::size_t source_end,
                 bool is_cjk) {
    active.begin = source_begin;
    active.end = source_end;
    active.is_cjk = is_cjk;
    active.active = true;
}

void append_to_token(TokenAccumulator& active, std::string_view encoded_codepoint,
                     std::size_t source_end, std::uint64_t maximum_term_bytes) {
    const auto observed =
        checked_resource_sum("max_term_bytes", static_cast<std::uint64_t>(active.term.size()),
                             static_cast<std::uint64_t>(encoded_codepoint.size()));
    enforce_resource_limit("max_term_bytes", observed, maximum_term_bytes);
    active.term.append(encoded_codepoint);
    active.end = source_end;
}

void consume_normalized_grapheme(std::string_view normalized, std::size_t source_begin,
                                 std::size_t source_end, std::uint64_t maximum_term_bytes,
                                 TokenAccumulator& active, std::vector<AnalyzedToken>& tokens,
                                 ResourceCounter& token_count) {
    std::size_t position = 0;

    while (position < normalized.size()) {
        utf8proc_int32_t codepoint = 0;
        const auto consumed = decode_codepoint(normalized, position, codepoint);
        const auto encoded = normalized.substr(position, consumed);
        const auto letter_or_number = is_letter_or_number(codepoint);
        const auto cjk = letter_or_number && is_cjk_character(codepoint);

        if (is_combining_mark(codepoint)) {
            if (active.active) {
                append_to_token(active, encoded, source_end, maximum_term_bytes);
            }
        } else if (cjk) {
            flush_token(active, tokens, token_count);
            start_token(active, source_begin, source_end, true);
            append_to_token(active, encoded, source_end, maximum_term_bytes);
            ++active.meaningful_characters;
        } else if (letter_or_number || is_technical_token_character(codepoint)) {
            if (active.active && active.is_cjk) {
                flush_token(active, tokens, token_count);
            }

            if (!active.active) {
                start_token(active, source_begin, source_end, false);
            }

            append_to_token(active, encoded, source_end, maximum_term_bytes);
            ++active.meaningful_characters;
        } else {
            flush_token(active, tokens, token_count);
        }

        position += consumed;
    }
}

void analyze_ascii(std::string_view input, std::uint64_t maximum_term_bytes,
                   std::vector<AnalyzedToken>& tokens, ResourceCounter& token_count) {
    TokenAccumulator active{};

    for (std::size_t position = 0; position < input.size(); ++position) {
        const auto byte = static_cast<unsigned char>(input[position]);
        const auto letter =
            (byte >= static_cast<unsigned char>('A') && byte <= static_cast<unsigned char>('Z')) ||
            (byte >= static_cast<unsigned char>('a') && byte <= static_cast<unsigned char>('z'));
        const auto number =
            byte >= static_cast<unsigned char>('0') && byte <= static_cast<unsigned char>('9');
        const auto technical = byte == static_cast<unsigned char>('+') ||
                               byte == static_cast<unsigned char>('#') ||
                               byte == static_cast<unsigned char>('_');

        if (!letter && !number && !technical) {
            flush_token(active, tokens, token_count);
            continue;
        }

        if (!active.active) {
            start_token(active, position, position + 1U, false);
        }

        const char normalized =
            byte >= static_cast<unsigned char>('A') && byte <= static_cast<unsigned char>('Z')
                ? static_cast<char>(byte + static_cast<unsigned char>('a' - 'A'))
                : static_cast<char>(byte);
        append_to_token(active, std::string_view(&normalized, 1U), position + 1U,
                        maximum_term_bytes);
        ++active.meaningful_characters;
    }

    flush_token(active, tokens, token_count);
}

void analyze_graphemes(std::string_view input, std::uint64_t maximum_term_bytes,
                       std::vector<AnalyzedToken>& tokens, ResourceCounter& token_count) {
    if (input.empty()) {
        return;
    }

    std::size_t cluster_begin = 0;
    std::size_t position = 0;
    utf8proc_int32_t previous_codepoint = 0;
    position += decode_codepoint(input, position, previous_codepoint);
    utf8proc_int32_t grapheme_state = 0;
    TokenAccumulator active{};
    std::size_t source_span_begin = 0;
    std::size_t source_span_end = 0;
    bool has_source_span = false;

    const auto flush_source_span = [&] {
        if (!has_source_span) {
            return;
        }

        const auto source = input.substr(source_span_begin, source_span_end - source_span_begin);
        const auto normalized = normalize_span(source, maximum_term_bytes);
        consume_normalized_grapheme(normalized, source_span_begin, source_span_end,
                                    maximum_term_bytes, active, tokens, token_count);
        has_source_span = false;
    };

    const auto consume_cluster = [&](std::size_t cluster_end) {
        const auto cluster = input.substr(cluster_begin, cluster_end - cluster_begin);

        switch (classify_source_cluster(cluster)) {
        case SourceClusterKind::general:
            if (!has_source_span) {
                source_span_begin = cluster_begin;
                has_source_span = true;
            }
            source_span_end = cluster_end;
            break;
        case SourceClusterKind::cjk: {
            flush_source_span();
            const auto normalized = normalize_span(cluster, maximum_term_bytes);
            consume_normalized_grapheme(normalized, cluster_begin, cluster_end, maximum_term_bytes,
                                        active, tokens, token_count);
            break;
        }
        case SourceClusterKind::delimiter:
            flush_source_span();
            flush_token(active, tokens, token_count);
            break;
        }
    };

    while (position < input.size()) {
        utf8proc_int32_t codepoint = 0;
        const auto consumed = decode_codepoint(input, position, codepoint);

        if (utf8proc_grapheme_break_stateful(previous_codepoint, codepoint, &grapheme_state) != 0) {
            consume_cluster(position);
            cluster_begin = position;
            // utf8proc explicitly permits resetting this state after a break.
            grapheme_state = 0;
        }

        previous_codepoint = codepoint;
        position += consumed;
    }

    consume_cluster(input.size());
    flush_source_span();
    flush_token(active, tokens, token_count);
}
} // namespace

void validate_utf8(std::string_view input) {
    std::size_t position = 0;

    while (position < input.size()) {
        utf8proc_int32_t codepoint = 0;
        position += decode_codepoint(input, position, codepoint);
    }
}

std::vector<AnalyzedToken> analyze_tokens(std::string_view input, std::uint64_t maximum_term_bytes,
                                          std::uint64_t maximum_token_count) {
    std::vector<AnalyzedToken> tokens;
    ResourceCounter token_count{"max_tokens_per_text", maximum_token_count};

    // ASCII is an exact subset of analyzer v1: NFKC is identity, full case
    // folding is A-Z to a-z, and Unicode categories match these explicit
    // ranges. Keeping this fast path avoids Unicode-library allocation for
    // the common benchmark and English-corpus case.
    if (is_ascii(input)) {
        analyze_ascii(input, maximum_term_bytes, tokens, token_count);
        return tokens;
    }

    // Validate the complete input before constructing any result so malformed
    // suffixes cannot produce a partial analysis.
    validate_utf8(input);
    analyze_graphemes(input, maximum_term_bytes, tokens, token_count);

    return tokens;
}

std::vector<std::string> tokenize(std::string_view input, std::uint64_t maximum_term_bytes,
                                  std::uint64_t maximum_token_count) {
    auto analyzed_tokens = ::analyze_tokens(input, maximum_term_bytes, maximum_token_count);
    std::vector<std::string> tokens;
    tokens.reserve(analyzed_tokens.size());

    for (auto& token : analyzed_tokens) {
        tokens.push_back(std::move(token.term));
    }

    return tokens;
}
