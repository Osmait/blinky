#include "features/diff.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "features/diff_align.h"
#include "features/diff_join.h"
#include "features/diff_lines.h"
#include "features/diff_moves.h"
#include "features/diff_refine.h"
#include "features/diff_shift.h"
#include "features/diff_side.h"
#include "features/diff_table.h"
#include "text/blocks.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DIFF_UNITS_USUAL (1U << 18U)
#define DIFF_WORK_JOB 16U // To start with some lines, in letters.

static uint32_t limit_between(uint64_t wanted, uint32_t least, uint32_t most) {
    BK_ASSERT(least > 0);
    BK_ASSERT(least <= most);
    if (wanted < least) return least;
    return wanted > most ? most : (uint32_t)wanted;
}

bk_diff_limits bk_diff_usual_limits(uint32_t lines_max, uint32_t text_bytes_max) {
    BK_ASSERT(lines_max > 0);
    BK_ASSERT(lines_max <= BK_DIFF_LINES_MAX);
    const uint32_t units = limit_between((uint64_t)text_bytes_max + 1U, 1024, DIFF_UNITS_USUAL);
    const uint32_t items = lines_max > units / 4U ? lines_max : units / 4U;
    return (bk_diff_limits){
        .lines_max = lines_max,
        .units_max = units,
        .changes_max = limit_between(lines_max, 1024, BK_DIFF_LINES_MAX),
        .parts_max = limit_between(2U * (uint64_t)lines_max, 4096, BK_DIFF_LINES_MAX),
        .raw_max = 0,
        .pairs_max = limit_between(text_bytes_max / 8U, 2048, 1U << 15U),
        .snakes_max = limit_between(items, 1U << 14U, 1U << 20U),
        .moves_max = limit_between(lines_max / 8U, 256, 1U << 16U),
        .mappings_max = limit_between(2U * (uint64_t)lines_max, 4096, 1U << 18U),
    };
}

static bk_diff_slot *diff_take_slots(bk_arena *arena, uint32_t lines_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(lines_max > 0);
    return bk_arena_take(arena, (uint64_t)bk_diff_lines_slots(lines_max) * sizeof(bk_diff_slot),
        alignof(bk_diff_slot));
}

// The memory for one work after another: whatever the largest one needs.
static uint64_t diff_desk_bytes(const bk_diff_limits *limits) {
    const uint32_t items = limits->lines_max > limits->units_max ? limits->lines_max
                                                                 : limits->units_max;
    bk_arena slots = bk_arena_measure();
    (void)diff_take_slots(&slots, limits->lines_max);
    uint64_t most = slots.used_bytes;
    const uint64_t align_bytes = bk_diff_align_bytes(items, limits->snakes_max);
    const uint64_t moves_bytes = bk_diff_moves_bytes(
        limits->lines_max, limits->changes_max, limits->mappings_max);
    BK_ASSERT(align_bytes > 0);
    BK_ASSERT(moves_bytes > 0);
    if (align_bytes > most) most = align_bytes;
    return moves_bytes > most ? moves_bytes : most;
}

bk_diff bk_diff_create(bk_arena *arena, const bk_diff_limits *limits) {
    BK_ASSERT(limits->changes_max > 0);
    BK_ASSERT(limits->parts_max > 0);
    BK_ASSERT(limits->pairs_max > 0);
    bk_diff diff = {.limits = *limits, .stage = BK_DIFF_STAGE_END};
    diff.desk.size_bytes = diff_desk_bytes(limits);
    diff.desk.memory = bk_arena_take(arena, diff.desk.size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
    diff.align = (bk_diff_align){.desk = diff.desk, .snakes_max = limits->snakes_max};
    diff.lines = bk_diff_lines_create(arena, limits->lines_max);
    diff.refine = bk_diff_refine_create(
        arena, limits->units_max, limits->lines_max, limits->pairs_max);
    diff.moves = bk_diff_moves_create(
        arena, limits->lines_max, limits->changes_max, limits->moves_max, limits->mappings_max);
    const uint64_t changes = limits->changes_max;
    diff.pairs = (bk_diff_list){
        .items = bk_arena_take(arena, changes * sizeof(bk_diff_pair), alignof(bk_diff_pair)),
        .max = limits->changes_max};
    diff.changes = bk_arena_take(arena, changes * sizeof(bk_diff_change), alignof(bk_diff_change));
    diff.parts = bk_arena_take(
        arena, (uint64_t)limits->parts_max * sizeof(bk_diff_part), alignof(bk_diff_part));
    if (limits->raw_max > 0) {
        diff.raw = bk_arena_take(
            arena, (uint64_t)limits->raw_max * sizeof(bk_diff_part), alignof(bk_diff_part));
    }
    return diff;
}

bk_result bk_diff_open(bk_diff *diff, const bk_reader *original, const bk_reader *modified,
    const bk_diff_options *options) {
    BK_ASSERT(diff->desk.memory != NULL);
    BK_ASSERT(!options->has_raw || diff->limits.raw_max > 0);
    diff->stage = BK_DIFF_STAGE_END;
    diff->changes_count = 0;
    diff->changes_own = 0;
    diff->parts_count = 0;
    diff->raw_count = 0;
    diff->moves.count = 0;
    diff->is_late = false;
    diff->is_coarse = false;
    diff->lacks_moves = false;
    diff->is_raw_full = false;
    if (bk_line_count(original) > diff->limits.lines_max) return BK_LIMIT_REACHED;
    if (bk_line_count(modified) > diff->limits.lines_max) return BK_LIMIT_REACHED;
    diff->options = *options;
    diff->pair = 0;
    diff->place[0] = 0;
    diff->place[1] = 0;
    diff->group = 0;
    diff->steps = (bk_diff_steps){.left = options->steps_max > 0 ? options->steps_max : UINT64_MAX};
    diff->refine.is_late = false;
    diff->refine.is_full = false;
    diff->refine.options = (bk_diff_refine_options){.is_trimmed = options->ignores_blanks,
        .has_parts = options->has_parts,
        .has_raw = options->has_raw};
    bk_arena arena = bk_arena_open(diff->desk.memory, diff->desk.size_bytes);
    bk_diff_slot *slots = diff_take_slots(&arena, diff->limits.lines_max);
    bk_diff_lines_open(&diff->lines, original, modified, slots);
    diff->stage = BK_DIFF_STAGE_READ;
    return BK_OK;
}

bk_diff_result bk_diff_get(const bk_diff *diff) {
    BK_ASSERT(diff->stage == BK_DIFF_STAGE_END);
    BK_ASSERT(diff->changes_own <= diff->changes_count);
    return (bk_diff_result){.changes = diff->changes,
        .changes_count = diff->changes_own,
        .parts = diff->parts,
        .moves = diff->moves.items,
        .moves_count = diff->moves.count,
        .raw = diff->raw,
        .raw_count = diff->raw_count,
        .is_late = diff->is_late,
        .is_coarse = diff->is_coarse,
        .lacks_moves = diff->lacks_moves};
}

// Parts
// ---------------------------------------------------------------------------------------------

static bool lines_touch(const bk_diff_pair *first, const bk_diff_pair *second) {
    BK_ASSERT(first->of[0].start <= first->of[0].end);
    BK_ASSERT(second->of[0].start <= second->of[0].end);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const bk_diff_range range = first->of[side];
        const bk_diff_range other = second->of[side];
        if (range.start <= other.end && other.start <= range.end) return true;
    }
    return false;
}

// A part that is all the rest of both texts: what is said when there is no room for more.
static void diff_to_end(const bk_diff *diff, bk_diff_part *part) {
    BK_ASSERT(part != NULL);
    BK_ASSERT(diff->lines.side == BK_DIFF_SIDES);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        part->end[side] = (bk_byte){
            bk_reader_end(&diff->lines.texts[side].reader).of[BK_SUM_BYTES]};
    }
}

// Between two changes, and after the last one, there are as many lines in both texts. If only the
// blanks of the last line changed, and lines were added after it, the parts may say something else.
// Monaco notices it and leaves it so. Here the change takes the lines that are too many.
static void diff_mend_lines(bk_diff *diff, uint32_t original, uint32_t modified) {
    BK_ASSERT(diff->group <= diff->changes_count);
    if (diff->changes_count == diff->group) return;
    bk_diff_range *lines = diff->changes[diff->changes_count - 1U].lines.of;
    BK_ASSERT(lines[0].end <= original);
    BK_ASSERT(lines[1].end <= modified);
    const uint32_t first = original - lines[0].end;
    const uint32_t second = modified - lines[1].end;
    const uint32_t gap = first < second ? first : second;
    lines[0].end = original - gap;
    lines[1].end = modified - gap;
}

// Adds a part to the last change, or to a new one if there are lines between them that are the
// same. False if there is no room for the part.
static bool diff_add_part(bk_diff *diff, const bk_diff_detail *detail) {
    BK_ASSERT(diff->group <= diff->changes_count);
    BK_ASSERT(diff->parts_count <= diff->limits.parts_max);
    if (diff->parts_count == diff->limits.parts_max) return false;
    const bool has_group = diff->changes_count > diff->group;
    bool is_new = !has_group || !lines_touch(&diff->group_last, &detail->lines);
    if (is_new && diff->changes_count == diff->limits.changes_max) {
        if (!has_group) return false;
        diff->is_coarse = true;
        is_new = false;
    }
    if (is_new) {
        diff_mend_lines(diff, detail->lines.of[0].start, detail->lines.of[1].start);
        diff->changes[diff->changes_count] = (bk_diff_change){
            .parts_first = diff->parts_count, .parts_count = 0};
        diff->changes_count += 1;
        diff->group_first = detail->lines;
    }
    diff->group_last = detail->lines;
    bk_diff_change *change = &diff->changes[diff->changes_count - 1U];
    change->lines = bk_diff_pair_join(&diff->group_first, &diff->group_last);
    change->parts_count += 1;
    diff->parts[diff->parts_count] = (bk_diff_part){
        .start = {detail->start[0], detail->start[1]}, .end = {detail->end[0], detail->end[1]}};
    diff->parts_count += 1;
    return true;
}

// There is no room for more parts, so the last one goes up to the end of the texts.
static void diff_end_coarse(bk_diff *diff) {
    bk_diff_change *change = &diff->changes[diff->changes_count - 1U];
    BK_ASSERT(diff->changes_count > 0);
    BK_ASSERT(diff->parts_count == diff->limits.parts_max);
    diff_to_end(diff, &diff->parts[diff->parts_count - 1U]);
    // Nobody will look for the shortest changes of what is left either.
    if (diff->raw_count > 0) diff_to_end(diff, &diff->raw[diff->raw_count - 1U]);
    change->lines.of[0].end = diff->lines.texts[0].count;
    change->lines.of[1].end = diff->lines.texts[1].count;
    diff->is_coarse = true;
    if (diff->refine.is_late) diff->is_late = true;
    diff->lacks_moves = diff->options.has_moves;
    diff->changes_own = diff->changes_count;
    diff->stage = BK_DIFF_STAGE_END;
}

static void diff_add_raw(bk_diff *diff, const bk_diff_detail *detail) {
    BK_ASSERT(diff->raw_count <= diff->limits.raw_max);
    BK_ASSERT(diff->limits.raw_max > 0);
    if (diff->is_raw_full) return;
    if (diff->raw_count == diff->limits.raw_max) {
        diff_to_end(diff, &diff->raw[diff->raw_count - 1U]);
        diff->is_raw_full = true;
        diff->is_coarse = true;
        return;
    }
    diff->raw[diff->raw_count] = (bk_diff_part){
        .start = {detail->start[0], detail->start[1]}, .end = {detail->end[0], detail->end[1]}};
    diff->raw_count += 1;
}

// Lines
// ---------------------------------------------------------------------------------------------

static bool text_is_empty(const bk_diff_text *text) {
    BK_ASSERT(text->count > 0);
    BK_ASSERT(text->lines != NULL);
    return text->count == 1 && text->lines[0].units == 0;
}

// Both texts are known now. An empty one has nothing to compare.
static void diff_start(bk_diff *diff) {
    const bk_diff_text *texts = diff->lines.texts;
    BK_ASSERT(diff->stage == BK_DIFF_STAGE_READ);
    BK_ASSERT(diff->lines.side == BK_DIFF_SIDES);
    const bool is_same = texts[0].count == 1 && texts[1].count == 1 &&
                         texts[0].lines[0].whole == texts[1].lines[0].whole;
    if (is_same) {
        diff->stage = BK_DIFF_STAGE_END;
        return;
    }
    if (text_is_empty(&texts[0]) || text_is_empty(&texts[1])) {
        bk_diff_part all = {0};
        diff_to_end(diff, &all);
        const bk_diff_detail detail = {.end = {all.end[0], all.end[1]},
            .lines = {{{.start = 0, .end = texts[0].count}, {.start = 0, .end = texts[1].count}}}};
        const bool has_room = diff_add_part(diff, &detail);
        BK_ASSERT(has_room);
        if (diff->options.has_raw) diff_add_raw(diff, &detail);
        diff->changes_own = diff->changes_count;
        diff->stage = BK_DIFF_STAGE_END;
        return;
    }
    const bk_diff_side sides[BK_DIFF_SIDES] = {
        bk_diff_text_side(&texts[0]), bk_diff_text_side(&texts[1])};
    bk_diff_align_open(&diff->align, sides, true, &diff->steps);
    diff->stage = BK_DIFF_STAGE_LINES;
}

static void diff_run_lines(bk_diff *diff, uint32_t *work) {
    BK_ASSERT(diff->stage == BK_DIFF_STAGE_LINES);
    BK_ASSERT(diff->pair == 0);
    const bk_diff_answer answer = bk_diff_align_run(&diff->align, &diff->steps, work, &diff->pairs);
    if (answer == BK_DIFF_MORE) return;
    if (answer == BK_DIFF_LATE) diff->is_late = true;
    if (answer == BK_DIFF_FULL) diff->is_coarse = true;
    const bk_diff_side sides[BK_DIFF_SIDES] = {diff->align.sides[0], diff->align.sides[1]};
    bk_diff_shift(sides, &diff->pairs);
    bk_diff_join_lines(sides, &diff->pairs);
    diff->stage = BK_DIFF_STAGE_NEXT;
}

// The next lines to compare letter by letter: a change, or a line where only the blanks changed.
static bool diff_next_lines(bk_diff *diff, bk_diff_pair *lines) {
    const bk_diff_text *texts = diff->lines.texts;
    BK_ASSERT(diff->pair <= diff->pairs.count);
    BK_ASSERT(diff->place[0] <= texts[0].count);
    const bool has_pair = diff->pair < diff->pairs.count;
    const uint32_t end = has_pair ? diff->pairs.items[diff->pair].of[0].start : texts[0].count;
    while (diff->place[0] < end) {
        const uint32_t original = diff->place[0];
        const uint32_t modified = diff->place[1];
        diff->place[0] += 1;
        diff->place[1] += 1;
        BK_ASSERT(modified < texts[1].count);
        if (diff->options.ignores_blanks) continue;
        if (texts[0].lines[original].whole == texts[1].lines[modified].whole) continue;
        *lines = (bk_diff_pair){
            {{.start = original, .end = original + 1U}, {.start = modified, .end = modified + 1U}}};
        return true;
    }
    if (!has_pair) return false;
    *lines = diff->pairs.items[diff->pair];
    BK_ASSERT(diff->place[1] == lines->of[1].start);
    diff->place[0] = lines->of[0].end;
    diff->place[1] = lines->of[1].end;
    diff->pair += 1;
    return true;
}

static void diff_run_next(bk_diff *diff) {
    bk_diff_pair lines = {0};
    BK_ASSERT(diff->stage == BK_DIFF_STAGE_NEXT);
    BK_ASSERT(diff->group == 0);
    if (diff_next_lines(diff, &lines)) {
        bk_diff_refine_open(&diff->refine, &diff->align, diff->lines.texts, &lines, &diff->steps);
        diff->stage = BK_DIFF_STAGE_LETTERS;
        return;
    }
    diff_mend_lines(diff, diff->lines.texts[0].count, diff->lines.texts[1].count);
    diff->changes_own = diff->changes_count;
    if (diff->refine.is_late) diff->is_late = true;
    if (diff->refine.is_full) diff->is_coarse = true;
    diff->stage = BK_DIFF_STAGE_END;
    if (!diff->options.has_moves || diff->changes_count == 0) return;
    bk_diff_moves_open(
        &diff->moves, diff->desk, diff->lines.texts, diff->changes, diff->changes_count);
    diff->stage = BK_DIFF_STAGE_MOVES;
}

// Letters
// -------------------------------------------------------------------------------------------

static void diff_run_letters(bk_diff *diff, uint32_t *work) {
    bk_diff_detail found = {0};
    const bool is_move = diff->stage == BK_DIFF_STAGE_MOVE_LETTERS;
    BK_ASSERT(is_move || diff->stage == BK_DIFF_STAGE_LETTERS);
    BK_ASSERT(diff->group <= diff->changes_count);
    const bk_diff_refine_answer answer = bk_diff_refine_run(
        &diff->refine, &diff->align, &diff->steps, work, &found);
    (void)bk_diff_work_take(work, 1);
    if (answer == BK_DIFF_REFINE_MORE) return;
    if (answer == BK_DIFF_REFINE_END) {
        diff->stage = is_move ? BK_DIFF_STAGE_MOVE_NEXT : BK_DIFF_STAGE_NEXT;
        if (!is_move) return;
        bk_diff_move *move = &diff->moves.items[diff->move];
        move->changes_count = diff->changes_count - move->changes_first;
        diff->move += 1;
        return;
    }
    if (answer == BK_DIFF_REFINE_FOUND_RAW) {
        diff_add_raw(diff, &found);
        return;
    }
    if (diff_add_part(diff, &found)) return;
    if (!is_move) {
        diff_end_coarse(diff);
        return;
    }
    // This move and the ones after it go away.
    diff->moves.count = diff->move;
    diff->lacks_moves = true;
    diff->stage = BK_DIFF_STAGE_END;
}

static void diff_run_move(bk_diff *diff) {
    BK_ASSERT(diff->stage == BK_DIFF_STAGE_MOVE_NEXT);
    BK_ASSERT(diff->move <= diff->moves.count);
    if (diff->move == diff->moves.count) {
        if (diff->refine.is_full) diff->is_coarse = true;
        // Monaco does not say that its time ended here.
        if (diff->steps.is_over) diff->lacks_moves = true;
        diff->stage = BK_DIFF_STAGE_END;
        return;
    }
    bk_diff_move *move = &diff->moves.items[diff->move];
    move->changes_first = diff->changes_count;
    diff->group = diff->changes_count;
    bk_diff_refine_open(&diff->refine, &diff->align, diff->lines.texts, &move->lines, &diff->steps);
    diff->stage = BK_DIFF_STAGE_MOVE_LETTERS;
}

static void diff_run_moves(bk_diff *diff, uint32_t *work) {
    BK_ASSERT(diff->stage == BK_DIFF_STAGE_MOVES);
    BK_ASSERT(diff->changes_own == diff->changes_count);
    if (!bk_diff_moves_run(&diff->moves, &diff->refine, &diff->align, &diff->steps, work)) return;
    if (diff->moves.is_full) diff->lacks_moves = true;
    diff->move = 0;
    diff->refine.options.has_raw = false;
    diff->refine.is_full = false; // What it did until now was only to find the moves.
    diff->stage = BK_DIFF_STAGE_MOVE_NEXT;
}

bool bk_diff_run(bk_diff *diff, uint32_t work) {
    BK_ASSERT(work > 0);
    BK_ASSERT(diff->desk.memory != NULL);
    uint32_t left = work;
    while (left > 0 && diff->stage != BK_DIFF_STAGE_END) {
        switch (diff->stage) {
        case BK_DIFF_STAGE_READ:
            if (bk_diff_lines_run(&diff->lines, &left)) diff_start(diff);
            break;
        case BK_DIFF_STAGE_LINES:
            diff_run_lines(diff, &left);
            break;
        case BK_DIFF_STAGE_NEXT:
            (void)bk_diff_work_take(&left, DIFF_WORK_JOB);
            diff_run_next(diff);
            break;
        case BK_DIFF_STAGE_LETTERS:
        case BK_DIFF_STAGE_MOVE_LETTERS:
            diff_run_letters(diff, &left);
            break;
        case BK_DIFF_STAGE_MOVES:
            diff_run_moves(diff, &left);
            break;
        case BK_DIFF_STAGE_MOVE_NEXT:
            (void)bk_diff_work_take(&left, DIFF_WORK_JOB);
            diff_run_move(diff);
            break;
        case BK_DIFF_STAGE_END:
            break;
        }
    }
    return diff->stage == BK_DIFF_STAGE_END;
}
