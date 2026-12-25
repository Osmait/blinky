// The part of `blinky.h` about how each line starts, over `src/language/indents.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/growth.h"
#include "api/objects.h"
#include "base/app_memory.h"
#include "base/app_structs.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/users.h"
#include "language/indents.h"
#include "rules/grammar.h"
#include "text/document.h"
#include "text/growers.h"
#include "text/positions.h"
#include "text/reader.h"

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
    bk_users users;      // Editors.
    bk_users *languages; // What it uses.
    api_growth growth;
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

bk_users *bk_api_indents_users(blk_document_indents *indents) {
    api_indents *self = indents_of(indents);
    BK_ASSERT(self->allocator.release != NULL);
    return &self->users;
}

static blk_result indents_options_check(const blk_document_indents_options *options) {
    BK_ASSERT(options != NULL);
    if (options->reserved != 0) return BLK_UNSUPPORTED;
    if (options->document == NULL || options->lines_max > BK_INDENTS_LINES_MAX) return BLK_INVALID;
    if (options->line_bytes_max > INT32_MAX) return BLK_INVALID;
    if (options->line_bytes_max > 0 && options->line_bytes_max < BK_HEAD_BLANKS_MAX)
        return BLK_INVALID;
    uint32_t language = BK_INDEX_NONE;
    return bk_api_language(options->languages, options->language, &language) ? BLK_OK : BLK_INVALID;
}

static uint32_t indents_lines_usual(uint64_t text_bytes) {
    const uint64_t lines = (text_bytes / LINE_BYTES_USED) + LINES_MORE;
    BK_ASSERT(lines <= BK_INDENTS_LINES_MAX);
    BK_ASSERT(lines >= LINES_MORE);
    return (uint32_t)lines;
}

static bk_indents_limits indents_limits(const blk_document_indents_options *options) {
    const uint64_t text_bytes = bk_api_document(options->document)->limits.text_bytes_max;
    BK_ASSERT(text_bytes > 0);
    BK_ASSERT(options->lines_max <= BK_INDENTS_LINES_MAX);
    return (bk_indents_limits){
        .lines_max = options->lines_max > 0 ? options->lines_max : indents_lines_usual(text_bytes),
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

static bk_result indents_room_take(void *context, uint64_t text_bytes_max) {
    api_indents *self = context;
    const bk_document *document = self->inside.document;
    BK_ASSERT(text_bytes_max > document->limits.text_bytes_max);
    const uint32_t more = indents_lines_usual(text_bytes_max) -
                          indents_lines_usual(document->limits.text_bytes_max);
    const bk_reader reader = bk_document_reader(document);
    const uint32_t before = self->inside.lines_max;
    const uint32_t limit = bk_api_growth_limit(
        before, bk_line_count(&reader), more, BK_INDENTS_LINES_MAX);
    if (limit == before) return BK_OK;
    bk_arena arena = bk_arena_measure();
    (void)bk_indents_room_create(&arena, limit);
    return bk_api_growth_take(&self->growth, &self->allocator, &arena, limit);
}

static void indents_room_end(void *context, bool is_good) {
    api_indents *self = context;
    BK_ASSERT(self->inside.document != NULL);
    if (!bk_api_growth_is_ready(&self->growth)) return;
    if (is_good) {
        bk_arena arena = bk_api_growth_arena(&self->growth);
        const bk_indents_room room = bk_indents_room_create(&arena, self->growth.next_max);
        bk_arena_seal(&arena);
        bk_indents_grow(&self->inside, &room);
    }
    bk_api_growth_end(&self->growth, &self->allocator, is_good);
    BK_ASSERT(!bk_api_growth_is_ready(&self->growth));
}

blk_result blk_document_indents_create(
    const blk_document_indents_options *options, blk_document_indents **indents) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(indents != NULL);
    blk_document_indents_options own;
    blk_result known = bk_app_document_indents_options_read(&own, options);
    if (known == BLK_OK) known = indents_options_check(&own);
    if (known != BLK_OK) return known;
    const bk_indents_limits limits = indents_limits(&own);
    bk_arena arena = bk_arena_measure();
    (void)indents_layout(&arena, &limits);
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_indents *self = indents_layout(&arena, &limits);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)self == (void *)arena.memory);
    self->allocator = own.allocator;
    self->memory_bytes = arena.size_bytes;
    bk_indents_rules rules = {.languages = bk_api_languages(own.languages),
        .language = BK_INDEX_NONE,
        .tab_size = INDENTS_TAB_FIRST};
    (void)bk_api_language(own.languages, own.language, &rules.language);
    const bk_result result = bk_indents_attach(
        &self->inside, bk_api_document(own.document), &rules);
    if (result != BK_OK) {
        bk_app_memory_release(&own.allocator, self, arena.size_bytes);
        return bk_api_result(result);
    }
    self->languages = NULL;
    bk_users_open(&self->users);
    bk_users_use(&self->languages, rules.languages->users);
    bk_api_growth_open(&self->growth, self->inside.document,
        (bk_grower){.context = self, .prepare = indents_room_take, .finish = indents_room_end});
    *indents = (blk_document_indents *)self;
    return BLK_OK;
}

void blk_document_indents_destroy(blk_document_indents *indents) {
    api_indents *self = indents_of(indents);
    BK_ASSERT(!bk_users_has_any(&self->users)); // The editors leave it first.
    bk_api_growth_close(&self->growth, &self->allocator);
    bk_indents_detach(&self->inside);
    bk_users_use(&self->languages, NULL);
    BK_ASSERT(self->inside.document == NULL);
    bk_app_memory_release(&self->allocator, self, self->memory_bytes);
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
    BK_ASSERT(rules.languages != NULL);
    const blk_languages *languages = (const blk_languages *)rules.languages;
    if (!bk_api_language(languages, language, &rules.language)) return BLK_INVALID;
    bk_indents_rules_set(&self->inside, &rules);
    BK_ASSERT(self->inside.rules.language == rules.language);
    return BLK_OK;
}

blk_result blk_document_indents_info_get(
    const blk_document_indents *indents, blk_document_indents_info *info) {
    BK_ASSERT(indents != NULL);
    BK_ASSERT(info != NULL);
    const blk_result known = bk_app_document_indents_info_fits(info);
    if (known != BLK_OK) return known;
    const bk_indents *inside = &((const api_indents *)indents)->inside;
    BK_ASSERT(inside->document != NULL);
    BK_ASSERT(inside->known <= inside->lines_max);
    const blk_document_indents_info own = {.lines_known = inside->known,
        .lines_max = inside->lines_max,
        .is_full = bk_indents_is_done(inside) && !bk_indents_is_whole(inside) ? 1U : 0U};
    bk_app_document_indents_info_write(info, &own);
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
