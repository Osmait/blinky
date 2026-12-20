// The undo of a document, as a ring of records. A record says how to go back: where the edit was,
// how much it wrote, and what it took out. After going back, the same record says how to do it
// again.
//
// The ring does not know about trees or blocks. Whoever takes a record out gives back its text.
#pragma once

#include "base/arena.h"
#include "base/tree_nodes.h"

#include <stdbool.h>
#include <stdint.h>

// It opens a group. Undo goes back until one of these.
#define ED_RECORD_OPENS 1U
// What was taken out is a tree, and `slot` is its root. If not, it is one piece.
#define ED_RECORD_TREE 2U
// No text changed, only the line ending that is written when saving. `slot` has the other one.
#define ED_RECORD_NEWLINE 4U

typedef struct ed_record {
    uint32_t at; // A byte.
    uint32_t inserted_bytes;
    uint32_t removed_bytes;
    uint32_t slot;
    uint16_t breaks; // Of the piece, with what follows.
    uint16_t points;
    uint16_t units;
    uint16_t flags;
    uint32_t content; // Which content there is on the other side of this record.
    uint32_t tag;     // Of the app, for edits of several documents.
} ed_record;

/// First the records of undo, from the oldest one. Then the ones of redo. At the end, the ones of
/// redo that were forgotten, and whose text is still to be given back.
typedef struct ed_history {
    ed_record *records;
    uint32_t count_max;
    uint32_t first;
    uint32_t undo_count;
    uint32_t redo_end;
    uint32_t count;
} ed_history;

ed_history ed_history_create(ed_arena *arena, uint32_t count_max);

/// From the oldest one. The pointer is valid until the next record enters.
ed_record *ed_history_at(const ed_history *history, uint32_t index);

/// Takes the oldest one out, which must be of undo. The caller has given back its text.
void ed_history_remove_first(ed_history *history);

/// Takes the last one out, which must be forgotten. The caller has given back its text.
void ed_history_remove_last(ed_history *history);

/// There is no redo any more. Its records stay until their text is given back.
void ed_history_forget_redo(ed_history *history);

/// The same, only for the group that is furthest away. Answers how many records it had.
uint32_t ed_history_forget_redo_last(ed_history *history);

/// Adds one at the end of undo. There is no redo, and its place is empty.
ed_record *ed_history_add(ed_history *history);

/// How many records the last group of undo has, or the first one of redo. Zero if there is none.
uint32_t ed_history_undo_group(const ed_history *history);
uint32_t ed_history_redo_group(const ed_history *history);

/// What a record took out, if it is one piece.
ed_tree_item ed_record_piece(const ed_record *record);
void ed_record_piece_set(ed_record *record, const ed_tree_item *piece);
