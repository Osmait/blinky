// The part of `blinky.h` about languages and their colours.
#include "blinky.h"

#include "api/convert.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/utf8.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "rules/lexer_line.h"
#include "rules/names.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(BLK_LANGUAGE_UNKNOWN == BK_LANGUAGE_UNKNOWN, "the same number");
_Static_assert(BLK_COLOURS_GOOD == (uint32_t)BK_LINE_GOOD, "the same number");
_Static_assert(BLK_COLOURS_TOO_LONG == (uint32_t)BK_LINE_TOO_LONG, "the same number");
_Static_assert(BLK_COLOURS_WRONG == (uint32_t)BK_LINE_WRONG, "the same number");
_Static_assert(BLK_COLOURS_SLOW == (uint32_t)BK_LINE_SLOW, "the same number");

// What an app calls a lexer: one, with the memory that it asked for.
typedef struct api_lexer {
    blk_allocator allocator;
    uint64_t memory_bytes;
    bk_lexer lexer;
} api_lexer;

// Languages --------------------------------------------------------------------------------------

static const bk_languages *api_languages(const blk_languages *languages) {
    BK_ASSERT(languages != NULL);
    const bk_languages *same = (const bk_languages *)languages;
    BK_ASSERT(same->count > 0);
    return same;
}

blk_result blk_languages_create(const blk_allocator *allocator, const blk_grammar *const *grammars,
    uint32_t grammars_count, blk_languages **languages) {
    BK_ASSERT(allocator != NULL);
    BK_ASSERT(languages != NULL);
    if (grammars == NULL) return BLK_INVALID;
    for (uint32_t index = 0; index < grammars_count; index += 1) {
        if (grammars[index] == NULL) return BLK_INVALID;
    }
    bk_languages *created = NULL;
    const bk_result result = bk_languages_create(allocator, grammars, grammars_count, &created);
    if (result == BK_OK) *languages = (blk_languages *)created;
    return bk_api_result(result);
}

void blk_languages_destroy(blk_languages *languages) {
    BK_ASSERT(languages != NULL);
    bk_languages *inside = (bk_languages *)languages;
    BK_ASSERT(inside->count > 0);
    bk_languages_destroy(inside);
}

blk_result blk_language_find(
    const blk_languages *languages, const uint8_t *name, uint64_t name_bytes, uint32_t *language) {
    const bk_languages *inside = api_languages(languages);
    BK_ASSERT(language != NULL);
    if (name == NULL && name_bytes > 0) return BLK_INVALID;
    if (name_bytes == 0 || name_bytes > UINT32_MAX) return BLK_NOTHING_TO_DO;
    const uint32_t found = bk_languages_find(
        inside, (bk_name){.text = name, .size = (uint32_t)name_bytes});
    if (found == BK_INDEX_NONE) return BLK_NOTHING_TO_DO;
    BK_ASSERT(found < inside->count);
    *language = found;
    return BLK_OK;
}

blk_result blk_language_name(
    const blk_languages *languages, uint32_t language, const uint8_t **name, uint64_t *name_bytes) {
    const bk_languages *inside = api_languages(languages);
    BK_ASSERT(name != NULL);
    BK_ASSERT(name_bytes != NULL);
    if (language >= inside->count) return BLK_INVALID;
    const bk_name found = bk_names_at(&inside->names, inside->languages[language].name);
    *name = found.text;
    *name_bytes = found.size;
    return BLK_OK;
}

// Colours ----------------------------------------------------------------------------------------

static bk_lexer *api_lexer_inside(blk_lexer *lexer) {
    BK_ASSERT(lexer != NULL);
    api_lexer *same = (api_lexer *)lexer;
    BK_ASSERT(same->memory_bytes > 0);
    return &same->lexer;
}

// Runs twice, to count and to share out.
static api_lexer *api_lexer_layout(bk_arena *arena, const bk_languages *languages) {
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    api_lexer *made = bk_arena_take(arena, sizeof(api_lexer), alignof(api_lexer));
    const bk_lexer inside = bk_lexer_create(arena, languages, &limits);
    BK_ASSERT(arena->used_bytes > sizeof(api_lexer));
    BK_ASSERT((made == NULL) == bk_arena_is_measuring(arena));
    if (made != NULL) made->lexer = inside;
    return made;
}

blk_result blk_lexer_create(
    const blk_allocator *allocator, const blk_languages *languages, blk_lexer **lexer) {
    BK_ASSERT(allocator != NULL);
    BK_ASSERT(lexer != NULL);
    const bk_languages *inside = api_languages(languages);
    bk_arena arena = bk_arena_measure();
    (void)api_lexer_layout(&arena, inside);
    const uint64_t size = arena.used_bytes;
    void *memory = allocator->allocate(allocator->context, size, BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (memory == NULL) return BLK_OUT_OF_MEMORY;
    arena = bk_arena_open(memory, size);
    api_lexer *made = api_lexer_layout(&arena, inside);
    BK_ASSERT((void *)made == memory);
    bk_arena_seal(&arena);
    made->allocator = *allocator;
    made->memory_bytes = size;
    bk_lexer_clear(&made->lexer);
    *lexer = (blk_lexer *)made;
    return BLK_OK;
}

void blk_lexer_destroy(blk_lexer *lexer) {
    BK_ASSERT(lexer != NULL);
    const api_lexer *made = (const api_lexer *)lexer;
    BK_ASSERT(made->memory_bytes > 0);
    const blk_allocator allocator = made->allocator;
    const uint64_t size = made->memory_bytes;
    bk_memory_allow(lexer, size);
    allocator.release(allocator.context, lexer, size, BK_ARENA_ALIGNMENT_BYTES_MAX);
}

void blk_lexer_clear(blk_lexer *lexer) {
    bk_lexer *inside = api_lexer_inside(lexer);
    BK_ASSERT(inside->languages->count > 0);
    bk_lexer_clear(inside);
    BK_ASSERT(inside->lines_table.count_top == 0);
}

blk_result blk_lexer_start(blk_lexer *lexer, uint32_t language, uint32_t *state) {
    bk_lexer *inside = api_lexer_inside(lexer);
    BK_ASSERT(state != NULL);
    if (language >= inside->languages->count) return BLK_INVALID;
    const uint32_t start = bk_lexer_start(inside, language);
    if (start == BK_LEXER_NONE) return BLK_LIMIT_REACHED;
    BK_ASSERT(start < inside->lines_table.count_top);
    *state = start;
    return BLK_OK;
}

static blk_result colours_check(const bk_lexer *lexer, const blk_line_colours *colours) {
    const uint64_t size = colours->text_bytes;
    BK_ASSERT(lexer->lines != NULL);
    BK_ASSERT(colours->size == sizeof(*colours));
    if (colours->state >= lexer->lines_table.count_top) return BLK_INVALID;
    if (colours->text == NULL && size > 0) return BLK_INVALID;
    if (colours->tokens == NULL || colours->tokens_max == 0) return BLK_INVALID;
    if (size > BK_LINE_BYTES_MAX) return BLK_OK; // It is too long to look at it.
    if (bk_utf8_find_byte(colours->text, size, '\n') != size) return BLK_INVALID;
    return bk_utf8_is_valid(colours->text, size) ? BLK_OK : BLK_INVALID;
}

blk_result blk_lexer_line(blk_lexer *lexer, blk_line_colours *colours) {
    _Static_assert(sizeof(blk_line_colours) == 32U + (2U * sizeof(void *)), "without holes");
    bk_lexer *inside = api_lexer_inside(lexer);
    BK_ASSERT(colours != NULL);
    if (colours->size != sizeof(*colours)) return BLK_INVALID;
    const blk_result checked = colours_check(inside, colours);
    if (checked != BLK_OK) return checked;
    const uint64_t size = colours->text_bytes;
    const bk_line_text line = {
        .text = colours->text,
        .size_bytes = size > BK_LINE_BYTES_MAX ? BK_LINE_BYTES_MAX + 1U : (uint32_t)size,
        .has_newline = true,
    };
    const uint32_t language = inside->stacks[inside->lines[colours->state].stack].language;
    bk_line_colours made = {.tokens = colours->tokens, .tokens_max = colours->tokens_max};
    bk_lexer_colour(inside, language, colours->state, &line, &made);
    if (made.outcome == BK_LINE_FULL) return BLK_LIMIT_REACHED;
    BK_ASSERT(made.state < inside->lines_table.count_top);
    colours->state = made.state;
    colours->tokens_count = made.tokens_count;
    colours->outcome = (uint32_t)made.outcome;
    colours->is_cut = made.is_cut ? 1U : 0U;
    return BLK_OK;
}

blk_result blk_lexer_type(
    const blk_lexer *lexer, uint32_t type, const uint8_t **name, uint64_t *name_bytes) {
    BK_ASSERT(lexer != NULL);
    const bk_lexer *inside = &((const api_lexer *)lexer)->lexer;
    BK_ASSERT(name != NULL);
    BK_ASSERT(name_bytes != NULL);
    const uint32_t first = inside->names.id_first;
    const uint32_t end = type < first ? inside->languages->names.count_top
                                      : first + inside->names.count_top;
    if (type >= end) return BLK_INVALID;
    const bk_name found = bk_lexer_name(inside, type);
    *name = found.text;
    *name_bytes = found.size;
    return BLK_OK;
}

blk_result blk_lexer_language_of_file(blk_lexer *lexer, const uint8_t *path, uint64_t path_bytes,
    const uint8_t *first_line, uint64_t first_line_bytes, uint32_t *language) {
    bk_lexer *inside = api_lexer_inside(lexer);
    BK_ASSERT(language != NULL);
    if (path == NULL && path_bytes > 0) return BLK_INVALID;
    if (first_line == NULL && first_line_bytes > 0) return BLK_INVALID;
    if (path_bytes > UINT32_MAX) return BLK_INVALID;
    // A line that long says nothing about its file.
    const uint32_t line_bytes = first_line_bytes > BK_LINE_BYTES_MAX ? 0
                                                                     : (uint32_t)first_line_bytes;
    if (!bk_utf8_is_valid(first_line, line_bytes)) return BLK_INVALID;
    const uint32_t found = bk_languages_of_file(inside->languages, &inside->room,
        (bk_name){.text = path, .size = (uint32_t)path_bytes},
        (bk_name){.text = first_line, .size = line_bytes});
    if (found == BK_INDEX_NONE) return BLK_NOTHING_TO_DO;
    BK_ASSERT(found < inside->languages->count);
    *language = found;
    return BLK_OK;
}
