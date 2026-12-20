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

static bool slot_is_used(const ed_anchor_slot *slot) {
    ED_ASSERT(slot->side <= ED_SIDE_AFTER);
    return slot->age % 2U == 1U;
}

static ed_anchor_slot *anchor_slot(const ed_document *document, ed_anchor anchor) {
    const ed_anchors *anchors = &document->anchors;
    ED_ASSERT(anchor.index < anchors->count_top);
    ed_anchor_slot *slot = &anchors->slots[anchor.index];
    ED_ASSERT(slot_is_used(slot));
    ED_ASSERT(slot->age == anchor.age);
    return slot;
}

ed_anchors ed_anchors_create(ed_arena *arena, uint32_t count_max) {
    ED_ASSERT(count_max > 0);
    ED_ASSERT(count_max < ANCHOR_NONE);
    return (ed_anchors){
        .slots = ed_arena_take(
            arena, (uint64_t)sizeof(ed_anchor_slot) * count_max, alignof(ed_anchor_slot)),
        .count_max = count_max,
        .free_first = ANCHOR_NONE,
    };
}

ed_result ed_anchor_add(ed_document *document, uint64_t byte, ed_side side, ed_anchor *added) {
    ed_anchors *anchors = &document->anchors;
    ED_ASSERT(added != NULL);
    ED_ASSERT(side == ED_SIDE_BEFORE || side == ED_SIDE_AFTER);
    const ed_reader reader = ed_document_reader(document);
    if (!ed_reader_is_place(&reader, byte)) return ED_INVALID;

    uint32_t index = anchors->free_first;
    uint32_t age = 0;
    if (index != ANCHOR_NONE) {
        anchors->free_first = anchors->slots[index].byte;
        age = anchors->slots[index].age;
    } else {
        if (anchors->count_top == anchors->count_max) return ED_LIMIT_REACHED;
        index = anchors->count_top;
        anchors->count_top += 1;
    }
    ED_ASSERT(age % 2U == 0);
    anchors->count_used += 1;
    anchors->slots[index] = (ed_anchor_slot){
        .byte = (uint32_t)byte, .age = age + 1U, .side = (uint16_t)side, .is_inside = false};
    *added = (ed_anchor){.index = index, .age = age + 1U};
    return ED_OK;
}

void ed_anchor_remove(ed_document *document, ed_anchor anchor) {
    ed_anchors *anchors = &document->anchors;
    ed_anchor_slot *slot = anchor_slot(document, anchor);
    ED_ASSERT(anchors->count_used > 0);
    anchors->count_used -= 1;
    slot->age += 1; // After 2^31 uses it starts again, so an index that old could seem good.
    slot->byte = anchors->free_first;
    anchors->free_first = anchor.index;
}

ed_byte ed_anchor_place(const ed_document *document, ed_anchor anchor) {
    const ed_anchor_slot *slot = anchor_slot(document, anchor);
    ED_ASSERT(!slot->is_inside);
    return (ed_byte){slot->byte};
}

// The ones inside of what is removed, or at its end, keep how far from the start they were.
void ed_anchors_leave(ed_document *document, const ed_change *change, bool moves_all) {
    const ed_anchors *anchors = &document->anchors;
    const uint32_t start = change->start.of[ED_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[ED_SUM_BYTES];
    const uint32_t inserted_units = change->end_new.of[ED_SUM_UNITS] -
                                    change->start.of[ED_SUM_UNITS];
    ED_ASSERT(start <= end_old);
    ED_ASSERT(anchors->count_used <= anchors->count_top);
    if (anchors->count_used == 0) return;
    const ed_reader reader = ed_document_reader(document);
    for (uint32_t index = 0; index < anchors->count_top; index += 1) {
        ed_anchor_slot *slot = &anchors->slots[index];
        if (slot->byte < start || slot->byte > end_old || !slot_is_used(slot)) continue;
        uint32_t units = inserted_units;
        if (slot->byte == start) {
            const bool stays = end_old > start || slot->side == ED_SIDE_BEFORE;
            if (stays && !moves_all) units = 0;
        } else if (!moves_all && (slot->byte < end_old || slot->side == ED_SIDE_BEFORE)) {
            const ed_tree_sums place = ed_reader_place(&reader, (ed_byte){slot->byte});
            const uint32_t inside = place.of[ED_SUM_UNITS] - change->start.of[ED_SUM_UNITS];
            if (inside < units) units = inside;
        }
        slot->byte = units;
        slot->is_inside = true;
    }
}

void ed_anchors_follow(ed_document *document, const ed_change *change) {
    const ed_anchors *anchors = &document->anchors;
    const uint32_t end_old = change->end_old.of[ED_SUM_BYTES];
    const uint32_t end_new = change->end_new.of[ED_SUM_BYTES];
    ED_ASSERT(change->start.of[ED_SUM_BYTES] <= end_new);
    ED_ASSERT(anchors->count_top <= anchors->count_max);
    if (anchors->count_used == 0) return;
    const ed_reader reader = ed_document_reader(document);
    for (uint32_t index = 0; index < anchors->count_top; index += 1) {
        ed_anchor_slot *slot = &anchors->slots[index];
        if (!slot_is_used(slot)) continue;
        if (slot->is_inside) {
            slot->is_inside = false;
            const ed_unit unit = {change->start.of[ED_SUM_UNITS] + slot->byte};
            ED_ASSERT(unit.at <= change->end_new.of[ED_SUM_UNITS]);
            // Most of them go to one of both ends, and those are known.
            if (slot->byte == 0) {
                slot->byte = change->start.of[ED_SUM_BYTES];
            } else if (unit.at == change->end_new.of[ED_SUM_UNITS]) {
                slot->byte = end_new;
            } else {
                slot->byte = ed_unit_find(&reader, unit).of[ED_SUM_BYTES];
            }
        } else if (slot->byte > end_old) {
            slot->byte = slot->byte - end_old + end_new;
        }
    }
}
