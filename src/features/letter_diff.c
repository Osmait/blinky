#include "features/letter_diff.h"

#include "base/arena.h"
#include "base/assert.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LETTERS_MAX (1U << 28U)
#define ROUNDS_MAX 32767U
#define PARTS_MAX 64U // Each one has half the changes of the one before.

// The first two numbers of a round that is remembered.
#define ROUND_BASE 0U
#define ROUND_LAST 1U

// Letters of both texts, from the first one to the last one, both inside. An empty one has the
// last one before the first one.
typedef struct diff_part {
    int32_t first[BK_LETTER_DIFF_SIDES];
    int32_t last[BK_LETTER_DIFF_SIDES];
} diff_part;

// One of the two ways to look for the middle: from the start, or from the end.
typedef struct diff_way {
    int32_t *points;
    int32_t base;   // The diagonal where it starts.
    int32_t offset; // From a diagonal to the place in the second text.
    int32_t low;    // The diagonals of this round.
    int32_t high;
} diff_way;

typedef struct diff_search {
    diff_part part;
    diff_way ways[BK_LETTER_DIFF_SIDES];
    int32_t diagonals;
    int32_t round;
    int32_t middle[BK_LETTER_DIFF_SIDES];
    bool is_even;
} diff_search;

typedef enum diff_found {
    DIFF_NOTHING, // Yet.
    DIFF_MIDDLE,  // Only where to cut.
    DIFF_WHOLE,   // Every step to it is remembered.
    DIFF_LATE,
} diff_found;

bk_letter_diff bk_letter_diff_create(bk_arena *arena, const bk_letter_diff_limits *limits) {
    BK_ASSERT(limits->letters_max > 0);
    BK_ASSERT(limits->letters_max <= LETTERS_MAX);
    BK_ASSERT(limits->rounds_max > 0);
    BK_ASSERT(limits->rounds_max <= ROUNDS_MAX);
    const uint64_t letters = limits->letters_max;
    const uint64_t rounds = limits->rounds_max;
    bk_letter_diff self = {.limits = *limits, .changes_max = limits->letters_max + 2U};
    for (uint32_t side = 0; side < BK_LETTER_DIFF_SIDES; side += 1) {
        self.letters[side] = bk_arena_take(arena, letters * sizeof(uint32_t), alignof(uint32_t));
        self.points[side] = bk_arena_take(
            arena, (2U * letters + 1U) * sizeof(int32_t), alignof(int32_t));
        self.rounds[side] = bk_arena_take(
            arena, rounds * (rounds + 4U) * sizeof(int32_t), alignof(int32_t));
    }
    self.changes = bk_arena_take(
        arena, (letters + 2U) * sizeof(bk_letter_change), alignof(bk_letter_change));
    return self;
}

static bool diff_is_same(const bk_letter_diff *self, int32_t before, int32_t after) {
    BK_ASSERT(before >= 0);
    BK_ASSERT(after >= 0);
    BK_ASSERT((uint32_t)before < self->counts[0]);
    BK_ASSERT((uint32_t)after < self->counts[1]);
    return self->letters[0][before] == self->letters[1][after];
}

// The answer -------------------------------------------------------------------------------------

static uint32_t change_end(const bk_letter_change *change, uint32_t side) {
    BK_ASSERT(side < BK_LETTER_DIFF_SIDES);
    BK_ASSERT(change->start[side] <= UINT32_MAX - change->count[side]);
    return change->start[side] + change->count[side];
}

// `ChangesOverlap`: the second one goes into the first one if nothing is between them.
static bool pair_join(bk_letter_change *first, const bk_letter_change *second) {
    BK_ASSERT(first->start[0] <= second->start[0]);
    BK_ASSERT(first->start[1] <= second->start[1]);
    const bool touches[] = {
        change_end(first, 0) >= second->start[0], change_end(first, 1) >= second->start[1]};
    if (!touches[0] && !touches[1]) return false;
    for (uint32_t side = 0; side < BK_LETTER_DIFF_SIDES; side += 1) {
        if (touches[side]) first->count[side] = change_end(second, side) - first->start[side];
    }
    return true;
}

static void pair_add(bk_letter_diff *self, const bk_letter_change *change) {
    BK_ASSERT(change->count[0] > 0 || change->count[1] > 0);
    if (self->changes_count > 0 && pair_join(&self->changes[self->changes_count - 1U], change)) {
        return;
    }
    BK_ASSERT(self->changes_count < self->changes_max);
    self->changes[self->changes_count] = *change;
    self->changes_count += 1;
}

static void pair_add_part(bk_letter_diff *self, const diff_part *part) {
    bk_letter_change change;
    for (uint32_t side = 0; side < BK_LETTER_DIFF_SIDES; side += 1) {
        BK_ASSERT(part->last[side] >= part->first[side] - 1);
        change.start[side] = (uint32_t)part->first[side];
        change.count[side] = (uint32_t)(part->last[side] - part->first[side] + 1);
    }
    if (change.count[0] == 0 && change.count[1] == 0) return;
    BK_ASSERT(change_end(&change, 0) <= self->counts[0]);
    pair_add(self, &change);
}

// The way back -----------------------------------------------------------------------------------

// Where a round is kept: its base, its last diagonal, and then the points of its diagonals from 1.
static int32_t *round_at(const bk_letter_diff *self, uint32_t way, uint32_t round) {
    BK_ASSERT(round > 0);
    BK_ASSERT(round <= self->limits.rounds_max);
    const uint32_t place = (round - 1U) * (round + 3U);
    return &self->rounds[way][place];
}

static void round_keep(const bk_letter_diff *self, uint32_t way, const diff_search *search) {
    const diff_way *from = &search->ways[way];
    int32_t *kept = round_at(self, way, (uint32_t)search->round);
    BK_ASSERT(from->low <= from->high);
    BK_ASSERT(from->high - from->low <= 2 * search->round);
    kept[ROUND_BASE] = from->base - from->low + 1;
    kept[ROUND_LAST] = from->high - from->low + 1;
    for (int32_t at = from->low; at <= from->high; at += 1) {
        kept[at - from->low + 2] = from->points[at];
    }
}

// The points of a way in one of its rounds, while it is walked back.
typedef struct diff_back {
    const int32_t *points; // From the diagonal 0.
    int32_t base;
    int32_t low;
    int32_t high;
    int32_t from; // The diagonal, from the base.
    int32_t offset;
    int32_t last; // Of the first text: a change ends where the letters are the same.
} diff_back;

static void back_open(diff_back *back, const bk_letter_diff *self, uint32_t way, uint32_t round) {
    const int32_t *kept = round_at(self, way, round);
    BK_ASSERT(kept[ROUND_LAST] >= 1);
    back->points = &kept[1];
    back->base = kept[ROUND_BASE];
    BK_ASSERT(back->base >= 1);
    back->low = 1;
    back->high = kept[ROUND_LAST];
}

// One letter that changes. The first text of the ones that are given goes into the change that is
// open, or opens another one.
static void back_put(
    bk_letter_diff *self, bool is_other, uint32_t side, int32_t before, int32_t after) {
    BK_ASSERT(before >= 0);
    BK_ASSERT(after >= 0);
    bk_letter_change *change = &self->changes[self->changes_count];
    if (is_other) {
        self->changes_count += 1;
        change += 1;
        *change = (bk_letter_change){.start = {UINT32_MAX, UINT32_MAX}};
    }
    BK_ASSERT(self->changes_count < self->changes_max);
    if ((uint32_t)before < change->start[0]) change->start[0] = (uint32_t)before;
    if ((uint32_t)after < change->start[1]) change->start[1] = (uint32_t)after;
    change->count[side] += 1;
}

// One step back of the way from the start.
static void back_first(bk_letter_diff *self, diff_back *back) {
    const int32_t at = back->from + back->base;
    const int32_t *points = back->points;
    BK_ASSERT(at >= back->low);
    BK_ASSERT(at <= back->high);
    if (at == back->low || (at < back->high && points[at - 1] < points[at + 1])) {
        const int32_t before = points[at + 1];
        const int32_t after = before - back->from - back->offset;
        back_put(self, before < back->last, 1, before + 1, after);
        back->last = before;
        back->from += 1;
    } else {
        const int32_t before = points[at - 1] + 1;
        const int32_t after = before - back->from - back->offset;
        back_put(self, before < back->last, 0, before, after + 1);
        back->last = before - 1;
        back->from -= 1;
    }
}

// The same of the way from the end.
static void back_last(bk_letter_diff *self, diff_back *back) {
    const int32_t at = back->from + back->base;
    const int32_t *points = back->points;
    BK_ASSERT(at >= back->low);
    BK_ASSERT(at <= back->high);
    if (at == back->low || (at < back->high && points[at - 1] >= points[at + 1])) {
        const int32_t before = points[at + 1] - 1;
        const int32_t after = before - back->from - back->offset;
        back_put(self, before > back->last, 0, before + 1, after + 1);
        back->last = before + 1;
        back->from += 1;
    } else {
        const int32_t before = points[at - 1];
        const int32_t after = before - back->from - back->offset;
        back_put(self, before > back->last, 1, before + 1, after + 1);
        back->last = before;
        back->from -= 1;
    }
}

// Joins the changes from `first` on, that a way left, with the ones before.
static void back_close(bk_letter_diff *self, uint32_t first, bool is_reversed) {
    uint32_t end = self->changes_count + 1U;
    BK_ASSERT(first < end);
    BK_ASSERT(end <= self->changes_max);
    if (is_reversed) {
        for (uint32_t low = first, high = end - 1U; low < high; low += 1, high -= 1) {
            const bk_letter_change kept = self->changes[low];
            self->changes[low] = self->changes[high];
            self->changes[high] = kept;
        }
    }
    self->changes_count = first;
    if (first == 0) {
        self->changes_count = end;
        return;
    }
    // Only the first one may touch another one, and then the others go one place back.
    for (uint32_t index = first; index < end; index += 1) {
        const bk_letter_change change = self->changes[index];
        pair_add(self, &change);
    }
}

// `WALKTRACE`: from the middle to the start, and then from the middle to the end.
static void search_walk(bk_letter_diff *self, const diff_search *search) {
    const uint32_t round = (uint32_t)search->round;
    BK_ASSERT(round > 0);
    BK_ASSERT(round <= self->limits.rounds_max + 1U);
    for (uint32_t way = 0; way < BK_LETTER_DIFF_SIDES; way += 1) {
        const diff_way *from = &search->ways[way];
        diff_back back = {.points = from->points,
            .base = from->base,
            .low = from->low,
            .high = from->high,
            .from = search->middle[0] - search->middle[1] - from->offset,
            .offset = from->offset,
            .last = way == 0 ? INT32_MIN : INT32_MAX};
        const uint32_t first = self->changes_count;
        self->changes[first] = (bk_letter_change){.start = {UINT32_MAX, UINT32_MAX}};
        // If the ways met before the second one had its turn, it is still in the round before, and
        // that one is remembered too.
        uint32_t left = round;
        if (way == 1 && !search->is_even) left -= 1;
        for (; left > 0; left -= 1) {
            if (way == 0) {
                back_first(self, &back);
            } else {
                back_last(self, &back);
            }
            if (left > 1) back_open(&back, self, way, left - 1U);
        }
        const bool has_any = self->changes[first].count[0] > 0 || self->changes[first].count[1] > 0;
        if (has_any) back_close(self, first, way == 0);
    }
}

// The middle -------------------------------------------------------------------------------------

// `ClipDiagonalBound`: the closest diagonal that there is, of the ones that go in this round.
static int32_t search_clip(const diff_search *search, int32_t diagonal, int32_t base) {
    BK_ASSERT(base >= 0);
    BK_ASSERT(base < search->diagonals);
    if (diagonal >= 0 && diagonal < search->diagonals) return diagonal;
    const uint32_t round = (uint32_t)search->round % 2U;
    if (diagonal < 0) return (uint32_t)base % 2U == round ? 0 : 1;
    const uint32_t above = (uint32_t)(search->diagonals - base - 1) % 2U;
    return above == round ? search->diagonals - 1 : search->diagonals - 2;
}

static void search_open(bk_letter_diff *self, const diff_part *part, diff_search *search) {
    *search = (diff_search){.part = *part};
    // The start is just before the first letters.
    search->part.first[0] -= 1;
    search->part.first[1] -= 1;
    const int32_t rows = search->part.last[1] - search->part.first[1];
    const int32_t columns = search->part.last[0] - search->part.first[0];
    BK_ASSERT(rows > 0);
    BK_ASSERT(columns > 0);
    search->diagonals = rows + columns + 1;
    search->ways[0] = (diff_way){.points = self->points[0],
        .base = rows,
        .offset = search->part.first[0] - search->part.first[1]};
    search->ways[1] = (diff_way){.points = self->points[1],
        .base = columns,
        .offset = search->part.last[0] - search->part.last[1]};
    search->is_even = (uint32_t)rows % 2U == (uint32_t)columns % 2U;
    for (int32_t at = 0; at < search->diagonals; at += 1) {
        self->points[0][at] = 0;
        self->points[1][at] = 0;
    }
    self->points[0][rows] = search->part.first[0];
    self->points[1][columns] = search->part.last[0];
}

// Whether both ways met in a diagonal. If the letters that are the same go over the other way,
// only where to cut is known.
static diff_found search_meet(
    const bk_letter_diff *self, diff_search *search, bool is_clean, int32_t before, int32_t after) {
    BK_ASSERT(before >= search->part.first[0]);
    BK_ASSERT(before <= search->part.last[0]);
    search->middle[0] = before;
    search->middle[1] = after;
    const bool is_kept = (uint32_t)search->round <= self->limits.rounds_max + 1U;
    return is_clean && is_kept ? DIFF_WHOLE : DIFF_MIDDLE;
}

static int32_t distance(int32_t a, int32_t b) {
    BK_ASSERT(a >= 0);
    BK_ASSERT(b >= 0);
    return a > b ? a - b : b - a;
}

static diff_found search_first(bk_letter_diff *self, diff_search *search) {
    diff_way *way = &search->ways[0];
    const diff_way *other = &search->ways[1];
    int32_t *points = way->points;
    way->low = search_clip(search, way->base - search->round, way->base);
    way->high = search_clip(search, way->base + search->round, way->base);
    for (int32_t at = way->low; at <= way->high; at += 2) {
        const bool is_down = at == way->low || (at < way->high && points[at - 1] < points[at + 1]);
        int32_t before = is_down ? points[at + 1] : points[at - 1] + 1;
        int32_t after = before - (at - way->base) - way->offset;
        const int32_t start = before;
        while (before < search->part.last[0] && after < search->part.last[1]) {
            if (!diff_is_same(self, before + 1, after + 1)) break;
            before += 1;
            after += 1;
        }
        const uint64_t steps = (uint64_t)(before - start) + 1U;
        if (self->steps < steps) return DIFF_LATE;
        self->steps -= steps;
        points[at] = before;
        if (search->is_even || distance(at, other->base) > search->round - 1) continue;
        if (before < other->points[at]) continue;
        return search_meet(self, search, start <= other->points[at], before, after);
    }
    BK_ASSERT(way->low >= 0);
    BK_ASSERT(way->high < search->diagonals);
    return DIFF_NOTHING;
}

static diff_found search_last(bk_letter_diff *self, diff_search *search) {
    diff_way *way = &search->ways[1];
    const diff_way *other = &search->ways[0];
    int32_t *points = way->points;
    way->low = search_clip(search, way->base - search->round, way->base);
    way->high = search_clip(search, way->base + search->round, way->base);
    for (int32_t at = way->low; at <= way->high; at += 2) {
        const bool is_left = at == way->low || (at < way->high && points[at - 1] >= points[at + 1]);
        int32_t before = is_left ? points[at + 1] - 1 : points[at - 1];
        int32_t after = before - (at - way->base) - way->offset;
        const int32_t start = before;
        while (before > search->part.first[0] && after > search->part.first[1]) {
            if (!diff_is_same(self, before, after)) break;
            before -= 1;
            after -= 1;
        }
        const uint64_t steps = (uint64_t)(start - before) + 1U;
        if (self->steps < steps) return DIFF_LATE;
        self->steps -= steps;
        points[at] = before;
        if (!search->is_even || distance(at, other->base) > search->round) continue;
        if (before > other->points[at]) continue;
        return search_meet(self, search, start >= other->points[at], before, after);
    }
    BK_ASSERT(way->low >= 0);
    BK_ASSERT(way->high < search->diagonals);
    return DIFF_NOTHING;
}

// `ComputeRecursionPoint`.
static diff_found search_run(bk_letter_diff *self, diff_search *search) {
    BK_ASSERT(search->round == 0);
    BK_ASSERT(search->diagonals > 2);
    for (search->round = 1;; search->round += 1) {
        // The ways meet at half the letters of both texts at the latest.
        BK_ASSERT(search->round <= (search->diagonals / 2) + 1);
        diff_found found = search_first(self, search);
        if (found == DIFF_NOTHING) found = search_last(self, search);
        if (found != DIFF_NOTHING) return found;
        if ((uint32_t)search->round > self->limits.rounds_max) continue;
        round_keep(self, 0, search);
        round_keep(self, 1, search);
    }
}

// Takes out the letters that are the same at both ends.
static void part_trim(bk_letter_diff *self, diff_part *part) {
    BK_ASSERT(part->last[0] < (int32_t)self->counts[0]);
    BK_ASSERT(part->last[1] < (int32_t)self->counts[1]);
    while (part->first[0] <= part->last[0] && part->first[1] <= part->last[1]) {
        if (!diff_is_same(self, part->first[0], part->first[1])) break;
        part->first[0] += 1;
        part->first[1] += 1;
    }
    while (part->first[0] <= part->last[0] && part->first[1] <= part->last[1]) {
        if (!diff_is_same(self, part->last[0], part->last[1])) break;
        part->last[0] -= 1;
        part->last[1] -= 1;
    }
}

// `ComputeDiffRecursive`, with the parts that are left in a stack. False if it was late.
static bool diff_find(bk_letter_diff *self) {
    diff_part parts[PARTS_MAX];
    uint32_t count = 1;
    parts[0] = (diff_part){.last = {(int32_t)self->counts[0] - 1, (int32_t)self->counts[1] - 1}};
    while (count > 0) {
        count -= 1;
        diff_part part = parts[count];
        part_trim(self, &part);
        const bool is_empty = part.first[0] > part.last[0] || part.first[1] > part.last[1];
        // There is always room: each part has half the changes of the one that it comes from.
        if (is_empty || count + 2U > PARTS_MAX) {
            pair_add_part(self, &part);
            continue;
        }
        diff_search search;
        search_open(self, &part, &search);
        const diff_found found = search_run(self, &search);
        if (found == DIFF_LATE) return false;
        if (found == DIFF_WHOLE) {
            search_walk(self, &search);
            continue;
        }
        BK_ASSERT(found == DIFF_MIDDLE);
        diff_part after = part;
        diff_part before = part;
        for (uint32_t side = 0; side < BK_LETTER_DIFF_SIDES; side += 1) {
            before.last[side] = search.middle[side];
            after.first[side] = search.middle[side] + 1;
        }
        parts[count] = after;
        parts[count + 1U] = before;
        count += 2;
    }
    BK_ASSERT(self->changes_count <= self->changes_max);
    return true;
}

// Where a change goes, if there is a choice ------------------------------------------------------

// Whether the letter that comes into a change that moves is the one that goes out of it.
static bool change_slides(
    const bk_letter_diff *self, const bk_letter_change *change, const uint32_t *start) {
    BK_ASSERT(change->count[0] > 0 || change->count[1] > 0);
    for (uint32_t side = 0; side < BK_LETTER_DIFF_SIDES; side += 1) {
        const uint32_t count = change->count[side];
        if (count == 0) continue;
        BK_ASSERT(start[side] + count < self->counts[side]);
        const uint32_t *letters = self->letters[side];
        if (letters[start[side]] != letters[start[side] + count]) return false;
    }
    return true;
}

// Moves a change down as far as it goes.
static void change_down(bk_letter_diff *self, uint32_t index) {
    BK_ASSERT(index < self->changes_count);
    bk_letter_change *change = &self->changes[index];
    const bool is_last = index + 1U == self->changes_count;
    const uint32_t *stop = is_last ? self->counts : self->changes[index + 1U].start;
    BK_ASSERT(change_end(change, 0) <= stop[0]);
    while (change_end(change, 0) < stop[0] && change_end(change, 1) < stop[1]) {
        if (!change_slides(self, change, change->start)) break;
        const bool is_same = diff_is_same(
            self, (int32_t)change->start[0], (int32_t)change->start[1]);
        const bool is_same_end = diff_is_same(
            self, (int32_t)change_end(change, 0), (int32_t)change_end(change, 1));
        if (is_same_end && !is_same) break;
        change->start[0] += 1;
        change->start[1] += 1;
    }
}

// Whether a change starts or ends at an end of its text. Monaco counts the last letter as one.
static uint32_t change_score_side(uint32_t start, uint32_t count, uint32_t letters) {
    BK_ASSERT(count <= letters);
    BK_ASSERT(start <= letters - count);
    if (start <= 1U || start + 1U >= letters) return 1;
    return count > 0 && start + count + 1U >= letters ? 1 : 0;
}

static uint32_t change_score(
    const bk_letter_diff *self, const bk_letter_change *change, const uint32_t *start) {
    uint32_t score = 0;
    BK_ASSERT(start[0] <= self->counts[0]);
    BK_ASSERT(start[1] <= self->counts[1]);
    for (uint32_t side = 0; side < BK_LETTER_DIFF_SIDES; side += 1) {
        score += change_score_side(start[side], change->count[side], self->counts[side]);
    }
    return score;
}

// Moves a change up to the best place that it finds.
static void change_up(bk_letter_diff *self, uint32_t index) {
    BK_ASSERT(index < self->changes_count);
    bk_letter_change *change = &self->changes[index];
    uint32_t stop[BK_LETTER_DIFF_SIDES] = {0, 0};
    if (index > 0) {
        stop[0] = change_end(&self->changes[index - 1U], 0);
        stop[1] = change_end(&self->changes[index - 1U], 1);
    }
    uint32_t best = 0;
    uint32_t best_score = change_score(self, change, change->start);
    for (uint32_t moved = 1;; moved += 1) {
        if (change->start[0] < stop[0] + moved || change->start[1] < stop[1] + moved) break;
        const uint32_t start[] = {change->start[0] - moved, change->start[1] - moved};
        if (!change_slides(self, change, start)) break;
        uint32_t score = change_score(self, change, start);
        if (start[0] == stop[0] && start[1] == stop[1]) score += 5U;
        if (score <= best_score) continue;
        best = moved;
        best_score = score;
    }
    change->start[0] -= best;
    change->start[1] -= best;
    BK_ASSERT(change->start[0] >= stop[0]);
}

// Joins a change with the one after it, if they touch.
static bool pair_join_next(bk_letter_diff *self, uint32_t index) {
    BK_ASSERT(index + 1U < self->changes_count);
    if (!pair_join(&self->changes[index], &self->changes[index + 1U])) return false;
    for (uint32_t at = index + 1U; at + 1U < self->changes_count; at += 1) {
        self->changes[at] = self->changes[at + 1U];
    }
    self->changes_count -= 1;
    BK_ASSERT(self->changes_count > 0);
    return true;
}

// `PrettifyChanges`.
static void changes_place(bk_letter_diff *self) {
    uint32_t index = 0;
    while (index < self->changes_count) {
        change_down(self, index);
        const bool has_next = index + 1U < self->changes_count;
        if (!has_next || !pair_join_next(self, index)) index += 1;
    }
    BK_ASSERT(index == self->changes_count);
    while (index > 0) {
        const uint32_t at = index - 1U;
        BK_ASSERT(at < self->changes_count);
        change_up(self, at);
        // After joining, the one before is tried again with what it has now.
        if (at > 0) (void)pair_join_next(self, at - 1U);
        index -= 1;
    }
}

bool bk_letter_diff_run(bk_letter_diff *self, bool is_pretty, uint64_t steps_max) {
    BK_ASSERT(self->counts[0] <= self->limits.letters_max);
    BK_ASSERT(self->counts[1] <= self->limits.letters_max);
    self->changes_count = 0;
    self->steps = steps_max;
    if (!diff_find(self)) {
        self->changes_count = 0;
        const diff_part whole = {
            .last = {(int32_t)self->counts[0] - 1, (int32_t)self->counts[1] - 1}};
        pair_add_part(self, &whole);
        return false;
    }
    if (is_pretty) changes_place(self);
    return true;
}
