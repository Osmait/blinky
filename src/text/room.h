// Makes sure that a command has everything that it needs before it changes anything.
#pragma once

#include "base/result.h"
#include "text/document.h"

#include <stdbool.h>
#include <stdint.h>

/// What a command will do, to know what it needs at most.
typedef struct blk_room {
    uint32_t text_bytes; // New.
    uint32_t changes;    // Of the text.
    // With undo and redo, the changes are these records of the history.
    bool is_history;
    uint32_t record_first;
    // It may forget old undo to have them. Undo and redo always may: to refuse them would be worse.
    bool forgets;
} blk_room;

typedef struct blk_answer {
    uint64_t missing_bytes;     // With BLK_LIMIT_REACHED: how much to reserve.
    uint32_t forgotten_records; // Of undo, the oldest ones. Undo and redo may forget redo too.
    uint32_t tag;               // With undo and redo: the one that the app gave to that edit.
    bool is_almost_full;        // Above 75%: better to reserve now than in the middle of a key.
} blk_answer;

/// The little work that every command does for the memory.
void blk_room_tidy(blk_document *document, uint32_t steps);

/// BLK_OK if there is room. If not, why: nothing that a person sees has changed.
blk_result blk_room_make(blk_document *document, const blk_room *room, blk_answer *answer);

/// Forgets the oldest undo until there is a place for so many new records. There is no redo.
void blk_room_make_records(blk_document *document, uint32_t count, blk_answer *answer);

/// Whether the text and its undo take more than 75% of their limit.
bool blk_room_is_almost_full(const blk_document *document);
