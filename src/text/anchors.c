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

static bool slot_is_used(const blk_anchor_slot *slot) {
    BLK_ASSERT(slot->side <= BLK_SIDE_AFTER);
    return slot->age % 2U == 1U;
}

static blk_anchor_slot *anchor_slot(const blk_document *document, blk_anchor anchor) {
    const blk_anchors *anchors = &document->anchors;
    BLK_ASSERT(anchor.index < anchors->count_top);
    blk_anchor_slot *slot = &anchors->slots[anchor.index];
    BLK_ASSERT(slot_is_used(slot));
    BLK_ASSERT(slot->age == anchor.age);
    return slot;
}

blk_anchors blk_anchors_create(blk_arena *arena, uint32_t count_max) {
    BLK_ASSERT(count_max > 0);
    BLK_ASSERT(count_max < ANCHOR_NONE);
    return (blk_anchors){
        .slots = blk_arena_take(
            arena, (uint64_t)sizeof(blk_anchor_slot) * count_max, alignof(blk_anchor_slot)),
        .count_max = count_max,
        .free_first = ANCHOR_NONE,
    };
}

blk_result blk_anchor_add(blk_document *document, uint64_t byte, blk_side side, blk_anchor *added) {
    blk_anchors *anchors = &document->anchors;
    BLK_ASSERT(added != NULL);
    BLK_ASSERT(side == BLK_SIDE_BEFORE || side == BLK_SIDE_AFTER);
    const blk_reader reader = blk_document_reader(document);
    if (!blk_reader_is_place(&reader, byte)) return BLK_INVALID;

    uint32_t index = anchors->free_first;
    uint32_t age = 0;
    if (index != ANCHOR_NONE) {
        anchors->free_first = anchors->slots[index].byte;
        age = anchors->slots[index].age;
    } else {
        if (anchors->count_top == anchors->count_max) return BLK_LIMIT_REACHED;
        index = anchors->count_top;
        anchors->count_top += 1;
    }
    BLK_ASSERT(age % 2U == 0);
    anchors->count_used += 1;
    anchors->slots[index] = (blk_anchor_slot){
        .byte = (uint32_t)byte, .age = age + 1U, .side = (uint16_t)side, .is_inside = false};
    *added = (blk_anchor){.index = index, .age = age + 1U};
    return BLK_OK;
}

void blk_anchor_remove(blk_document *document, blk_anchor anchor) {
    blk_anchors *anchors = &document->anchors;
    blk_anchor_slot *slot = anchor_slot(document, anchor);
    BLK_ASSERT(anchors->count_used > 0);
    anchors->count_used -= 1;
    slot->age += 1; // After 2^31 uses it starts again, so an index that old could seem good.
    slot->byte = anchors->free_first;
    anchors->free_first = anchor.index;
}

blk_byte blk_anchor_place(const blk_document *document, blk_anchor anchor) {
    const blk_anchor_slot *slot = anchor_slot(document, anchor);
    BLK_ASSERT(!slot->is_inside);
    return (blk_byte){slot->byte};
}

// The ones inside of what is removed, or at its end, keep how far from the start they were.
void blk_anchors_leave(blk_document *document, const blk_change *change, bool moves_all) {
    const blk_anchors *anchors = &document->anchors;
    const uint32_t start = change->start.of[BLK_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[BLK_SUM_BYTES];
    const uint32_t inserted_units = change->end_new.of[BLK_SUM_UNITS] -
                                    change->start.of[BLK_SUM_UNITS];
    BLK_ASSERT(start <= end_old);
    BLK_ASSERT(anchors->count_used <= anchors->count_top);
    if (anchors->count_used == 0) return;
    const blk_reader reader = blk_document_reader(document);
    for (uint32_t index = 0; index < anchors->count_top; index += 1) {
        blk_anchor_slot *slot = &anchors->slots[index];
        if (slot->byte < start || slot->byte > end_old || !slot_is_used(slot)) continue;
        uint32_t units = inserted_units;
        if (slot->byte == start) {
            const bool stays = end_old > start || slot->side == BLK_SIDE_BEFORE;
            if (stays && !moves_all) units = 0;
        } else if (!moves_all && (slot->byte < end_old || slot->side == BLK_SIDE_BEFORE)) {
            const blk_tree_sums place = blk_reader_place(&reader, (blk_byte){slot->byte});
            const uint32_t inside = place.of[BLK_SUM_UNITS] - change->start.of[BLK_SUM_UNITS];
            if (inside < units) units = inside;
        }
        slot->byte = units;
        slot->is_inside = true;
    }
}

void blk_anchors_follow(blk_document *document, const blk_change *change) {
    const blk_anchors *anchors = &document->anchors;
    const uint32_t end_old = change->end_old.of[BLK_SUM_BYTES];
    const uint32_t end_new = change->end_new.of[BLK_SUM_BYTES];
    BLK_ASSERT(change->start.of[BLK_SUM_BYTES] <= end_new);
    BLK_ASSERT(anchors->count_top <= anchors->count_max);
    if (anchors->count_used == 0) return;
    const blk_reader reader = blk_document_reader(document);
    for (uint32_t index = 0; index < anchors->count_top; index += 1) {
        blk_anchor_slot *slot = &anchors->slots[index];
        if (!slot_is_used(slot)) continue;
        if (slot->is_inside) {
            slot->is_inside = false;
            const blk_unit unit = {change->start.of[BLK_SUM_UNITS] + slot->byte};
            BLK_ASSERT(unit.at <= change->end_new.of[BLK_SUM_UNITS]);
            // Most of them go to one of both ends, and those are known.
            if (slot->byte == 0) {
                slot->byte = change->start.of[BLK_SUM_BYTES];
            } else if (unit.at == change->end_new.of[BLK_SUM_UNITS]) {
                slot->byte = end_new;
            } else {
                slot->byte = blk_unit_find(&reader, unit).of[BLK_SUM_BYTES];
            }
        } else if (slot->byte > end_old) {
            slot->byte = slot->byte - end_old + end_new;
        }
    }
}
