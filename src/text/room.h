// Makes sure that a command has everything that it needs before it changes anything.
#pragma once

#include "base/result.h"
#include "text/document.h"

#include <stdbool.h>
#include <stdint.h>

/// What a command will do, to know what it needs at most.
typedef struct ed_room {
    uint32_t text_bytes; // New.
    uint32_t changes;    // Of the text.
    // With undo and redo, the changes are these records of the history.
    bool is_history;
    uint32_t record_first;
    // It may forget old undo to have them. Undo and redo always may: to refuse them would be worse.
    bool forgets;
} ed_room;

typedef struct ed_answer {
    uint64_t missing_bytes;     // With ED_LIMIT_REACHED: how much to reserve.
    uint32_t forgotten_records; // Of undo, the oldest ones. Undo and redo may forget redo too.
    uint32_t tag;               // With undo and redo: the one that the app gave to that edit.
    bool is_almost_full;        // Above 75%: better to reserve now than in the middle of a key.
} ed_answer;

/// The little work that every command does for the memory.
void ed_room_tidy(ed_document *document, uint32_t steps);

/// ED_OK if there is room. If not, why: nothing that a person sees has changed.
ed_result ed_room_make(ed_document *document, const ed_room *room, ed_answer *answer);

/// Forgets the oldest undo until there is a place for so many new records. There is no redo.
void ed_room_make_records(ed_document *document, uint32_t count, ed_answer *answer);

/// Whether the text and its undo take more than 75% of their limit.
bool ed_room_is_almost_full(const ed_document *document);
