#include "rules/colours.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/utf8.h"
#include "blinky_grammars.h"
#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/lexer_line.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"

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
