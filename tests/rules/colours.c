#include "rules/colours.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/utf8.h"
#include "blinky_grammars.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "rules/lexer_cut.h"
#include "rules/lexer_line.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define GRAMMARS_MAX 128U

bk_languages *colours_languages(app_memory *memory) {
    const blk_grammar *all[GRAMMARS_MAX];
    const uint32_t count = blk_grammars_all(all, GRAMMARS_MAX);
    TEST_CHECK(count <= GRAMMARS_MAX);
    const blk_allocator allocator = app_allocator(memory);
    bk_languages *languages = NULL;
    TEST_CHECK(bk_languages_create(&allocator, all, count, &languages) == BK_OK);
    return languages;
}

uint32_t colours_language(const bk_languages *languages, const char *name) {
    const bk_name wanted = {.text = (const uint8_t *)name, .size = (uint32_t)strlen(name)};
    for (uint32_t index = 0; index < languages->count; index += 1) {
        const bk_name each = bk_names_at(&languages->names, languages->languages[index].name);
        if (each.size != wanted.size || memcmp(each.text, name, each.size) != 0) continue;
        return index;
    }
    TEST_CHECK(0);
    return 0;
}

void colours_lexer(
    const bk_languages *languages, const bk_lexer_limits *limits, uint32_t place, bk_lexer *lexer) {
    static struct {
        void *memory; // Of the one before.
        uint64_t size;
    } places[COLOURS_LEXERS];
    TEST_CHECK(place < COLOURS_LEXERS);
    if (places[place].memory != NULL) bk_memory_allow(places[place].memory, places[place].size);
    free(places[place].memory);
    bk_arena arena = bk_arena_measure();
    (void)bk_lexer_create(&arena, languages, limits);
    const uint64_t size = arena.used_bytes;
    places[place].size = size;
    places[place].memory = aligned_alloc(64, (size_t)((size + 63U) / 64U * 64U));
    TEST_CHECK(places[place].memory != NULL);
    arena = bk_arena_open(places[place].memory, size);
    *lexer = bk_lexer_create(&arena, languages, limits);
    TEST_CHECK(arena.used_bytes == size);
    bk_lexer_clear(lexer);
}

void colours_columns_check(
    bk_lexer *lexer, uint32_t state, const bk_line_text *line, const bk_line_colours *whole) {
    static bk_lexer_places places;
    const uint32_t size = line->size_bytes;
    if (whole->outcome != BK_LINE_GOOD || whole->is_cut || size == 0) return;
    static uint8_t other[4096];
    if (size > sizeof(other) - 8U) return;
    for (uint32_t turn = 0; turn < 3; turn += 1) {
        bk_lexer_places_open(&places, size);
        for (uint32_t step = 0; step < size && step < 200; step += 1) {
            uint32_t column = turn == 0 ? step : size - 1U - step;
            if (turn == 2) column = (step * 7919U) % size;
            if (bk_utf8_is_tail(line->text[column])) continue;
            uint32_t token = 0;
            while (token + 1U < whole->tokens_count && whole->tokens[token + 1U].start <= column) {
                token += 1;
            }
            uint32_t type = 0;
            const bk_line_outcome outcome = bk_lexer_type_at(
                lexer, state, line, column, &places, &type);
            if (outcome == BK_LINE_FULL) return;
            TEST_CHECK(outcome == BK_LINE_GOOD);
            TEST_CHECK(type == whole->tokens[token].type);
            // Another text there, as with a letter more. What it leaves has to hold for the others.
            memcpy(other, line->text, column);
            other[column] = '"';
            other[column + 1U] = 'x';
            const bk_line_text changed = {
                .text = other, .size_bytes = column + 2U, .has_newline = line->has_newline};
            (void)bk_lexer_type_at(lexer, state, &changed, column, &places, &type);
        }
    }
}

#define CUT_BYTES_MAX 4096U

// What each letter of a line is, and the state after it. False if it has no colours.
typedef struct cut_line {
    bk_code_kind kinds[CUT_BYTES_MAX];
    uint32_t languages[CUT_BYTES_MAX];
    uint32_t state;
} cut_line;

static bool cut_line_read(bk_lexer *lexer, uint32_t state, const bk_line_text *line, cut_line *to) {
    static blk_token tokens[CUT_BYTES_MAX];
    bk_line_colours colours = {.tokens = tokens, .tokens_max = CUT_BYTES_MAX};
    const uint32_t stack = lexer->lines[state].stack;
    bk_lexer_colour(lexer, lexer->stacks[stack].language, state, line, &colours);
    if (colours.outcome != BK_LINE_GOOD) return false;
    TEST_CHECK(!colours.is_cut);
    to->state = colours.state;
    for (uint32_t index = 0; index < colours.tokens_count; index += 1) {
        const uint32_t end = index + 1U < colours.tokens_count ? tokens[index + 1U].start
                                                               : line->size_bytes;
        const bk_code_kind kind = bk_code_kind_of(bk_lexer_name(lexer, tokens[index].type));
        for (uint32_t at = tokens[index].start; at < end; at += 1) {
            to->kinds[at] = kind;
            to->languages[at] = tokens[index].language;
        }
    }
    return true;
}

uint32_t colours_cuts_check(
    bk_lexer *lexer, uint32_t state, const bk_line_text *line, test_random *random) {
    static uint8_t text[CUT_BYTES_MAX];
    static blk_token room[CUT_BYTES_MAX];
    static bk_lexer_marks marks;
    static cut_line old;
    static cut_line now;
    uint32_t kept = 0;
    if (line->size_bytes == 0 || line->size_bytes > CUT_BYTES_MAX) return 0;
    memcpy(text, line->text, line->size_bytes);
    bk_line_text whole = {.text = text, .size_bytes = line->size_bytes, .has_newline = true};
    bk_lexer_line_cut cut = {.text = text,
        .size_bytes = line->size_bytes,
        .state = state,
        .tokens = room,
        .tokens_max = CUT_BYTES_MAX};
    if (!cut_line_read(lexer, state, &whole, &old)) return 0;
    bool is_open = false;
    for (uint32_t turn = 0; turn < 40U && cut.size_bytes > 0; turn += 1) {
        if (!is_open && !bk_lexer_marks_open(lexer, &cut, &marks)) return kept;
        // Nearly all of them take one letter, as a bracket is.
        uint32_t start = test_random_next(random) % cut.size_bytes;
        while (start > 0 && bk_utf8_is_tail(text[start])) start -= 1U;
        uint32_t end = start + 1U;
        if (test_random_next(random) % 8U == 0) end += test_random_next(random) % 40U;
        while (end < cut.size_bytes && bk_utf8_is_tail(text[end])) end += 1U;
        if (end > cut.size_bytes) end = cut.size_bytes;
        static uint8_t expected[CUT_BYTES_MAX];
        memcpy(expected, text, start);
        memcpy(&expected[start], &text[end], cut.size_bytes - end);
        const uint32_t size = cut.size_bytes - (end - start);
        is_open = bk_lexer_line_keeps(lexer, &cut, &marks, start, end);
        // It may answer before it cuts anything.
        cut.size_bytes = size;
        memcpy(text, expected, size);
        whole.size_bytes = size;
        const bool is_good = cut_line_read(lexer, state, &whole, &now);
        if (is_open) {
            TEST_CHECK(is_good);
            TEST_CHECK(now.state == old.state);
            for (uint32_t at = 0; at < size; at += 1) {
                const uint32_t before = at < start ? at : at + (end - start);
                TEST_CHECK(now.kinds[at] == old.kinds[before]);
                TEST_CHECK(now.languages[at] == old.languages[before]);
            }
            kept += 1;
        }
        if (!is_good) return kept;
        old = now;
    }
    return kept;
}
