#include "edit/brackets.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/bytes.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/brackets_kept.h"
#include "edit/tokens.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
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
    uint32_t kind;
} brackets_token;

// Where a reading of the text is.
typedef struct brackets_scan {
    bk_brackets *brackets;
    const bk_reader *reader;
    uint32_t line; // The next one to read.
    uint32_t lines;
    bk_name text; // Of the line being read.
    uint64_t line_start;
    bk_bracket_part part;    // Of the token being read: a bracket is inside one token.
    uint32_t token_language; // Of that token.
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
        .index = NULL,
        .rich = bk_arena_take(
            arena, sizeof(bk_bracket_text) * BK_BRACKETS_TEXTS_MAX, alignof(bk_bracket_text)),
        .rich_count = 0,
        .rich_language = BK_INDEX_NONE,
        .groups = bk_arena_take(arena, sizeof(uint32_t) * BK_BRACKETS_TEXTS_MAX, alignof(uint32_t)),
        .opens = bk_arena_take(
            arena, sizeof(bk_bracket_open) * BK_BRACKETS_DEPTH_MAX, alignof(bk_bracket_open)),
        .line = bk_arena_take(arena, line_bytes_max, 1),
        .line_bytes_max = line_bytes_max,
        .kept = {.language = BK_INDEX_NONE, .line_bytes_max = line_bytes_max},
    };
}

static bk_name brackets_name(const bk_brackets *brackets, uint32_t name) {
    BK_ASSERT(brackets->languages != NULL);
    BK_ASSERT(name != BK_NAME_NONE);
    return bk_names_at(&brackets->languages->names, name);
}

// The pairs of `brackets` that `RichEditBrackets` groups: the first half of `groups` has where each
// one is in the language, and the second half its group.
#define BRACKETS_RICH_PAIRS (BK_BRACKETS_TEXTS_MAX / 2U)

static const bk_pair *brackets_rich_pair(const bk_brackets *brackets, uint32_t index) {
    BK_ASSERT(index < BRACKETS_RICH_PAIRS);
    BK_ASSERT(brackets->rich_language < brackets->languages->count);
    return &brackets->languages->languages[brackets->rich_language].pairs[brackets->groups[index]];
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
        is_word = is_word && (text.text[at] == ' ' || bk_byte_is_word(text.text[at]));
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

void bk_brackets_language(bk_brackets *brackets, const bk_languages *languages, uint32_t language) {
    BK_ASSERT(languages != NULL || language == BK_INDEX_NONE);
    brackets->languages = languages;
    brackets->language = language;
    brackets->rich_count = 0;
    brackets->rich_language = BK_INDEX_NONE;
    bk_brackets_kept_language(&brackets->kept, languages, language);
    if (language != BK_INDEX_NONE) bk_brackets_rich_of(brackets, language);
}

void bk_brackets_rich_of(bk_brackets *brackets, uint32_t language) {
    BK_ASSERT(brackets->languages != NULL);
    BK_ASSERT(language < brackets->languages->count);
    if (brackets->rich_language == language) return;
    brackets->rich_count = 0;
    brackets->rich_language = language;
    brackets_rich(brackets, &brackets->languages->languages[language]);
}

void bk_brackets_index_set(bk_brackets *brackets, const bk_brackets_index *index) {
    BK_ASSERT(brackets->line_bytes_max > 0);
    BK_ASSERT(index == NULL || index->open_of != NULL);
    brackets->index = index;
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
    scan->part = (bk_bracket_part){.line = scan->brackets->line, .from = 0, .end = 0};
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

// Goes to the next token of the line whose brackets are brackets: a plain one with
// `containsBalancedBrackets`, as the tokenizer of the bracket tree only looks in those. False at
// the end of the line.
static bool brackets_token_next(brackets_scan *scan) {
    BK_ASSERT(scan->has_line);
    BK_ASSERT(scan->tokens_count > 0);
    bk_bracket_part *part = &scan->part;
    while (part->from < scan->text.size) {
        const uint32_t index = bk_tokens_at(scan->tokens, scan->tokens_count, part->from);
        const bk_token *token = &scan->tokens[index];
        const bool is_last = index + 1U == scan->tokens_count;
        uint32_t end = is_last ? scan->text.size : scan->tokens[index + 1U].start;
        if (end > scan->text.size) end = scan->text.size;
        BK_ASSERT(end > part->from);
        const uint32_t language = bk_token_language(token, scan->brackets->language);
        const bool is_code = token->kind == BK_CODE_PLAIN && token->has_brackets;
        if (is_code && language != BK_INDEX_NONE) {
            part->end = end;
            scan->token_language = language;
            return true;
        }
        part->from = end;
    }
    return false;
}

// The next bracket of the text, as the tokenizer of the bracket tree finds it, or false at the end
// or when the tokens of a line are not ready.
static bool brackets_next(brackets_scan *scan, brackets_token *token) {
    BK_ASSERT(scan->brackets->languages != NULL);
    BK_ASSERT(token != NULL);
    const bk_languages *languages = scan->brackets->languages;
    for (uint32_t step = 0; step <= scan->lines; step += 1) {
        if (!scan->has_line && !brackets_line(scan)) return false;
        // Each token goes on, or the line ends: `from` only grows.
        while (scan->part.from < scan->part.end || brackets_token_next(scan)) {
            uint32_t at = 0;
            const uint32_t kind = bk_bracket_next(
                languages, scan->token_language, &scan->part, &at);
            if (kind == BK_BRACKET_NONE) continue;
            token->start = scan->line_start + at;
            token->end = token->start + bk_bracket_kind_at(languages, kind)->size;
            token->kind = kind;
            return true;
        }
        scan->has_line = false;
    }
    return false;
}

static brackets_scan brackets_scan_open(
    bk_brackets *brackets, const bk_reader *reader, bk_tokens_ask *ask) {
    BK_ASSERT(brackets->language != BK_INDEX_NONE);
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

static const bk_bracket_kind *brackets_kind(const bk_brackets *brackets, uint32_t kind) {
    BK_ASSERT(brackets->languages != NULL);
    BK_ASSERT(kind != BK_BRACKET_NONE);
    return bk_bracket_kind_at(brackets->languages, kind);
}

// The open bracket of the stack that a closing one closes, from the top, or `BK_INDEX_NONE`.
static uint32_t brackets_closed(const bk_brackets *brackets, uint32_t depth, uint32_t close) {
    BK_ASSERT(depth <= BK_BRACKETS_DEPTH_MAX);
    const bk_bracket_kind *closes = brackets_kind(brackets, close);
    BK_ASSERT(closes->is_close);
    for (uint32_t index = depth; index > 0; index -= 1) {
        if (bk_bracket_closes(closes, brackets_kind(brackets, brackets->opens[index - 1U].kind))) {
            return index - 1U;
        }
    }
    return BK_INDEX_NONE;
}

// Whether the tokens of a line are ready. If they are not, the need is the first line up to it that
// has none, because the question reads all of them.
static bool brackets_line_ready(bk_tokens_ask *ask, uint32_t line) {
    BK_ASSERT(ask->tokens != NULL);
    BK_ASSERT(!ask->is_without_tokens);
    const bk_token *tokens = NULL;
    uint32_t count = 0;
    const bool is_given = ask->tokens->source == BK_TOKENS_GIVEN;
    if (is_given && !bk_tokens_line(ask->tokens, ask->document->version, line, &tokens, &count)) {
        for (uint32_t before = 0; before < line; before += 1) {
            if (!bk_tokens_ask_ready(ask, before)) return false;
        }
    }
    return bk_tokens_ask_ready(ask, line);
}

// The kind of a text in the language at a place, `getLanguageIdAtPosition`, or `BK_BRACKET_NONE`
// if it is not a bracket that opens or that closes, as asked. Also when the tokens are not ready:
// then the ask has the need.
static uint32_t brackets_kind_at(const bk_brackets *brackets, bk_tokens_ask *ask,
    const bk_tree_sums *place, uint32_t name, bool is_close) {
    BK_ASSERT(name != BK_NAME_NONE);
    if (brackets->language == BK_INDEX_NONE) return BK_BRACKET_NONE;
    const bk_reader reader = bk_document_reader(ask->document);
    const uint32_t line = place->of[BK_SUM_BREAKS];
    const uint32_t start = bk_line_start(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    BK_ASSERT(start <= place->of[BK_SUM_BYTES]);
    const bk_token *tokens = bk_tokens_plain();
    uint32_t count = 1;
    if (!ask->is_without_tokens && !brackets_line_ready(ask, line)) return BK_BRACKET_NONE;
    if (!bk_tokens_ask_line(ask, line, &tokens, &count)) {
        BK_ASSERT(ask->is_without_tokens);
        tokens = bk_tokens_plain();
        count = 1;
    }
    const uint32_t token = bk_tokens_at(tokens, count, place->of[BK_SUM_BYTES] - start);
    const uint32_t language = bk_token_language(&tokens[token], brackets->language);
    if (language == BK_INDEX_NONE) return BK_BRACKET_NONE;
    const uint32_t kind = bk_bracket_kind_of(brackets->languages, language, name);
    if (kind == BK_BRACKET_NONE) return BK_BRACKET_NONE;
    return brackets_kind(brackets, kind)->is_close == is_close ? kind : BK_BRACKET_NONE;
}

// The pair of an open bracket of the stack ends at `end`: it is the answer if `place` is inside
// and it starts after the one found before.
static void brackets_consider(const bk_brackets *brackets, uint32_t index, uint64_t end,
    const bk_brackets_question *question, uint64_t *best) {
    BK_ASSERT(index < BK_BRACKETS_DEPTH_MAX);
    const bk_bracket_open *open = &brackets->opens[index];
    BK_ASSERT(open->start <= question->place);
    if (end < question->place) return;
    const bk_bracket_kind *close = brackets_kind(brackets, question->kind);
    if (!bk_bracket_closes(close, brackets_kind(brackets, open->kind))) return;
    if (*best == UINT64_MAX || open->start > *best) *best = open->start;
}

// A bracket that opens goes on the stack, unless it is too deep.
static void brackets_push(bk_brackets *brackets, const brackets_token *token, uint32_t *depth) {
    BK_ASSERT(!brackets_kind(brackets, token->kind)->is_close);
    BK_ASSERT(*depth <= BK_BRACKETS_DEPTH_MAX);
    if (*depth == BK_BRACKETS_DEPTH_MAX) return;
    brackets->opens[*depth] = (bk_bracket_open){.start = token->start, .kind = token->kind};
    *depth += 1;
}

static bool brackets_read_open_of(bk_brackets *brackets, bk_tokens_ask *ask,
    const bk_brackets_question *question, uint32_t lines, uint64_t *open) {
    brackets_scan scan = brackets_scan_open(brackets, question->reader, ask);
    BK_ASSERT(lines <= scan.lines);
    BK_ASSERT(lines > 0);
    // Every bracket after the line of `place` starts after it, and its tokens may not be ready.
    scan.lines = lines;
    uint32_t depth = 0;
    uint64_t best = UINT64_MAX;
    brackets_token token;
    // The pairs that start after `place` do not have it inside, and the rest end at it or after.
    while (brackets_next(&scan, &token) && token.start <= question->place) {
        if (!brackets_kind(brackets, token.kind)->is_close) {
            brackets_push(brackets, &token, &depth);
            continue;
        }
        const uint32_t closed = brackets_closed(brackets, depth, token.kind);
        if (closed == BK_INDEX_NONE) continue;
        for (uint32_t index = depth - 1U; index > closed; index -= 1) {
            brackets_consider(brackets, index, token.start, question, &best);
        }
        brackets_consider(brackets, closed, token.end, question, &best);
        depth = closed;
    }
    if (ask->has_need) return false;
    for (uint32_t index = 0; index < depth; index += 1) {
        brackets_consider(brackets, index, UINT64_MAX, question, &best);
    }
    *open = best;
    return best != UINT64_MAX;
}

bool bk_brackets_open_of(bk_brackets *brackets, const bk_reader *reader, bk_tokens_ask *ask,
    uint32_t close, uint64_t place, uint64_t *open) {
    BK_ASSERT(open != NULL);
    BK_ASSERT(place <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    const bk_tree_sums sums = bk_reader_place(reader, (bk_byte){(uint32_t)place});
    const uint32_t kind = brackets_kind_at(brackets, ask, &sums, close, true);
    if (kind == BK_BRACKET_NONE) return false;
    const bk_brackets_question question = {
        .reader = reader, .tokens = ask->tokens, .kind = kind, .place = place};
    const bk_brackets_index *index = brackets->index;
    if (index != NULL) {
        const bk_brackets_answer answer = index->open_of(index->context, &question, open);
        if (answer != BK_BRACKETS_UNKNOWN) return answer == BK_BRACKETS_YES;
    }
    return brackets_read_open_of(brackets, ask, &question, sums.of[BK_SUM_BREAKS] + 1U, open);
}

// All of the text: the next cursor is at another place. `deepest` is how deep the stack was.
static bk_brackets_last brackets_read_unmatched(bk_brackets *brackets, bk_tokens_ask *ask,
    const bk_brackets_question *question, uint32_t *deepest) {
    BK_ASSERT(question->kind != BK_BRACKET_NONE);
    const bk_bracket_kind *open = brackets_kind(brackets, question->kind);
    BK_ASSERT(!open->is_close);
    brackets_scan scan = brackets_scan_open(brackets, question->reader, ask);
    bk_brackets_last last = {.kind = question->kind, .is_known = true};
    uint32_t depth = 0;
    *deepest = 0;
    brackets_token token;
    while (brackets_next(&scan, &token)) {
        const bk_bracket_kind *kind = brackets_kind(brackets, token.kind);
        if (!kind->is_close) {
            brackets_push(brackets, &token, &depth);
            if (depth > *deepest) *deepest = depth;
            continue;
        }
        const uint32_t closed = brackets_closed(brackets, depth, token.kind);
        if (closed != BK_INDEX_NONE) {
            depth = closed;
        } else if (bk_bracket_closes(kind, open)) {
            last.start = token.start;
            last.is_there = true;
        }
    }
    last.is_known = !ask->has_need;
    return last;
}

bool bk_brackets_unmatched_after(bk_brackets *brackets, const bk_reader *reader, bk_tokens_ask *ask,
    uint32_t open, uint64_t place, bk_brackets_last *last) {
    BK_ASSERT(last != NULL);
    BK_ASSERT(open != BK_NAME_NONE);
    BK_ASSERT(place <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    if (bk_reader_end(reader).of[BK_SUM_UNITS] > BK_BRACKETS_UNITS_MAX) return false;
    // Monaco waits until the tokens of the last line are right, and does not ask for them.
    if (!bk_tokens_ask_complete(ask)) return false;
    const bk_tree_sums sums = bk_reader_place(reader, (bk_byte){(uint32_t)place});
    const uint32_t kind = brackets_kind_at(brackets, ask, &sums, open, false);
    if (kind == BK_BRACKET_NONE) return false;
    const bk_brackets_question question = {
        .reader = reader, .tokens = ask->tokens, .kind = kind, .place = place};
    const bk_brackets_index *index = brackets->index;
    if (index != NULL) {
        const bk_brackets_answer answer = index->unmatched_after(index->context, &question);
        if (answer != BK_BRACKETS_UNKNOWN) return answer == BK_BRACKETS_YES;
    }
    if (!last->is_known || last->kind != kind) {
        // With colours, any edit may turn what is far from it into a comment.
        const bool is_kept = ask->tokens->source == BK_TOKENS_NONE;
        *last = is_kept ? bk_brackets_kept_find(&brackets->kept, reader, kind)
                        : (bk_brackets_last){.is_known = false};
        if (!last->is_known) {
            uint32_t deepest = 0;
            *last = brackets_read_unmatched(brackets, ask, &question, &deepest);
            if (is_kept) bk_brackets_kept_add(&brackets->kept, last, deepest);
        }
    }
    return last->is_there && last->start >= place;
}
