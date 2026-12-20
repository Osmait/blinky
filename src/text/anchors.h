// Places that follow the text: each one moves with every edit, undo and redo. They belong to the
// document, and `docs/budgets/anchors.md` says where they go.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "text/change.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct blk_document blk_document;

/// Where an anchor stays when something is inserted just there.
typedef enum blk_side {
    BLK_SIDE_BEFORE,
    BLK_SIDE_AFTER,
} blk_side;

/// Two numbers that the app keeps. Using one that was removed stops the program.
typedef struct blk_anchor {
    uint32_t index;
    uint32_t age;
} blk_anchor;

typedef struct blk_anchor_slot {
    uint32_t byte; // If it is free, the next free one.
    uint32_t age;  // Odd if it is in use.
    uint16_t side;
    bool is_inside; // Only during an edit: `byte` is how many units of UTF-16 from its start.
} blk_anchor_slot;

typedef struct blk_anchors {
    blk_anchor_slot *slots;
    uint32_t count_max;
    uint32_t count_top; // From this one on, nobody has used them.
    uint32_t count_used;
    uint32_t free_first;
} blk_anchors;

blk_anchors blk_anchors_create(blk_arena *arena, uint32_t count_max);

/// BLK_INVALID if there is no such place, and BLK_LIMIT_REACHED if there are already `anchors_max`.
blk_result blk_anchor_add(blk_document *document, uint64_t byte, blk_side side, blk_anchor *added);
void blk_anchor_remove(blk_document *document, blk_anchor anchor);

/// Always a place of the text as it is now.
blk_byte blk_anchor_place(const blk_document *document, blk_anchor anchor);

/// One change of the text. `leave` goes before it, while the old text can be read, and `follow`
/// after it. With `moves_all`, the ones that touch it go to the end of the new text.
void blk_anchors_leave(blk_document *document, const blk_change *change, bool moves_all);
void blk_anchors_follow(blk_document *document, const blk_change *change);
