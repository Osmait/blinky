#include "features/diff_moves.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/sort.h"
#include "base/units.h"
#include "features/diff_align.h"
#include "features/diff_lines.h"
#include "features/diff_refine.h"
#include "features/diff_side.h"
#include "features/diff_slice.h"
#include "features/diff_table.h"
#include "text/letters.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MOVE_LINES_MIN 3U
#define MOVE_LETTERS (1U << 16U) // The units of UTF-16.
#define MOVE_GAP_MAX 2U
#define MOVE_UNITS_MIN 15U
#define MOVE_TEXT_LINES_MIN 2U
#define MOVE_TEXT_UNITS_MIN 2U
#define MOVE_LONG_LINE 300U
#define MOVE_COMMON_MIN 10U // It needs more.
#define MOVE_WORK_LINE 8U   // To look at a line, in letters.

// Memory -----------------------------------------------------------------------------------------

static uint32_t moves_heads(uint32_t lines_max) {
    uint32_t heads = 8;
    BK_ASSERT(lines_max > 0);
    BK_ASSERT(lines_max <= BK_DIFF_LINES_MAX);
    for (uint32_t step = 0; step < 32U && heads < lines_max; step += 1) heads *= 2U;
    return heads;
}

static void moves_take_tally(bk_diff_moves *moves, bk_arena *arena) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(moves->changes_max > 0);
    moves->tally = bk_arena_take(arena, MOVE_LETTERS * sizeof(int32_t), alignof(int32_t));
    moves->totals = bk_arena_take(
        arena, (uint64_t)moves->changes_max * sizeof(uint64_t), alignof(uint64_t));
}

static void moves_take_mappings(bk_diff_moves *moves, bk_arena *arena) {
    const uint64_t line_bytes = (uint64_t)moves->lines_max * sizeof(uint32_t);
    const uint32_t heads = moves_heads(moves->lines_max);
    BK_ASSERT(line_bytes > 0);
    BK_ASSERT(moves->mappings_max > 0);
    moves->heads_mask = heads - 1U;
    moves->heads = bk_arena_take(arena, (uint64_t)heads * sizeof(uint32_t), alignof(uint32_t));
    moves->nexts = bk_arena_take(arena, line_bytes, alignof(uint32_t));
    moves->lasts = bk_arena_take(arena, 2U * line_bytes, alignof(uint32_t));
    moves->mappings = bk_arena_take(
        arena, (uint64_t)moves->mappings_max * sizeof(bk_diff_mapping), alignof(bk_diff_mapping));
}

uint64_t bk_diff_moves_bytes(uint32_t lines_max, uint32_t changes_max, uint32_t mappings_max) {
    bk_diff_moves moves = {
        .lines_max = lines_max, .changes_max = changes_max, .mappings_max = mappings_max};
    bk_arena first = bk_arena_measure();
    bk_arena second = bk_arena_measure();
    moves_take_tally(&moves, &first);
    moves_take_mappings(&moves, &second);
    BK_ASSERT(first.used_bytes > 0);
    BK_ASSERT(second.used_bytes > 0);
    return first.used_bytes > second.used_bytes ? first.used_bytes : second.used_bytes;
}

static uint64_t moves_bits_bytes(uint32_t count) {
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= BK_DIFF_LINES_MAX);
    return (((uint64_t)count / 32U) + 1U) * sizeof(uint32_t);
}

bk_diff_moves bk_diff_moves_create(bk_arena *arena, uint32_t lines_max, uint32_t changes_max,
    uint32_t moves_max, uint32_t mappings_max) {
    BK_ASSERT(moves_max > 0);
    BK_ASSERT(mappings_max > 0);
    bk_diff_moves moves = {.lines_max = lines_max,
        .changes_max = changes_max,
        .count_max = moves_max,
        .mappings_max = mappings_max,
        .stage = BK_DIFF_MOVES_END};
    moves.items = bk_arena_take(
        arena, (uint64_t)moves_max * sizeof(bk_diff_move), alignof(bk_diff_move));
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        moves.taken[side] = bk_arena_take(arena, moves_bits_bytes(lines_max), alignof(uint32_t));
    }
    moves.used = bk_arena_take(arena, moves_bits_bytes(changes_max), alignof(uint32_t));
    return moves;
}

static bool bit_is_set(const uint32_t *bits, uint32_t at) {
    BK_ASSERT(bits != NULL);
    BK_ASSERT(at < BK_DIFF_LINES_MAX);
    return (bits[at / 32U] & ((uint32_t)1U << (at % 32U))) != 0;
}

static void bits_set(uint32_t *bits, bk_diff_range range) {
    BK_ASSERT(bits != NULL);
    BK_ASSERT(range.end <= BK_DIFF_LINES_MAX);
    for (uint32_t at = range.start; at < range.end; at += 1) {
        bits[at / 32U] |= (uint32_t)1U << (at % 32U);
    }
}

void bk_diff_moves_open(bk_diff_moves *moves, bk_diff_desk desk, const bk_diff_text *texts,
    const bk_diff_change *changes, uint32_t changes_count) {
    BK_ASSERT(changes_count <= moves->changes_max);
    BK_ASSERT(texts[0].count <= moves->lines_max);
    BK_ASSERT(texts[1].count <= moves->lines_max);
    moves->texts = texts;
    moves->changes = changes;
    moves->changes_count = changes_count;
    moves->count = 0;
    moves->alone_count = 0;
    moves->is_full = false;
    moves->change = 0;
    moves->stage = BK_DIFF_MOVES_NEXT;
    bk_memory_zero(moves->taken[0], moves_bits_bytes(texts[0].count));
    bk_memory_zero(moves->taken[1], moves_bits_bytes(texts[1].count));
    bk_memory_zero(moves->used, moves_bits_bytes(moves->changes_max));
    bk_arena arena = bk_arena_open(desk.memory, desk.size_bytes);
    moves_take_tally(moves, &arena);
    bk_memory_zero(moves->tally, MOVE_LETTERS * sizeof(int32_t));
    for (uint32_t change = 0; change < changes_count; change += 1) {
        const bk_diff_pair *lines = &changes[change].lines;
        const uint32_t side = bk_diff_range_is_empty(lines->of[0]) ? 1U : 0U;
        const bk_diff_range range = lines->of[side];
        uint64_t total = 0;
        for (uint32_t line = range.start; line < range.end; line += 1) {
            total += (uint64_t)texts[side].lines[line].units + 1U;
        }
        moves->totals[change] = total;
    }
}

static bool moves_add(bk_diff_moves *moves, const bk_diff_pair *lines) {
    BK_ASSERT(moves->count <= moves->count_max);
    BK_ASSERT(bk_diff_range_count(lines->of[0]) >= MOVE_LINES_MIN);
    BK_ASSERT(bk_diff_range_count(lines->of[1]) >= MOVE_LINES_MIN);
    if (moves->count == moves->count_max) {
        moves->is_full = true;
        return false;
    }
    moves->items[moves->count] = (bk_diff_move){.lines = *lines, .changes_first = moves->count};
    moves->count += 1;
    return true;
}

// Whole changes ----------------------------------------------------------------------------------

// Whether a change only takes away some lines of a side.
static bool change_is_alone(const bk_diff_change *change, uint32_t side) {
    BK_ASSERT(side < BK_DIFF_SIDES);
    BK_ASSERT(change != NULL);
    return bk_diff_range_is_empty(change->lines.of[1U - side]) &&
           bk_diff_range_count(change->lines.of[side]) >= MOVE_LINES_MIN;
}

static void tally_letter(bk_diff_moves *moves, uint32_t letter) {
    int32_t *count = &moves->tally[letter];
    BK_ASSERT(letter < MOVE_LETTERS);
    if (moves->stage == BK_DIFF_MOVES_TAKE) {
        // One that both have is one less, and one that only this has is one more.
        if (*count > 0) {
            moves->differences -= 1;
        } else {
            moves->differences += 1;
        }
    }
    const bool is_more = moves->stage == BK_DIFF_MOVES_ADD || moves->stage == BK_DIFF_MOVES_GIVE;
    *count += is_more ? 1 : -1;
    BK_ASSERT(moves->stage != BK_DIFF_MOVES_CLEAR || *count >= 0);
}

// Counts the letters of the lines of a change, some lines in each call. True at the end.
static bool tally_lines(bk_diff_moves *moves, uint32_t change, uint32_t side, uint32_t *work) {
    const bk_diff_text *text = &moves->texts[side];
    const bk_diff_range range = moves->changes[change].lines.of[side];
    BK_ASSERT(moves->line >= range.start);
    BK_ASSERT(change < moves->changes_count);
    while (moves->line < range.end) {
        if (*work == 0) return false;
        const bk_diff_line *line = &text->lines[moves->line];
        bk_letters letters = bk_letters_open(&text->reader, (bk_byte){line->start_bytes});
        for (uint32_t unit = 0; unit < line->units; unit += 1) {
            uint32_t point = 0;
            const bool has_letter = bk_letters_next(&letters, &point);
            BK_ASSERT(has_letter);
            if (point < MOVE_LETTERS) {
                tally_letter(moves, point);
                continue;
            }
            tally_letter(moves, 0xD800U + ((point - 0x10000U) >> 10U));
            tally_letter(moves, 0xDC00U + ((point - 0x10000U) & 0x3FFU));
            unit += 1;
        }
        tally_letter(moves, '\n');
        moves->line += 1;
        (void)bk_diff_work_take(work, line->units + 1U);
    }
    return true;
}

// Two texts of very different sizes cannot be similar enough.
static bool totals_are_close(uint64_t first, uint64_t second) {
    BK_ASSERT(first > 0);
    BK_ASSERT(second > 0);
    const uint64_t apart = first > second ? first - second : second - first;
    return 10U * apart < first + second;
}

static void moves_next_alone(bk_diff_moves *moves, bk_diff_steps *steps) {
    BK_ASSERT(moves->stage == BK_DIFF_MOVES_NEXT);
    BK_ASSERT(moves->change <= moves->changes_count);
    while (moves->change < moves->changes_count &&
           !change_is_alone(&moves->changes[moves->change], BK_DIFF_ORIGINAL)) {
        moves->change += 1;
    }
    if (moves->change < moves->changes_count) {
        moves->line = moves->changes[moves->change].lines.of[BK_DIFF_ORIGINAL].start;
        moves->similar = 0;
        moves->stage = BK_DIFF_MOVES_ADD;
        return;
    }
    moves->alone_count = moves->count;
    if (bk_diff_steps_take(steps, 1)) {
        moves->stage = BK_DIFF_MOVES_INDEX;
        return;
    }
    moves->count = 0;
    moves->stage = BK_DIFF_MOVES_END;
}

static void moves_next_pair(bk_diff_moves *moves, bk_diff_steps *steps, uint32_t *work) {
    BK_ASSERT(moves->stage == BK_DIFF_MOVES_PAIR);
    BK_ASSERT(moves->other <= moves->changes_count);
    while (moves->other < moves->changes_count && *work > 0) {
        const uint32_t other = moves->other;
        (void)bk_diff_work_take(work, 1);
        const bool is_free = change_is_alone(&moves->changes[other], BK_DIFF_MODIFIED) &&
                             !bit_is_set(moves->used, other);
        if (is_free) {
            const bool is_close = totals_are_close(
                moves->totals[moves->change], moves->totals[other]);
            steps->waiting += 1U + (is_close ? moves->totals[other] : 0);
            if (is_close) {
                moves->line = moves->changes[other].lines.of[BK_DIFF_MODIFIED].start;
                moves->differences = moves->totals[moves->change];
                moves->stage = BK_DIFF_MOVES_TAKE;
                return;
            }
        }
        moves->other += 1;
    }
    if (moves->other < moves->changes_count) return;
    moves->line = moves->changes[moves->change].lines.of[BK_DIFF_ORIGINAL].start;
    moves->stage = BK_DIFF_MOVES_CLEAR;
}

// The first of the ones that are most similar.
static void moves_compare_pair(bk_diff_moves *moves) {
    const uint64_t total = moves->totals[moves->change] + moves->totals[moves->other];
    BK_ASSERT(moves->differences <= total);
    BK_ASSERT(moves->stage == BK_DIFF_MOVES_TAKE);
    const bool is_better = moves->similar == 0 ||
                           bk_diff_part_is_less(moves->differences, total,
                               moves->similar_differences, moves->similar_total);
    if (is_better) {
        moves->similar = moves->other + 1U;
        moves->similar_differences = moves->differences;
        moves->similar_total = total;
    }
    moves->line = moves->changes[moves->other].lines.of[BK_DIFF_MODIFIED].start;
    moves->stage = BK_DIFF_MOVES_GIVE;
}

static void moves_end_alone(bk_diff_moves *moves, bk_diff_steps *steps) {
    BK_ASSERT(moves->stage == BK_DIFF_MOVES_CLEAR);
    BK_ASSERT(moves->change < moves->changes_count);
    if (moves->similar != 0 && 10U * moves->similar_differences < moves->similar_total) {
        const uint32_t other = moves->similar - 1U;
        const bk_diff_pair lines = {
            {moves->changes[moves->change].lines.of[0], moves->changes[other].lines.of[1]}};
        if (moves_add(moves, &lines)) {
            bits_set(moves->used, (bk_diff_range){moves->change, moves->change + 1U});
            bits_set(moves->used, (bk_diff_range){other, other + 1U});
        }
    }
    moves->change += 1;
    moves->stage = BK_DIFF_MOVES_NEXT;
    if (bk_diff_steps_take(steps, 1)) return;
    moves->count = 0;
    moves->stage = BK_DIFF_MOVES_END;
}

// One step of the search of changes that went whole to another place.
static void moves_run_alone(bk_diff_moves *moves, bk_diff_steps *steps, uint32_t *work) {
    BK_ASSERT(moves->stage <= BK_DIFF_MOVES_CLEAR);
    BK_ASSERT(moves->tally != NULL);
    switch (moves->stage) {
    case BK_DIFF_MOVES_NEXT:
        moves_next_alone(moves, steps);
        break;
    case BK_DIFF_MOVES_ADD:
        if (!tally_lines(moves, moves->change, BK_DIFF_ORIGINAL, work)) break;
        moves->other = 0;
        moves->stage = BK_DIFF_MOVES_PAIR;
        break;
    case BK_DIFF_MOVES_PAIR:
        moves_next_pair(moves, steps, work);
        break;
    case BK_DIFF_MOVES_TAKE:
        if (tally_lines(moves, moves->other, BK_DIFF_MODIFIED, work)) moves_compare_pair(moves);
        break;
    case BK_DIFF_MOVES_GIVE:
        if (!tally_lines(moves, moves->other, BK_DIFF_MODIFIED, work)) break;
        moves->other += 1;
        moves->stage = BK_DIFF_MOVES_PAIR;
        break;
    case BK_DIFF_MOVES_CLEAR:
        if (tally_lines(moves, moves->change, BK_DIFF_ORIGINAL, work)) {
            moves_end_alone(moves, steps);
        }
        break;
    case BK_DIFF_MOVES_INDEX:
    case BK_DIFF_MOVES_MATCH:
    case BK_DIFF_MOVES_SELECT:
    case BK_DIFF_MOVES_GROW:
    case BK_DIFF_MOVES_JOIN:
    case BK_DIFF_MOVES_END:
        BK_ASSERT(false);
    }
}

// Three lines ------------------------------------------------------------------------------------

static uint32_t three_hash(const bk_diff_line *lines) {
    uint64_t hash = 0;
    BK_ASSERT(lines != NULL);
    for (uint32_t line = 0; line < MOVE_LINES_MIN; line += 1) {
        BK_ASSERT(lines[line].text > 0);
        hash = (hash ^ lines[line].text) * 0x9E3779B97F4A7C15U;
        hash ^= hash >> 32U;
    }
    return (uint32_t)hash;
}

static bool three_are_equal(const bk_diff_line *first, const bk_diff_line *second) {
    BK_ASSERT(first != NULL);
    BK_ASSERT(second != NULL);
    return first[0].text == second[0].text && first[1].text == second[1].text &&
           first[2].text == second[2].text;
}

// Writes down where each three lines of the changes are in the first text.
static void moves_index(bk_diff_moves *moves, bk_diff_desk desk) {
    const bk_diff_line *lines = moves->texts[BK_DIFF_ORIGINAL].lines;
    BK_ASSERT(moves->stage == BK_DIFF_MOVES_INDEX);
    bk_arena arena = bk_arena_open(desk.memory, desk.size_bytes);
    moves_take_mappings(moves, &arena);
    bk_memory_zero(moves->heads, ((uint64_t)moves->heads_mask + 1U) * sizeof(uint32_t));
    const uint64_t distances = (uint64_t)moves->texts[0].count + moves->texts[1].count;
    BK_ASSERT(distances <= 2U * (uint64_t)moves->lines_max);
    bk_memory_zero(moves->lasts, distances * sizeof(uint32_t));
    // From the end, so that the first one is the first of its list.
    for (uint32_t change = moves->changes_count; change > 0; change -= 1) {
        const bk_diff_range range = moves->changes[change - 1U].lines.of[BK_DIFF_ORIGINAL];
        if (bit_is_set(moves->used, change - 1U)) continue;
        for (uint32_t end = range.end; end >= range.start + MOVE_LINES_MIN; end -= 1) {
            const uint32_t line = end - MOVE_LINES_MIN;
            uint32_t *head = &moves->heads[three_hash(&lines[line]) & moves->heads_mask];
            moves->nexts[line] = *head;
            *head = line + 1U;
        }
    }
    moves->mappings_count = 0;
    moves->change = 0;
    moves->other = 0;
    moves->is_matching = false;
    moves->stage = BK_DIFF_MOVES_MATCH;
}

// Three lines that are the same in both texts make a mapping longer, or are a new one.
static bool moves_map(bk_diff_moves *moves, uint32_t original, uint32_t modified) {
    uint32_t *last = &moves->lasts[original + moves->texts[1].count - 1U - modified];
    BK_ASSERT(modified < moves->texts[1].count);
    BK_ASSERT(original < moves->texts[0].count);
    if (*last != 0) {
        bk_diff_mapping *mapping = &moves->mappings[*last - 1U];
        if (mapping->start[1] + mapping->count == modified + MOVE_LINES_MIN - 1U) {
            mapping->count += 1;
            return true;
        }
    }
    if (moves->mappings_count == moves->mappings_max) return false;
    moves->mappings[moves->mappings_count] = (bk_diff_mapping){
        .start = {original, modified}, .count = MOVE_LINES_MIN, .order = moves->mappings_count};
    moves->mappings_count += 1;
    *last = moves->mappings_count;
    return true;
}

static void moves_forget_mappings(bk_diff_moves *moves) {
    BK_ASSERT(moves->stage == BK_DIFF_MOVES_MATCH);
    BK_ASSERT(moves->count == moves->alone_count);
    moves->mappings_count = 0;
    moves->stage = BK_DIFF_MOVES_JOIN;
}

// Where the three lines of `line` start in the first text, for the first time.
static uint32_t moves_first_match(const bk_diff_moves *moves) {
    const bk_diff_range range = moves->changes[moves->change].lines.of[BK_DIFF_MODIFIED];
    BK_ASSERT(moves->line >= range.start);
    BK_ASSERT(moves->change < moves->changes_count);
    if (moves->line + MOVE_LINES_MIN > range.end) return 0;
    const bk_diff_line *three = &moves->texts[BK_DIFF_MODIFIED].lines[moves->line];
    return moves->heads[three_hash(three) & moves->heads_mask];
}

// Goes over the lines of the first text that may be as three of the second one. False if there is
// no more work to do now, or no room.
static bool moves_match_line(bk_diff_moves *moves, bk_diff_steps *steps, uint32_t *work) {
    const bk_diff_line *original = moves->texts[BK_DIFF_ORIGINAL].lines;
    const bk_diff_line *three = &moves->texts[BK_DIFF_MODIFIED].lines[moves->line];
    BK_ASSERT(moves->is_matching);
    while (moves->match != 0) {
        if (*work == 0) return false;
        (void)bk_diff_work_take(work, 1);
        const uint32_t line = moves->match - 1U;
        BK_ASSERT(line < moves->texts[0].count);
        moves->match = moves->nexts[line];
        if (!three_are_equal(&original[line], three)) continue;
        steps->waiting += 1;
        if (moves_map(moves, line, moves->line)) continue;
        moves->is_full = true;
        moves_forget_mappings(moves);
        return false;
    }
    return true;
}

static bool mapping_is_after(const void *context, uint32_t first, uint32_t second) {
    const bk_diff_mapping *mappings = context;
    BK_ASSERT(mappings != NULL);
    BK_ASSERT(first != second);
    if (mappings[first].count != mappings[second].count) {
        return mappings[first].count < mappings[second].count;
    }
    return mappings[first].order > mappings[second].order;
}

static void mapping_swap(void *context, uint32_t first, uint32_t second) {
    bk_diff_mapping *mappings = context;
    BK_ASSERT(mappings != NULL);
    BK_ASSERT(first <= second);
    const bk_diff_mapping kept = mappings[first];
    mappings[first] = mappings[second];
    mappings[second] = kept;
}

// Looks for each three lines of the second text in the first one: a line in each call.
static void moves_match(bk_diff_moves *moves, bk_diff_steps *steps, uint32_t *work) {
    BK_ASSERT(moves->stage == BK_DIFF_MOVES_MATCH);
    BK_ASSERT(moves->change <= moves->changes_count);
    if (moves->change == moves->changes_count) {
        const bk_sort_by by = {
            .context = moves->mappings, .is_after = mapping_is_after, .swap = mapping_swap};
        bk_sort(&by, moves->mappings_count);
        moves->index = 0;
        moves->stage = BK_DIFF_MOVES_SELECT;
        return;
    }
    const bk_diff_range range = moves->changes[moves->change].lines.of[BK_DIFF_MODIFIED];
    const bool is_used = bit_is_set(moves->used, moves->change);
    if (!moves->is_matching) {
        moves->line = range.start;
        moves->match = moves_first_match(moves);
        moves->is_matching = true;
    }
    if (!is_used && moves->line + MOVE_LINES_MIN <= range.end) {
        if (!moves_match_line(moves, steps, work)) return;
        moves->line += 1;
        moves->match = moves_first_match(moves);
        return;
    }
    moves->is_matching = false;
    moves->change += 1;
    if (!is_used && !bk_diff_steps_take(steps, 1)) moves_forget_mappings(moves);
}

// The order of the moves -------------------------------------------------------------------------

static bool move_is_after(const void *context, uint32_t first, uint32_t second) {
    const bk_diff_move *moves = context;
    const uint32_t start = moves[first].lines.of[0].start;
    const uint32_t other = moves[second].lines.of[0].start;
    BK_ASSERT(first != second);
    if (start != other) return start > other;
    BK_ASSERT(moves[first].changes_first != moves[second].changes_first);
    return moves[first].changes_first > moves[second].changes_first;
}

static void move_swap(void *context, uint32_t first, uint32_t second) {
    bk_diff_move *moves = context;
    BK_ASSERT(moves != NULL);
    BK_ASSERT(first <= second);
    const bk_diff_move kept = moves[first];
    moves[first] = moves[second];
    moves[second] = kept;
}

// By their place in the first text, and those in the same one as they were found.
static void moves_sort(bk_diff_move *moves, uint32_t count) {
    BK_ASSERT(moves != NULL);
    for (uint32_t move = 0; move < count; move += 1) moves[move].changes_first = move;
    const bk_sort_by by = {.context = moves, .is_after = move_is_after, .swap = move_swap};
    bk_sort(&by, count);
    BK_ASSERT(count < 2U || moves[0].lines.of[0].start <= moves[1].lines.of[0].start);
}

// The lines of a mapping that did not move in a longer one, if there are three together.
static void moves_select(bk_diff_moves *moves, uint32_t *work) {
    BK_ASSERT(moves->stage == BK_DIFF_MOVES_SELECT);
    BK_ASSERT(moves->index <= moves->mappings_count);
    if (moves->index == moves->mappings_count) {
        const uint32_t alone = moves->alone_count;
        if (moves->count > alone) moves_sort(&moves->items[alone], moves->count - alone);
        moves->index = alone;
        moves->grown = 0;
        moves->is_growing_down = false;
        moves->is_comparing = false;
        moves->stage = BK_DIFF_MOVES_GROW;
        return;
    }
    const bk_diff_mapping *mapping = &moves->mappings[moves->index];
    uint32_t free = 0;
    for (uint32_t at = 0; at <= mapping->count; at += 1) {
        const bool is_free = at < mapping->count &&
                             !bit_is_set(moves->taken[0], mapping->start[0] + at) &&
                             !bit_is_set(moves->taken[1], mapping->start[1] + at);
        if (is_free) {
            free += 1;
            continue;
        }
        if (free >= MOVE_LINES_MIN) {
            bk_diff_pair lines = {0};
            for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
                const uint32_t end = mapping->start[side] + at;
                lines.of[side] = (bk_diff_range){.start = end - free, .end = end};
            }
            if (moves_add(moves, &lines)) {
                bits_set(moves->taken[0], lines.of[0]);
                bits_set(moves->taken[1], lines.of[1]);
            }
        }
        free = 0;
    }
    (void)bk_diff_work_take(work, mapping->count);
    moves->index += 1;
}

// Lines around a move ----------------------------------------------------------------------------

// The last change that starts before `line` in a side, of the ones that are not all of a move, or
// one that is not there.
static uint32_t moves_change_before(const bk_diff_moves *moves, uint32_t side, uint32_t line) {
    uint32_t low = 0;
    uint32_t high = moves->changes_count;
    BK_ASSERT(side < BK_DIFF_SIDES);
    for (uint32_t step = 0; step < 32U && low < high; step += 1) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (moves->changes[middle].lines.of[side].start < line) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low == high);
    while (low > 0 && bit_is_set(moves->used, low - 1U)) low -= 1;
    return low > 0 ? low - 1U : moves->changes_count;
}

// How many lines a move may grow: up to the edge of the change that is farther.
static uint32_t moves_grow_max(const bk_diff_moves *moves, const bk_diff_move *move) {
    uint32_t grow_max = 0;
    BK_ASSERT(move->lines.of[0].start < move->lines.of[0].end);
    BK_ASSERT(moves->changes_count > 0);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const bk_diff_range lines = move->lines.of[side];
        const uint32_t before = moves->is_growing_down ? lines.end : lines.start + 1U;
        const uint32_t change = moves_change_before(moves, side, before);
        if (change == moves->changes_count) continue;
        const bk_diff_range range = moves->changes[change].lines.of[side];
        uint32_t room = lines.start - range.start;
        if (moves->is_growing_down) room = range.end > lines.end ? range.end - lines.end : 0;
        if (room > grow_max) grow_max = room;
    }
    return grow_max;
}

static uint32_t similar_marks(const uint16_t *letters, bk_diff_range range) {
    uint32_t marks = 0;
    BK_ASSERT(letters != NULL);
    BK_ASSERT(range.start <= range.end);
    for (uint32_t at = range.start; at < range.end; at += 1) {
        if (letters[at] != ' ' && letters[at] != '\t') marks += 1;
    }
    return marks;
}

// Takes the letters of two lines to compare them. False if there is no need, and then `is_similar`
// is the answer.
static bool similar_open(bk_diff_moves *moves, bk_diff_refine *refine, bk_diff_align *align,
    bk_diff_steps *steps, const uint32_t *lines, bool *is_similar) {
    bk_diff_side sides[BK_DIFF_SIDES];
    const bk_diff_line *first = &moves->texts[0].lines[lines[0]];
    const bk_diff_line *second = &moves->texts[1].lines[lines[1]];
    BK_ASSERT(moves->stage == BK_DIFF_MOVES_GROW);
    BK_ASSERT(!moves->is_comparing);
    *is_similar = first->text == second->text;
    if (*is_similar) return false;
    if (first->units > MOVE_LONG_LINE && second->units > MOVE_LONG_LINE) return false;
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        bk_diff_slice *slice = &refine->slices[side];
        const bk_diff_range range = {.start = lines[side], .end = lines[side] + 1U};
        const bk_diff_text *text = &moves->texts[side];
        if (!bk_diff_slice_open(slice, text, BK_DIFF_SLICE_TO_END, range, false)) {
            moves->is_full = true;
            return false;
        }
        const bk_diff_line *line = &text->lines[lines[side]];
        BK_ASSERT(slice->count == line->units);
        uint32_t blanks = 0;
        while (blanks < slice->count && bk_diff_letter_is_blank(slice->letters[blanks]))
            blanks += 1;
        // Monaco leaves out the last letter of the line, and then the blanks at its ends.
        const uint32_t rest = slice->count > blanks ? slice->count - 1U - blanks : 0;
        sides[side] = (bk_diff_side){.letters = &slice->letters[blanks],
            .count = rest < line->text_units ? rest : line->text_units};
    }
    bk_diff_align_open(align, sides, false, steps);
    return true;
}

// Most of the letters of the longer line are in both. Monaco counts the ones that are in both in
// the first line from its start, although the changes are from its first letter that is no blank.
// And it counts the ones of the longer line only up to where the first one ends, so a line that
// starts a much longer one is similar to it. The moves of its fixture `noisy-move1` depend on that.
static bool similar_end(const bk_diff_refine *refine) {
    const bk_diff_slice *first = &refine->slices[0];
    const bk_diff_slice *second = &refine->slices[1];
    const bk_diff_list *list = &refine->list;
    uint32_t common = 0;
    uint32_t start = 0;
    BK_ASSERT(first->lines_count == 1);
    BK_ASSERT(second->lines_count == 1);
    for (uint32_t at = 0; at <= list->count; at += 1) {
        const uint32_t end = at < list->count ? list->items[at].of[0].start : first->count;
        common += similar_marks(first->letters, (bk_diff_range){.start = start, .end = end});
        if (at < list->count) start = list->items[at].of[0].end;
    }
    const bk_diff_slice *longer = first->count > second->count ? first : second;
    const uint32_t marks = similar_marks(
        longer->letters, (bk_diff_range){.start = 0, .end = first->count});
    return marks > MOVE_COMMON_MIN && 5U * (uint64_t)common > 3U * (uint64_t)marks;
}

// The move has all its lines in this direction.
static void moves_end_growing(bk_diff_moves *moves) {
    bk_diff_move *move = &moves->items[moves->index];
    BK_ASSERT(moves->index < moves->count);
    BK_ASSERT(!moves->is_comparing);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        bk_diff_range *lines = &move->lines.of[side];
        BK_ASSERT(moves->is_growing_down || lines->start >= moves->grown);
        if (moves->is_growing_down) {
            lines->end += moves->grown;
        } else {
            lines->start -= moves->grown;
        }
        bits_set(moves->taken[side], *lines);
    }
    if (moves->is_growing_down) moves->index += 1;
    moves->is_growing_down = !moves->is_growing_down;
    moves->grown = 0;
}

// The next line in the direction where a move grows. False if there is none.
static bool moves_next_line(const bk_diff_moves *moves, uint32_t *lines) {
    const bk_diff_move *move = &moves->items[moves->index];
    BK_ASSERT(moves->index < moves->count);
    BK_ASSERT(lines != NULL);
    if (moves->grown >= moves_grow_max(moves, move)) return false;
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const bk_diff_range range = move->lines.of[side];
        if (moves->is_growing_down) {
            lines[side] = range.end + moves->grown;
            if (lines[side] >= moves->texts[side].count) return false;
        } else {
            if (range.start <= moves->grown) return false;
            lines[side] = range.start - 1U - moves->grown;
        }
        if (bit_is_set(moves->taken[side], lines[side])) return false;
    }
    return true;
}

static void moves_grow(bk_diff_moves *moves, bk_diff_refine *refine, bk_diff_align *align,
    bk_diff_steps *steps, uint32_t *work) {
    bool is_similar = false;
    BK_ASSERT(moves->stage == BK_DIFF_MOVES_GROW);
    BK_ASSERT(moves->index <= moves->count);
    if (moves->index == moves->count) {
        moves->stage = BK_DIFF_MOVES_JOIN;
        return;
    }
    if (!moves->is_comparing) {
        uint32_t lines[BK_DIFF_SIDES] = {0};
        (void)bk_diff_work_take(work, MOVE_WORK_LINE);
        if (moves_next_line(moves, lines)) {
            moves->is_comparing = similar_open(moves, refine, align, steps, lines, &is_similar);
        }
    }
    if (moves->is_comparing) {
        const bk_diff_answer answer = bk_diff_align_run(align, steps, work, &refine->list);
        if (answer == BK_DIFF_MORE) return;
        if (answer == BK_DIFF_FULL) moves->is_full = true;
        moves->is_comparing = false;
        is_similar = similar_end(refine);
    }
    if (is_similar) {
        moves->grown += 1;
    } else {
        moves_end_growing(moves);
    }
}

// The end ----------------------------------------------------------------------------------------

static bool move_goes_on(const bk_diff_move *last, const bk_diff_move *move) {
    uint32_t apart = 0;
    BK_ASSERT(last->lines.of[0].start <= move->lines.of[0].start);
    BK_ASSERT(last->lines.of[0].start < last->lines.of[0].end);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const uint32_t end = last->lines.of[side].end;
        const uint32_t start = move->lines.of[side].start;
        if (start < end) return false;
        if (start - end > MOVE_GAP_MAX) return false;
        apart += start - end;
    }
    return apart <= MOVE_GAP_MAX;
}

// A move with almost no text is by chance.
static bool move_has_text(const bk_diff_moves *moves, const bk_diff_move *move) {
    const bk_diff_range range = move->lines.of[BK_DIFF_ORIGINAL];
    uint64_t units = bk_diff_range_count(range) - 1U; // The line breaks.
    uint32_t lines = 0;
    BK_ASSERT(range.start < range.end);
    BK_ASSERT(range.end <= moves->texts[BK_DIFF_ORIGINAL].count);
    for (uint32_t line = range.start; line < range.end; line += 1) {
        const uint32_t text_units = moves->texts[BK_DIFF_ORIGINAL].lines[line].text_units;
        units += text_units;
        if (text_units >= MOVE_TEXT_UNITS_MIN) lines += 1;
    }
    return units >= MOVE_UNITS_MIN && lines >= MOVE_TEXT_LINES_MIN;
}

// Lines that are in the same change of both texts did not go anywhere.
static bool move_is_in_one_change(const bk_diff_moves *moves, const bk_diff_move *move) {
    uint32_t found[BK_DIFF_SIDES] = {0};
    BK_ASSERT(moves->changes_count > 0);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const uint32_t end = move->lines.of[side].end;
        BK_ASSERT(end > 0);
        uint32_t high = moves->changes_count;
        for (uint32_t step = 0; step < 32U && found[side] < high; step += 1) {
            const uint32_t middle = found[side] + ((high - found[side]) / 2U);
            if (moves->changes[middle].lines.of[side].start < end) {
                found[side] = middle + 1U;
            } else {
                high = middle;
            }
        }
    }
    return found[0] == found[1] && found[0] > 0;
}

static void moves_join(bk_diff_moves *moves) {
    uint32_t kept = 0;
    BK_ASSERT(moves->stage == BK_DIFF_MOVES_JOIN);
    BK_ASSERT(moves->count <= moves->count_max);
    moves->stage = BK_DIFF_MOVES_END;
    if (moves->count == 0) return;
    moves_sort(moves->items, moves->count);
    for (uint32_t at = 1; at < moves->count; at += 1) {
        const bk_diff_move move = moves->items[at];
        bk_diff_move *last = &moves->items[kept];
        if (move_goes_on(last, &move)) {
            last->lines = bk_diff_pair_join(&last->lines, &move.lines);
        } else {
            kept += 1;
            moves->items[kept] = move;
        }
    }
    const uint32_t count = kept + 1U;
    moves->count = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        const bk_diff_move move = moves->items[at];
        if (!move_has_text(moves, &move) || move_is_in_one_change(moves, &move)) continue;
        moves->items[moves->count] = move;
        moves->count += 1;
    }
}

bool bk_diff_moves_run(bk_diff_moves *moves, bk_diff_refine *refine, bk_diff_align *align,
    bk_diff_steps *steps, uint32_t *work) {
    BK_ASSERT(moves->texts != NULL);
    BK_ASSERT(moves->stage <= BK_DIFF_MOVES_END);
    while (*work > 0 && moves->stage != BK_DIFF_MOVES_END) {
        if (moves->stage <= BK_DIFF_MOVES_CLEAR) {
            moves_run_alone(moves, steps, work);
            continue;
        }
        if (moves->stage == BK_DIFF_MOVES_INDEX) {
            moves_index(moves, align->desk);
        } else if (moves->stage == BK_DIFF_MOVES_MATCH) {
            moves_match(moves, steps, work);
        } else if (moves->stage == BK_DIFF_MOVES_SELECT) {
            moves_select(moves, work);
        } else if (moves->stage == BK_DIFF_MOVES_GROW) {
            moves_grow(moves, refine, align, steps, work);
        } else {
            moves_join(moves);
        }
    }
    return moves->stage == BK_DIFF_MOVES_END;
}
