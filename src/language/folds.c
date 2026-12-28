#include "language/folds.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/units.h"
#include "language/fold_given.h"
#include "language/fold_ranges.h"
#include "language/fold_scan.h"
#include "language/indents.h"
#include "text/anchors.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The flags of `shown` that are not of the list. The ones of an edit are only there during it.
#define GROWS 8U // What is written at its ends goes inside.
#define START_IS_BEFORE 16U
#define START_IS_INSIDE 32U
#define END_IS_BEFORE 64U
#define END_IS_INSIDE 128U
#define VERSION_NONE UINT64_MAX
#define KEPT_BY_A_MERGE (BK_FOLD_IS_COLLAPSED | BK_FOLD_IS_MADE | BK_FOLD_IS_RECOVERED)
#define FOLLOWED_FEW 64U
#define FOLLOWED_MAX (1U << 18U) // Some milliseconds.
#define OF_START (START_IS_BEFORE | START_IS_INSIDE)
#define OF_END (END_IS_BEFORE | END_IS_INSIDE)

// Following the text -----------------------------------------------------------------------------

// The lines of a change, and which ranges may have an end in them.
typedef struct folds_change {
    const bk_reader *reader;
    const bk_change *change;
    uint32_t line;      // The first one.
    uint32_t line_old;  // The last one, before the change.
    uint32_t line_end;  // Where the first one ends, before the change or after it.
    uint32_t line_last; // The last one, before the change or after it.
    uint32_t last_end;
    uint32_t delta; // How many lines more, which may be less than none.
    bool moves_all;
} folds_change;

/// `is_after`: whether `reader` has the text that the change leaves.
static folds_change folds_change_of(
    const bk_reader *reader, const bk_change *change, bool is_after) {
    BK_ASSERT(reader != NULL);
    BK_ASSERT(change->start.of[BK_SUM_BREAKS] <= change->end_old.of[BK_SUM_BREAKS]);
    const bk_line line = {change->start.of[BK_SUM_BREAKS]};
    const bk_line last = {(is_after ? change->end_new : change->end_old).of[BK_SUM_BREAKS]};
    const uint32_t end = bk_reader_line(reader, line).end;
    return (folds_change){.reader = reader,
        .change = change,
        .line = line.at,
        .line_end = end,
        .line_last = last.at,
        .last_end = last.at == line.at ? end : bk_reader_line(reader, last).end,
        .line_old = change->end_old.of[BK_SUM_BREAKS],
        .delta = change->end_new.of[BK_SUM_BREAKS] - change->end_old.of[BK_SUM_BREAKS]};
}

// After edits that joined many blocks thousands of ends are in the first line of a change or in the
// last one, so both are found once.
static uint32_t folds_line_end(const folds_change *of, uint32_t line) {
    BK_ASSERT(line >= of->line);
    BK_ASSERT(of->line_end >= of->change->start.of[BK_SUM_BYTES]);
    if (line == of->line) return of->line_end;
    if (line == of->line_last) return of->last_end;
    return bk_reader_line(of->reader, (bk_line){line}).end;
}

// Where a place goes: `*tail` becomes how far it will be from the start of the change, or the byte
// where it is if the change does not move it.
static uint32_t place_leave(
    const folds_change *of, uint32_t line, uint32_t *tail, bk_side side, uint32_t flag_before) {
    BK_ASSERT(line >= of->line);
    BK_ASSERT(line <= of->line_old);
    const uint32_t end = folds_line_end(of, line);
    BK_ASSERT(*tail <= end);
    const uint32_t place = end - *tail;
    if (place > of->change->end_old.of[BK_SUM_BYTES]) return 0;
    if (place < of->change->start.of[BK_SUM_BYTES]) {
        *tail = place;
        return flag_before;
    }
    const bk_anchor_move move = {
        .reader = of->reader, .change = of->change, .moves_all = of->moves_all};
    *tail = bk_anchor_leave(&move, (bk_byte){place}, side);
    BK_ASSERT(flag_before == START_IS_BEFORE || flag_before == END_IS_BEFORE);
    return flag_before << 1U;
}

static void range_leave(bk_folds *folds, const folds_change *change, uint32_t index) {
    _Static_assert(START_IS_INSIDE == START_IS_BEFORE << 1U, "the flags of a start are together");
    _Static_assert(END_IS_INSIDE == END_IS_BEFORE << 1U, "the flags of an end are together");
    bk_fold_list *shown = &folds->shown;
    BK_ASSERT(index < shown->count);
    const bool grows = (shown->flags[index] & GROWS) != 0;
    const uint32_t start = shown->starts[index];
    const uint32_t end = shown->ends[index];
    uint32_t flags = shown->flags[index];
    BK_ASSERT((flags & (OF_START | OF_END)) == 0);
    if (start >= change->line && start <= change->line_old) {
        const bk_side side = grows ? BK_SIDE_BEFORE : BK_SIDE_AFTER;
        flags |= place_leave(change, start, &folds->start_tails[index], side, START_IS_BEFORE);
    }
    if (end >= change->line && end <= change->line_old) {
        const bk_side side = grows ? BK_SIDE_AFTER : BK_SIDE_BEFORE;
        flags |= place_leave(change, end, &folds->end_tails[index], side, END_IS_BEFORE);
    }
    shown->flags[index] = (uint8_t)flags;
}

// The parents of what is shown, and in which order it is.
static void folds_nest(bk_folds *folds) {
    bk_fold_list *shown = &folds->shown;
    folds->is_ordered = bk_fold_list_nest(shown);
    folds->is_sorted = folds->is_ordered || bk_fold_list_is_sorted(shown);
    BK_ASSERT(folds->is_sorted || !folds->is_ordered);
    BK_ASSERT(shown->count > 1U || folds->is_sorted);
}

// The ranges that are open and were found go. The next merge does not look at them, and finds them
// again if they are still there.
static void folds_drop_open(bk_folds *folds) {
    BK_SEEN(FOLDS_DROPPED);
    bk_fold_list *shown = &folds->shown;
    uint32_t count = 0;
    for (uint32_t index = 0; index < shown->count; index += 1) {
        BK_ASSERT((shown->flags[index] & (OF_START | OF_END)) == 0);
        if ((shown->flags[index] & KEPT_BY_A_MERGE) == 0) continue;
        shown->starts[count] = shown->starts[index];
        shown->ends[count] = shown->ends[index];
        shown->kinds[count] = shown->kinds[index];
        shown->flags[count] = shown->flags[index];
        folds->start_tails[count] = folds->start_tails[index];
        folds->end_tails[count] = folds->end_tails[index];
        count += 1;
    }
    BK_ASSERT(count <= shown->count);
    shown->count = count;
    folds->version += 1;
    folds_nest(folds);
}

// An edit that joins or moves lines may look at every range, and a command may make as many edits
// as there are lines. So there is a limit for all of them, until the next merge.
static void folds_follow_more(bk_folds *folds, uint32_t looked) {
    BK_ASSERT(looked <= folds->shown.count);
    BK_ASSERT(folds->followed <= FOLLOWED_MAX + folds->shown.count_max);
    if (looked <= FOLLOWED_FEW || folds->followed > FOLLOWED_MAX) return;
    folds->followed += looked;
}

static void folds_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool moves_all) {
    bk_folds *folds = context;
    const bk_fold_list *shown = &folds->shown;
    if (folds->followed > FOLLOWED_MAX && folds->is_stale) {
        folds_drop_open(folds);
        folds->followed = 0;
    }
    if (shown->count == 0) return;
    folds_change of = folds_change_of(reader, change, false);
    of.moves_all = moves_all;
    if (!folds->is_ordered) {
        folds_follow_more(folds, shown->count);
        for (uint32_t index = 0; index < shown->count; index += 1) range_leave(folds, &of, index);
        return;
    }
    // The ones that start in those lines, and the ones around the first line.
    const uint32_t first = bk_fold_list_from(shown, of.line);
    uint32_t index = first;
    while (index < shown->count && shown->starts[index] <= of.line_old) {
        range_leave(folds, &of, index);
        index += 1;
    }
    folds_follow_more(folds, index - first);
    index = first == 0 ? BK_FOLD_NONE : first - 1U;
    while (index != BK_FOLD_NONE) {
        range_leave(folds, &of, index);
        index = bk_fold_list_parent(shown, index);
    }
    BK_ASSERT(index == BK_FOLD_NONE);
}

typedef struct folds_place {
    uint32_t line;
    uint32_t tail;
} folds_place;

static folds_place place_follow(const folds_change *of, folds_place place, uint32_t which) {
    if (which == 0) {
        // After the change, maybe in its last line. In a line before, it stays.
        if (place.line >= of->line_old) place.line += of->delta;
        return place;
    }
    bk_byte byte = {place.tail};
    const bool is_before = which == START_IS_BEFORE || which == END_IS_BEFORE;
    if (!is_before) byte = bk_anchor_follow(of->reader, of->change, place.tail);
    BK_ASSERT(byte.at <= of->change->end_new.of[BK_SUM_BYTES]);
    // What was in the change is not before it.
    const bool is_first = is_before || byte.at <= of->line_end;
    const uint32_t line = is_first ? of->line : bk_reader_place(of->reader, byte).of[BK_SUM_BREAKS];
    const uint32_t end = folds_line_end(of, line);
    BK_ASSERT(byte.at <= end);
    return (folds_place){.line = line, .tail = end - byte.at};
}

static void range_follow(bk_folds *folds, const folds_change *change, uint32_t index) {
    bk_fold_list *shown = &folds->shown;
    BK_ASSERT(index < shown->count);
    BK_ASSERT(change->line <= change->line_old);
    const uint32_t flags = shown->flags[index];
    const folds_place start_old = {shown->starts[index], folds->start_tails[index]};
    const folds_place end_old = {shown->ends[index], folds->end_tails[index]};
    const folds_place start = place_follow(change, start_old, flags & OF_START);
    folds_place end = place_follow(change, end_old, flags & OF_END);
    // One that has nothing any more, whose start goes after what was written and its end before.
    if (end.line < start.line || (end.line == start.line && end.tail > start.tail)) end = start;
    shown->starts[index] = start.line;
    shown->ends[index] = end.line;
    folds->start_tails[index] = start.tail;
    folds->end_tails[index] = end.tail;
    shown->flags[index] = (uint8_t)(flags & ~(OF_START | OF_END));
}

// The ones after a change only have other numbers.
static void folds_shift(bk_fold_list *shown, uint32_t first, uint32_t delta) {
    BK_ASSERT(first <= shown->count);
    BK_ASSERT(shown->count <= shown->count_max);
    if (delta == 0) return;
    for (uint32_t index = first; index < shown->count; index += 1) shown->starts[index] += delta;
    for (uint32_t index = first; index < shown->count; index += 1) shown->ends[index] += delta;
}

// After a change, only looking at the ones that it touched: whether they are still in order, and
// each one is directly inside of the same one. They are the ones from `first` to before `last`, and
// the ones around the one before them. The ones after `last` start after all of the change.
static bool folds_are_as_before(const bk_fold_list *shown, uint32_t first, uint32_t last) {
    BK_ASSERT(first <= last);
    BK_ASSERT(last <= shown->count);
    uint32_t inside = first == 0 ? BK_FOLD_NONE : first - 1U;
    while (inside != BK_FOLD_NONE) {
        const uint32_t around = bk_fold_list_parent(shown, inside);
        if (around != BK_FOLD_NONE && shown->ends[around] < shown->ends[inside]) return false;
        inside = around;
    }
    for (uint32_t index = first; index < last; index += 1) {
        if (!bk_fold_list_is_next(shown, index)) return false;
    }
    return true;
}

static void folds_follow(void *context, const bk_reader *reader, const bk_change *change) {
    bk_folds *folds = context;
    bk_fold_list *shown = &folds->shown;
    folds->is_stale = folds->options.is_enabled;
    if (shown->count == 0) return;
    const folds_change of = folds_change_of(reader, change, true);
    BK_ASSERT(folds->options.is_enabled);
    // The same ones as in `leave`, or all of them.
    if (!folds->is_ordered) {
        for (uint32_t index = 0; index < shown->count; index += 1) range_follow(folds, &of, index);
        folds_nest(folds);
        return;
    }
    const uint32_t first = bk_fold_list_from(shown, of.line);
    uint32_t last = first;
    while (last < shown->count && shown->starts[last] <= of.line_old) last += 1;
    for (uint32_t index = first == 0 ? BK_FOLD_NONE : first - 1U; index != BK_FOLD_NONE;) {
        range_follow(folds, &of, index);
        index = bk_fold_list_parent(shown, index);
    }
    for (uint32_t index = first; index < last; index += 1) range_follow(folds, &of, index);
    BK_ASSERT(first <= last);
    folds_shift(shown, last, of.delta);
    // Two ends that were in different lines may be in the same one, or change places.
    const bool has_lines = of.delta != 0 || of.line != of.line_old;
    if (has_lines && !folds_are_as_before(shown, first, last)) {
        folds_follow_more(folds, shown->count);
        folds_nest(folds);
    }
}

// What is shown ----------------------------------------------------------------------------------

void bk_folds_touch(bk_folds *folds) {
    bk_fold_list *shown = &folds->shown;
    BK_ASSERT(shown->count <= shown->count_max);
    // One that is hidden, or open and found, does not take what is written at its ends.
    uint32_t hidden = 0; // Every line before this one that something hides.
    for (uint32_t index = 0; index < shown->count; index += 1) {
        const uint32_t flags = shown->flags[index];
        BK_ASSERT((flags & (OF_START | OF_END)) == 0);
        const uint32_t end = shown->ends[index];
        const bool grows = end >= hidden && (flags & KEPT_BY_A_MERGE) != 0;
        shown->flags[index] = (uint8_t)(grows ? flags | GROWS : flags & ~GROWS);
        if ((flags & BK_FOLD_IS_COLLAPSED) != 0 && end >= hidden) hidden = end + 1U;
    }
    folds->version += 1;
}

void bk_folds_publish(bk_folds *folds) {
    const bk_fold_list published = folds->next;
    BK_ASSERT(published.count <= published.count_max);
    folds->next = folds->shown;
    folds->shown = published;
    folds->followed = 0;
    for (uint32_t index = 0; index < published.count; index += 1) folds->start_tails[index] = 0;
    for (uint32_t index = 0; index < published.count; index += 1) folds->end_tails[index] = 0;
    folds_nest(folds);
    bk_folds_touch(folds);
    BK_ASSERT(folds->shown.count == published.count);
}

// `_currentFoldedOrManualRanges`: what a merge has to keep. The lines are the ones of now.
static void folds_keep(bk_folds *folds, const bk_fold_lines *selected) {
    const bk_fold_list *shown = &folds->shown;
    bk_fold_list *kept = &folds->kept;
    BK_ASSERT(kept->count_max >= shown->count);
    uint32_t count = 0;
    for (uint32_t index = 0; index < shown->count; index += 1) {
        uint32_t flags = shown->flags[index] & KEPT_BY_A_MERGE;
        if (flags == 0) continue;
        // It opens for a cursor that is inside of it now.
        const bool opens = (flags & BK_FOLD_IS_COLLAPSED) != 0 &&
                           bk_fold_lines_have(
                               selected, shown->starts[index] + 1U, shown->ends[index]);
        if (opens) flags &= ~BK_FOLD_IS_COLLAPSED;
        kept->starts[count] = shown->starts[index];
        kept->ends[count] = shown->ends[index];
        kept->kinds[count] = shown->kinds[index];
        kept->flags[count] = (uint8_t)flags;
        count += 1;
    }
    kept->count = count;
    BK_ASSERT(kept->count <= shown->count);
}

// Every one of imports, once for each text.
static void folds_close_imports(bk_folds *folds) {
    if (!folds->options.folds_imports || folds->has_folded_imports) return;
    bk_fold_list *found = &folds->found;
    BK_ASSERT(found->count <= found->count_max);
    BK_ASSERT(folds->origin != BK_FOLDS_NOWHERE);
    for (uint32_t index = 0; index < found->count; index += 1) {
        if (found->kinds[index] != BK_FOLD_IMPORTS) continue;
        found->flags[index] |= BK_FOLD_IS_COLLAPSED;
        folds->has_folded_imports = true;
    }
}

static void folds_merge(bk_folds *folds, const bk_fold_lines *selected) {
    const bk_reader reader = bk_document_reader(folds->document);
    BK_ASSERT(folds->is_stale);
    BK_ASSERT(folds->origin != BK_FOLDS_NOWHERE);
    folds_close_imports(folds);
    folds_keep(folds, selected);
    const bk_fold_merge merge = {.found = &folds->found,
        .kept = &folds->kept,
        .lines = bk_line_count(&reader),
        .selected = *selected};
    folds->left_out = bk_fold_list_merge(&merge, &folds->next);
    // They are folded once. The same ranges may be merged again.
    for (uint32_t index = 0; index < folds->found.count; index += 1) folds->found.flags[index] = 0;
    folds->is_stale = false;
    bk_folds_publish(folds);
}

// The steps --------------------------------------------------------------------------------------

static bk_folds_state folds_step_indents(bk_folds *folds) {
    bk_indents *indents = folds->indents;
    BK_ASSERT(folds->options.is_enabled);
    BK_ASSERT(indents->document == folds->document);
    if (bk_indents_step(indents)) return BK_FOLDS_MORE;
    // Or else this step was the one that joins them.
    BK_ASSERT(folds->origin != BK_FOLDS_INDENTS || folds->origin_version != indents->version);
    if (!folds->is_scanning || folds->scan.version != indents->version) {
        bk_fold_scan_start(&folds->scan, indents, folds->options.limit);
        folds->is_scanning = true;
    }
    if (bk_fold_scan_step(&folds->scan, indents)) return BK_FOLDS_MORE;
    bk_fold_scan_give(&folds->scan, &folds->found);
    folds->is_scanning = false;
    folds->origin = BK_FOLDS_INDENTS;
    folds->origin_version = indents->version;
    folds->found_count = folds->scan.found;
    return BK_FOLDS_MORE;
}

bool bk_folds_is_ready(const bk_folds *folds) {
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(folds->indents != NULL);
    if (!folds->options.is_enabled) return true;
    if (folds->is_stale) return false;
    const uint64_t version = folds->document->version;
    if (folds->options.uses_given && folds->none_version != version) {
        return folds->origin == BK_FOLDS_GIVEN && folds->origin_version == version;
    }
    return folds->origin == BK_FOLDS_INDENTS && bk_indents_is_done(folds->indents) &&
           folds->origin_version == folds->indents->version;
}

bool bk_folds_joins_next(const bk_folds *folds) {
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(folds->indents != NULL);
    if (!folds->options.is_enabled || !folds->is_stale) return false;
    const uint64_t version = folds->document->version;
    if (folds->options.uses_given && folds->none_version != version) {
        return folds->origin == BK_FOLDS_GIVEN && folds->origin_version == version;
    }
    return folds->origin == BK_FOLDS_INDENTS && bk_indents_is_done(folds->indents) &&
           folds->origin_version == folds->indents->version;
}

bk_folds_state bk_folds_step(bk_folds *folds, const bk_fold_lines *selected) {
    BK_ASSERT(folds->document != NULL);
    if (!folds->options.is_enabled) return BK_FOLDS_DONE;
    const uint64_t version = folds->document->version;
    BK_ASSERT(selected->count == 0 || selected->of != NULL);
    if (bk_folds_joins_next(folds)) {
        folds_merge(folds, selected);
        return BK_FOLDS_DONE;
    }
    if (folds->options.uses_given && folds->none_version != version) {
        const bool has_given = folds->origin == BK_FOLDS_GIVEN && folds->origin_version == version;
        return has_given ? BK_FOLDS_DONE : BK_FOLDS_NEED_RANGES;
    }
    // Other rules for the lines, or room for more of them, change the ranges without an edit.
    const bool is_same = folds->origin == BK_FOLDS_INDENTS && bk_indents_is_done(folds->indents) &&
                         folds->origin_version == folds->indents->version;
    if (!is_same) folds->is_stale = true;
    if (!folds->is_stale) return BK_FOLDS_DONE;
    return folds_step_indents(folds);
}

bk_result bk_folds_give(bk_folds *folds, uint64_t version, bk_fold_given *ranges, uint32_t count) {
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(ranges != NULL || count == 0);
    if (version != folds->document->version) return BK_INVALID;
    if (!folds->options.is_enabled || !folds->options.uses_given) return BK_NOTHING_TO_DO;
    folds->is_stale = true;
    if (ranges == NULL) {
        folds->none_version = version;
        return BK_OK;
    }
    const bk_reader reader = bk_document_reader(folds->document);
    folds->none_version = VERSION_NONE;
    folds->found_count = bk_fold_given_take(
        ranges, count, bk_line_count(&reader), folds->options.limit, &folds->found);
    folds->origin = BK_FOLDS_GIVEN;
    folds->origin_version = version;
    return BK_OK;
}

static void folds_look_again(bk_folds *folds) {
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(folds->options.limit > 0);
    folds->none_version = VERSION_NONE;
    if (folds->origin == BK_FOLDS_GIVEN) folds->origin = BK_FOLDS_NOWHERE;
    folds->is_stale = folds->options.is_enabled;
}

void bk_folds_forget_given(bk_folds *folds) {
    BK_ASSERT(folds->document != NULL);
    // Nobody looks at them.
    if (!folds->options.uses_given) return;
    folds_look_again(folds);
}

// Hidden lines -----------------------------------------------------------------------------------

bool bk_folds_hidden_next(const bk_folds *folds, uint32_t *next, bk_fold_hidden *hidden) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(*next <= shown->count);
    uint32_t index = *next;
    while (index < shown->count) {
        const uint32_t start = shown->starts[index];
        const uint32_t end = shown->ends[index];
        const bool hides = (shown->flags[index] & BK_FOLD_IS_COLLAPSED) != 0 && end > start;
        index += 1;
        if (!hides) continue;
        *hidden = (bk_fold_hidden){.first = start + 1U, .last = end};
        // The ones inside of it hide nothing more. After an edit one that starts before may come
        // later.
        while (index < shown->count && shown->ends[index] <= end) {
            if (shown->starts[index] < start) break;
            index += 1;
        }
        *next = index;
        return true;
    }
    BK_ASSERT(index == shown->count);
    *next = index;
    return false;
}

uint32_t bk_folds_around_first(const bk_folds *folds, uint32_t line) {
    const bk_fold_list *shown = &folds->shown;
    BK_ASSERT(shown->count <= shown->count_max);
    BK_ASSERT(folds->is_sorted || !folds->is_ordered);
    if (folds->is_ordered) return bk_fold_list_find(shown, line);
    return shown->count == 0 ? BK_FOLD_NONE : shown->count - 1U;
}

uint32_t bk_folds_around_next(const bk_folds *folds, uint32_t index) {
    BK_ASSERT(index < folds->shown.count);
    BK_ASSERT(folds->is_sorted || !folds->is_ordered);
    if (folds->is_ordered) return bk_fold_list_parent(&folds->shown, index);
    return index == 0 ? BK_FOLD_NONE : index - 1U;
}

uint32_t bk_folds_hiding(const bk_folds *folds, uint32_t line) {
    const bk_fold_list *shown = &folds->shown;
    uint32_t index = bk_folds_around_first(folds, line);
    uint32_t hiding = BK_FOLD_NONE;
    while (index != BK_FOLD_NONE) {
        const bool is_collapsed = (shown->flags[index] & BK_FOLD_IS_COLLAPSED) != 0;
        const bool has_line = shown->starts[index] < line && line <= shown->ends[index];
        if (is_collapsed && has_line) hiding = index;
        index = bk_folds_around_next(folds, index);
    }
    BK_ASSERT(hiding == BK_FOLD_NONE || hiding < shown->count);
    return hiding;
}

// The object -------------------------------------------------------------------------------------

bk_folds bk_folds_create(bk_arena *arena, const bk_folds_limits *limits) {
    BK_ASSERT(limits->limit_max > 0);
    BK_ASSERT(limits->limit_max <= BK_FOLDS_MAX);
    BK_ASSERT(limits->kept_max <= BK_FOLDS_MAX - limits->limit_max);
    const uint32_t count = limits->limit_max + limits->kept_max;
    const uint64_t tails_bytes = sizeof(uint32_t) * (uint64_t)count;
    return (bk_folds){
        .limit_max = limits->limit_max,
        .shown = bk_fold_list_create(arena, count),
        .start_tails = bk_arena_take(arena, tails_bytes, alignof(uint32_t)),
        .end_tails = bk_arena_take(arena, tails_bytes, alignof(uint32_t)),
        .next = bk_fold_list_create(arena, count),
        .kept = bk_fold_list_create(arena, count),
        .found = bk_fold_list_create(arena, limits->limit_max),
        .origin = BK_FOLDS_NOWHERE,
        .scan = bk_fold_scan_create(arena, limits->limit_max),
        .is_ordered = true,
        .is_sorted = true,
        .version = 1,
    };
}

// `onModelChanged`: as if the text was another one.
static void folds_clear(bk_folds *folds) {
    BK_ASSERT(folds->options.limit > 0);
    BK_ASSERT(folds->options.limit <= folds->limit_max);
    folds->next.count = 0;
    folds->origin = BK_FOLDS_NOWHERE;
    folds->found_count = 0;
    folds->none_version = VERSION_NONE;
    folds->is_scanning = false;
    folds->is_stale = folds->options.is_enabled;
    folds->has_folded_imports = false;
    folds->left_out = 0;
    bk_folds_publish(folds);
}

bk_result bk_folds_attach(bk_folds *folds, bk_indents *indents, const bk_folds_options *options) {
    BK_ASSERT(folds->document == NULL);
    BK_ASSERT(indents->document != NULL);
    const bk_follower follower = {.context = folds, .leave = folds_leave, .follow = folds_follow};
    const bk_result result = bk_followers_add(indents->document, &follower);
    if (result != BK_OK) return result;
    folds->document = indents->document;
    folds->indents = indents;
    folds->options = *options;
    folds_clear(folds);
    return BK_OK;
}

void bk_folds_detach(bk_folds *folds) {
    BK_ASSERT(folds->document != NULL);
    BK_ASSERT(folds->indents != NULL);
    bk_followers_remove(folds->document, folds);
    folds->document = NULL;
    folds->indents = NULL;
}

void bk_folds_options_set(bk_folds *folds, const bk_folds_options *options) {
    const bk_folds_options old = folds->options;
    BK_ASSERT(options->limit > 0);
    BK_ASSERT(options->limit <= folds->limit_max);
    folds->options = *options;
    const bool is_other = old.is_enabled != options->is_enabled || old.limit != options->limit;
    if (is_other) {
        folds_clear(folds);
    } else if (old.uses_given != options->uses_given) {
        folds->is_scanning = false;
        folds_look_again(folds);
    }
}
