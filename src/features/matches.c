#include "features/matches.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/search.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_matches bk_matches_create(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max <= BK_MARKS_MAX);
    bk_matches self = {.shown = 0};
    self.sets[0] = bk_marks_create(arena, count_max);
    self.sets[1] = bk_marks_create(arena, count_max);
    return self;
}

bk_result bk_matches_attach(bk_matches *self, bk_document *document) {
    BK_ASSERT(self->sets[0].count == 0);
    BK_ASSERT(self->sets[1].count == 0);
    const bk_result result = bk_marks_attach(&self->sets[0], document);
    if (result != BK_OK) return result;
    const bk_result second = bk_marks_attach(&self->sets[1], document);
    if (second != BK_OK) bk_marks_detach(&self->sets[0], document);
    return second;
}

void bk_matches_detach(bk_matches *self, bk_document *document) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(self->shown < 2);
    bk_marks_detach(&self->sets[0], document);
    bk_marks_detach(&self->sets[1], document);
}

void bk_matches_start(bk_matches *self) {
    BK_ASSERT(self->shown < 2);
    bk_marks_clear(&self->sets[1U - self->shown]);
    BK_ASSERT(self->sets[1U - self->shown].count == 0);
}

bool bk_matches_add(bk_matches *self, const bk_match *match) {
    bk_marks *marks = &self->sets[1U - self->shown];
    BK_ASSERT(match->start.at <= match->end.at);
    // What is written at its ends stays out of it: `NeverGrowsWhenTypingAtEdges`.
    const bk_mark_options options = {.range = {.start = match->start.at, .end = match->end.at},
        .flags = BK_MARK_START_AFTER,
        .value = marks->count};
    bk_mark added;
    if (bk_marks_add(marks, &options, &added) != BK_OK) return false;
    // None is ever removed alone, so its index is its place in the order.
    BK_ASSERT(added.index == options.value);
    return true;
}

void bk_matches_show(bk_matches *self) {
    BK_ASSERT(self->shown < 2);
    self->shown = 1U - self->shown;
    // The old ones would follow the edits for nothing.
    bk_marks_clear(&self->sets[1U - self->shown]);
    BK_ASSERT(self->sets[1U - self->shown].count == 0);
}

uint32_t bk_matches_count(const bk_matches *self) {
    BK_ASSERT(self->shown < 2);
    BK_ASSERT(self->sets[self->shown].count < BK_MATCHES_NONE);
    return self->sets[self->shown].count;
}

const bk_marks *bk_matches_marks(const bk_matches *self) {
    BK_ASSERT(self->shown < 2);
    const bk_marks *marks = &self->sets[self->shown];
    BK_ASSERT(marks->count <= marks->count_max);
    return marks;
}

bk_match bk_matches_at(const bk_matches *self, uint32_t index) {
    const bk_marks *marks = &self->sets[self->shown];
    BK_ASSERT(index < marks->count);
    const bk_mark_range range = bk_marks_range(marks, bk_marks_at(marks, index));
    BK_ASSERT(range.start <= range.end);
    return (bk_match){.start = {range.start}, .end = {range.end}};
}

// Edits keep both the starts and the ends in order, so all these look at a few of them.
typedef enum matches_side {
    MATCHES_END_BEFORE,   // It ends before a place or at it.
    MATCHES_START_BEFORE, // It starts before a place.
    MATCHES_LESS,         // It goes before a range.
} matches_side;

static bool match_is_on(
    const bk_match *match, matches_side side, bk_match_place place, const bk_match *range) {
    BK_ASSERT(match->start.at <= match->end.at);
    BK_ASSERT(side <= MATCHES_LESS);
    if (side == MATCHES_END_BEFORE) return match->end.at <= place.byte;
    if (side == MATCHES_START_BEFORE) {
        return match->start.at < place.byte || (place.is_past && match->start.at == place.byte);
    }
    if (match->start.at != range->start.at) return match->start.at < range->start.at;
    return match->end.at < range->end.at;
}

// How many are on that side, which are the first ones.
static uint32_t matches_split(
    const bk_matches *self, matches_side side, bk_match_place place, const bk_match *range) {
    uint32_t first = 0;
    uint32_t last = bk_matches_count(self);
    BK_ASSERT(side != MATCHES_LESS || range != NULL);
    while (first < last) {
        const uint32_t middle = first + ((last - first) / 2U);
        const bk_match match = bk_matches_at(self, middle);
        if (match_is_on(&match, side, place, range)) {
            first = middle + 1U;
        } else {
            last = middle;
        }
    }
    BK_ASSERT(first <= bk_matches_count(self));
    return first;
}

uint32_t bk_matches_before(const bk_matches *self, bk_match_place place) {
    const uint32_t count = bk_matches_count(self);
    if (count == 0) return BK_MATCHES_NONE;
    BK_ASSERT(count <= self->sets[self->shown].count_max);
    const uint32_t before = matches_split(self, MATCHES_END_BEFORE, place, NULL);
    BK_ASSERT(before <= count);
    return before == 0 ? count - 1U : before - 1U;
}

uint32_t bk_matches_after(const bk_matches *self, bk_match_place place) {
    const uint32_t count = bk_matches_count(self);
    if (count == 0) return BK_MATCHES_NONE;
    BK_ASSERT(count <= self->sets[self->shown].count_max);
    const uint32_t before = matches_split(self, MATCHES_START_BEFORE, place, NULL);
    BK_ASSERT(before <= count);
    return before == count ? 0 : before;
}

uint32_t bk_matches_rank(const bk_matches *self, const bk_match *range) {
    BK_ASSERT(range->start.at <= range->end.at);
    BK_ASSERT(self->shown < 2);
    return matches_split(self, MATCHES_LESS, (bk_match_place){0}, range);
}

uint32_t bk_matches_find(const bk_matches *self, const bk_match *range) {
    BK_ASSERT(range->start.at <= range->end.at);
    const uint32_t rank = bk_matches_rank(self, range);
    BK_ASSERT(rank <= bk_matches_count(self));
    if (rank == bk_matches_count(self)) return BK_MATCHES_NONE;
    const bk_match match = bk_matches_at(self, rank);
    const bool is_same = match.start.at == range->start.at && match.end.at == range->end.at;
    return is_same ? rank : BK_MATCHES_NONE;
}

uint32_t bk_matches_touching(const bk_matches *self, const bk_match *range) {
    BK_ASSERT(range->start.at <= range->end.at);
    BK_ASSERT(self->shown < 2);
    // The first one that does not end before the range starts.
    uint32_t index = 0;
    if (range->start.at > 0) {
        const bk_match_place before = {.byte = range->start.at - 1U};
        index = matches_split(self, MATCHES_END_BEFORE, before, NULL);
    }
    if (index == bk_matches_count(self)) return BK_MATCHES_NONE;
    return bk_matches_at(self, index).start.at <= range->end.at ? index : BK_MATCHES_NONE;
}
