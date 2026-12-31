#include "view/folding.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/sort.h"
#include "base/units.h"
#include "language/fold_commands.h"
#include "language/fold_ranges.h"
#include "language/folds.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/reader.h"
#include "view/projection.h"
#include "view/spans.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Following the text -----------------------------------------------------------------------------

// After its first line, a change takes some lines out and puts others, which the projection hides
// if that line is hidden.
typedef struct folding_change {
    uint32_t line;
    uint32_t removed;
    uint32_t added;
} folding_change;

// False if nothing of the range is left.
static bool hidden_move(bk_fold_hidden *range, const folding_change *change) {
    BK_ASSERT(range->first <= range->last);
    const uint32_t line = change->line;
    const uint32_t last_old = line + change->removed;
    BK_ASSERT(last_old >= line);
    const bool goes_after = range->last > last_old;
    if (range->last < line) return true;
    if (range->first > line) {
        if (range->last <= last_old) return false;
        const uint32_t first = range->first > last_old ? range->first : last_old + 1U;
        range->first = first - change->removed + change->added;
    }
    range->last = goes_after ? range->last - change->removed + change->added : line + change->added;
    return true;
}

static void folding_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool moves_all) {
    const bk_folding *folding = context;
    BK_ASSERT(reader != NULL);
    BK_ASSERT(folding->document != NULL);
    (void)change;
    (void)moves_all;
}

static void folding_follow(void *context, const bk_reader *reader, const bk_change *change) {
    bk_folding *folding = context;
    BK_ASSERT(reader != NULL);
    BK_ASSERT(folding->count <= folding->count_max);
    // When every line that was seen goes away, the projection shows all of them. It heard the
    // change before, and only it knows: a range that is seen may be one that had no room.
    const uint64_t shows_all = folding->projection->shows_all;
    const bool is_shown = shows_all != folding->shows_all;
    folding->shows_all = shows_all;
    const uint32_t line = change->start.of[BK_SUM_BREAKS];
    const folding_change of = {.line = line,
        .removed = change->end_old.of[BK_SUM_BREAKS] - line,
        .added = change->end_new.of[BK_SUM_BREAKS] - line};
    if (folding->count == 0 || (of.removed == 0 && of.added == 0)) return;
    folding->has_moved = true;
    uint32_t count = 0;
    for (uint32_t index = 0; index < folding->count && !is_shown; index += 1) {
        bk_fold_hidden range = folding->hidden[index];
        if (!hidden_move(&range, &of)) continue;
        folding->hidden[count] = range;
        count += 1;
    }
    folding->count = count;
}

// Joining both -----------------------------------------------------------------------------------

static bool hidden_is_after(const void *context, uint32_t a, uint32_t b) {
    const bk_fold_hidden *ranges = context;
    BK_ASSERT(ranges != NULL);
    if (ranges[a].first == ranges[b].first) return ranges[a].last < ranges[b].last;
    return ranges[a].first > ranges[b].first;
}

static void hidden_swap(void *context, uint32_t a, uint32_t b) {
    bk_fold_hidden *ranges = context;
    BK_ASSERT(ranges != NULL);
    BK_ASSERT(a != b);
    const bk_fold_hidden kept = ranges[a];
    ranges[a] = ranges[b];
    ranges[b] = kept;
}

// What the folds hide goes to `next`. After an edit the ranges may be out of order, or cross each
// other.
static uint32_t folding_read(const bk_folding *folding) {
    bk_fold_hidden *next = folding->next;
    uint32_t count = 0;
    uint32_t at = 0;
    bool is_ordered = true;
    bk_fold_hidden range;
    while (bk_folds_hidden_next(folding->folds, &at, &range)) {
        BK_ASSERT(count < folding->count_max);
        if (count > 0 && range.first <= next[count - 1U].last) is_ordered = false;
        next[count] = range;
        count += 1;
    }
    if (is_ordered) return count;
    const bk_sort_by by = {.is_after = hidden_is_after, .swap = hidden_swap, .context = next};
    bk_sort(&by, count);
    uint32_t joined = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_fold_hidden one = next[index];
        if (joined > 0 && one.first <= next[joined - 1U].last) {
            if (one.last > next[joined - 1U].last) next[joined - 1U].last = one.last;
            continue;
        }
        next[joined] = one;
        joined += 1;
    }
    BK_ASSERT(joined <= count);
    return joined;
}

static bool folding_is_same(const bk_folding *folding, uint32_t next_count) {
    BK_ASSERT(next_count <= folding->count_max);
    BK_ASSERT(folding->count <= folding->count_max);
    if (folding->count != next_count) return false;
    for (uint32_t index = 0; index < next_count; index += 1) {
        if (folding->hidden[index].first != folding->next[index].first) return false;
        if (folding->hidden[index].last != folding->next[index].last) return false;
    }
    return true;
}

typedef struct folding_ranges {
    const bk_fold_hidden *of;
    uint32_t count;
} folding_ranges;

// Hides or shows the lines of some ranges that are not in others. Answers how many could not be.
static uint32_t folding_change_lines(
    bk_projection *projection, folding_ranges ranges, folding_ranges others, bool hides) {
    uint32_t left_out = 0;
    uint32_t other = 0;
    for (uint32_t index = 0; index < ranges.count; index += 1) {
        const uint32_t last = ranges.of[index].last;
        uint32_t line = ranges.of[index].first;
        BK_ASSERT(line <= last);
        BK_ASSERT(index == 0 || line > ranges.of[index - 1U].last);
        while (line <= last) {
            while (other < others.count && others.of[other].last < line) other += 1;
            const bool has_other = other < others.count && others.of[other].first <= last;
            const uint32_t end = has_other ? others.of[other].first : last + 1U;
            if (end > line) {
                const bk_line first = {line};
                const bk_result result = hides ? bk_projection_hide(projection, first, end - line,
                                                     BK_HIDDEN_BY_FOLDS)
                                               : bk_projection_show(projection, first, end - line,
                                                     BK_HIDDEN_BY_FOLDS);
                if (result != BK_OK) left_out += 1;
            }
            if (!has_other) break;
            line = others.of[other].last + 1U;
        }
    }
    return left_out;
}

// All that the folds hide. Two ranges that an edit left together may be one span with what the app
// hides, and to show one of them needs room: without it, nobody would ever show it. The ones of all
// the text cut no span, so they are never refused.
static void folding_show_all(bk_folding *folding) {
    bk_projection *projection = folding->projection;
    const uint32_t lines = bk_spans_lines(&projection->spans);
    BK_ASSERT(lines > 0);
    const bk_result result = bk_projection_show(
        projection, (bk_line){0}, lines, BK_HIDDEN_BY_FOLDS);
    BK_ASSERT(result == BK_OK);
}

// Whether the ranges that were left out may be hidden now, though the folds are the same.
static bool folding_has_new_room(const bk_folding *folding) {
    const bk_projection *projection = folding->projection;
    BK_ASSERT(folding->is_applied);
    BK_ASSERT(folding->hides <= projection->hides);
    if (folding->left_out == 0) return false;
    const bool has_changed = projection->hides != folding->hides ||
                             projection->spans.alone_count < folding->alone;
    return has_changed && bk_projection_has_room_to_hide(projection);
}

bool bk_folding_apply(bk_folding *folding) {
    const bk_folds *folds = folding->folds;
    BK_ASSERT(folding->document != NULL);
    BK_ASSERT(folds->document == folding->document);
    const bool is_same_version = folding->is_applied && folding->version == folds->version;
    if (is_same_version && !folding_has_new_room(folding)) return false;
    folding->is_applied = true;
    folding->version = folds->version;
    const uint32_t next_count = folding_read(folding);
    const bool is_same = folding_is_same(folding, next_count);
    const bool has_moved = folding->has_moved;
    folding->has_moved = false;
    // The ones that were left out still are, if there is no more room than there was for them.
    const bool is_full = folding->left_out > 0 &&
                         !bk_projection_has_room_to_hide(folding->projection);
    if (is_same && (folding->left_out == 0 || is_full)) return has_moved;
    const folding_ranges next = {.of = folding->next, .count = next_count};
    folding_ranges hidden = {.of = folding->hidden, .count = folding->count};
    // To show some lines in the middle of others, the projection needs room. To show all of them it
    // does not, so then it starts again.
    if (folding_change_lines(folding->projection, hidden, next, false) > 0 ||
        folding->left_out > 0) {
        folding_show_all(folding);
        hidden = (folding_ranges){.of = NULL, .count = 0};
    }
    folding->left_out = folding_change_lines(folding->projection, next, hidden, true);
    folding->alone = folding->projection->spans.alone_count;
    folding->hides = folding->projection->hides;
    bk_fold_hidden *kept = folding->hidden;
    folding->hidden = folding->next;
    folding->next = kept;
    folding->count = next_count;
    return true;
}

bk_byte bk_folding_place(const bk_folding *folding, bk_byte place) {
    BK_ASSERT(folding->document != NULL);
    const bk_reader reader = bk_document_reader(folding->document);
    const uint32_t line = bk_reader_place(&reader, place).of[BK_SUM_BREAKS];
    const uint32_t seen = bk_folds_seen_line(folding->folds, line);
    BK_ASSERT(seen <= line);
    if (seen == line) return place;
    return (bk_byte){bk_reader_line(&reader, (bk_line){seen}).end};
}

// Its life ---------------------------------------------------------------------------------------

bk_folding bk_folding_create(bk_arena *arena, uint32_t ranges_max) {
    BK_ASSERT(ranges_max > 0);
    BK_ASSERT(ranges_max <= BK_FOLDS_MAX);
    const uint64_t size = sizeof(bk_fold_hidden) * (uint64_t)ranges_max;
    return (bk_folding){.hidden = bk_arena_take(arena, size, alignof(bk_fold_hidden)),
        .next = bk_arena_take(arena, size, alignof(bk_fold_hidden)),
        .count_max = ranges_max};
}

bk_result bk_folding_attach(bk_folding *folding, bk_projection *projection, const bk_folds *folds) {
    BK_ASSERT(folding->document == NULL);
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(projection->document == folds->document);
    BK_ASSERT(folding->count_max >= folds->shown.count_max);
    const bk_follower follower = {
        .context = folding, .leave = folding_leave, .follow = folding_follow};
    const bk_result result = bk_followers_add(folds->document, &follower);
    if (result != BK_OK) return result;
    folding->document = folds->document;
    folding->projection = projection;
    folding->folds = folds;
    folding->count = 0;
    folding->is_applied = false;
    folding->has_moved = false;
    folding->shows_all = projection->shows_all;
    folding->hides = projection->hides; // Another one counts its own.
    folding->left_out = 0;
    return BK_OK;
}

void bk_folding_detach(bk_folding *folding) {
    BK_ASSERT(folding->document != NULL);
    BK_ASSERT(folding->projection->document == folding->document);
    const folding_ranges hidden = {.of = folding->hidden, .count = folding->count};
    const folding_ranges none = {.of = NULL, .count = 0};
    if (folding_change_lines(folding->projection, hidden, none, false) > 0) {
        folding_show_all(folding);
    }
    bk_followers_remove(folding->document, folding);
    folding->document = NULL;
    folding->count = 0;
}
