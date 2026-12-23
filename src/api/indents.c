// The part of `blinky.h` about how each line starts, over `src/language/indents.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "language/indents.h"
#include "rules/grammar.h"
#include "text/document.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LINE_BYTES_USUAL 16384U
#define LINE_BYTES_USED 16U // Fewer than the ones of nearly any line of code, which has 30 or more.
#define LINES_MORE 1024U
#define PATTERN_WAYS 1024U // Of the marks of the regions, which are short.
#define PATTERN_MARKS_WORDS 1024U
#define INDENTS_TAB_FIRST 4U // Until an editor says it.

// One block of the allocator of the app: this, then the lines.
typedef struct api_indents {
    bk_indents inside;
    blk_allocator allocator;
    uint64_t memory_bytes;
} api_indents;

static api_indents *indents_of(blk_document_indents *indents) {
    BK_ASSERT(indents != NULL);
    api_indents *same = (api_indents *)indents;
    BK_ASSERT(same->memory_bytes > sizeof(*same));
    BK_ASSERT(same->inside.document != NULL);
    return same;
}

bk_indents *bk_api_indents(blk_document_indents *indents) {
    api_indents *self = indents_of(indents);
    BK_ASSERT(self->allocator.release != NULL);
    BK_ASSERT(self->inside.rules.tab_size > 0);
    return &self->inside;
}

static bool indents_options_are_good(const blk_document_indents_options *options) {
    BK_ASSERT(options != NULL);
    if (options->size != sizeof(*options) || options->reserved != 0) return false;
    if (options->allocator.allocate == NULL || options->allocator.release == NULL) return false;
    if (options->document == NULL || options->lines_max > BK_INDENTS_LINES_MAX) return false;
    if (options->line_bytes_max > INT32_MAX) return false;
    if (options->line_bytes_max > 0 && options->line_bytes_max < BK_HEAD_BLANKS_MAX) return false;
    if (options->language == BLK_LANGUAGE_UNKNOWN) return true;
    const bk_languages *languages = (const bk_languages *)options->languages;
    BK_ASSERT(languages == NULL || languages->count > 0);
    return languages != NULL && options->language < languages->count;
}

static bk_indents_limits indents_limits(const blk_document_indents_options *options) {
    const uint64_t text_bytes = bk_api_document(options->document)->limits.text_bytes_max;
    const uint64_t lines = (text_bytes / LINE_BYTES_USED) + LINES_MORE;
    BK_ASSERT(lines <= BK_INDENTS_LINES_MAX);
    BK_ASSERT(lines >= LINES_MORE);
    return (bk_indents_limits){
        .lines_max = options->lines_max > 0 ? options->lines_max : (uint32_t)lines,
        .line_bytes_max = options->line_bytes_max > 0 ? options->line_bytes_max : LINE_BYTES_USUAL,
        .pattern_ways_max = PATTERN_WAYS,
        .pattern_marks_words = PATTERN_MARKS_WORDS};
}

// The same layout when it measures and when it makes.
static api_indents *indents_layout(bk_arena *arena, const bk_indents_limits *limits) {
    api_indents *self = bk_arena_take(arena, sizeof(api_indents), alignof(api_indents));
    const bk_indents inside = bk_indents_create(arena, limits);
    BK_ASSERT((self == NULL) == bk_arena_is_measuring(arena));
    BK_ASSERT(inside.document == NULL);
    if (self != NULL) self->inside = inside;
    return self;
}

blk_result blk_document_indents_create(
    const blk_document_indents_options *options, blk_document_indents **indents) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(indents != NULL);
    if (!indents_options_are_good(options)) return BLK_INVALID;
    const bk_indents_limits limits = indents_limits(options);
    bk_arena arena = bk_arena_measure();
    (void)indents_layout(&arena, &limits);
    const uint64_t size_bytes = arena.used_bytes;
    if (size_bytes > SIZE_MAX) return BLK_OUT_OF_MEMORY;
    const blk_allocator *allocator = &options->allocator;
    void *memory = allocator->allocate(
        allocator->context, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (memory == NULL) return BLK_OUT_OF_MEMORY;
    arena = bk_arena_open(memory, size_bytes);
    api_indents *self = indents_layout(&arena, &limits);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)self == memory);
    self->allocator = *allocator;
    self->memory_bytes = size_bytes;
    const bool is_known = options->language != BLK_LANGUAGE_UNKNOWN;
    const bk_indents_rules rules = {.languages = (const bk_languages *)options->languages,
        .language = is_known ? options->language : BK_INDEX_NONE,
        .tab_size = INDENTS_TAB_FIRST};
    const bk_result result = bk_indents_attach(
        &self->inside, bk_api_document(options->document), &rules);
    if (result != BK_OK) {
        bk_memory_allow(memory, size_bytes);
        allocator->release(allocator->context, memory, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
        return bk_api_result(result);
    }
    *indents = (blk_document_indents *)self;
    return BLK_OK;
}

void blk_document_indents_destroy(blk_document_indents *indents) {
    api_indents *self = indents_of(indents);
    const blk_allocator allocator = self->allocator;
    const uint64_t size_bytes = self->memory_bytes;
    bk_indents_detach(&self->inside);
    BK_ASSERT(self->inside.document == NULL);
    BK_ASSERT(allocator.release != NULL);
    bk_memory_allow(self, size_bytes);
    allocator.release(allocator.context, self, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
}

uint32_t blk_document_indents_run(blk_document_indents *indents, uint32_t lines) {
    api_indents *self = indents_of(indents);
    const uint32_t steps = lines / BK_INDENTS_PAGE_LINES;
    bool has_more = bk_indents_step(&self->inside);
    for (uint32_t step = 1; step < steps && has_more; step += 1) {
        has_more = bk_indents_step(&self->inside);
    }
    BK_ASSERT(has_more || bk_indents_is_done(&self->inside));
    BK_ASSERT(self->inside.known > 0);
    return bk_indents_is_done(&self->inside) ? 1U : 0U;
}

blk_result blk_document_indents_language_set(blk_document_indents *indents, uint32_t language) {
    api_indents *self = indents_of(indents);
    bk_indents_rules rules = self->inside.rules;
    BK_ASSERT(rules.languages == NULL || rules.languages->count > 0);
    rules.language = BK_INDEX_NONE;
    if (language != BLK_LANGUAGE_UNKNOWN) {
        if (rules.languages == NULL || language >= rules.languages->count) return BLK_INVALID;
        rules.language = language;
    }
    bk_indents_rules_set(&self->inside, &rules);
    BK_ASSERT(self->inside.rules.language == rules.language);
    return BLK_OK;
}

void bk_api_indents_tab_set(blk_document_indents *indents, uint32_t tab_size) {
    api_indents *self = indents_of(indents);
    BK_ASSERT(tab_size > 0);
    bk_indents_rules rules = self->inside.rules;
    rules.tab_size = tab_size;
    bk_indents_rules_set(&self->inside, &rules);
    BK_ASSERT(self->inside.rules.tab_size == tab_size);
}
