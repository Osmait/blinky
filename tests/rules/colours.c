#include "rules/colours.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky_grammars.h"
#include "rules/grammar.h"
#include "rules/lexer.h"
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
