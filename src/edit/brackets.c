#include "edit/brackets.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/tokens.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// A bracket in the text.
typedef struct brackets_token {
    uint64_t start;
    uint64_t end;
    uint32_t name;
    bool is_close;
} brackets_token;

// Where a reading of the text is.
typedef struct brackets_scan {
    bk_brackets *brackets;
    const bk_reader *reader;
    uint32_t line; // The next one to read.
    uint32_t lines;
    bk_name text; // Of the line being read.
    uint64_t line_start;
    uint32_t from; // In it: where the next search starts, which is also a start of a word.
    uint32_t end;  // Of the token of `from`: a bracket is inside one token.
    bool has_line;
    bk_tokens_ask *ask;
    const bk_token *tokens; // Of the line.
    uint32_t tokens_count;
} brackets_scan;

bk_brackets bk_brackets_create(bk_arena *arena, uint32_t line_bytes_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(line_bytes_max > 0);
    return (bk_brackets){
        .languages = NULL,
        .language = BK_INDEX_NONE,
        .texts = bk_arena_take(
            arena, sizeof(bk_bracket_text) * BK_BRACKETS_TEXTS_MAX, alignof(bk_bracket_text)),
        .texts_count = 0,
        .rich = bk_arena_take(
            arena, sizeof(bk_bracket_text) * BK_BRACKETS_TEXTS_MAX, alignof(bk_bracket_text)),
        .rich_count = 0,
        .groups = bk_arena_take(arena, sizeof(uint32_t) * BK_BRACKETS_TEXTS_MAX, alignof(uint32_t)),
        .opens = bk_arena_take(
            arena, sizeof(bk_bracket_open) * BK_BRACKETS_DEPTH_MAX, alignof(bk_bracket_open)),
        .line = bk_arena_take(arena, line_bytes_max, 1),
        .line_bytes_max = line_bytes_max,
    };
}

// `\w` of JavaScript, without the flag `u`.
static bool brackets_is_word_byte(uint8_t byte) {
    BK_ASSERT(byte != '\n');
    const bool is_letter = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z');
    const bool is_word = is_letter || (byte >= '0' && byte <= '9') || byte == '_';
    BK_ASSERT(!is_word || byte < 0x80U);
    return is_word;
}

static bk_name brackets_name(const bk_brackets *brackets, uint32_t name) {
    BK_ASSERT(brackets->languages != NULL);
    BK_ASSERT(name != BK_NAME_NONE);
    return bk_names_at(&brackets->languages->names, name);
}

// Whether a pair of `brackets` or `colorizedBracketPairs` goes from one to the other.
static bool brackets_is_pair(const bk_brackets *brackets, uint32_t open, uint32_t close) {
    BK_ASSERT(brackets->language < brackets->languages->count);
    BK_ASSERT(open != BK_NAME_NONE);
    const bk_language *language = &brackets->languages->languages[brackets->language];
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        const bk_pair *pair = &language->pairs[index];
        const bool is_bracket = pair->kind == BK_PAIR_BRACKET || pair->kind == BK_PAIR_COLORED;
        if (is_bracket && pair->open == open && pair->close == close) return true;
    }
    return false;
}

// `filterValidBrackets` leaves out the empty ones. A text that closes stays a closing bracket.
static void brackets_add(bk_brackets *brackets, uint32_t name, bool is_close) {
    BK_ASSERT(brackets->texts_count <= BK_BRACKETS_TEXTS_MAX);
    BK_ASSERT(name != BK_NAME_NONE);
    const bk_name text = brackets_name(brackets, name);
    if (text.size == 0) return;
    for (uint32_t index = 0; index < brackets->texts_count; index += 1) {
        if (brackets->texts[index].name != name) continue;
        brackets->texts[index].is_close = brackets->texts[index].is_close || is_close;
        return;
    }
    if (brackets->texts_count == BK_BRACKETS_TEXTS_MAX) return;
    bool is_word = true; // `/^[\w ]+$/`
    for (uint32_t at = 0; at < text.size; at += 1) {
        is_word = is_word && (text.text[at] == ' ' || brackets_is_word_byte(text.text[at]));
    }
    brackets->texts[brackets->texts_count] = (bk_bracket_text){
        .name = name, .is_close = is_close, .is_word = is_word};
    brackets->texts_count += 1;
}

static uint8_t brackets_lower(uint8_t byte) {
    BK_ASSERT(byte != '\n');
    const uint8_t lower = byte >= 'A' && byte <= 'Z' ? (uint8_t)(byte + ('a' - 'A')) : byte;
    BK_ASSERT(lower >= byte);
    BK_ASSERT(lower - byte == 0 || lower - byte == 'a' - 'A');
    return lower;
}

bool bk_brackets_is_same_text(bk_name one, bk_name other) {
    BK_ASSERT(one.text != NULL || one.size == 0);
    BK_ASSERT(other.text != NULL || other.size == 0);
    if (one.size != other.size) return false;
    for (uint32_t at = 0; at < one.size; at += 1) {
        if (brackets_lower(one.text[at]) != brackets_lower(other.text[at])) return false;
    }
    return true;
}

// The pairs of `brackets` that `RichEditBrackets` groups: the first half of `groups` has where each
// one is in the language, and the second half its group.
#define BRACKETS_RICH_PAIRS (BK_BRACKETS_TEXTS_MAX / 2U)

static const bk_pair *brackets_rich_pair(const bk_brackets *brackets, uint32_t index) {
    BK_ASSERT(index < BRACKETS_RICH_PAIRS);
    BK_ASSERT(brackets->language < brackets->languages->count);
    return &brackets->languages->languages[brackets->language].pairs[brackets->groups[index]];
}

// `areOverlapping` of `groupFuzzyBrackets`.
static bool brackets_is_overlapping(const bk_brackets *brackets, uint32_t one, uint32_t other) {
    BK_ASSERT(one != other);
    const bk_pair *a = brackets_rich_pair(brackets, one);
    const bk_pair *b = brackets_rich_pair(brackets, other);
    BK_ASSERT(a->kind == BK_PAIR_BRACKET);
    BK_ASSERT(b->kind == BK_PAIR_BRACKET);
    const uint32_t a_texts[2] = {a->open, a->close};
    const uint32_t b_texts[2] = {b->open, b->close};
    for (uint32_t index = 0; index < 4U; index += 1) {
        const bk_name a_text = brackets_name(brackets, a_texts[index / 2U]);
        if (bk_brackets_is_same_text(a_text, brackets_name(brackets, b_texts[index % 2U]))) {
            return true;
        }
    }
    return false;
}

// A text of the group that `RichEditBrackets` lists, once without looking at capitals.
static void brackets_rich_add(bk_brackets *brackets, uint32_t name, bool is_close) {
    BK_ASSERT(brackets->rich_count <= BK_BRACKETS_TEXTS_MAX);
    const bk_name text = brackets_name(brackets, name);
    if (text.size == 0) return;
    for (uint32_t index = 0; index < brackets->rich_count; index += 1) {
        if (!bk_brackets_is_same_text(brackets_name(brackets, brackets->rich[index].name), text)) {
            continue;
        }
        brackets->rich[index].is_close = is_close; // `textIsOpenBracket`: the last one says.
        return;
    }
    BK_ASSERT(brackets->rich_count < BK_BRACKETS_TEXTS_MAX);
    bool is_word = text.size > 0;
    for (uint32_t at = 0; at < text.size; at += 1) {
        is_word = is_word && (text.text[at] == ' ' || brackets_is_word_byte(text.text[at]));
    }
    brackets->rich[brackets->rich_count] = (bk_bracket_text){
        .name = name, .is_close = is_close, .is_word = is_word};
    brackets->rich_count += 1;
}

// `groupFuzzyBrackets`, and the texts of each group in the order of its pairs: those that open,
// then those that close.
static void brackets_rich(bk_brackets *brackets, const bk_language *language) {
    BK_ASSERT(brackets->rich_count == 0);
    uint32_t count = 0;
    for (uint32_t index = 0; index < language->pairs_count && count < BRACKETS_RICH_PAIRS;
        index += 1) {
        if (language->pairs[index].kind != BK_PAIR_BRACKET) continue;
        brackets->groups[count] = index;
        brackets->groups[BRACKETS_RICH_PAIRS + count] = count;
        count += 1;
    }
    uint32_t *group = &brackets->groups[BRACKETS_RICH_PAIRS];
    for (uint32_t one = 0; one < count; one += 1) {
        for (uint32_t other = one + 1U; other < count; other += 1) {
            if (!brackets_is_overlapping(brackets, one, other)) continue;
            const uint32_t kept = group[one] < group[other] ? group[one] : group[other];
            const uint32_t gone = group[one] < group[other] ? group[other] : group[one];
            for (uint32_t index = 0; index < count; index += 1) {
                if (group[index] == gone) group[index] = kept;
            }
        }
    }
    for (uint32_t number = 0; number < count; number += 1) {
        for (uint32_t side = 0; side < 2U; side += 1) {
            for (uint32_t index = 0; index < count; index += 1) {
                if (group[index] != number) continue;
                const bk_pair *pair = brackets_rich_pair(brackets, index);
                brackets_rich_add(brackets, side == 0 ? pair->open : pair->close, side == 1U);
            }
        }
    }
    BK_ASSERT(brackets->rich_count <= 2U * count);
}

// Whether one text comes after the other, as `sort` of JavaScript orders them.
static bool brackets_is_after(bk_name one, bk_name other) {
    BK_ASSERT(one.text != NULL);
    BK_ASSERT(other.text != NULL);
    const uint32_t size = one.size < other.size ? one.size : other.size;
    for (uint32_t at = 0; at < size; at += 1) {
        if (one.text[at] != other.text[at]) return one.text[at] > other.text[at];
    }
    return one.size > other.size;
}

void bk_brackets_language(bk_brackets *brackets, const bk_languages *languages, uint32_t language) {
    BK_ASSERT(languages != NULL || language == BK_INDEX_NONE);
    brackets->languages = languages;
    brackets->language = language;
    brackets->texts_count = 0;
    brackets->rich_count = 0;
    if (language == BK_INDEX_NONE) return;
    BK_ASSERT(language < languages->count);
    const bk_language *about = &languages->languages[language];
    brackets_rich(brackets, about);
    for (uint32_t index = 0; index < about->pairs_count; index += 1) {
        const bk_pair *pair = &about->pairs[index];
        if (pair->kind != BK_PAIR_BRACKET && pair->kind != BK_PAIR_COLORED) continue;
        if (brackets_name(brackets, pair->open).size == 0) continue;
        if (brackets_name(brackets, pair->close).size == 0) continue;
        brackets_add(brackets, pair->open, false);
        brackets_add(brackets, pair->close, true);
    }
    // The alternatives of the pattern of Monaco go from the greatest text to the smallest.
    for (uint32_t index = 1; index < brackets->texts_count; index += 1) {
        const bk_bracket_text moved = brackets->texts[index];
        const bk_name text = brackets_name(brackets, moved.name);
        uint32_t at = index;
        while (at > 0 &&
               brackets_is_after(text, brackets_name(brackets, brackets->texts[at - 1U].name))) {
            brackets->texts[at] = brackets->texts[at - 1U];
            at -= 1;
        }
        brackets->texts[at] = moved;
    }
}

// Whether there is a word boundary between `at - 1` and `at`, for `\b`.
static bool brackets_is_boundary(const brackets_scan *scan, uint32_t at) {
    BK_ASSERT(at >= scan->from);
    BK_ASSERT(at <= scan->end);
    const bool is_word_before = at > scan->from && brackets_is_word_byte(scan->text.text[at - 1U]);
    const bool is_word_after = at < scan->end && brackets_is_word_byte(scan->text.text[at]);
    return is_word_before != is_word_after;
}

// Whether a text of brackets is at a place of the line, without looking at the case, as the flag
// `i`. `is_exact` says whether it is there with its case too.
static bool brackets_is_at(
    const brackets_scan *scan, const bk_bracket_text *bracket, uint32_t at, bool *is_exact) {
    BK_ASSERT(at < scan->end);
    const bk_name text = brackets_name(scan->brackets, bracket->name);
    BK_ASSERT(text.size > 0);
    if (text.size > scan->end - at) return false;
    bool is_same = true;
    *is_exact = true;
    for (uint32_t index = 0; index < text.size; index += 1) {
        const uint8_t byte = scan->text.text[at + index];
        is_same = is_same && brackets_lower(byte) == brackets_lower(text.text[index]);
        *is_exact = *is_exact && byte == text.text[index];
    }
    if (!is_same || !bracket->is_word) return is_same;
    return brackets_is_boundary(scan, at) && brackets_is_boundary(scan, at + text.size);
}

// The next line, or false at the end, or if its tokens are not ready. A line longer than the copy
// has no brackets.
static bool brackets_line(brackets_scan *scan) {
    BK_ASSERT(scan->line <= scan->lines);
    BK_ASSERT(!scan->has_line);
    if (scan->line == scan->lines) return false;
    const bk_line line = {scan->line};
    scan->line += 1;
    const bk_tree_sums start = bk_line_start(scan->reader, line);
    const uint64_t end = bk_line_end(scan->reader, line).of[BK_SUM_BYTES];
    const uint64_t bytes = end - start.of[BK_SUM_BYTES];
    scan->line_start = start.of[BK_SUM_BYTES];
    scan->from = 0;
    scan->end = 0;
    scan->text = (bk_name){.text = scan->brackets->line, .size = 0};
    // The tree of Monaco reads the tokens that a line has, also its default ones: only a command
    // that waits for them stops here.
    if (!bk_tokens_ask_line(scan->ask, line.at, &scan->tokens, &scan->tokens_count)) {
        if (!scan->ask->is_without_tokens) return false;
        scan->tokens = bk_tokens_plain();
        scan->tokens_count = 1;
    }
    scan->has_line = true;
    if (bytes > scan->brackets->line_bytes_max) return true;
    const bk_byte place = {start.of[BK_SUM_BYTES]};
    const uint64_t copied = bk_reader_copy(scan->reader, place, scan->brackets->line, bytes);
    BK_ASSERT(copied == bytes);
    scan->text.size = (uint32_t)bytes;
    return true;
}

// The first text of brackets in the rest of the line, at its leftmost place: the first
// alternative that matches there. False if there is none.
static bool brackets_find(
    const brackets_scan *scan, uint32_t *at, const bk_bracket_text **found, bool *is_exact) {
    BK_ASSERT(scan->has_line);
    BK_ASSERT(scan->from <= scan->end);
    for (uint32_t place = scan->from; place < scan->end; place += 1) {
        for (uint32_t index = 0; index < scan->brackets->texts_count; index += 1) {
            if (!brackets_is_at(scan, &scan->brackets->texts[index], place, is_exact)) continue;
            *at = place;
            *found = &scan->brackets->texts[index];
            return true;
        }
    }
    return false;
}

// Goes to the next token of the line whose brackets are brackets: a plain one with
// `containsBalancedBrackets`, as the tokenizer of the bracket tree only looks in those. False at
// the end of the line.
static bool brackets_token_next(brackets_scan *scan) {
    BK_ASSERT(scan->has_line);
    BK_ASSERT(scan->tokens_count > 0);
    while (scan->from < scan->text.size) {
        const uint32_t index = bk_tokens_at(scan->tokens, scan->tokens_count, scan->from);
        const bk_token *token = &scan->tokens[index];
        const bool is_last = index + 1U == scan->tokens_count;
        uint32_t end = is_last ? scan->text.size : scan->tokens[index + 1U].start;
        if (end > scan->text.size) end = scan->text.size;
        BK_ASSERT(end > scan->from);
        if (token->kind == BK_CODE_PLAIN && token->has_brackets) {
            scan->end = end;
            return true;
        }
        scan->from = end;
    }
    return false;
}

// The next bracket of the text, as the tokenizer of the bracket tree finds it, or false at the end
// or when the tokens of a line are not ready.
static bool brackets_next(brackets_scan *scan, brackets_token *token) {
    BK_ASSERT(scan->brackets->texts_count > 0);
    BK_ASSERT(token != NULL);
    for (uint32_t step = 0; step <= scan->lines; step += 1) {
        if (!scan->has_line && !brackets_line(scan)) return false;
        // Each token goes on, or the line ends: `from` only grows.
        while (scan->from < scan->end || brackets_token_next(scan)) {
            uint32_t at = 0;
            const bk_bracket_text *found = NULL;
            bool is_exact = false;
            // A match with another case is no bracket, and the rest of the token has none.
            if (brackets_find(scan, &at, &found, &is_exact) && is_exact) {
                const uint32_t size = brackets_name(scan->brackets, found->name).size;
                *token = (brackets_token){.start = scan->line_start + at,
                    .end = scan->line_start + at + size,
                    .name = found->name,
                    .is_close = found->is_close};
                scan->from = at + size;
                return true;
            }
            scan->from = scan->end;
        }
        scan->has_line = false;
    }
    return false;
}

static brackets_scan brackets_scan_open(
    bk_brackets *brackets, const bk_reader *reader, bk_tokens_ask *ask) {
    BK_ASSERT(brackets->texts_count > 0);
    BK_ASSERT(reader != NULL);
    BK_ASSERT(ask != NULL);
    return (brackets_scan){
        .brackets = brackets,
        .reader = reader,
        .ask = ask,
        .line = 0,
        .lines = bk_line_count(reader),
        .has_line = false,
    };
}

// The open bracket of the stack that a closing one closes, from the top, or `BK_INDEX_NONE`.
static uint32_t brackets_closed(const bk_brackets *brackets, uint32_t depth, uint32_t close) {
    BK_ASSERT(depth <= BK_BRACKETS_DEPTH_MAX);
    BK_ASSERT(close != BK_NAME_NONE);
    for (uint32_t index = depth; index > 0; index -= 1) {
        if (brackets_is_pair(brackets, brackets->opens[index - 1U].name, close)) return index - 1U;
    }
    return BK_INDEX_NONE;
}

static bool brackets_has_text(const bk_brackets *brackets, uint32_t name, bool is_close) {
    BK_ASSERT(brackets->texts_count <= BK_BRACKETS_TEXTS_MAX);
    BK_ASSERT(name != BK_NAME_NONE);
    for (uint32_t index = 0; index < brackets->texts_count; index += 1) {
        const bk_bracket_text *text = &brackets->texts[index];
        if (text->name == name) return text->is_close == is_close;
    }
    return false;
}

// The pair of an open bracket of the stack ends at `end`: it is the answer if `place` is inside
// and it starts after the one found before.
static void brackets_consider(const bk_brackets *brackets, uint32_t index, uint64_t end,
    uint32_t close, uint64_t place, uint64_t *best) {
    BK_ASSERT(index < BK_BRACKETS_DEPTH_MAX);
    const bk_bracket_open *open = &brackets->opens[index];
    BK_ASSERT(open->start <= place);
    if (end < place || !brackets_is_pair(brackets, open->name, close)) return;
    if (*best == UINT64_MAX || open->start > *best) *best = open->start;
}

bool bk_brackets_open_of(bk_brackets *brackets, const bk_reader *reader, bk_tokens_ask *ask,
    uint32_t close, uint64_t place, uint64_t *open) {
    BK_ASSERT(open != NULL);
    BK_ASSERT(place <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    if (brackets->texts_count == 0 || !brackets_has_text(brackets, close, true)) return false;
    brackets_scan scan = brackets_scan_open(brackets, reader, ask);
    // Every bracket after the line of `place` starts after it, and its tokens may not be ready.
    const bk_tree_sums sums = bk_reader_place(reader, (bk_byte){(uint32_t)place});
    BK_ASSERT(sums.of[BK_SUM_BREAKS] < scan.lines);
    scan.lines = (uint32_t)sums.of[BK_SUM_BREAKS] + 1U;
    uint32_t depth = 0;
    uint64_t best = UINT64_MAX;
    brackets_token token;
    // The pairs that start after `place` do not have it inside, and the rest end at it or after.
    while (brackets_next(&scan, &token) && token.start <= place) {
        if (!token.is_close) {
            if (depth == BK_BRACKETS_DEPTH_MAX) continue;
            brackets->opens[depth] = (bk_bracket_open){.start = token.start, .name = token.name};
            depth += 1;
            continue;
        }
        const uint32_t closed = brackets_closed(brackets, depth, token.name);
        if (closed == BK_INDEX_NONE) continue;
        for (uint32_t index = depth - 1U; index > closed; index -= 1) {
            brackets_consider(brackets, index, token.start, close, place, &best);
        }
        brackets_consider(brackets, closed, token.end, close, place, &best);
        depth = closed;
    }
    if (ask->has_need) return false;
    for (uint32_t index = 0; index < depth; index += 1) {
        brackets_consider(brackets, index, UINT64_MAX, close, place, &best);
    }
    *open = best;
    return best != UINT64_MAX;
}

bool bk_brackets_unmatched_after(bk_brackets *brackets, const bk_reader *reader, bk_tokens_ask *ask,
    uint32_t open, uint64_t place) {
    BK_ASSERT(open != BK_NAME_NONE);
    BK_ASSERT(place <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    if (brackets->texts_count == 0 || !brackets_has_text(brackets, open, false)) return false;
    if (bk_reader_end(reader).of[BK_SUM_UNITS] > BK_BRACKETS_UNITS_MAX) return false;
    // Monaco waits until the tokens of the last line are right, and does not ask for them.
    if (!bk_tokens_ask_complete(ask)) return false;
    brackets_scan scan = brackets_scan_open(brackets, reader, ask);
    uint32_t depth = 0;
    brackets_token token;
    while (brackets_next(&scan, &token)) {
        if (!token.is_close) {
            if (depth == BK_BRACKETS_DEPTH_MAX) continue;
            brackets->opens[depth] = (bk_bracket_open){.start = token.start, .name = token.name};
            depth += 1;
            continue;
        }
        const uint32_t closed = brackets_closed(brackets, depth, token.name);
        if (closed != BK_INDEX_NONE) {
            depth = closed;
        } else if (token.start >= place && brackets_is_pair(brackets, open, token.name)) {
            return true;
        }
    }
    return false;
}
