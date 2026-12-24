// The part of `blinky.h` about the headings of a text, over `src/features/headings.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/units.h"
#include "features/headings.h"
#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HEADINGS_ALL (BLK_HEADINGS_REGIONS | BLK_HEADINGS_MARKS)
#define HEADING_PATTERN_BYTES_MAX 4096U

// `markSectionHeaderRegex`, as it is if nobody changes it.
static const char heading_usual[] = "\\bMARK:\\s*(?<separator>\\-?)\\s*(?<label>.*)$";

// One block of the allocator of the app: this, then the room of its patterns.
typedef struct api_headings {
    blk_allocator allocator;
    uint64_t size_bytes;
    uint32_t flags;
    bool is_open;
    bk_pattern_workshop shop; // The pattern of the marks stays here.
    bk_pattern_room room;
    bk_pattern pattern;
    bk_heading_pattern marks;
    bk_headings inside;
} api_headings;

static api_headings *headings_of(blk_headings *headings) {
    BK_ASSERT(headings != NULL);
    api_headings *same = (api_headings *)headings;
    BK_ASSERT(same->size_bytes > sizeof(*same));
    return same;
}

static bool headings_options_are_good(const blk_headings_options *options) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(HEADINGS_ALL > 0);
    if (options->size != sizeof(*options)) return false;
    if (options->allocator.allocate == NULL || options->allocator.release == NULL) return false;
    if (options->flags == 0 || options->flags > HEADINGS_ALL) return false;
    return options->pattern.text != NULL || options->pattern.text_bytes == 0;
}

static api_headings *headings_layout(bk_arena *arena) {
    static const bk_pattern_limits limits = {.nodes_max = 4096,
        .ops_max = 8192,
        .sets_max = 512,
        .ranges_max = 4096,
        .drafts_max = 4096};
    const bk_lexer_limits usual = bk_lexer_limits_usual();
    api_headings *self = bk_arena_take(arena, sizeof(api_headings), alignof(api_headings));
    const bk_pattern_workshop shop = bk_pattern_workshop_create(arena, &limits);
    const bk_pattern_room room = bk_pattern_room_create(arena, usual.ways_max, usual.marks_words);
    BK_ASSERT(usual.ways_max > 0);
    if (bk_arena_is_measuring(arena)) return NULL;
    BK_ASSERT(self != NULL);
    self->shop = shop;
    self->room = room;
    self->marks = (bk_heading_pattern){.pattern = NULL};
    self->is_open = false;
    return self;
}

// The pattern of the marks, which may be good but of no use: then there are no marks.
static bk_pattern_error headings_compile(api_headings *self, blk_piece pattern) {
    BK_ASSERT(pattern.text_bytes <= HEADING_PATTERN_BYTES_MAX);
    BK_ASSERT(self->marks.pattern == NULL);
    bk_name source = {.text = pattern.text, .size = (uint32_t)pattern.text_bytes};
    if (source.size == 0) {
        source = (bk_name){(const uint8_t *)heading_usual, sizeof(heading_usual) - 1U};
    }
    return bk_heading_compile(&self->shop, &self->room, source, &self->pattern, &self->marks);
}

blk_result blk_headings_create(const blk_headings_options *options, blk_headings **headings) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(headings != NULL);
    if (!headings_options_are_good(options)) return BLK_INVALID;
    if (options->pattern.text_bytes > HEADING_PATTERN_BYTES_MAX) return BLK_LIMIT_REACHED;
    bk_arena arena = bk_arena_measure();
    (void)headings_layout(&arena);
    const uint64_t size_bytes = arena.used_bytes;
    if (size_bytes > SIZE_MAX) return BLK_OUT_OF_MEMORY;
    void *memory = options->allocator.allocate(
        options->allocator.context, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (memory == NULL) return BLK_OUT_OF_MEMORY;
    arena = bk_arena_open(memory, size_bytes);
    api_headings *self = headings_layout(&arena);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)self == memory);
    self->allocator = options->allocator;
    self->size_bytes = size_bytes;
    self->flags = options->flags;
    if ((options->flags & BLK_HEADINGS_MARKS) != 0) {
        const bk_pattern_error error = headings_compile(self, options->pattern);
        if (error != BK_PATTERN_GOOD) {
            blk_headings_destroy((blk_headings *)self);
            if (error == BK_PATTERN_WRONG) return BLK_INVALID;
            return error == BK_PATTERN_UNKNOWN ? BLK_UNSUPPORTED : BLK_LIMIT_REACHED;
        }
    }
    *headings = (blk_headings *)self;
    return BLK_OK;
}

void blk_headings_destroy(blk_headings *headings) {
    api_headings *self = headings_of(headings);
    const blk_allocator allocator = self->allocator;
    const uint64_t size_bytes = self->size_bytes;
    BK_ASSERT(allocator.release != NULL);
    bk_memory_allow(self, size_bytes);
    allocator.release(allocator.context, self, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
}

blk_result blk_headings_open(blk_headings *headings, const blk_text *text,
    const blk_languages *languages, uint32_t language) {
    api_headings *self = headings_of(headings);
    BK_ASSERT(text != NULL);
    const bk_languages *known = (const bk_languages *)languages;
    if (known != NULL && language >= known->count) return BLK_INVALID;
    bk_headings_options options = {.marks = self->marks, .room = &self->room};
    if (known != NULL) {
        const bk_language *own = &known->languages[language];
        options.comment_open = bk_names_at(&known->names, own->own.comment_open);
        options.comment_close = bk_names_at(&known->names, own->own.comment_close);
        const uint32_t opens = own->own.fold_open;
        BK_ASSERT(opens <= own->own_patterns_count);
        // None of the languages names the label of its regions: it is what comes after the mark.
        const bool has_regions = opens > 0 && (self->flags & BLK_HEADINGS_REGIONS) != 0;
        if (has_regions) options.regions.pattern = &own->patterns_own[opens - 1U];
    }
    bk_headings_open(&self->inside, bk_api_reader(text), &options);
    self->is_open = true;
    return BLK_OK;
}

blk_result blk_headings_next(blk_headings *headings, uint32_t work, blk_heading *heading) {
    api_headings *self = headings_of(headings);
    BK_ASSERT(heading != NULL);
    if (!self->is_open) return BLK_INVALID;
    bk_heading found = {.has_line = false};
    const bk_headings_state state = bk_headings_next(&self->inside, work == 0 ? 1U : work, &found);
    if (state == BK_HEADINGS_MORE) return BLK_BUSY;
    if (state == BK_HEADINGS_DONE) return BLK_NOTHING_TO_DO;
    // A pattern of the app may see the label without taking it.
    BK_ASSERT(found.label.start.at <= found.label.end.at);
    *heading = (blk_heading){.range = {.start = found.range.start.at, .end = found.range.end.at},
        .label = {.start = found.label.start.at, .end = found.label.end.at},
        .has_line = found.has_line ? 1U : 0U,
        .is_mark = found.is_mark ? 1U : 0U};
    return BLK_OK;
}
