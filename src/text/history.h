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
#define BK_RECORD_OPENS 1U
// What was taken out is a tree, and `slot` is its root. If not, it is one piece.
#define BK_RECORD_TREE 2U
// No text changed, only the line ending that is written when saving. `slot` has the other one.
#define BK_RECORD_NEWLINE 4U
// Somebody else has it: `text/author.h`. `at` is the first of its counts, and `inserted_bytes` how
// many there are.
#define BK_RECORD_AUTHOR 8U
// The first one of something that is asked for later: `bk_step`.
#define BK_RECORD_PROPOSAL 16U
#define BK_RECORD_SNIPPET 32U
#define BK_RECORD_OTHERS 64U // As the first one, for the key that puts another one instead.

typedef struct bk_record {
    uint32_t at; // A byte.
    uint32_t inserted_bytes;
    uint32_t removed_bytes;
    uint32_t slot;
    uint16_t breaks; // Of the piece, with what follows.
    uint16_t points;
    uint16_t units;
    uint8_t flags;
    uint8_t content_high; // `bk_record_content`.
    uint32_t content_low;
    uint32_t tag; // Of the app, for edits of several documents.
} bk_record;

// The numbers of the contents go up to here: 35 years of a thousand edits each second.
#define BK_CONTENT_MAX ((UINT64_C(1) << 40U) - 1U)

/// Which content there is on the other side of a record.
uint64_t bk_record_content(const bk_record *record);
void bk_record_content_set(bk_record *record, uint64_t content);

/// First the records of undo, from the oldest one. Then the ones of redo. At the end, the ones of
/// redo that were forgotten, and whose text is still to be given back.
typedef struct bk_history {
    bk_record *records;
    uint32_t count_max;
    uint32_t first;
    uint32_t undo_count;
    uint32_t redo_end;
    uint32_t count;
    // The records of undo before `group_end` that are of the same group as the last one of them. So
    // a group with thousands of edits is not counted again for each one. Zero if it is not known.
    uint32_t group_end;
    uint32_t group_size;
    uint32_t group_trees; // How many of them have a tree.
    uint32_t trees;       // Of all the records.
} bk_history;

bk_history bk_history_create(bk_arena *arena, uint32_t count_max);

/// From the oldest one. The pointer is valid until the next record enters.
bk_record *bk_history_at(const bk_history *history, uint32_t index);

/// Takes the oldest one out, which must be of undo. The caller has given back its text.
void bk_history_remove_first(bk_history *history);

/// Takes the last one out, which must be forgotten. The caller has given back its text.
void bk_history_remove_last(bk_history *history);

/// There is no redo any more. Its records stay until their text is given back.
void bk_history_forget_redo(bk_history *history);

/// The same, only for the group that is furthest away. Answers how many records it had.
uint32_t bk_history_forget_redo_last(bk_history *history);

/// Adds one at the end of undo. There is no redo, and its place is empty.
bk_record *bk_history_add(bk_history *history);

/// The last record of undo is the first one of redo from now on, and the other way round.
void bk_history_go_back(bk_history *history);
void bk_history_go_on(bk_history *history);

/// Whether there is something to undo, or to redo. It costs the same with groups of any size.
bool bk_history_has_undo(const bk_history *history);
bool bk_history_has_redo(const bk_history *history);

/// How many records the last group of undo has, or the first one of redo. Zero if there is none.
uint32_t bk_history_undo_group(const bk_history *history);
/// Whether all the records that have a tree are of the last group of undo.
bool bk_history_trees_are_last(const bk_history *history);
uint32_t bk_history_redo_group(const bk_history *history);

/// How many records the group has that comes after `passed` of them, going back or, with `is_redo`,
/// on: they are of the groups before it, whole. Zero if there are no more.
uint32_t bk_history_group_after(const bk_history *history, bool is_redo, uint32_t passed);

/// What a record took out is a tree, or it is not one any more.
void bk_history_tree_set(bk_history *history, bk_record *record, uint32_t tree);
void bk_history_tree_clear(bk_history *history, bk_record *record);

/// What a record took out, if it is one piece.
bk_tree_item bk_record_piece(const bk_record *record);
void bk_record_piece_set(bk_record *record, const bk_tree_item *piece);
