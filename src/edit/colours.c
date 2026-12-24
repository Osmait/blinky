#include "edit/colours.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/units.h"
#include "blinky.h"
#include "edit/tokens.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "rules/lexer_line.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_colours bk_colours_create(
    bk_arena *arena, const bk_languages *languages, const bk_colours_limits *limits) {
    BK_ASSERT(limits->lines_max >= 2U);
    BK_ASSERT(limits->tokens_max > 0);
    const bk_lexer_limits lexer_limits = bk_lexer_limits_usual();
    const uint64_t tokens_max = limits->tokens_max;
    bk_colours colours = {
        .lexer = bk_lexer_create(arena, languages, &lexer_limits),
        .listener = NULL,
        .limits = *limits,
        .document = NULL,
        .language = BK_INDEX_NONE,
        .states = bk_arena_take(
            arena, (uint64_t)limits->lines_max * sizeof(uint32_t), alignof(uint32_t)),
        .line = bk_arena_take(arena, BK_LINE_BYTES_MAX, 1),
        .raw = bk_arena_take(arena, tokens_max * sizeof(blk_token), alignof(blk_token)),
        .tokens = bk_arena_take(arena, tokens_max * sizeof(bk_token), alignof(bk_token)),
    };
    return colours;
}

bk_colours_limits bk_colours_limits_usual(uint64_t text_bytes) {
    const uint64_t lines = (text_bytes / 8U) + 1000U;
    BK_ASSERT(lines >= 1000U);
    BK_ASSERT(BK_COLOURS_TOKENS_USUAL > 0);
    return (bk_colours_limits){
        .lines_max = lines > UINT32_MAX / 2U ? UINT32_MAX / 2U : (uint32_t)lines,
        .tokens_max = BK_COLOURS_TOKENS_USUAL,
        .command_lines = BK_COLOURS_COMMAND_LINES_USUAL,
    };
}

// The states that the text has: one for each line and the one after it, as far as there is room.
static uint32_t colours_states(const bk_colours *colours, uint32_t lines_count) {
    BK_ASSERT(lines_count > 0);
    BK_ASSERT(colours->limits.lines_max >= 2U);
    const uint64_t wanted = (uint64_t)lines_count + 1U;
    const uint64_t max = colours->limits.lines_max;
    return (uint32_t)(wanted < max ? wanted : max);
}

void bk_colours_open(bk_colours *colours, const bk_document *document, uint32_t language) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(language == BK_INDEX_NONE || language < colours->lexer.languages->count);
    bk_lexer_clear(&colours->lexer);
    const bk_reader reader = bk_document_reader(document);
    colours->document = document;
    colours->version = document->version;
    colours->language = language;
    colours->lines_count = bk_line_count(&reader);
    colours->known = 0;
    colours->kept_from = 0;
    colours->kept_to = 0;
    colours->epoch += 1; // Also without a language: what was seen had other colours.
    if (language == BK_INDEX_NONE) return;
    const uint32_t start = bk_lexer_start(&colours->lexer, language);
    BK_ASSERT(start != BK_LEXER_NONE); // A lexer that was cleared has room for it.
    colours->states[0] = start;
    colours->known = 1;
}

void bk_colours_listen(bk_colours *colours, const bk_colours_listener *listener) {
    BK_ASSERT(listener == NULL || listener->line != NULL);
    BK_ASSERT(listener == NULL || listener->context != NULL);
    colours->listener = listener;
}

// Following the document
// ---------------------------------------------------------------------------

// The states from `from` move to `to`, as far as there is room. The others stay as they were.
static void colours_move(bk_colours *colours, uint32_t from, uint32_t to, uint32_t end) {
    BK_ASSERT(from <= end);
    BK_ASSERT(end <= colours->limits.lines_max);
    const uint32_t max = colours->limits.lines_max;
    uint32_t count = end - from;
    if (to == from || to >= max) return; // Most keys do not change how many lines there are.
    if (count > max - to) count = max - to;
    uint32_t *states = colours->states;
    if (to < from) {
        for (uint32_t index = 0; index < count; index += 1)
            states[to + index] = states[from + index];
    } else {
        for (uint32_t index = count; index > 0; index -= 1) {
            states[to + index - 1U] = states[from + index - 1U];
        }
    }
}

// One change: lines `start` to `end_old` became `start` to `end_new`.
static void colours_change(
    bk_colours *colours, uint32_t start, uint32_t end_old, uint32_t end_new) {
    BK_ASSERT(start <= end_old);
    BK_ASSERT(start <= end_new);
    BK_ASSERT(end_old < colours->lines_count);
    const uint32_t lines = colours->lines_count - (end_old - start) + (end_new - start);
    const uint32_t old_states = colours_states(colours, colours->lines_count);
    const uint32_t new_states = colours_states(colours, lines);
    // The old states after the change that may still be right.
    const uint32_t from = end_old + 1U;
    uint32_t to = from;
    if (from < colours->known) {
        to = colours->known;
    } else if (colours->kept_from <= from && from < colours->kept_to) {
        to = colours->kept_to;
    }
    if (from < old_states) colours_move(colours, from, end_new + 1U, old_states);
    if (colours->known > start + 1U) colours->known = start + 1U;
    if (colours->known > new_states) colours->known = new_states;
    const uint64_t kept_to = (uint64_t)to - from + end_new + 1U;
    colours->kept_from = end_new + 1U;
    colours->kept_to = kept_to < new_states ? (uint32_t)kept_to : new_states;
    if (colours->kept_from >= colours->kept_to) {
        colours->kept_from = 0;
        colours->kept_to = 0;
    }
    colours->lines_count = lines;
}

void bk_colours_follow(bk_colours *colours) {
    const bk_document *document = colours->document;
    BK_ASSERT(document != NULL);
    BK_ASSERT(colours->version <= document->version);
    if (colours->version == document->version) return;
    const bk_reader reader = bk_document_reader(document);
    const bool is_next = document->version == colours->version + 1U;
    if (is_next) {
        for (uint32_t index = document->changes_first; index < document->changes_count;
            index += 1) {
            const bk_change *change = &document->changes[index];
            colours_change(colours, change->start.of[BK_SUM_BREAKS],
                change->end_old.of[BK_SUM_BREAKS], change->end_new.of[BK_SUM_BREAKS]);
        }
    } else {
        colours->known = colours->known < 1U ? colours->known : 1U;
        colours->kept_from = 0;
        colours->kept_to = 0;
    }
    colours->lines_count = bk_line_count(&reader);
    colours->version = document->version;
    BK_ASSERT(colours->known <= colours_states(colours, colours->lines_count));
}

// Colouring --------------------------------------------------------------------------------------

// The states that lines still use, so that the lexer may forget the others.
static void colours_room(bk_colours *colours) {
    BK_ASSERT(colours->known <= colours->limits.lines_max);
    BK_ASSERT(colours->kept_to <= colours->limits.lines_max);
    colours->epoch += 1;
    bk_lexer_keep_open(&colours->lexer);
    for (uint32_t line = 0; line < colours->known; line += 1) {
        bk_lexer_keep_state(&colours->lexer, colours->states[line]);
    }
    for (uint32_t line = colours->kept_from; line < colours->kept_to; line += 1) {
        bk_lexer_keep_state(&colours->lexer, colours->states[line]);
    }
    bk_lexer_keep_close(&colours->lexer);
}

// A text from a state: the state after it, and its tokens in `raw`. With no room for a new state,
// once the lexer forgot what no line uses, it has no colours and the state goes over it.
static bk_line_colours colours_text(bk_colours *colours, uint32_t state, bk_line_text text) {
    bk_lexer *lexer = &colours->lexer;
    BK_ASSERT(state < lexer->lines_table.count_top);
    const uint32_t language = lexer->stacks[lexer->lines[state].stack].language;
    bk_line_colours made = {.tokens = colours->raw, .tokens_max = colours->limits.tokens_max};
    bk_lexer_colour(lexer, language, state, &text, &made);
    if (made.outcome == BK_LINE_FULL) {
        colours_room(colours);
        bk_lexer_colour(lexer, language, state, &text, &made);
    }
    BK_ASSERT(made.tokens_count <= colours->limits.tokens_max);
    return made;
}

// A line of the text, from the state before it.
static bk_line_colours colours_of(bk_colours *colours, uint32_t line) {
    BK_ASSERT(line < colours->known || line >= colours->kept_from);
    BK_ASSERT(line < colours->known || line < colours->kept_to);
    BK_ASSERT(line < colours->lines_count);
    const bk_reader reader = bk_document_reader(colours->document);
    const uint32_t start = bk_line_start(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    const uint32_t end = bk_line_end(&reader, (bk_line){line}).of[BK_SUM_BYTES];
    BK_ASSERT(start <= end);
    bk_line_text text = {.text = colours->line, .size_bytes = BK_LINE_BYTES_MAX + 1U};
    text.has_newline = true;
    if (end - start <= BK_LINE_BYTES_MAX) {
        text.size_bytes = end - start;
        const uint64_t copied = bk_reader_copy(
            &reader, (bk_byte){start}, colours->line, end - start);
        BK_ASSERT(copied == end - start);
    }
    return colours_text(colours, colours->states[line], text);
}

// Whether `\w` of JavaScript has a byte.
static bool colours_is_word_byte(uint8_t byte) {
    const bool is_letter = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z');
    return is_letter || (byte >= '0' && byte <= '9') || byte == '_';
}

// `toStandardTokenType`: the first of `comment`, `string`, `regex` or `regexp` that is a whole word
// of the name of a type.
static uint32_t colours_kind(bk_name type) {
    static const char words[4][8] = {"comment", "string", "regex", "regexp"};
    static const uint32_t kinds[4] = {
        BK_CODE_COMMENT, BK_CODE_STRING, BK_CODE_REGEX, BK_CODE_REGEX};
    for (uint32_t at = 0; at < type.size; at += 1) {
        if (at > 0 && colours_is_word_byte(type.text[at - 1U])) continue;
        for (uint32_t index = 0; index < 4U; index += 1) {
            const char *word = words[index];
            uint32_t size = 0;
            while (word[size] != '\0' && at + size < type.size &&
                   type.text[at + size] == (uint8_t)word[size]) {
                size += 1U;
            }
            if (word[size] != '\0') continue;
            if (at + size < type.size && colours_is_word_byte(type.text[at + size])) continue;
            return kinds[index];
        }
    }
    return BK_CODE_PLAIN;
}

// The tokens of the lexer as a command reads them: at least one. Monarch gives every token the bit
// of balanced brackets.
static uint32_t colours_tokens(bk_colours *colours, const bk_line_colours *made) {
    BK_ASSERT(made->tokens == colours->raw);
    BK_ASSERT(made->tokens_count <= colours->limits.tokens_max);
    const uint32_t count = made->tokens_count;
    const uint32_t languages = colours->lexer.languages->count;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_token *raw = &colours->raw[index];
        colours->tokens[index] = (bk_token){
            .start = index == 0 ? 0 : raw->start,
            .language = raw->language < languages ? raw->language : BK_INDEX_NONE,
            .kind = colours_kind(bk_lexer_name(&colours->lexer, raw->type)),
            .type = raw->type,
            .has_brackets = true,
        };
    }
    if (count > 0) return count;
    colours->tokens[0] = (bk_token){.start = 0,
        .language = colours->language,
        .kind = BK_CODE_PLAIN,
        .type = BK_INDEX_NONE,
        .has_brackets = true};
    return 1;
}

// Colours the line after the right states: a range of old states that starts with the same state is
// right again, as in Monaco.
static void colours_next(bk_colours *colours) {
    const uint32_t known = colours->known;
    BK_ASSERT(known > 0);
    BK_ASSERT(known < colours_states(colours, colours->lines_count));
    const bk_line_colours made = colours_of(colours, known - 1U);
    const uint32_t after = made.state;
    if (colours->listener != NULL) {
        const uint32_t count = colours_tokens(colours, &made);
        colours->listener->line(colours->listener->context, known - 1U, colours->tokens, count);
    }
    const bool is_kept = colours->kept_from == known && known < colours->kept_to;
    if (is_kept && colours->states[known] == after) {
        colours->known = colours->kept_to;
        colours->kept_from = 0;
        colours->kept_to = 0;
        return;
    }
    colours->states[known] = after;
    colours->known = known + 1U;
    if (!is_kept) return;
    colours->kept_from = known + 1U;
    if (colours->kept_from >= colours->kept_to) {
        colours->kept_from = 0;
        colours->kept_to = 0;
    }
}

bool bk_colours_is_complete(const bk_colours *colours) {
    BK_ASSERT(colours->document != NULL);
    BK_ASSERT(colours->version == colours->document->version);
    if (colours->language == BK_INDEX_NONE) return true;
    return colours->known == colours_states(colours, colours->lines_count);
}

bool bk_colours_run(bk_colours *colours, uint32_t *lines) {
    BK_ASSERT(colours->document != NULL);
    BK_ASSERT(lines != NULL);
    bk_colours_follow(colours);
    while (!bk_colours_is_complete(colours) && *lines > 0) {
        colours_next(colours);
        *lines -= 1U;
    }
    return bk_colours_is_complete(colours);
}

// Up to the state before a line, with `*lines` lines at most. False if they are not enough.
static bool colours_up_to(bk_colours *colours, uint32_t line, uint32_t *lines) {
    BK_ASSERT(line < colours->lines_count);
    BK_ASSERT(line + 1U < colours->limits.lines_max);
    while (colours->known <= line) {
        if (*lines == 0) return false;
        colours_next(colours);
        *lines -= 1U;
    }
    return true;
}

// A line that is not coloured: one plain token, as Monaco's default tokens.
static const bk_token colours_plain = {.start = 0,
    .language = BK_INDEX_NONE,
    .kind = BK_CODE_PLAIN,
    .type = BK_INDEX_NONE,
    .has_brackets = true};

static bool colours_is_plain(const bk_colours *colours, uint32_t line) {
    BK_ASSERT(colours->document != NULL);
    BK_ASSERT(line < colours->lines_count);
    return colours->language == BK_INDEX_NONE || line + 1U >= colours->limits.lines_max;
}

bk_colours_sure bk_colours_state(bk_colours *colours, uint32_t line, uint32_t *state) {
    BK_ASSERT(state != NULL);
    bk_colours_follow(colours);
    *state = 0;
    // These lines are plain, and always the same.
    if (colours_is_plain(colours, line)) return BK_COLOURS_RIGHT;
    const bool is_kept = line >= colours->kept_from && line < colours->kept_to;
    if (line >= colours->known && !is_kept) return BK_COLOURS_UNKNOWN;
    *state = colours->states[line];
    return line < colours->known ? BK_COLOURS_RIGHT : BK_COLOURS_OLD;
}

bool bk_colours_line(
    bk_colours *colours, uint32_t line, uint32_t *lines, const bk_token **first, uint32_t *count) {
    BK_ASSERT(first != NULL);
    BK_ASSERT(count != NULL);
    BK_ASSERT(lines != NULL);
    bk_colours_follow(colours);
    if (colours_is_plain(colours, line)) {
        *first = &colours_plain;
        *count = 1;
        return true;
    }
    if (!colours_up_to(colours, line, lines)) return false;
    const bk_line_colours made = colours_of(colours, line);
    *count = colours_tokens(colours, &made);
    *first = colours->tokens;
    return true;
}

bool bk_colours_show(
    bk_colours *colours, uint32_t line, uint32_t *lines, const bk_token **first, uint32_t *count) {
    if (bk_colours_line(colours, line, lines, first, count)) return true;
    uint32_t state = 0;
    BK_ASSERT(*lines == 0);
    if (bk_colours_state(colours, line, &state) == BK_COLOURS_UNKNOWN) return false;
    const bk_line_colours made = colours_of(colours, line);
    *count = colours_tokens(colours, &made);
    *first = colours->tokens;
    BK_ASSERT(*count > 0);
    return true;
}

// A letter as UTF-8: how many bytes.
static uint32_t colours_letter(uint32_t point, uint8_t *to) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(point < 0xD800U || point > 0xDFFFU);
    if (point < 0x80U) {
        to[0] = (uint8_t)point;
        return 1;
    }
    if (point < 0x800U) {
        to[0] = (uint8_t)(0xC0U | (point >> 6U));
        to[1] = (uint8_t)(0x80U | (point & 0x3FU));
        return 2;
    }
    if (point < 0x10000U) {
        to[0] = (uint8_t)(0xE0U | (point >> 12U));
        to[1] = (uint8_t)(0x80U | ((point >> 6U) & 0x3FU));
        to[2] = (uint8_t)(0x80U | (point & 0x3FU));
        return 3;
    }
    to[0] = (uint8_t)(0xF0U | (point >> 18U));
    to[1] = (uint8_t)(0x80U | ((point >> 12U) & 0x3FU));
    to[2] = (uint8_t)(0x80U | ((point >> 6U) & 0x3FU));
    to[3] = (uint8_t)(0x80U | (point & 0x3FU));
    return 4;
}

bool bk_colours_inserting(
    bk_colours *colours, const bk_tokens_need *need, uint32_t *lines, uint32_t *kind) {
    BK_ASSERT(need->letter != 0);
    BK_ASSERT(kind != NULL);
    bk_colours_follow(colours);
    BK_ASSERT(need->line < colours->lines_count);
    *kind = BK_CODE_PLAIN;
    if (colours->language == BK_INDEX_NONE || need->line + 1U >= colours->limits.lines_max) {
        return true;
    }
    if (!colours_up_to(colours, need->line, lines)) return false;
    const bk_reader reader = bk_document_reader(colours->document);
    const uint32_t start = bk_line_start(&reader, (bk_line){need->line}).of[BK_SUM_BYTES];
    const uint32_t end = bk_line_end(&reader, (bk_line){need->line}).of[BK_SUM_BYTES];
    BK_ASSERT(need->column <= end - start);
    // A line that is too long has no colours.
    if (end - start + 4U > BK_LINE_BYTES_MAX) return true;
    uint8_t *line = colours->line;
    const uint64_t before = bk_reader_copy(&reader, (bk_byte){start}, line, need->column);
    BK_ASSERT(before == need->column);
    const uint32_t letter = colours_letter(need->letter, &line[need->column]);
    const uint64_t rest = end - start - need->column;
    const uint64_t after = bk_reader_copy(
        &reader, (bk_byte){start + need->column}, &line[need->column + letter], rest);
    BK_ASSERT(after == rest);
    const bk_line_text text = {
        .text = line, .size_bytes = (uint32_t)(end - start) + letter, .has_newline = true};
    const bk_line_colours made = colours_text(colours, colours->states[need->line], text);
    const uint32_t count = colours_tokens(colours, &made);
    *kind = colours->tokens[bk_tokens_at(colours->tokens, count, need->column)].kind;
    return true;
}
