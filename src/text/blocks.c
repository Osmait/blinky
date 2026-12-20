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

ed_blocks ed_blocks_empty(uint32_t block_log2) {
    ED_ASSERT(block_log2 >= ED_BLOCK_LOG2_MIN);
    ED_ASSERT(block_log2 <= ED_BLOCK_LOG2_MAX);
    return (ed_blocks){
        .block_log2 = block_log2,
        .free_first = ED_BLOCK_NONE,
        .waiting_first = ED_BLOCK_NONE,
        .waiting_last = ED_BLOCK_NONE,
        .tail = ED_BLOCK_NONE,
    };
}

void ed_blocks_add(ed_blocks *blocks, ed_arena *arena, uint32_t count) {
    ED_ASSERT(count > 0);
    const uint32_t old = blocks->count_total;
    ED_ASSERT(count <= (UINT32_MAX >> blocks->block_log2) - old);
    const uint32_t total = old + count;
    const uint32_t marks = (1U << blocks->block_log2) / ED_BLOCK_MARK_BYTES;
    ed_block_place *places = ed_arena_take(
        arena, (uint64_t)sizeof(ed_block_place) * total, alignof(ed_block_place));
    ed_block *table = ed_arena_take(arena, (uint64_t)sizeof(ed_block) * total, alignof(ed_block));
    ed_block_mark *mark_first = ed_arena_take(
        arena, (uint64_t)sizeof(ed_block_mark) * marks * count, alignof(ed_block_mark));
    uint8_t *text = ed_arena_take(
        arena, (uint64_t)count << blocks->block_log2, ED_ARENA_ALIGNMENT_BYTES_MAX);
    if (ed_arena_is_measuring(arena)) return;

    ed_memory_copy(places, blocks->places, (uint64_t)sizeof(ed_block_place) * old);
    ed_memory_copy(table, blocks->blocks, (uint64_t)sizeof(ed_block) * old);
    ed_memory_forbid(text, (uint64_t)count << blocks->block_log2);
    for (uint32_t step = count; step > 0; step -= 1) {
        const uint32_t index = step - 1U;
        places[old + index] = (ed_block_place){
            .text = &text[(uint64_t)index << blocks->block_log2],
            .marks = &mark_first[(uint64_t)index * marks],
        };
        table[old + index] = (ed_block){.state = ED_BLOCK_FREE, .next = blocks->free_first};
        blocks->free_first = old + index;
    }
    blocks->places = places;
    blocks->blocks = table;
    blocks->count_total = total;
    blocks->count_free += count;
}

ed_block_places ed_blocks_places(const ed_blocks *blocks) {
    ED_ASSERT(blocks->places != NULL);
    ED_ASSERT(blocks->block_log2 <= ED_BLOCK_LOG2_MAX);
    return (ed_block_places){.of = blocks->places, .block_log2 = blocks->block_log2};
}

uint32_t ed_blocks_room(const ed_blocks *blocks) {
    ED_ASSERT(blocks->block_log2 >= ED_BLOCK_LOG2_MIN);
    ED_ASSERT(blocks->block_log2 <= ED_BLOCK_LOG2_MAX);
    return (1U << blocks->block_log2) - 1U;
}

uint32_t ed_blocks_tail_room(const ed_blocks *blocks) {
    if (blocks->tail == ED_BLOCK_NONE) return 0;
    const ed_block *block = &blocks->blocks[blocks->tail];
    ED_ASSERT(block->state == ED_BLOCK_USED);
    ED_ASSERT(block->written_bytes <= ed_blocks_room(blocks));
    return ed_blocks_room(blocks) - block->written_bytes;
}

static void block_wait(ed_blocks *blocks, uint32_t index, uint64_t age) {
    ed_block *block = &blocks->blocks[index];
    ED_ASSERT(block->live_bytes == 0);
    ED_ASSERT(index != blocks->tail);
    block->state = ED_BLOCK_WAITING;
    block->age = age;
    block->next = ED_BLOCK_NONE;
    blocks->waiting_bytes += block->written_bytes;
    if (blocks->waiting_first == ED_BLOCK_NONE) {
        blocks->waiting_first = index;
    } else {
        blocks->blocks[blocks->waiting_last].next = index;
    }
    blocks->waiting_last = index;
}

void ed_blocks_tail_next(ed_blocks *blocks, uint64_t age) {
    ED_ASSERT(blocks->count_free > 0);
    const uint32_t old = blocks->tail;
    const uint32_t index = blocks->free_first;
    ed_block *block = &blocks->blocks[index];
    ED_ASSERT(block->state == ED_BLOCK_FREE);
    blocks->free_first = block->next;
    blocks->count_free -= 1;
    *block = (ed_block){.state = ED_BLOCK_USED, .next = ED_BLOCK_NONE};
    blocks->tail = index;
    blocks->tail_counts = (ed_utf8_counts){.breaks = 0, .points = 0, .units = 0};

    const ed_block_place *place = &blocks->places[index];
    ed_memory_allow(place->text, ed_blocks_room(blocks));
    ed_memory_undefined(place->text, ed_blocks_room(blocks));
    place->marks[0] = (ed_block_mark){.breaks = 0, .points = 0, .units = 0};
    if (old == ED_BLOCK_NONE) return;
    if (blocks->blocks[old].live_bytes == 0) block_wait(blocks, old, age);
}

uint8_t *ed_blocks_tail(ed_blocks *blocks) {
    ED_ASSERT(blocks->tail != ED_BLOCK_NONE);
    ED_ASSERT(blocks->blocks[blocks->tail].state == ED_BLOCK_USED);
    return &blocks->places[blocks->tail].text[blocks->blocks[blocks->tail].written_bytes];
}

// Counts new bytes, and leaves a mark each time that it goes over the place of one.
static void blocks_count_tail(ed_blocks *blocks, uint32_t start, uint32_t end) {
    const ed_block_place *place = &blocks->places[blocks->tail];
    ed_utf8_counts *counts = &blocks->tail_counts;
    ED_ASSERT(start < end);
    ED_ASSERT(end <= ed_blocks_room(blocks));
    uint32_t at = start;
    while (at < end) {
        const uint32_t mark = (at / ED_BLOCK_MARK_BYTES) + 1U;
        const uint32_t mark_at = mark * ED_BLOCK_MARK_BYTES;
        const uint32_t stop = end < mark_at ? end : mark_at;
        const ed_utf8_counts part = ed_utf8_count(&place->text[at], stop - at);
        counts->breaks += part.breaks;
        counts->points += part.points;
        counts->units += part.units;
        if (stop == mark_at) {
            place->marks[mark] = (ed_block_mark){
                .breaks = (uint16_t)counts->breaks,
                .points = (uint16_t)counts->points,
                .units = (uint16_t)counts->units,
            };
        }
        at = stop;
    }
}

ed_tree_item ed_blocks_commit(ed_blocks *blocks, uint32_t size_bytes) {
    ED_ASSERT(size_bytes > 0);
    ED_ASSERT(size_bytes <= ed_blocks_tail_room(blocks));
    ed_block *block = &blocks->blocks[blocks->tail];
    const uint32_t start = block->written_bytes;
    const ed_utf8_counts before = blocks->tail_counts;
    ED_ASSERT(!ed_utf8_is_tail(blocks->places[blocks->tail].text[start]));
    blocks_count_tail(blocks, start, start + size_bytes);
    block->written_bytes += size_bytes;
    block->live_bytes += size_bytes;
    blocks->written_bytes += size_bytes;
    blocks->live_bytes += size_bytes;
    return (ed_tree_item){
        .slot = (blocks->tail << blocks->block_log2) + start,
        .sums = {.of = {size_bytes, blocks->tail_counts.breaks - before.breaks,
                     blocks->tail_counts.points - before.points,
                     blocks->tail_counts.units - before.units}},
    };
}

void ed_blocks_drop(ed_blocks *blocks, const ed_tree_item *piece, uint64_t age) {
    const uint32_t index = piece->slot >> blocks->block_log2;
    const uint32_t size_bytes = piece->sums.of[ED_SUM_BYTES];
    ed_block *block = &blocks->blocks[index];
    ED_ASSERT(index < blocks->count_total);
    ED_ASSERT(block->live_bytes >= size_bytes);
    ED_ASSERT(blocks->live_bytes >= size_bytes);
    block->live_bytes -= size_bytes;
    blocks->live_bytes -= size_bytes;
    if (block->state == ED_BLOCK_LEAVING) {
        ED_ASSERT(blocks->leaving_bytes >= size_bytes);
        blocks->leaving_bytes -= size_bytes;
        return;
    }
    ED_ASSERT(block->state == ED_BLOCK_USED);
    if (block->live_bytes == 0 && index != blocks->tail) block_wait(blocks, index, age);
}

bool ed_blocks_collect(ed_blocks *blocks, uint64_t age_oldest, uint32_t steps) {
    ED_ASSERT(steps > 0);
    bool changed = false;
    for (uint32_t step = 0; step < steps && blocks->waiting_first != ED_BLOCK_NONE; step += 1) {
        const uint32_t index = blocks->waiting_first;
        ed_block *block = &blocks->blocks[index];
        ED_ASSERT(block->state == ED_BLOCK_WAITING);
        // A snapshot of that age, or an older one, may be reading it.
        if (age_oldest <= block->age) break;
        blocks->waiting_first = block->next;
        blocks->waiting_bytes -= block->written_bytes;
        blocks->written_bytes -= block->written_bytes;
        blocks->freed_bytes += block->written_bytes;
        *block = (ed_block){.state = ED_BLOCK_FREE, .next = blocks->free_first};
        blocks->free_first = index;
        blocks->count_free += 1;
        ed_memory_forbid(blocks->places[index].text, 1ULL << blocks->block_log2);
        changed = true;
    }
    return changed;
}

void ed_blocks_leave(ed_blocks *blocks, uint32_t index) {
    ed_block *block = &blocks->blocks[index];
    ED_ASSERT(block->state == ED_BLOCK_USED);
    ED_ASSERT(index != blocks->tail);
    block->state = ED_BLOCK_LEAVING;
    blocks->leaving_bytes += block->live_bytes;
    blocks->count_leaving += 1;
}

void ed_blocks_leave_end(ed_blocks *blocks, uint64_t age) {
    ED_ASSERT(blocks->leaving_bytes == 0);
    for (uint32_t index = 0; index < blocks->count_total; index += 1) {
        if (blocks->blocks[index].state != ED_BLOCK_LEAVING) continue;
        block_wait(blocks, index, age);
        blocks->count_leaving -= 1;
    }
    ED_ASSERT(blocks->count_leaving == 0);
}

bool ed_blocks_is_leaving(const ed_blocks *blocks, uint32_t address) {
    const uint32_t index = address >> blocks->block_log2;
    ED_ASSERT(index < blocks->count_total);
    ED_ASSERT(blocks->blocks[index].live_bytes > 0);
    return blocks->blocks[index].state == ED_BLOCK_LEAVING;
}

uint64_t ed_blocks_garbage(const ed_blocks *blocks) {
    ED_ASSERT(blocks->written_bytes >= blocks->live_bytes);
    ED_ASSERT(blocks->written_bytes - blocks->live_bytes >= blocks->waiting_bytes);
    return blocks->written_bytes - blocks->live_bytes - blocks->waiting_bytes;
}

const uint8_t *ed_block_letters(const ed_block_places *places, uint32_t address) {
    ED_ASSERT(places->of != NULL);
    ED_ASSERT(places->block_log2 <= ED_BLOCK_LOG2_MAX);
    const uint32_t inside_mask = (1U << places->block_log2) - 1U;
    return &places->of[address >> places->block_log2].text[address & inside_mask];
}

// The sums of a block before one of its bytes.
static ed_tree_sums block_sums_before(const ed_block_place *place, uint32_t at) {
    ED_ASSERT(at < 1U << ED_BLOCK_LOG2_MAX);
    const ed_block_mark *mark = &place->marks[at / ED_BLOCK_MARK_BYTES];
    const uint32_t rest_bytes = at % ED_BLOCK_MARK_BYTES;
    const ed_utf8_counts rest = ed_utf8_count(&place->text[at - rest_bytes], rest_bytes);
    ED_ASSERT(rest.points <= rest_bytes);
    return (ed_tree_sums){
        .of = {at, mark->breaks + rest.breaks, mark->points + rest.points,
            mark->units + rest.units},
    };
}

ed_tree_sums ed_block_sums(const ed_block_places *places, uint32_t address, uint32_t size_bytes) {
    const uint32_t at = address & ((1U << places->block_log2) - 1U);
    ED_ASSERT(at + size_bytes < 1U << places->block_log2);
    const ed_block_place *place = &places->of[address >> places->block_log2];
    ED_ASSERT(place->text != NULL);
    if (size_bytes <= ED_BLOCK_MARK_BYTES) {
        const ed_utf8_counts counts = ed_utf8_count(&place->text[at], size_bytes);
        return (ed_tree_sums){.of = {size_bytes, counts.breaks, counts.points, counts.units}};
    }
    const ed_tree_sums before = block_sums_before(place, at);
    const ed_tree_sums after = block_sums_before(place, at + size_bytes);
    return ed_tree_sums_subtract(&after, &before);
}

static uint32_t mark_sum(const ed_block_mark *mark, uint32_t sum) {
    ED_ASSERT(sum >= ED_SUM_BREAKS);
    ED_ASSERT(sum <= ED_SUM_UNITS);
    if (sum == ED_SUM_BREAKS) return mark->breaks;
    return sum == ED_SUM_POINTS ? mark->points : mark->units;
}

static uint32_t counts_sum(const ed_utf8_counts *counts, uint32_t sum) {
    ED_ASSERT(sum >= ED_SUM_BREAKS);
    ED_ASSERT(sum <= ED_SUM_UNITS);
    if (sum == ED_SUM_BREAKS) return counts->breaks;
    return sum == ED_SUM_POINTS ? counts->points : counts->units;
}

// The last mark between two places with less than `goal` before it, or the first place.
static uint32_t block_mark_before(
    const ed_block_place *place, uint32_t start, uint32_t end, uint32_t sum, uint32_t goal) {
    ED_ASSERT(start <= end);
    ED_ASSERT(goal > 0);
    uint32_t low = start / ED_BLOCK_MARK_BYTES;
    uint32_t high = end / ED_BLOCK_MARK_BYTES;
    while (low < high) {
        const uint32_t middle = low + ((high - low + 1U) / 2U);
        if (mark_sum(&place->marks[middle], sum) < goal) {
            low = middle;
        } else {
            high = middle - 1U;
        }
    }
    const uint32_t at = low * ED_BLOCK_MARK_BYTES;
    return at > start ? at : start;
}

uint32_t ed_block_locate(
    const ed_block_places *places, const ed_tree_item *piece, uint32_t sum, uint32_t goal) {
    ED_ASSERT(goal <= piece->sums.of[sum]);
    ED_ASSERT(sum != ED_SUM_BYTES);
    if (goal == 0) return 0;
    const ed_block_place *place = &places->of[piece->slot >> places->block_log2];
    const uint32_t start = piece->slot & ((1U << places->block_log2) - 1U);
    const uint32_t end = start + piece->sums.of[ED_SUM_BYTES];
    const uint32_t target = goal + block_sums_before(place, start).of[sum];
    uint32_t at = block_mark_before(place, start, end, sum, target);
    uint32_t reached = block_sums_before(place, at).of[sum];
    while (end - at > LOCATE_STEP_BYTES) {
        const ed_utf8_counts part = ed_utf8_count(&place->text[at], LOCATE_STEP_BYTES);
        if (reached + counts_sum(&part, sum) >= target) break;
        reached += counts_sum(&part, sum);
        at += LOCATE_STEP_BYTES;
    }
    // One letter at a time. A place can be between two marks, and then it starts inside of one.
    while (at < end && ed_utf8_is_tail(place->text[at])) at += 1;
    while (at < end) {
        const uint32_t letter_bytes = ed_utf8_letter_bytes(&place->text[at], end - at);
        ED_ASSERT(letter_bytes > 0);
        const ed_utf8_counts letter = ed_utf8_count(&place->text[at], letter_bytes);
        if (reached + counts_sum(&letter, sum) > target) break;
        reached += counts_sum(&letter, sum);
        at += letter_bytes;
        if (sum == ED_SUM_BREAKS && reached == target) break;
    }
    return at - start;
}
