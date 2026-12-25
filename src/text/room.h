// Makes sure that a command has everything that it needs before it changes anything.
#pragma once

#include "base/result.h"
#include "text/document.h"

#include <stdbool.h>
#include <stdint.h>

/// What a command will do, to know what it needs at most.
typedef struct bk_room {
    uint32_t text_bytes;    // New.
    uint64_t deleted_bytes; // Only for an author, who may not have them all.
    uint32_t changes;       // Of the text.
    // How many of them may take out more than one piece, and keep it. Each one needs a tree.
    uint32_t trees;
    // The same if making room moves text, which splits pieces. Less than `trees` is the same as it.
    uint32_t trees_moved;
    // How many of the changes, or groups of them, are commands of their own that come later. Each
    // one looks for room again, when the ones before it have taken theirs.
    uint32_t more;
    uint32_t records; // New ones. With undo and redo, as many as the changes.
    bool continues;   // It is undone with the last group.
    // With undo and redo, the changes are these records of the history.
    bool is_history;
    uint32_t record_first;
    // It may forget old undo to have them. Undo does it only when nothing else is enough.
    bool forgets;
} bk_room;

typedef struct bk_answer {
    // How much to reserve, also with BK_SNAPSHOT_HOLDS_MEMORY, so as not to wait. Zero if more
    // memory does not help.
    uint64_t missing_bytes;
    uint32_t forgotten_records; // Of undo, the oldest ones. Undo and redo may forget redo too.
    uint32_t tag;               // With undo and redo: the one that the app gave to that edit.
    bool is_almost_full;        // Above 75%: better to reserve now than in the middle of a key.
    bk_limit limit;             // Only of use with BK_LIMIT_REACHED.
} bk_answer;

/// The little work that every command does for the memory.
void bk_room_tidy(bk_document *document, uint32_t steps);

/// BK_OK if there is room. If not, why: nothing that a person sees has changed.
bk_result bk_room_make(bk_document *document, const bk_room *room, bk_answer *answer);

/// The records of undo that no command may forget, which are the last ones.
uint32_t bk_room_kept(const bk_document *document);

/// Forgets the oldest undo until there is a place for so many new records. There is no redo.
void bk_room_make_records(bk_document *document, uint32_t count, bk_answer *answer);

/// Whether the text and its undo take more than 75% of their limit.
bool bk_room_is_almost_full(const bk_document *document);
