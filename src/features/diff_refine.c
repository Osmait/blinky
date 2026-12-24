#include "features/diff_refine.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/units.h"
#include "features/diff_align.h"
#include "features/diff_join.h"
#include "features/diff_lines.h"
#include "features/diff_shift.h"
#include "features/diff_side.h"
#include "features/diff_slice.h"
#include "features/diff_table.h"
#include "features/diff_words.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bk_diff_list refine_list(bk_arena *arena, uint32_t pairs_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(pairs_max > 0);
    return (bk_diff_list){.items = bk_arena_take(arena, (uint64_t)pairs_max * sizeof(bk_diff_pair),
                              alignof(bk_diff_pair)),
        .max = pairs_max};
}

bk_diff_refine bk_diff_refine_create(
    bk_arena *arena, uint32_t units_max, uint32_t lines_max, uint32_t pairs_max) {
    BK_ASSERT(pairs_max > 0);
    BK_ASSERT(lines_max > 0);
    bk_diff_refine refine = {.stage = BK_DIFF_REFINE_SHOW};
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        refine.slices[side] = bk_diff_slice_create(arena, units_max, lines_max);
    }
    refine.list = refine_list(arena, pairs_max);
    refine.extra = refine_list(arena, pairs_max);
    refine.made = refine_list(arena, pairs_max);
    return refine;
}

void bk_diff_refine_open(bk_diff_refine *refine, bk_diff_align *align, const bk_diff_text *texts,
    const bk_diff_pair *lines, bk_diff_steps *steps) {
    BK_ASSERT(texts != NULL);
    BK_ASSERT(lines->of[0].end <= texts[0].count);
    BK_ASSERT(lines->of[1].end <= texts[1].count);
    refine->texts = texts;
    refine->lines = *lines;
    refine->kind = bk_diff_slice_kind_of(&texts[0], &texts[1], lines);
    refine->shown = 0;
    refine->stage = BK_DIFF_REFINE_COARSE;
    bk_diff_side sides[BK_DIFF_SIDES] = {{0}, {0}};
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const bool fits = bk_diff_slice_open(&refine->slices[side], &texts[side], refine->kind,
            lines->of[side], refine->options.is_trimmed);
        if (!fits) return;
        sides[side] = bk_diff_slice_side(&refine->slices[side]);
    }
    refine->stage = BK_DIFF_REFINE_FIRST;
    bk_diff_align_open(align, sides, true, steps);
}

// Places -----------------------------------------------------------------------------------------

// Which lines a change is about. If it goes from the end of a line, that line stays, and if it goes
// up to the start of one, that one stays too.
static bk_diff_detail refine_detail(const bk_diff_place *starts, const bk_diff_place *ends) {
    bk_diff_detail detail = {0};
    uint32_t start_more = 0;
    uint32_t end_more = 1;
    BK_ASSERT(starts != NULL);
    BK_ASSERT(ends != NULL);
    if (ends[0].is_line_start && ends[1].is_line_start) end_more = 0;
    if (starts[0].is_line_end && starts[1].is_line_end &&
        starts[0].line + 1U <= ends[0].line + end_more &&
        starts[1].line + 1U <= ends[1].line + end_more) {
        start_more = 1;
    }
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        BK_ASSERT(starts[side].byte <= ends[side].byte);
        detail.start[side] = (bk_byte){starts[side].byte};
        detail.end[side] = (bk_byte){ends[side].byte};
        detail.lines.of[side].start = starts[side].line + start_more;
        detail.lines.of[side].end = ends[side].line + end_more;
        BK_ASSERT(detail.lines.of[side].start <= detail.lines.of[side].end);
    }
    return detail;
}

static bk_diff_detail refine_show(bk_diff_refine *refine, const bk_diff_pair *pair) {
    bk_diff_place starts[BK_DIFF_SIDES];
    bk_diff_place ends[BK_DIFF_SIDES];
    BK_ASSERT(pair->of[0].end <= refine->slices[0].count);
    BK_ASSERT(pair->of[1].end <= refine->slices[1].count);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        bk_diff_slice *slice = &refine->slices[side];
        starts[side] = bk_diff_slice_place(slice, pair->of[side].start, false);
        ends[side] = bk_diff_slice_place(slice, pair->of[side].end, true);
        // Nothing at the start of a line is after the blanks as a start, and before as an end.
        if (ends[side].byte < starts[side].byte) starts[side] = ends[side];
    }
    return refine_detail(starts, ends);
}

static bk_diff_place refine_line_start(const bk_diff_text *text, uint32_t line) {
    const uint32_t byte = text->lines[line].start_bytes;
    BK_ASSERT(line < text->count);
    BK_ASSERT(byte <= bk_diff_text_line_end(text, line));
    return (bk_diff_place){.line = line,
        .byte = byte,
        .is_line_start = true,
        .is_line_end = byte == bk_diff_text_line_end(text, line)};
}

static bk_diff_place refine_line_end(const bk_diff_text *text, uint32_t line) {
    const uint32_t byte = bk_diff_text_line_end(text, line);
    BK_ASSERT(line < text->count);
    BK_ASSERT(byte >= text->lines[line].start_bytes);
    return (bk_diff_place){.line = line,
        .byte = byte,
        .is_line_start = byte == text->lines[line].start_bytes,
        .is_line_end = true};
}

// All the lines as one change.
static bk_diff_detail refine_coarse(const bk_diff_refine *refine) {
    bk_diff_place starts[BK_DIFF_SIDES];
    bk_diff_place ends[BK_DIFF_SIDES];
    BK_ASSERT(refine->texts != NULL);
    BK_ASSERT(refine->stage == BK_DIFF_REFINE_COARSE);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const bk_diff_text *text = &refine->texts[side];
        const bk_diff_range lines = refine->lines.of[side];
        const bool starts_before = refine->kind == BK_DIFF_SLICE_FROM_BEFORE;
        starts[side] = starts_before ? refine_line_end(text, lines.start - 1U)
                                     : refine_line_start(text, lines.start);
        ends[side] = refine->kind == BK_DIFF_SLICE_TO_NEXT ? refine_line_start(text, lines.end)
                                                           : refine_line_end(text, lines.end - 1U);
    }
    return refine_detail(starts, ends);
}

// Stages -----------------------------------------------------------------------------------------

static void refine_copy_raw(bk_diff_refine *refine, const bk_diff_list *from) {
    BK_ASSERT(from != &refine->extra);
    BK_ASSERT(from->count <= refine->extra.max);
    refine->extra.count = 0;
    for (uint32_t at = 0; at < from->count; at += 1) {
        const bool has_room = bk_diff_list_add(&refine->extra, &from->items[at]);
        BK_ASSERT(has_room);
    }
    bk_diff_words_whole(refine->slices, &refine->extra);
}

static void refine_swap(bk_diff_refine *refine) {
    const bk_diff_list kept = refine->list;
    BK_ASSERT(refine->list.max == refine->made.max);
    refine->list = refine->made;
    refine->made = kept;
    BK_ASSERT(refine->list.items != refine->made.items);
}

// The changes as a person expects them.
static void refine_improve(bk_diff_refine *refine) {
    const bk_diff_slice *slices = refine->slices;
    const bk_diff_side sides[BK_DIFF_SIDES] = {
        bk_diff_slice_side(&slices[0]), bk_diff_slice_side(&slices[1])};
    BK_ASSERT(refine->list.count <= refine->list.max);
    BK_ASSERT(refine->stage == BK_DIFF_REFINE_LAST);
    bk_diff_shift(sides, &refine->list);
    // Without room for this, the changes are as good as they were.
    if (bk_diff_words(slices, &refine->list, false, &refine->extra, &refine->made)) {
        refine_swap(refine);
    } else {
        refine->is_full = true;
    }
    if (refine->options.has_parts) {
        if (bk_diff_words(slices, &refine->list, true, &refine->extra, &refine->made)) {
            refine_swap(refine);
        } else {
            refine->is_full = true;
        }
    }
    bk_diff_join_near(&refine->list);
    bk_diff_join_long(slices, &refine->list);
    bk_diff_words_whole(slices, &refine->list);
}

static void refine_rewind(bk_diff_refine *refine, bk_diff_refine_stage stage) {
    BK_ASSERT(stage != BK_DIFF_REFINE_COARSE);
    BK_ASSERT(refine->slices[0].text != NULL);
    refine->shown = 0;
    refine->stage = stage;
    bk_diff_slice_rewind(&refine->slices[0]);
    bk_diff_slice_rewind(&refine->slices[1]);
}

// The first time gives the changes, and the second one the shortest ones, which are the same if the
// texts are long.
static bool refine_align(
    bk_diff_refine *refine, bk_diff_align *align, bk_diff_steps *steps, uint32_t *work) {
    const bool is_first = refine->stage == BK_DIFF_REFINE_FIRST;
    bk_diff_list *found = is_first ? &refine->list : &refine->made;
    BK_ASSERT(is_first || refine->stage == BK_DIFF_REFINE_RAW);
    BK_ASSERT(found->max > 0);
    const bk_diff_answer answer = bk_diff_align_run(align, steps, work, found);
    if (answer == BK_DIFF_MORE) return false;
    if (answer == BK_DIFF_LATE) refine->is_late = true;
    if (answer == BK_DIFF_FULL) refine->is_full = true;
    if (!refine->options.has_raw) {
        refine->stage = BK_DIFF_REFINE_LAST;
    } else if (is_first && align->has_table && answer != BK_DIFF_LATE) {
        const bk_diff_side sides[BK_DIFF_SIDES] = {align->sides[0], align->sides[1]};
        refine->stage = BK_DIFF_REFINE_RAW;
        bk_diff_align_open(align, sides, false, steps);
    } else {
        refine_copy_raw(refine, found);
        refine_rewind(refine, BK_DIFF_REFINE_SHOW_RAW);
    }
    return true;
}

bk_diff_refine_answer bk_diff_refine_run(bk_diff_refine *refine, bk_diff_align *align,
    bk_diff_steps *steps, uint32_t *work, bk_diff_detail *found) {
    BK_ASSERT(refine->texts != NULL);
    BK_ASSERT(found != NULL);
    if (refine->stage == BK_DIFF_REFINE_COARSE) {
        *found = refine_coarse(refine);
        // If one text has none of the lines, there is nothing to compare, and one change says all.
        const bk_diff_range *lines = refine->lines.of;
        if (!bk_diff_range_is_empty(lines[0]) && !bk_diff_range_is_empty(lines[1])) {
            refine->is_full = true;
        }
        const bool is_raw = refine->options.has_raw && refine->shown == 0;
        refine->shown += 1;
        if (is_raw) return BK_DIFF_REFINE_FOUND_RAW;
        refine->list.count = 0;
        refine->shown = 0;
        refine->stage = BK_DIFF_REFINE_SHOW;
        return BK_DIFF_REFINE_FOUND;
    }
    // At most: both alignments, and the end of the raw ones.
    for (uint32_t step = 0; step < 4U; step += 1) {
        if (refine->stage != BK_DIFF_REFINE_FIRST && refine->stage != BK_DIFF_REFINE_RAW) break;
        if (!refine_align(refine, align, steps, work)) return BK_DIFF_REFINE_MORE;
    }
    if (refine->stage == BK_DIFF_REFINE_SHOW_RAW) {
        if (refine->shown < refine->extra.count) {
            *found = refine_show(refine, &refine->extra.items[refine->shown]);
            refine->shown += 1;
            return BK_DIFF_REFINE_FOUND_RAW;
        }
        refine->stage = BK_DIFF_REFINE_LAST;
    }
    if (refine->stage == BK_DIFF_REFINE_LAST) {
        refine_improve(refine);
        refine_rewind(refine, BK_DIFF_REFINE_SHOW);
    }
    BK_ASSERT(refine->stage == BK_DIFF_REFINE_SHOW);
    if (refine->shown == refine->list.count) return BK_DIFF_REFINE_END;
    *found = refine_show(refine, &refine->list.items[refine->shown]);
    refine->shown += 1;
    return BK_DIFF_REFINE_FOUND;
}
