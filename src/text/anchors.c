#include "text/anchors.h"

#include "base/arena.h"
#include "base/assert.h"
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

static bool slot_is_used(const bk_anchor_slot *slot) {
    BK_ASSERT(slot->side <= BK_SIDE_AFTER);
    return slot->age % 2U == 1U;
}

static bk_anchor_slot *anchor_slot(const bk_document *document, bk_anchor anchor) {
    const bk_anchors *anchors = &document->anchors;
    BK_ASSERT(anchor.index < anchors->count_top);
    bk_anchor_slot *slot = &anchors->slots[anchor.index];
    BK_ASSERT(slot_is_used(slot));
    BK_ASSERT(slot->age == anchor.age);
    return slot;
}

bk_anchors bk_anchors_create(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max < ANCHOR_NONE);
    return (bk_anchors){
        .slots = bk_arena_take(
            arena, (uint64_t)sizeof(bk_anchor_slot) * count_max, alignof(bk_anchor_slot)),
        .count_max = count_max,
        .free_first = ANCHOR_NONE,
    };
}

bk_result bk_anchor_add(bk_document *document, uint64_t byte, bk_side side, bk_anchor *added) {
    bk_anchors *anchors = &document->anchors;
    BK_ASSERT(added != NULL);
    BK_ASSERT(side == BK_SIDE_BEFORE || side == BK_SIDE_AFTER);
    const bk_reader reader = bk_document_reader(document);
    if (!bk_reader_is_place(&reader, byte)) return BK_INVALID;

    uint32_t index = anchors->free_first;
    uint32_t age = 0;
    if (index != ANCHOR_NONE) {
        anchors->free_first = anchors->slots[index].byte;
        age = anchors->slots[index].age;
    } else {
        if (anchors->count_top == anchors->count_max) return BK_LIMIT_REACHED;
        index = anchors->count_top;
        anchors->count_top += 1;
    }
    BK_ASSERT(age % 2U == 0);
    anchors->count_used += 1;
    anchors->slots[index] = (bk_anchor_slot){
        .byte = (uint32_t)byte, .age = age + 1U, .side = (uint16_t)side, .is_inside = false};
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
    slot->age += 1; // After 2^31 uses it starts again, so an index that old could seem good.
    slot->byte = anchors->free_first;
    anchors->free_first = anchor.index;
}

bk_byte bk_anchor_place(const bk_document *document, bk_anchor anchor) {
    const bk_anchor_slot *slot = anchor_slot(document, anchor);
    BK_ASSERT(!slot->is_inside);
    return (bk_byte){slot->byte};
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

void bk_anchors_leave(bk_document *document, const bk_change *change, bool moves_all) {
    const bk_anchors *anchors = &document->anchors;
    const uint32_t start = change->start.of[BK_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[BK_SUM_BYTES];
    BK_ASSERT(start <= end_old);
    BK_ASSERT(anchors->count_used <= anchors->count_top);
    if (anchors->count_used == 0) return;
    const bk_reader reader = bk_document_reader(document);
    const bk_anchor_move move = {.reader = &reader, .change = change, .moves_all = moves_all};
    for (uint32_t index = 0; index < anchors->count_top; index += 1) {
        bk_anchor_slot *slot = &anchors->slots[index];
        if (slot->byte < start || slot->byte > end_old || !slot_is_used(slot)) continue;
        slot->byte = bk_anchor_leave(&move, (bk_byte){slot->byte}, (bk_side)slot->side);
        slot->is_inside = true;
    }
}

void bk_anchors_follow(bk_document *document, const bk_change *change) {
    const bk_anchors *anchors = &document->anchors;
    const uint32_t end_old = change->end_old.of[BK_SUM_BYTES];
    const uint32_t end_new = change->end_new.of[BK_SUM_BYTES];
    BK_ASSERT(change->start.of[BK_SUM_BYTES] <= end_new);
    BK_ASSERT(anchors->count_top <= anchors->count_max);
    if (anchors->count_used == 0) return;
    const bk_reader reader = bk_document_reader(document);
    for (uint32_t index = 0; index < anchors->count_top; index += 1) {
        bk_anchor_slot *slot = &anchors->slots[index];
        if (!slot_is_used(slot)) continue;
        if (slot->is_inside) {
            slot->is_inside = false;
            slot->byte = bk_anchor_follow(&reader, change, slot->byte).at;
        } else if (slot->byte > end_old) {
            slot->byte = slot->byte - end_old + end_new;
        }
    }
}
