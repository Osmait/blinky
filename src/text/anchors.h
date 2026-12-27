// Places that follow the text: each one moves with every edit, undo and redo. They belong to the
// document, and `docs/budgets/anchors.md` says where they go.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "text/change.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_document bk_document;

/// Where an anchor stays when something is inserted just there.
typedef enum bk_side {
    BK_SIDE_BEFORE,
    BK_SIDE_AFTER,
} bk_side;

/// Two numbers that the app keeps. Using one that was removed stops the program.
typedef struct bk_anchor {
    uint32_t index;
    uint32_t age;
} bk_anchor;

/// Of a free slot, only the age can be read. AddressSanitizer reports `byte`, and `side` when no
/// slot starts in the same 8 bytes.
typedef struct bk_anchor_slot {
    uint32_t age;  // Odd if it is in use.
    uint32_t byte; // Without the shift of its block. If it is free, the next free one.
    uint8_t side;
    uint8_t side_of_others; // For what other people write: `text/author.h`.
    bool is_inside; // Only during an edit: `byte` is how many units of UTF-16 from its start.
} bk_anchor_slot;

/// How many slots go together.
#define BK_ANCHORS_BLOCK 64U

/// How many blocks go together.
#define BK_ANCHORS_GROUP 64U

/// The slots that are next to each other move as one when a change is before all of them, and are
/// not looked at when it is after. A place is its byte and the shifts of its block and of its
/// group, which may go around.
typedef struct bk_anchor_block {
    uint32_t low;  // No place is before it, and none after `high`. They may be further than needed.
    uint32_t high; // Both are without the shift of the group.
    uint32_t shift;
    uint32_t count;  // In use.
    bool has_inside; // Only during an edit.
} bk_anchor_block;

/// The same, for the blocks that are next to each other.
typedef struct bk_anchor_group {
    uint32_t low;
    uint32_t high;
    uint32_t shift;
    uint32_t count; // Slots in use.
} bk_anchor_group;

typedef struct bk_anchors {
    bk_anchor_slot *slots;
    bk_anchor_block *blocks;
    bk_anchor_group *groups;
    uint32_t count_max;
    uint32_t count_top; // From this one on, nobody has used them.
    uint32_t count_used;
    uint32_t free_first;
} bk_anchors;

bk_anchors bk_anchors_create(bk_arena *arena, uint32_t count_max);

/// BK_INVALID if there is no such place, and BK_LIMIT_REACHED if there are already `anchors_max`.
bk_result bk_anchor_add(bk_document *document, uint64_t byte, bk_side side, bk_anchor *added);
/// The same with another side for what other people write there: a selection grows with what its
/// person types at its ends, and not with what somebody else does.
bk_result bk_anchor_add_apart(
    bk_document *document, uint64_t byte, bk_side side, bk_side side_of_others, bk_anchor *added);
/// Whether it was added and not removed. For what comes from outside.
bool bk_anchor_is_used(const bk_document *document, bk_anchor anchor);

void bk_anchor_remove(bk_document *document, bk_anchor anchor);

/// Always a place of the text as it is now.
bk_byte bk_anchor_place(const bk_document *document, bk_anchor anchor);

/// A change for one place that it touches.
typedef struct bk_anchor_move {
    const bk_reader *reader; // Of the old text.
    const bk_change *change;
    bool moves_all; // To the end of the new text.
    bool of_others; // For a block of anchors, which side is the good one.
} bk_anchor_move;

/// How many units of UTF-16 after the start of the change a place will be, if it is not before the
/// change nor after it. The rules are in `docs/budgets/anchors.md`.
uint32_t bk_anchor_leave(const bk_anchor_move *move, bk_byte place, bk_side side);

/// The place of the new text with so many units after the start of the change.
bk_byte bk_anchor_follow(const bk_reader *reader, const bk_change *change, uint32_t units);

/// One change of the text. `leave` goes before it, while the old text can be read, and `follow`
/// after it. With `moves_all`, the ones that touch it go to the end of the new text.
void bk_anchors_leave(bk_document *document, const bk_change *change, bool moves_all);
void bk_anchors_follow(bk_document *document, const bk_change *change);
