#include "text/anchors.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ANCHOR_NONE UINT32_MAX
#define GROUP_SLOTS (BK_ANCHORS_BLOCK * BK_ANCHORS_GROUP)
#define SLOT_BYTES sizeof(bk_anchor_slot)
#define SLOT_AGE_BYTES offsetof(bk_anchor_slot, byte)
_Static_assert(SLOT_AGE_BYTES == sizeof(uint32_t), "a free slot only has its age");

static bool slot_is_used(const bk_anchor_slot *slot) {
    const bool is_used = slot->age % 2U == 1U;
    BK_ASSERT(!is_used || slot->side <= BK_SIDE_AFTER);
    return is_used;
}

static bk_anchor_slot *anchor_slot(const bk_document *document, bk_anchor anchor) {
    const bk_anchors *anchors = &document->anchors;
    BK_ASSERT(anchor.index < anchors->count_top);
    bk_anchor_slot *slot = &anchors->slots[anchor.index];
    BK_ASSERT(slot_is_used(slot));
    BK_ASSERT(slot->age == anchor.age);
    return slot;
}

static bk_anchor_block *anchor_block(const bk_anchors *anchors, uint32_t slot) {
    BK_ASSERT(slot < anchors->count_top);
    BK_ASSERT(anchors->blocks != NULL);
    return &anchors->blocks[slot / BK_ANCHORS_BLOCK];
}

static bk_anchor_group *anchor_group(const bk_anchors *anchors, uint32_t block) {
    BK_ASSERT(block <= (anchors->count_top - 1U) / BK_ANCHORS_BLOCK);
    BK_ASSERT(anchors->groups != NULL);
    return &anchors->groups[block / BK_ANCHORS_GROUP];
}

// One more place in a block and in its group. What is empty has no range nor shift.
static void block_add(bk_anchor_group *group, bk_anchor_block *block, uint32_t byte) {
    BK_ASSERT(block->count < BK_ANCHORS_BLOCK);
    BK_ASSERT(!block->has_inside);
    if (group->count == 0) *group = (bk_anchor_group){.low = byte, .high = byte};
    if (byte < group->low) group->low = byte;
    if (byte > group->high) group->high = byte;
    group->count += 1U;
    const uint32_t mine = byte - group->shift;
    if (block->count == 0) *block = (bk_anchor_block){.low = mine, .high = mine};
    if (byte < block->low + group->shift) block->low = mine;
    if (byte > block->high + group->shift) block->high = mine;
    block->count += 1U;
}

bk_anchors bk_anchors_create(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max < ANCHOR_NONE);
    const uint32_t blocks = ((count_max - 1U) / BK_ANCHORS_BLOCK) + 1U;
    const uint32_t groups = ((blocks - 1U) / BK_ANCHORS_GROUP) + 1U;
    const uint64_t slots_bytes = (uint64_t)SLOT_BYTES * count_max;
    bk_anchor_slot *slots = bk_arena_take(arena, slots_bytes, alignof(bk_anchor_slot));
    if (!bk_arena_is_measuring(arena)) bk_memory_forbid(slots, slots_bytes);
    return (bk_anchors){
        .slots = slots,
        .blocks = bk_arena_take(
            arena, (uint64_t)sizeof(bk_anchor_block) * blocks, alignof(bk_anchor_block)),
        .groups = bk_arena_take(
            arena, (uint64_t)sizeof(bk_anchor_group) * groups, alignof(bk_anchor_group)),
        .count_max = count_max,
        .free_first = ANCHOR_NONE,
    };
}

bk_result bk_anchor_add(bk_document *document, uint64_t byte, bk_side side, bk_anchor *added) {
    BK_ASSERT(added != NULL);
    BK_ASSERT(side == BK_SIDE_BEFORE || side == BK_SIDE_AFTER);
    return bk_anchor_add_apart(document, byte, side, side, added);
}

bk_result bk_anchor_add_apart(
    bk_document *document, uint64_t byte, bk_side side, bk_side side_of_others, bk_anchor *added) {
    bk_anchors *anchors = &document->anchors;
    BK_ASSERT(added != NULL);
    BK_ASSERT(side == BK_SIDE_BEFORE || side == BK_SIDE_AFTER);
    const bk_reader reader = bk_document_reader(document);
    if (!bk_reader_is_place(&reader, byte)) return BK_INVALID;

    uint32_t index = anchors->free_first;
    uint32_t age = 0;
    if (index != ANCHOR_NONE) {
        bk_memory_allow(&anchors->slots[index], SLOT_BYTES);
        anchors->free_first = anchors->slots[index].byte;
        age = anchors->slots[index].age;
    } else {
        if (anchors->count_top == anchors->count_max) return BK_LIMIT_REACHED;
        index = anchors->count_top;
        anchors->count_top += 1;
        bk_memory_allow(&anchors->slots[index], SLOT_BYTES);
        // The memory of a block and of a group is new with its first slot.
        const uint32_t block = index / BK_ANCHORS_BLOCK;
        if (index % BK_ANCHORS_BLOCK == 0) {
            anchors->blocks[block] = (bk_anchor_block){.count = 0};
            if (block % BK_ANCHORS_GROUP == 0) {
                anchors->groups[block / BK_ANCHORS_GROUP] = (bk_anchor_group){.count = 0};
            }
        }
    }
    BK_ASSERT(age % 2U == 0);
    bk_memory_undefined(&anchors->slots[index], SLOT_BYTES);
    anchors->count_used += 1;
    bk_anchor_block *block = anchor_block(anchors, index);
    bk_anchor_group *group = anchor_group(anchors, index / BK_ANCHORS_BLOCK);
    block_add(group, block, (uint32_t)byte);
    anchors->slots[index] = (bk_anchor_slot){.byte = (uint32_t)byte - group->shift - block->shift,
        .age = age + 1U,
        .side = (uint8_t)side,
        .side_of_others = (uint8_t)side_of_others,
        .is_inside = false};
    *added = (bk_anchor){.index = index, .age = age + 1U};
    return BK_OK;
}

bool bk_anchor_is_used(const bk_document *document, bk_anchor anchor) {
    const bk_anchors *anchors = &document->anchors;
    BK_ASSERT(anchors->count_top <= anchors->count_max);
    if (anchor.index >= anchors->count_top) return false;
    const bk_anchor_slot *slot = &anchors->slots[anchor.index];
    BK_ASSERT(anchors->count_used <= anchors->count_top);
    return slot_is_used(slot) && slot->age == anchor.age;
}

void bk_anchor_remove(bk_document *document, bk_anchor anchor) {
    bk_anchors *anchors = &document->anchors;
    bk_anchor_slot *slot = anchor_slot(document, anchor);
    BK_ASSERT(anchors->count_used > 0);
    anchors->count_used -= 1;
    bk_anchor_block *block = anchor_block(anchors, anchor.index);
    bk_anchor_group *group = anchor_group(anchors, anchor.index / BK_ANCHORS_BLOCK);
    BK_ASSERT(block->count > 0);
    BK_ASSERT(group->count >= block->count);
    block->count -= 1U;
    group->count -= 1U;
    slot->age += 1; // After 2^31 uses it starts again, so an index that old could seem good.
    slot->byte = anchors->free_first;
    anchors->free_first = anchor.index;
    bk_memory_forbid(&slot->byte, SLOT_BYTES - SLOT_AGE_BYTES);
}

bk_byte bk_anchor_place(const bk_document *document, bk_anchor anchor) {
    const bk_anchor_slot *slot = anchor_slot(document, anchor);
    BK_ASSERT(!slot->is_inside);
    const bk_anchors *anchors = &document->anchors;
    const uint32_t shift = anchor_group(anchors, anchor.index / BK_ANCHORS_BLOCK)->shift;
    return (bk_byte){slot->byte + anchor_block(anchors, anchor.index)->shift + shift};
}

uint32_t bk_anchor_leave(const bk_anchor_move *move, bk_byte place, bk_side side) {
    const bk_change *change = move->change;
    const uint32_t start = change->start.of[BK_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[BK_SUM_BYTES];
    BK_ASSERT(place.at >= start);
    BK_ASSERT(place.at <= end_old);
    const uint32_t units = change->end_new.of[BK_SUM_UNITS] - change->start.of[BK_SUM_UNITS];
    if (move->moves_all) return units;
    if (place.at == start) {
        const bool stays = end_old > start || side == BK_SIDE_BEFORE;
        return stays ? 0 : units;
    }
    if (place.at == end_old && side == BK_SIDE_AFTER) return units;
    // Inside of what is removed, or at its end, it keeps how far from the start it was.
    const bk_tree_sums sums = bk_reader_place(move->reader, place);
    const uint32_t inside = sums.of[BK_SUM_UNITS] - change->start.of[BK_SUM_UNITS];
    BK_ASSERT(inside > 0);
    return inside < units ? inside : units;
}

bk_byte bk_anchor_follow(const bk_reader *reader, const bk_change *change, uint32_t units) {
    const bk_unit unit = {change->start.of[BK_SUM_UNITS] + units};
    BK_ASSERT(unit.at <= change->end_new.of[BK_SUM_UNITS]);
    BK_ASSERT(change->start.of[BK_SUM_BYTES] <= change->end_new.of[BK_SUM_BYTES]);
    // Most of them go to one of both ends, and those are known.
    if (units == 0) return (bk_byte){change->start.of[BK_SUM_BYTES]};
    if (unit.at == change->end_new.of[BK_SUM_UNITS]) {
        return (bk_byte){change->end_new.of[BK_SUM_BYTES]};
    }
    return (bk_byte){bk_unit_find(reader, unit).of[BK_SUM_BYTES]};
}

// The slots of a block, which may be the last one.
static uint32_t block_slots(const bk_anchors *anchors, uint32_t block) {
    const uint32_t before = block * BK_ANCHORS_BLOCK;
    BK_ASSERT(before < anchors->count_top);
    const uint32_t left = anchors->count_top - before;
    return left < BK_ANCHORS_BLOCK ? left : BK_ANCHORS_BLOCK;
}

// Where the blocks of a group end.
static uint32_t group_end(const bk_anchors *anchors, uint32_t group) {
    const uint32_t blocks = ((anchors->count_top - 1U) / BK_ANCHORS_BLOCK) + 1U;
    const uint32_t end = (group + 1U) * BK_ANCHORS_GROUP;
    BK_ASSERT(anchors->count_top > 0);
    BK_ASSERT(group * BK_ANCHORS_GROUP < blocks);
    return end < blocks ? end : blocks;
}

// A block as it is in the text, with the shift of its group.
static bk_anchor_block block_there(const bk_anchor_block *block, uint32_t shift) {
    bk_anchor_block there = *block;
    there.low += shift;
    there.high += shift;
    there.shift += shift;
    BK_ASSERT(there.count > 0);
    BK_ASSERT(there.low <= there.high);
    return there;
}

// Whether all the slots of a block are in one place that the change takes to its start, whatever
// their sides are. After undoing many edits of a line they are, and nobody has to walk them again.
static bool block_moves_whole(const bk_anchor_block *there, const bk_change *change) {
    const uint32_t start = change->start.of[BK_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[BK_SUM_BYTES];
    BK_ASSERT(there->count > 0);
    BK_ASSERT(there->low <= end_old);
    if (there->low != there->high || change->end_new.of[BK_SUM_BYTES] != start) return false;
    return there->low >= start;
}

static void block_leave(
    const bk_anchors *anchors, uint32_t index, uint32_t shift, const bk_anchor_move *move) {
    const uint32_t start = move->change->start.of[BK_SUM_BYTES];
    const uint32_t end_old = move->change->end_old.of[BK_SUM_BYTES];
    bk_anchor_block *block = &anchors->blocks[index];
    BK_ASSERT(!block->has_inside);
    BK_ASSERT(start <= end_old);
    const uint32_t count = block_slots(anchors, index);
    for (uint32_t at = 0; at < count; at += 1) {
        bk_anchor_slot *slot = &anchors->slots[(index * BK_ANCHORS_BLOCK) + at];
        if (!slot_is_used(slot)) continue;
        const uint32_t place = slot->byte + block->shift + shift;
        if (place < start || place > end_old) continue;
        const uint8_t side = move->of_others ? slot->side_of_others : slot->side;
        slot->byte = bk_anchor_leave(move, (bk_byte){place}, (bk_side)side);
        slot->is_inside = true;
        block->has_inside = true;
    }
}

// Whoever walks a block leaves its range as short as it can be. `there` is the block in the text,
// before and after.
static void block_follow(const bk_anchors *anchors, uint32_t index, bk_anchor_block *there,
    const bk_reader *reader, const bk_change *change) {
    const uint32_t end_old = change->end_old.of[BK_SUM_BYTES];
    const uint32_t end_new = change->end_new.of[BK_SUM_BYTES];
    BK_ASSERT(there->count > 0);
    uint32_t low = UINT32_MAX;
    uint32_t high = 0;
    const uint32_t count = block_slots(anchors, index);
    for (uint32_t at = 0; at < count; at += 1) {
        bk_anchor_slot *slot = &anchors->slots[(index * BK_ANCHORS_BLOCK) + at];
        if (!slot_is_used(slot)) continue;
        uint32_t place = slot->byte + there->shift;
        if (slot->is_inside) {
            slot->is_inside = false;
            place = bk_anchor_follow(reader, change, slot->byte).at;
        } else if (place > end_old) {
            place = place - end_old + end_new;
        }
        slot->byte = place - there->shift;
        if (place < low) low = place;
        if (place > high) high = place;
    }
    BK_ASSERT(low <= high);
    there->low = low;
    there->high = high;
    there->has_inside = false;
}

static void group_leave(const bk_anchors *anchors, uint32_t index, const bk_anchor_move *move) {
    const uint32_t shift = anchors->groups[index].shift;
    const uint32_t end = group_end(anchors, index);
    BK_ASSERT(anchors->groups[index].count > 0);
    for (uint32_t at = index * BK_ANCHORS_GROUP; at < end; at += 1) {
        if (anchors->blocks[at].count == 0) continue;
        const bk_anchor_block there = block_there(&anchors->blocks[at], shift);
        if (there.high < move->change->start.of[BK_SUM_BYTES]) continue;
        if (there.low > move->change->end_old.of[BK_SUM_BYTES]) continue;
        if (!block_moves_whole(&there, move->change)) block_leave(anchors, at, shift, move);
    }
}

// The new range of a group is the one of its blocks.
static void group_follow(
    const bk_anchors *anchors, uint32_t index, const bk_reader *reader, const bk_change *change) {
    const uint32_t start = change->start.of[BK_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[BK_SUM_BYTES];
    const uint32_t end_new = change->end_new.of[BK_SUM_BYTES];
    bk_anchor_group *group = &anchors->groups[index];
    const uint32_t end = group_end(anchors, index);
    group->low = UINT32_MAX;
    group->high = 0;
    for (uint32_t at = index * BK_ANCHORS_GROUP; at < end; at += 1) {
        if (anchors->blocks[at].count == 0) continue;
        bk_anchor_block there = block_there(&anchors->blocks[at], group->shift);
        if (there.low > end_old) {
            BK_ASSERT(!there.has_inside);
            BK_ASSERT(there.high - end_old <= UINT32_MAX - end_new);
            there.low = there.low - end_old + end_new;
            there.high = there.high - end_old + end_new;
            there.shift += end_new - end_old;
        } else if (block_moves_whole(&there, change)) {
            BK_ASSERT(!there.has_inside);
            there.shift += start - there.low;
            there.low = start;
            there.high = start;
        } else if (there.has_inside || there.high > end_old) {
            block_follow(anchors, at, &there, reader, change);
        } else if (there.high > start) {
            // The last ones were removed, and now the text where they were. No range is longer than
            // the text, or it would go around with a long insertion before it.
            there.high = start;
        }
        if (there.low < group->low) group->low = there.low;
        if (there.high > group->high) group->high = there.high;
        there.low -= group->shift;
        there.high -= group->shift;
        there.shift -= group->shift;
        anchors->blocks[at] = there;
    }
    BK_ASSERT(group->low <= group->high);
}

void bk_anchors_leave(bk_document *document, const bk_change *change, bool moves_all) {
    const bk_anchors *anchors = &document->anchors;
    BK_ASSERT(change->start.of[BK_SUM_BYTES] <= change->end_old.of[BK_SUM_BYTES]);
    BK_ASSERT(anchors->count_used <= anchors->count_top);
    if (anchors->count_used == 0) return;
    const bk_reader reader = bk_document_reader(document);
    const bk_anchor_move move = {.reader = &reader,
        .change = change,
        .moves_all = moves_all,
        .of_others = document->authorship.is_of_others};
    const uint32_t groups = ((anchors->count_top - 1U) / GROUP_SLOTS) + 1U;
    for (uint32_t index = 0; index < groups; index += 1) {
        const bk_anchor_group *group = &anchors->groups[index];
        if (group->count == 0 || group->high < change->start.of[BK_SUM_BYTES]) continue;
        if (group->low > change->end_old.of[BK_SUM_BYTES]) continue;
        group_leave(anchors, index, &move);
    }
}

void bk_anchors_follow(bk_document *document, const bk_change *change) {
    const bk_anchors *anchors = &document->anchors;
    const uint32_t start = change->start.of[BK_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[BK_SUM_BYTES];
    const uint32_t end_new = change->end_new.of[BK_SUM_BYTES];
    BK_ASSERT(start <= end_new);
    BK_ASSERT(anchors->count_top <= anchors->count_max);
    if (anchors->count_used == 0) return;
    const bk_reader reader = bk_document_reader(document);
    const uint32_t groups = ((anchors->count_top - 1U) / GROUP_SLOTS) + 1U;
    for (uint32_t index = 0; index < groups; index += 1) {
        bk_anchor_group *group = &anchors->groups[index];
        if (group->count == 0 || group->high < start) continue;
        if (group->low <= end_old) {
            group_follow(anchors, index, &reader, change);
            continue;
        }
        BK_ASSERT(group->high >= group->low);
        BK_ASSERT(group->high - end_old <= UINT32_MAX - end_new);
        group->low = group->low - end_old + end_new;
        group->high = group->high - end_old + end_new;
        group->shift += end_new - end_old;
    }
}
