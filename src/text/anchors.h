// Places that follow the text: each one moves with every edit, undo and redo. They belong to the
// document, and `docs/budgets/anchors.md` says where they go.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "text/change.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct ed_document ed_document;

/// Where an anchor stays when something is inserted just there.
typedef enum ed_side {
    ED_SIDE_BEFORE,
    ED_SIDE_AFTER,
} ed_side;

/// Two numbers that the app keeps. Using one that was removed stops the program.
typedef struct ed_anchor {
    uint32_t index;
    uint32_t age;
} ed_anchor;

typedef struct ed_anchor_slot {
    uint32_t byte; // If it is free, the next free one.
    uint32_t age;  // Odd if it is in use.
    uint16_t side;
    bool is_inside; // Only during an edit: `byte` is how many units of UTF-16 from its start.
} ed_anchor_slot;

typedef struct ed_anchors {
    ed_anchor_slot *slots;
    uint32_t count_max;
    uint32_t count_top; // From this one on, nobody has used them.
    uint32_t count_used;
    uint32_t free_first;
} ed_anchors;

ed_anchors ed_anchors_create(ed_arena *arena, uint32_t count_max);

/// ED_INVALID if there is no such place, and ED_LIMIT_REACHED if there are already `anchors_max`.
ed_result ed_anchor_add(ed_document *document, uint64_t byte, ed_side side, ed_anchor *added);
void ed_anchor_remove(ed_document *document, ed_anchor anchor);

/// Always a place of the text as it is now.
ed_byte ed_anchor_place(const ed_document *document, ed_anchor anchor);

/// One change of the text. `leave` goes before it, while the old text can be read, and `follow`
/// after it. With `moves_all`, the ones that touch it go to the end of the new text.
void ed_anchors_leave(ed_document *document, const ed_change *change, bool moves_all);
void ed_anchors_follow(ed_document *document, const ed_change *change);
