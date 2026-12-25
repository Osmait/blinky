#include "text/blocks.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/tree.h"
#include "base/tree_nodes.h"
#include "base/utf8.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

// How many bytes are counted at once when looking for a place.
#define LOCATE_STEP_BYTES 16U

bk_blocks bk_blocks_empty(uint32_t block_log2) {
    BK_ASSERT(block_log2 >= BK_BLOCK_LOG2_MIN);
    BK_ASSERT(block_log2 <= BK_BLOCK_LOG2_MAX);
    return (bk_blocks){
        .block_log2 = block_log2,
        .free_first = BK_BLOCK_NONE,
        .waiting_first = BK_BLOCK_NONE,
        .waiting_last = BK_BLOCK_NONE,
        .tail = BK_BLOCK_NONE,
    };
}

void bk_blocks_add(bk_blocks *blocks, bk_arena *arena, uint32_t count) {
    BK_ASSERT(count > 0);
    const uint32_t old = blocks->count_total;
    BK_ASSERT(count <= (UINT32_MAX >> blocks->block_log2) - old);
    const uint32_t total = old + count;
    const uint32_t marks = (1U << blocks->block_log2) / BK_BLOCK_MARK_BYTES;
    bk_block_place *places = bk_arena_take(
        arena, (uint64_t)sizeof(bk_block_place) * total, alignof(bk_block_place));
    bk_block *table = bk_arena_take(arena, (uint64_t)sizeof(bk_block) * total, alignof(bk_block));
    bk_block_mark *mark_first = bk_arena_take(
        arena, (uint64_t)sizeof(bk_block_mark) * marks * count, alignof(bk_block_mark));
    uint8_t *text = bk_arena_take(
        arena, (uint64_t)count << blocks->block_log2, BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (bk_arena_is_measuring(arena)) return;

    bk_memory_copy(places, blocks->places, (uint64_t)sizeof(bk_block_place) * old);
    bk_memory_copy(table, blocks->blocks, (uint64_t)sizeof(bk_block) * old);
    bk_memory_forbid(text, (uint64_t)count << blocks->block_log2);
    for (uint32_t step = count; step > 0; step -= 1) {
        const uint32_t index = step - 1U;
        places[old + index] = (bk_block_place){
            .text = &text[(uint64_t)index << blocks->block_log2],
            .marks = &mark_first[(uint64_t)index * marks],
        };
        table[old + index] = (bk_block){.state = BK_BLOCK_FREE, .next = blocks->free_first};
        blocks->free_first = old + index;
    }
    blocks->places = places;
    blocks->blocks = table;
    blocks->count_total = total;
    blocks->count_free += count;
}

bk_block_places bk_blocks_places(const bk_blocks *blocks) {
    BK_ASSERT(blocks->places != NULL);
    BK_ASSERT(blocks->block_log2 <= BK_BLOCK_LOG2_MAX);
    return (bk_block_places){.of = blocks->places, .block_log2 = blocks->block_log2};
}

uint32_t bk_blocks_room(const bk_blocks *blocks) {
    BK_ASSERT(blocks->block_log2 >= BK_BLOCK_LOG2_MIN);
    BK_ASSERT(blocks->block_log2 <= BK_BLOCK_LOG2_MAX);
    return (1U << blocks->block_log2) - 1U;
}

uint32_t bk_blocks_tail_room(const bk_blocks *blocks) {
    if (blocks->tail == BK_BLOCK_NONE) return 0;
    const bk_block *block = &blocks->blocks[blocks->tail];
    BK_ASSERT(block->state == BK_BLOCK_USED);
    BK_ASSERT(block->written_bytes <= bk_blocks_room(blocks));
    return bk_blocks_room(blocks) - block->written_bytes;
}

static void block_wait(bk_blocks *blocks, uint32_t index, uint64_t age) {
    bk_block *block = &blocks->blocks[index];
    BK_ASSERT(block->live_bytes == 0);
    BK_ASSERT(index != blocks->tail);
    block->state = BK_BLOCK_WAITING;
    block->age = age;
    block->next = BK_BLOCK_NONE;
    blocks->waiting_bytes += block->written_bytes;
    if (blocks->waiting_first == BK_BLOCK_NONE) {
        blocks->waiting_first = index;
    } else {
        blocks->blocks[blocks->waiting_last].next = index;
    }
    blocks->waiting_last = index;
}

void bk_blocks_tail_next(bk_blocks *blocks, uint64_t age) {
    BK_ASSERT(blocks->count_free > 0);
    const uint32_t old = blocks->tail;
    const uint32_t index = blocks->free_first;
    bk_block *block = &blocks->blocks[index];
    BK_ASSERT(block->state == BK_BLOCK_FREE);
    blocks->free_first = block->next;
    blocks->count_free -= 1;
    *block = (bk_block){.state = BK_BLOCK_USED, .next = BK_BLOCK_NONE};
    blocks->tail = index;
    blocks->tail_counts = (bk_utf8_counts){.breaks = 0, .points = 0, .units = 0};

    const bk_block_place *place = &blocks->places[index];
    bk_memory_allow(place->text, bk_blocks_room(blocks));
    bk_memory_undefined(place->text, bk_blocks_room(blocks));
    const uint32_t marks = (1U << blocks->block_log2) / BK_BLOCK_MARK_BYTES;
    bk_memory_undefined(place->marks, (uint64_t)sizeof(bk_block_mark) * marks);
    place->marks[0] = (bk_block_mark){.breaks = 0, .points = 0, .units = 0};
    if (old == BK_BLOCK_NONE) return;
    if (blocks->blocks[old].live_bytes == 0) block_wait(blocks, old, age);
}

uint8_t *bk_blocks_tail(bk_blocks *blocks) {
    BK_ASSERT(blocks->tail != BK_BLOCK_NONE);
    BK_ASSERT(blocks->blocks[blocks->tail].state == BK_BLOCK_USED);
    return &blocks->places[blocks->tail].text[blocks->blocks[blocks->tail].written_bytes];
}

// Counts new bytes, and leaves a mark each time that it goes over the place of one.
static void blocks_count_tail(bk_blocks *blocks, uint32_t start, uint32_t end) {
    const bk_block_place *place = &blocks->places[blocks->tail];
    bk_utf8_counts *counts = &blocks->tail_counts;
    BK_ASSERT(start < end);
    BK_ASSERT(end <= bk_blocks_room(blocks));
    uint32_t at = start;
    while (at < end) {
        const uint32_t mark = (at / BK_BLOCK_MARK_BYTES) + 1U;
        const uint32_t mark_at = mark * BK_BLOCK_MARK_BYTES;
        const uint32_t stop = end < mark_at ? end : mark_at;
        const bk_utf8_counts part = bk_utf8_count(&place->text[at], stop - at);
        counts->breaks += part.breaks;
        counts->points += part.points;
        counts->units += part.units;
        if (stop == mark_at) {
            place->marks[mark] = (bk_block_mark){
                .breaks = (uint16_t)counts->breaks,
                .points = (uint16_t)counts->points,
                .units = (uint16_t)counts->units,
            };
        }
        at = stop;
    }
}

bk_tree_item bk_blocks_commit(bk_blocks *blocks, uint32_t size_bytes) {
    BK_ASSERT(size_bytes > 0);
    BK_ASSERT(size_bytes <= bk_blocks_tail_room(blocks));
    bk_block *block = &blocks->blocks[blocks->tail];
    const uint32_t start = block->written_bytes;
    const bk_utf8_counts before = blocks->tail_counts;
    BK_ASSERT(!bk_utf8_is_tail(blocks->places[blocks->tail].text[start]));
    blocks_count_tail(blocks, start, start + size_bytes);
    block->written_bytes += size_bytes;
    block->live_bytes += size_bytes;
    blocks->written_bytes += size_bytes;
    blocks->live_bytes += size_bytes;
    return (bk_tree_item){
        .slot = (blocks->tail << blocks->block_log2) + start,
        .sums = {.of = {size_bytes, blocks->tail_counts.breaks - before.breaks,
                     blocks->tail_counts.points - before.points,
                     blocks->tail_counts.units - before.units}},
    };
}

void bk_blocks_drop(bk_blocks *blocks, const bk_tree_item *piece, uint64_t age) {
    const uint32_t index = piece->slot >> blocks->block_log2;
    const uint32_t size_bytes = piece->sums.of[BK_SUM_BYTES];
    bk_block *block = &blocks->blocks[index];
    BK_ASSERT(index < blocks->count_total);
    BK_ASSERT(block->live_bytes >= size_bytes);
    BK_ASSERT(blocks->live_bytes >= size_bytes);
    block->live_bytes -= size_bytes;
    blocks->live_bytes -= size_bytes;
    if (block->state == BK_BLOCK_LEAVING) {
        BK_ASSERT(blocks->leaving_bytes >= size_bytes);
        blocks->leaving_bytes -= size_bytes;
        return;
    }
    BK_ASSERT(block->state == BK_BLOCK_USED);
    if (block->live_bytes == 0 && index != blocks->tail) block_wait(blocks, index, age);
}

bool bk_blocks_collect(bk_blocks *blocks, uint64_t age_oldest, uint32_t steps) {
    BK_ASSERT(steps > 0);
    bool changed = false;
    for (uint32_t step = 0; step < steps && blocks->waiting_first != BK_BLOCK_NONE; step += 1) {
        const uint32_t index = blocks->waiting_first;
        bk_block *block = &blocks->blocks[index];
        BK_ASSERT(block->state == BK_BLOCK_WAITING);
        // A snapshot of that age, or an older one, may be reading it.
        if (age_oldest <= block->age) break;
        blocks->waiting_first = block->next;
        blocks->waiting_bytes -= block->written_bytes;
        blocks->written_bytes -= block->written_bytes;
        blocks->freed_bytes += block->written_bytes;
        *block = (bk_block){.state = BK_BLOCK_FREE, .next = blocks->free_first};
        blocks->free_first = index;
        blocks->count_free += 1;
        bk_memory_forbid(blocks->places[index].text, 1ULL << blocks->block_log2);
        changed = true;
    }
    return changed;
}

void bk_blocks_leave(bk_blocks *blocks, uint32_t index) {
    bk_block *block = &blocks->blocks[index];
    BK_ASSERT(block->state == BK_BLOCK_USED);
    BK_ASSERT(index != blocks->tail);
    block->state = BK_BLOCK_LEAVING;
    blocks->leaving_bytes += block->live_bytes;
    blocks->count_leaving += 1;
}

void bk_blocks_leave_end(bk_blocks *blocks, uint64_t age) {
    BK_ASSERT(blocks->leaving_bytes == 0);
    for (uint32_t index = 0; index < blocks->count_total; index += 1) {
        if (blocks->blocks[index].state != BK_BLOCK_LEAVING) continue;
        block_wait(blocks, index, age);
        blocks->count_leaving -= 1;
    }
    BK_ASSERT(blocks->count_leaving == 0);
}

bool bk_blocks_is_leaving(const bk_blocks *blocks, uint32_t address) {
    const uint32_t index = address >> blocks->block_log2;
    BK_ASSERT(index < blocks->count_total);
    BK_ASSERT(blocks->blocks[index].live_bytes > 0);
    return blocks->blocks[index].state == BK_BLOCK_LEAVING;
}

uint64_t bk_blocks_garbage(const bk_blocks *blocks) {
    BK_ASSERT(blocks->written_bytes >= blocks->live_bytes);
    BK_ASSERT(blocks->written_bytes - blocks->live_bytes >= blocks->waiting_bytes);
    return blocks->written_bytes - blocks->live_bytes - blocks->waiting_bytes;
}

const uint8_t *bk_block_letters(const bk_block_places *places, uint32_t address) {
    BK_ASSERT(places->of != NULL);
    BK_ASSERT(places->block_log2 <= BK_BLOCK_LOG2_MAX);
    const uint32_t inside_mask = (1U << places->block_log2) - 1U;
    return &places->of[address >> places->block_log2].text[address & inside_mask];
}

// The sums of a block before one of its bytes.
static bk_tree_sums block_sums_before(const bk_block_place *place, uint32_t at) {
    BK_ASSERT(at < 1U << BK_BLOCK_LOG2_MAX);
    const bk_block_mark *mark = &place->marks[at / BK_BLOCK_MARK_BYTES];
    const uint32_t rest_bytes = at % BK_BLOCK_MARK_BYTES;
    const bk_utf8_counts rest = bk_utf8_count(&place->text[at - rest_bytes], rest_bytes);
    BK_ASSERT(rest.points <= rest_bytes);
    return (bk_tree_sums){
        .of = {at, mark->breaks + rest.breaks, mark->points + rest.points,
            mark->units + rest.units},
    };
}

bk_tree_sums bk_block_sums(const bk_block_places *places, uint32_t address, uint32_t size_bytes) {
    const uint32_t at = address & ((1U << places->block_log2) - 1U);
    BK_ASSERT(at + size_bytes < 1U << places->block_log2);
    const bk_block_place *place = &places->of[address >> places->block_log2];
    BK_ASSERT(place->text != NULL);
    if (size_bytes <= BK_BLOCK_MARK_BYTES) {
        const bk_utf8_counts counts = bk_utf8_count(&place->text[at], size_bytes);
        return (bk_tree_sums){.of = {size_bytes, counts.breaks, counts.points, counts.units}};
    }
    const bk_tree_sums before = block_sums_before(place, at);
    const bk_tree_sums after = block_sums_before(place, at + size_bytes);
    return bk_tree_sums_subtract(&after, &before);
}

static uint32_t mark_sum(const bk_block_mark *mark, uint32_t sum) {
    BK_ASSERT(sum >= BK_SUM_BREAKS);
    BK_ASSERT(sum <= BK_SUM_UNITS);
    if (sum == BK_SUM_BREAKS) return mark->breaks;
    return sum == BK_SUM_POINTS ? mark->points : mark->units;
}

static uint32_t counts_sum(const bk_utf8_counts *counts, uint32_t sum) {
    BK_ASSERT(sum >= BK_SUM_BREAKS);
    BK_ASSERT(sum <= BK_SUM_UNITS);
    if (sum == BK_SUM_BREAKS) return counts->breaks;
    return sum == BK_SUM_POINTS ? counts->points : counts->units;
}

// The last mark between two places with less than `goal` before it, or the first place.
static uint32_t block_mark_before(
    const bk_block_place *place, uint32_t start, uint32_t end, uint32_t sum, uint32_t goal) {
    BK_ASSERT(start <= end);
    BK_ASSERT(goal > 0);
    uint32_t low = start / BK_BLOCK_MARK_BYTES;
    uint32_t high = end / BK_BLOCK_MARK_BYTES;
    while (low < high) {
        const uint32_t middle = low + ((high - low + 1U) / 2U);
        if (mark_sum(&place->marks[middle], sum) < goal) {
            low = middle;
        } else {
            high = middle - 1U;
        }
    }
    const uint32_t at = low * BK_BLOCK_MARK_BYTES;
    return at > start ? at : start;
}

// After so many breaks more from `at`, which are there.
static uint32_t block_breaks_skip(
    const bk_block_place *place, uint32_t at, uint32_t end, uint32_t breaks) {
    BK_ASSERT(at <= end);
    BK_ASSERT(breaks <= end - at);
    for (uint32_t skipped = 0; skipped < breaks; skipped += 1) {
        at += (uint32_t)bk_utf8_find_byte(&place->text[at], end - at, '\n') + 1U;
        BK_ASSERT(at <= end);
    }
    return at;
}

uint32_t bk_block_locate(
    const bk_block_places *places, const bk_tree_item *piece, uint32_t sum, uint32_t goal) {
    BK_ASSERT(goal <= piece->sums.of[sum]);
    BK_ASSERT(sum != BK_SUM_BYTES);
    if (goal == 0) return 0;
    const bk_block_place *place = &places->of[piece->slot >> places->block_log2];
    const uint32_t start = piece->slot & ((1U << places->block_log2) - 1U);
    const uint32_t end = start + piece->sums.of[BK_SUM_BYTES];
    const uint32_t target = goal + block_sums_before(place, start).of[sum];
    uint32_t at = block_mark_before(place, start, end, sum, target);
    if (sum == BK_SUM_BREAKS) {
        // Finding lines is most of what a screen asks, and no other sum is needed for it.
        const uint32_t breaks = at == start
                                    ? goal
                                    : target -
                                          mark_sum(&place->marks[at / BK_BLOCK_MARK_BYTES], sum);
        return block_breaks_skip(place, at, end, breaks) - start;
    }
    uint32_t reached = block_sums_before(place, at).of[sum];
    while (end - at > LOCATE_STEP_BYTES) {
        const bk_utf8_counts part = bk_utf8_count(&place->text[at], LOCATE_STEP_BYTES);
        if (reached + counts_sum(&part, sum) >= target) break;
        reached += counts_sum(&part, sum);
        at += LOCATE_STEP_BYTES;
    }
    // One letter at a time. A place can be between two marks, and then it starts inside of one.
    while (at < end && bk_utf8_is_tail(place->text[at])) at += 1;
    while (at < end) {
        const uint32_t letter_bytes = bk_utf8_letter_bytes(&place->text[at], end - at);
        BK_ASSERT(letter_bytes > 0);
        const bk_utf8_counts letter = bk_utf8_count(&place->text[at], letter_bytes);
        if (reached + counts_sum(&letter, sum) > target) break;
        reached += counts_sum(&letter, sum);
        at += letter_bytes;
    }
    return at - start;
}
