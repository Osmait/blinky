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

blk_blocks blk_blocks_empty(uint32_t block_log2) {
    BLK_ASSERT(block_log2 >= BLK_BLOCK_LOG2_MIN);
    BLK_ASSERT(block_log2 <= BLK_BLOCK_LOG2_MAX);
    return (blk_blocks){
        .block_log2 = block_log2,
        .free_first = BLK_BLOCK_NONE,
        .waiting_first = BLK_BLOCK_NONE,
        .waiting_last = BLK_BLOCK_NONE,
        .tail = BLK_BLOCK_NONE,
    };
}

void blk_blocks_add(blk_blocks *blocks, blk_arena *arena, uint32_t count) {
    BLK_ASSERT(count > 0);
    const uint32_t old = blocks->count_total;
    BLK_ASSERT(count <= (UINT32_MAX >> blocks->block_log2) - old);
    const uint32_t total = old + count;
    const uint32_t marks = (1U << blocks->block_log2) / BLK_BLOCK_MARK_BYTES;
    blk_block_place *places = blk_arena_take(
        arena, (uint64_t)sizeof(blk_block_place) * total, alignof(blk_block_place));
    blk_block *table = blk_arena_take(
        arena, (uint64_t)sizeof(blk_block) * total, alignof(blk_block));
    blk_block_mark *mark_first = blk_arena_take(
        arena, (uint64_t)sizeof(blk_block_mark) * marks * count, alignof(blk_block_mark));
    uint8_t *text = blk_arena_take(
        arena, (uint64_t)count << blocks->block_log2, BLK_ARENA_ALIGNMENT_BYTES_MAX);
    if (blk_arena_is_measuring(arena)) return;

    blk_memory_copy(places, blocks->places, (uint64_t)sizeof(blk_block_place) * old);
    blk_memory_copy(table, blocks->blocks, (uint64_t)sizeof(blk_block) * old);
    blk_memory_forbid(text, (uint64_t)count << blocks->block_log2);
    for (uint32_t step = count; step > 0; step -= 1) {
        const uint32_t index = step - 1U;
        places[old + index] = (blk_block_place){
            .text = &text[(uint64_t)index << blocks->block_log2],
            .marks = &mark_first[(uint64_t)index * marks],
        };
        table[old + index] = (blk_block){.state = BLK_BLOCK_FREE, .next = blocks->free_first};
        blocks->free_first = old + index;
    }
    blocks->places = places;
    blocks->blocks = table;
    blocks->count_total = total;
    blocks->count_free += count;
}

blk_block_places blk_blocks_places(const blk_blocks *blocks) {
    BLK_ASSERT(blocks->places != NULL);
    BLK_ASSERT(blocks->block_log2 <= BLK_BLOCK_LOG2_MAX);
    return (blk_block_places){.of = blocks->places, .block_log2 = blocks->block_log2};
}

uint32_t blk_blocks_room(const blk_blocks *blocks) {
    BLK_ASSERT(blocks->block_log2 >= BLK_BLOCK_LOG2_MIN);
    BLK_ASSERT(blocks->block_log2 <= BLK_BLOCK_LOG2_MAX);
    return (1U << blocks->block_log2) - 1U;
}

uint32_t blk_blocks_tail_room(const blk_blocks *blocks) {
    if (blocks->tail == BLK_BLOCK_NONE) return 0;
    const blk_block *block = &blocks->blocks[blocks->tail];
    BLK_ASSERT(block->state == BLK_BLOCK_USED);
    BLK_ASSERT(block->written_bytes <= blk_blocks_room(blocks));
    return blk_blocks_room(blocks) - block->written_bytes;
}

static void block_wait(blk_blocks *blocks, uint32_t index, uint64_t age) {
    blk_block *block = &blocks->blocks[index];
    BLK_ASSERT(block->live_bytes == 0);
    BLK_ASSERT(index != blocks->tail);
    block->state = BLK_BLOCK_WAITING;
    block->age = age;
    block->next = BLK_BLOCK_NONE;
    blocks->waiting_bytes += block->written_bytes;
    if (blocks->waiting_first == BLK_BLOCK_NONE) {
        blocks->waiting_first = index;
    } else {
        blocks->blocks[blocks->waiting_last].next = index;
    }
    blocks->waiting_last = index;
}

void blk_blocks_tail_next(blk_blocks *blocks, uint64_t age) {
    BLK_ASSERT(blocks->count_free > 0);
    const uint32_t old = blocks->tail;
    const uint32_t index = blocks->free_first;
    blk_block *block = &blocks->blocks[index];
    BLK_ASSERT(block->state == BLK_BLOCK_FREE);
    blocks->free_first = block->next;
    blocks->count_free -= 1;
    *block = (blk_block){.state = BLK_BLOCK_USED, .next = BLK_BLOCK_NONE};
    blocks->tail = index;
    blocks->tail_counts = (blk_utf8_counts){.breaks = 0, .points = 0, .units = 0};

    const blk_block_place *place = &blocks->places[index];
    blk_memory_allow(place->text, blk_blocks_room(blocks));
    blk_memory_undefined(place->text, blk_blocks_room(blocks));
    place->marks[0] = (blk_block_mark){.breaks = 0, .points = 0, .units = 0};
    if (old == BLK_BLOCK_NONE) return;
    if (blocks->blocks[old].live_bytes == 0) block_wait(blocks, old, age);
}

uint8_t *blk_blocks_tail(blk_blocks *blocks) {
    BLK_ASSERT(blocks->tail != BLK_BLOCK_NONE);
    BLK_ASSERT(blocks->blocks[blocks->tail].state == BLK_BLOCK_USED);
    return &blocks->places[blocks->tail].text[blocks->blocks[blocks->tail].written_bytes];
}

// Counts new bytes, and leaves a mark each time that it goes over the place of one.
static void blocks_count_tail(blk_blocks *blocks, uint32_t start, uint32_t end) {
    const blk_block_place *place = &blocks->places[blocks->tail];
    blk_utf8_counts *counts = &blocks->tail_counts;
    BLK_ASSERT(start < end);
    BLK_ASSERT(end <= blk_blocks_room(blocks));
    uint32_t at = start;
    while (at < end) {
        const uint32_t mark = (at / BLK_BLOCK_MARK_BYTES) + 1U;
        const uint32_t mark_at = mark * BLK_BLOCK_MARK_BYTES;
        const uint32_t stop = end < mark_at ? end : mark_at;
        const blk_utf8_counts part = blk_utf8_count(&place->text[at], stop - at);
        counts->breaks += part.breaks;
        counts->points += part.points;
        counts->units += part.units;
        if (stop == mark_at) {
            place->marks[mark] = (blk_block_mark){
                .breaks = (uint16_t)counts->breaks,
                .points = (uint16_t)counts->points,
                .units = (uint16_t)counts->units,
            };
        }
        at = stop;
    }
}

blk_tree_item blk_blocks_commit(blk_blocks *blocks, uint32_t size_bytes) {
    BLK_ASSERT(size_bytes > 0);
    BLK_ASSERT(size_bytes <= blk_blocks_tail_room(blocks));
    blk_block *block = &blocks->blocks[blocks->tail];
    const uint32_t start = block->written_bytes;
    const blk_utf8_counts before = blocks->tail_counts;
    BLK_ASSERT(!blk_utf8_is_tail(blocks->places[blocks->tail].text[start]));
    blocks_count_tail(blocks, start, start + size_bytes);
    block->written_bytes += size_bytes;
    block->live_bytes += size_bytes;
    blocks->written_bytes += size_bytes;
    blocks->live_bytes += size_bytes;
    return (blk_tree_item){
        .slot = (blocks->tail << blocks->block_log2) + start,
        .sums = {.of = {size_bytes, blocks->tail_counts.breaks - before.breaks,
                     blocks->tail_counts.points - before.points,
                     blocks->tail_counts.units - before.units}},
    };
}

void blk_blocks_drop(blk_blocks *blocks, const blk_tree_item *piece, uint64_t age) {
    const uint32_t index = piece->slot >> blocks->block_log2;
    const uint32_t size_bytes = piece->sums.of[BLK_SUM_BYTES];
    blk_block *block = &blocks->blocks[index];
    BLK_ASSERT(index < blocks->count_total);
    BLK_ASSERT(block->live_bytes >= size_bytes);
    BLK_ASSERT(blocks->live_bytes >= size_bytes);
    block->live_bytes -= size_bytes;
    blocks->live_bytes -= size_bytes;
    if (block->state == BLK_BLOCK_LEAVING) {
        BLK_ASSERT(blocks->leaving_bytes >= size_bytes);
        blocks->leaving_bytes -= size_bytes;
        return;
    }
    BLK_ASSERT(block->state == BLK_BLOCK_USED);
    if (block->live_bytes == 0 && index != blocks->tail) block_wait(blocks, index, age);
}

bool blk_blocks_collect(blk_blocks *blocks, uint64_t age_oldest, uint32_t steps) {
    BLK_ASSERT(steps > 0);
    bool changed = false;
    for (uint32_t step = 0; step < steps && blocks->waiting_first != BLK_BLOCK_NONE; step += 1) {
        const uint32_t index = blocks->waiting_first;
        blk_block *block = &blocks->blocks[index];
        BLK_ASSERT(block->state == BLK_BLOCK_WAITING);
        // A snapshot of that age, or an older one, may be reading it.
        if (age_oldest <= block->age) break;
        blocks->waiting_first = block->next;
        blocks->waiting_bytes -= block->written_bytes;
        blocks->written_bytes -= block->written_bytes;
        blocks->freed_bytes += block->written_bytes;
        *block = (blk_block){.state = BLK_BLOCK_FREE, .next = blocks->free_first};
        blocks->free_first = index;
        blocks->count_free += 1;
        blk_memory_forbid(blocks->places[index].text, 1ULL << blocks->block_log2);
        changed = true;
    }
    return changed;
}

void blk_blocks_leave(blk_blocks *blocks, uint32_t index) {
    blk_block *block = &blocks->blocks[index];
    BLK_ASSERT(block->state == BLK_BLOCK_USED);
    BLK_ASSERT(index != blocks->tail);
    block->state = BLK_BLOCK_LEAVING;
    blocks->leaving_bytes += block->live_bytes;
    blocks->count_leaving += 1;
}

void blk_blocks_leave_end(blk_blocks *blocks, uint64_t age) {
    BLK_ASSERT(blocks->leaving_bytes == 0);
    for (uint32_t index = 0; index < blocks->count_total; index += 1) {
        if (blocks->blocks[index].state != BLK_BLOCK_LEAVING) continue;
        block_wait(blocks, index, age);
        blocks->count_leaving -= 1;
    }
    BLK_ASSERT(blocks->count_leaving == 0);
}

bool blk_blocks_is_leaving(const blk_blocks *blocks, uint32_t address) {
    const uint32_t index = address >> blocks->block_log2;
    BLK_ASSERT(index < blocks->count_total);
    BLK_ASSERT(blocks->blocks[index].live_bytes > 0);
    return blocks->blocks[index].state == BLK_BLOCK_LEAVING;
}

uint64_t blk_blocks_garbage(const blk_blocks *blocks) {
    BLK_ASSERT(blocks->written_bytes >= blocks->live_bytes);
    BLK_ASSERT(blocks->written_bytes - blocks->live_bytes >= blocks->waiting_bytes);
    return blocks->written_bytes - blocks->live_bytes - blocks->waiting_bytes;
}

const uint8_t *blk_block_letters(const blk_block_places *places, uint32_t address) {
    BLK_ASSERT(places->of != NULL);
    BLK_ASSERT(places->block_log2 <= BLK_BLOCK_LOG2_MAX);
    const uint32_t inside_mask = (1U << places->block_log2) - 1U;
    return &places->of[address >> places->block_log2].text[address & inside_mask];
}

// The sums of a block before one of its bytes.
static blk_tree_sums block_sums_before(const blk_block_place *place, uint32_t at) {
    BLK_ASSERT(at < 1U << BLK_BLOCK_LOG2_MAX);
    const blk_block_mark *mark = &place->marks[at / BLK_BLOCK_MARK_BYTES];
    const uint32_t rest_bytes = at % BLK_BLOCK_MARK_BYTES;
    const blk_utf8_counts rest = blk_utf8_count(&place->text[at - rest_bytes], rest_bytes);
    BLK_ASSERT(rest.points <= rest_bytes);
    return (blk_tree_sums){
        .of = {at, mark->breaks + rest.breaks, mark->points + rest.points,
            mark->units + rest.units},
    };
}

blk_tree_sums blk_block_sums(
    const blk_block_places *places, uint32_t address, uint32_t size_bytes) {
    const uint32_t at = address & ((1U << places->block_log2) - 1U);
    BLK_ASSERT(at + size_bytes < 1U << places->block_log2);
    const blk_block_place *place = &places->of[address >> places->block_log2];
    BLK_ASSERT(place->text != NULL);
    if (size_bytes <= BLK_BLOCK_MARK_BYTES) {
        const blk_utf8_counts counts = blk_utf8_count(&place->text[at], size_bytes);
        return (blk_tree_sums){.of = {size_bytes, counts.breaks, counts.points, counts.units}};
    }
    const blk_tree_sums before = block_sums_before(place, at);
    const blk_tree_sums after = block_sums_before(place, at + size_bytes);
    return blk_tree_sums_subtract(&after, &before);
}

static uint32_t mark_sum(const blk_block_mark *mark, uint32_t sum) {
    BLK_ASSERT(sum >= BLK_SUM_BREAKS);
    BLK_ASSERT(sum <= BLK_SUM_UNITS);
    if (sum == BLK_SUM_BREAKS) return mark->breaks;
    return sum == BLK_SUM_POINTS ? mark->points : mark->units;
}

static uint32_t counts_sum(const blk_utf8_counts *counts, uint32_t sum) {
    BLK_ASSERT(sum >= BLK_SUM_BREAKS);
    BLK_ASSERT(sum <= BLK_SUM_UNITS);
    if (sum == BLK_SUM_BREAKS) return counts->breaks;
    return sum == BLK_SUM_POINTS ? counts->points : counts->units;
}

// The last mark between two places with less than `goal` before it, or the first place.
static uint32_t block_mark_before(
    const blk_block_place *place, uint32_t start, uint32_t end, uint32_t sum, uint32_t goal) {
    BLK_ASSERT(start <= end);
    BLK_ASSERT(goal > 0);
    uint32_t low = start / BLK_BLOCK_MARK_BYTES;
    uint32_t high = end / BLK_BLOCK_MARK_BYTES;
    while (low < high) {
        const uint32_t middle = low + ((high - low + 1U) / 2U);
        if (mark_sum(&place->marks[middle], sum) < goal) {
            low = middle;
        } else {
            high = middle - 1U;
        }
    }
    const uint32_t at = low * BLK_BLOCK_MARK_BYTES;
    return at > start ? at : start;
}

uint32_t blk_block_locate(
    const blk_block_places *places, const blk_tree_item *piece, uint32_t sum, uint32_t goal) {
    BLK_ASSERT(goal <= piece->sums.of[sum]);
    BLK_ASSERT(sum != BLK_SUM_BYTES);
    if (goal == 0) return 0;
    const blk_block_place *place = &places->of[piece->slot >> places->block_log2];
    const uint32_t start = piece->slot & ((1U << places->block_log2) - 1U);
    const uint32_t end = start + piece->sums.of[BLK_SUM_BYTES];
    const uint32_t target = goal + block_sums_before(place, start).of[sum];
    uint32_t at = block_mark_before(place, start, end, sum, target);
    uint32_t reached = block_sums_before(place, at).of[sum];
    while (end - at > LOCATE_STEP_BYTES) {
        const blk_utf8_counts part = blk_utf8_count(&place->text[at], LOCATE_STEP_BYTES);
        if (reached + counts_sum(&part, sum) >= target) break;
        reached += counts_sum(&part, sum);
        at += LOCATE_STEP_BYTES;
    }
    // One letter at a time. A place can be between two marks, and then it starts inside of one.
    while (at < end && blk_utf8_is_tail(place->text[at])) at += 1;
    while (at < end) {
        const uint32_t letter_bytes = blk_utf8_letter_bytes(&place->text[at], end - at);
        BLK_ASSERT(letter_bytes > 0);
        const blk_utf8_counts letter = blk_utf8_count(&place->text[at], letter_bytes);
        if (reached + counts_sum(&letter, sum) > target) break;
        reached += counts_sum(&letter, sum);
        at += letter_bytes;
        if (sum == BLK_SUM_BREAKS && reached == target) break;
    }
    return at - start;
}
