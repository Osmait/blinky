// The part of `blinky.h` about a pattern of the app, over the engine of `src/rules`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "base/app_memory.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/utf8.h"
#include "edit/columns.h"
#include "rules/lexer.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_hint.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "text/blocks.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// As find has for a line, and for each byte.
#define STEPS_LEAST 2000000U
#define STEPS_PER_BYTE 16U
#define SOURCE_BYTES_MAX (1U << 16U)
#define FLAGS_ALL                                                                                  \
    (BLK_PATTERN_IGNORES_CASE | BLK_PATTERN_UNICODE | BLK_PATTERN_LINES | BLK_PATTERN_DOT_ALL |    \
        BLK_PATTERN_WHOLE_LETTERS | BLK_PATTERN_WORDS | BLK_PATTERN_LOOK_LIMITS)

_Static_assert(BLK_PATTERN_IGNORES_CASE == BK_PATTERN_IGNORES_CASE, "the same numbers");
_Static_assert(BLK_PATTERN_UNICODE == BK_PATTERN_UNICODE, "the same numbers");
_Static_assert(BLK_PATTERN_LINES == BK_PATTERN_LINES, "the same numbers");
_Static_assert(BLK_PATTERN_DOT_ALL == BK_PATTERN_DOT_ALL, "the same numbers");
_Static_assert(BLK_PATTERN_WHOLE_LETTERS == BK_PATTERN_WHOLE_LETTERS, "the same numbers");
_Static_assert(BLK_PATTERN_WORDS == BK_PATTERN_WORDS, "the same numbers");
_Static_assert(BLK_PATTERN_LOOK_LIMITS == BK_PATTERN_LOOK_LIMITS, "the same numbers");
_Static_assert(BLK_PATTERN_GROUPS_MAX == BK_PATTERN_GROUPS_MAX, "the same number");

// One block of the allocator of the app: this, the workshop, where the pattern stays, and the room.
typedef struct api_pattern {
    bk_pattern_workshop shop;
    bk_pattern_room room;
    bk_pattern made;
    bk_pattern_words words;
    bool is_made;
    blk_allocator allocator;
    uint64_t size_bytes;
} api_pattern;

static api_pattern *pattern_of(blk_pattern *pattern) {
    BK_ASSERT(pattern != NULL);
    api_pattern *same = (api_pattern *)pattern;
    BK_ASSERT(same->size_bytes > sizeof(*same));
    return same;
}

static api_pattern *pattern_layout(bk_arena *arena) {
    static const bk_pattern_limits limits = {.nodes_max = 8192,
        .ops_max = 16384,
        .sets_max = 1024,
        .ranges_max = 16384,
        .drafts_max = 4096};
    const bk_lexer_limits usual = bk_lexer_limits_usual();
    api_pattern *self = bk_arena_take(arena, sizeof(api_pattern), alignof(api_pattern));
    const bk_pattern_workshop shop = bk_pattern_workshop_create(arena, &limits);
    const bk_pattern_room room = bk_pattern_room_create(arena, usual.ways_max, usual.marks_words);
    BK_ASSERT((self == NULL) == bk_arena_is_measuring(arena));
    if (self == NULL) return NULL;
    self->shop = shop;
    self->room = room;
    self->words = (bk_pattern_words){0};
    self->is_made = false;
    BK_ASSERT(self->room.ways_max > 0);
    return self;
}

blk_result blk_pattern_create(const blk_allocator *allocator, blk_pattern **pattern) {
    BK_ASSERT(allocator != NULL);
    BK_ASSERT(pattern != NULL);
    bk_arena arena = bk_arena_measure();
    (void)pattern_layout(&arena);
    const bk_result taken = bk_app_memory_take(allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_pattern *self = pattern_layout(&arena);
    bk_arena_seal(&arena);
    self->allocator = *allocator;
    self->size_bytes = arena.size_bytes;
    *pattern = (blk_pattern *)self;
    return BLK_OK;
}

void blk_pattern_destroy(blk_pattern *pattern) {
    if (pattern == NULL) return;
    api_pattern *self = pattern_of(pattern);
    BK_ASSERT(self->size_bytes > sizeof(*self));
    BK_ASSERT(self->allocator.release != NULL);
    bk_app_memory_release(&self->allocator, self, self->size_bytes);
}

void blk_pattern_words_set(blk_pattern *pattern, blk_letter_kind kind, void *context) {
    api_pattern *self = pattern_of(pattern);
    self->words = (bk_pattern_words){.kind = kind, .context = context};
    // Without the kinds, one that is there and asks for them cannot run.
    if (self->is_made && (self->made.flags & BK_PATTERN_WORDS) != 0) self->is_made = false;
    BK_ASSERT(self->words.kind == kind);
}

blk_result blk_pattern_set(
    blk_pattern *pattern, const uint8_t *source, uint64_t source_bytes, uint32_t flags) {
    api_pattern *self = pattern_of(pattern);
    if ((flags & ~FLAGS_ALL) != 0) return BLK_UNSUPPORTED;
    if (source_bytes == 0) return BLK_INVALID;
    if ((flags & BLK_PATTERN_WORDS) != 0 && self->words.kind == NULL) return BLK_INVALID;
    if (!bk_api_text_is_good(source, source_bytes)) return BLK_INVALID;
    if (source_bytes > SOURCE_BYTES_MAX) return BLK_LIMIT_REACHED;
    self->is_made = false;
    const bk_pattern_error error = bk_pattern_compile(
        &self->shop, source, (uint32_t)source_bytes, flags, &self->made);
    if (error == BK_PATTERN_WRONG) return BLK_INVALID;
    if (error == BK_PATTERN_UNKNOWN) return BLK_UNSUPPORTED;
    if (error == BK_PATTERN_TOO_LARGE) return BLK_LIMIT_REACHED;
    BK_ASSERT(error == BK_PATTERN_GOOD);
    self->made.hint = bk_pattern_hint_find(&self->shop, &self->made);
    self->made.has_hint = true;
    self->made.words = self->words;
    self->is_made = true;
    BK_ASSERT(self->made.groups >= 1);
    return BLK_OK;
}

// Whether `from` is a place of what `before` and the text from its start on are together.
static bool pattern_is_place(
    const bk_reader *reader, const blk_pattern_before *before, uint64_t from) {
    const blk_piece *text = &before->text;
    if (!bk_reader_is_place(reader, before->start)) return false;
    BK_ASSERT(text->text != NULL || text->text_bytes == 0);
    if (from < text->text_bytes) return !bk_utf8_is_tail(text->text[from]);
    const uint64_t size = bk_reader_end(reader).of[BK_SUM_BYTES];
    BK_ASSERT(before->start <= size);
    const uint64_t after = from - text->text_bytes;
    return after <= size - before->start && bk_reader_is_place(reader, before->start + after);
}

static blk_result pattern_find(api_pattern *self, const bk_pattern_text *where,
    blk_range groups[BLK_PATTERN_GROUPS_MAX], uint32_t *groups_count) {
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    BK_ASSERT(self->is_made);
    BK_ASSERT(where->from <= where->size_bytes);
    self->room.steps_left = STEPS_LEAST + ((uint64_t)where->size_bytes * STEPS_PER_BYTE);
    const bk_match_result found = bk_pattern_match(&self->made, &self->room, where, places);
    if (found == BK_MATCH_NONE) return BLK_NOTHING_TO_DO;
    if (found == BK_MATCH_GAVE_UP) return BLK_LIMIT_REACHED;
    BK_ASSERT(found == BK_MATCH_FOUND);
    for (uint32_t index = 0; index < self->made.groups; index += 1) {
        const uint32_t *place = &places[(uint64_t)index * 2U];
        const bool has_part = place[0] != BK_PLACE_NONE;
        groups[index].start = has_part ? place[0] : UINT64_MAX;
        groups[index].end = has_part ? place[1] : UINT64_MAX;
    }
    *groups_count = self->made.groups;
    return BLK_OK;
}

blk_result blk_pattern_find_after(blk_pattern *pattern, const blk_text *text,
    const blk_pattern_before *before, uint64_t from, blk_range groups[BLK_PATTERN_GROUPS_MAX],
    uint32_t *groups_count) {
    api_pattern *self = pattern_of(pattern);
    const bk_reader *reader = bk_api_reader(text);
    const blk_pattern_before none = {0};
    if (before == NULL) before = &none;
    const blk_piece *first = &before->text;
    BK_ASSERT(groups != NULL);
    BK_ASSERT(groups_count != NULL);
    *groups_count = 0;
    if (!self->is_made || !bk_api_text_is_good(first->text, first->text_bytes)) return BLK_INVALID;
    if (!pattern_is_place(reader, before, from)) return BLK_INVALID;
    const uint64_t size = first->text_bytes + bk_reader_end(reader).of[BK_SUM_BYTES] -
                          before->start;
    if (size >= UINT32_MAX) return BLK_LIMIT_REACHED;
    return pattern_find(self,
        &(bk_pattern_text){.pieces = reader,
            .pieces_start = (uint32_t)before->start,
            .before = {.text = first->text, .size_bytes = (uint32_t)first->text_bytes},
            .size_bytes = (uint32_t)size,
            .from = (uint32_t)from},
        groups, groups_count);
}

blk_result blk_pattern_find(blk_pattern *pattern, const blk_text *text, uint64_t from,
    blk_range groups[BLK_PATTERN_GROUPS_MAX], uint32_t *groups_count) {
    BK_ASSERT(pattern != NULL);
    BK_ASSERT(text != NULL);
    return blk_pattern_find_after(pattern, text, NULL, from, groups, groups_count);
}

uint32_t blk_letter_columns(uint32_t point) {
    if (point > BK_PATTERN_POINT_MAX) return 1;
    const uint32_t columns = bk_columns_is_wide(point) ? 2U : 1U;
    BK_ASSERT(columns >= 1);
    BK_ASSERT(columns <= 2);
    return columns;
}
