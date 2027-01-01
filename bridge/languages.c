// The languages that were compiled. They never change, so there is one for the program.
#include "bridge.h"
#include "check.h"

#include <blinky.h>
#include <blinky_grammars.h>

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#define GRAMMARS_MAX 512U

// Whoever builds it may want only some: `-D BLK_BRIDGE_GRAMMARS=blk_grammar_c,blk_grammar_json`.
static uint32_t grammars_get(const blk_grammar **grammars, uint32_t grammars_max) {
#ifdef BLK_BRIDGE_GRAMMARS
    static const blk_grammar *(*const gives[])(void) = {BLK_BRIDGE_GRAMMARS};
    const uint32_t count = sizeof(gives) / sizeof(gives[0]);
    for (uint32_t index = 0; index < count && index < grammars_max; index += 1) {
        grammars[index] = gives[index]();
    }
    return count;
#else
    return blk_grammars_all(grammars, grammars_max);
#endif
}

static _Atomic(blk_languages *) all;

const blk_languages *blk_bridge_languages(void) {
    blk_languages *made = atomic_load(&all);
    if (made != NULL) return made;
    const blk_grammar *grammars[GRAMMARS_MAX];
    const uint32_t count = grammars_get(grammars, GRAMMARS_MAX);
    BLK_BRIDGE_CHECK(count <= GRAMMARS_MAX);
    if (blk_languages_create(&blk_bridge_allocator, grammars, count, &made) != BLK_OK) return NULL;
    blk_languages *before = NULL;
    if (atomic_compare_exchange_strong(&all, &before, made)) return made;
    blk_languages_destroy(made); // Another thread was first.
    return before;
}

uint32_t blk_bridge_languages_count(void) {
    return blk_bridge_languages() == NULL ? 0U : grammars_get(NULL, 0);
}

uint32_t blk_bridge_language_find(blk_piece name) {
    uint32_t language = BLK_LANGUAGE_UNKNOWN;
    const blk_languages *languages = blk_bridge_languages();
    if (languages == NULL) return language;
    const blk_result result = blk_language_find(languages, name.text, name.text_bytes, &language);
    return result == BLK_OK ? language : BLK_LANGUAGE_UNKNOWN;
}

// A lexer says it, and it takes 2 MiB, so it goes away again. Nobody opens a file in each key.
uint32_t blk_bridge_language_of_file(blk_piece path, blk_piece first_line) {
    uint32_t language = BLK_LANGUAGE_UNKNOWN;
    blk_lexer *lexer = NULL;
    const blk_languages *languages = blk_bridge_languages();
    if (languages == NULL || blk_lexer_create(&blk_bridge_allocator, languages, &lexer) != BLK_OK) {
        return language;
    }
    const blk_result result = blk_lexer_language_of_file(
        lexer, path.text, path.text_bytes, first_line.text, first_line.text_bytes, &language);
    blk_lexer_destroy(lexer);
    return result == BLK_OK ? language : BLK_LANGUAGE_UNKNOWN;
}

blk_piece blk_bridge_language_name(uint32_t language) {
    static const uint8_t plain[] = "plaintext";
    blk_piece name = {.text = plain, .text_bytes = sizeof(plain) - 1U};
    const blk_languages *languages = blk_bridge_languages();
    if (languages == NULL || language == BLK_LANGUAGE_UNKNOWN) return name;
    (void)blk_language_name(languages, language, &name.text, &name.text_bytes);
    return name;
}
