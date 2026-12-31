// The selections that each group of undo had before its first edit and after its last one, as the
// elements of the undo stack of Monaco keep them. Undo and redo of that group give them back.
//
// A group is known by the numbers of the content of the document before and after it: undo goes
// from the one after to the one before, and redo the other way. The groups are in the order of
// their contents, so one is found by halves however many there are. Old groups are forgotten when
// their room is needed. `docs/budgets/edit.md` has its memory.
#pragma once

#include "base/arena.h"
#include "edit/cursor.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_undo_group {
    uint64_t before_start; // Places in the ring, counted from its first use.
    uint64_t after_start;
    uint32_t before_at; // The same places, inside the ring.
    uint32_t after_at;
    uint32_t before_count;
    uint32_t after_count;
    uint64_t content_before;
    uint64_t content_after;
    bool has_before; // False if they did not fit: then only redo knows it.
    bool has_after;
} bk_undo_group;

typedef struct bk_undo {
    bk_undo_group *groups;
    bk_selection *selections;
    uint64_t written;      // Selections, with the ones skipped at the end of the ring.
    uint32_t written_at;   // Where the next one goes. 64 bits are not divided, for 32-bit machines.
    uint32_t groups_count; // Up to `groups_max`.
    uint32_t groups_last;
    uint32_t groups_max;
    uint32_t selections_max;
} bk_undo;

/// Some selections that are in the ring for somebody else, and of no group.
typedef struct bk_undo_kept {
    uint64_t start; // Counted as the ones of the groups.
    uint32_t at;
    uint32_t count; // Zero if nothing was kept.
} bk_undo_kept;

bk_undo bk_undo_create(bk_arena *arena, uint32_t groups_max, uint32_t selections_max);

/// A new group, with the selections before it. If they do not fit, undo of it is not known.
void bk_undo_open(bk_undo *undo, uint64_t content_before, const bk_cursor *cursors, uint32_t count);

/// Whether the last group opened ends with this content, so the next edit can be part of it.
bool bk_undo_is_last(const bk_undo *undo, uint64_t content_after);

/// Whether the last group opened started with this content.
bool bk_undo_is_opened_at(const bk_undo *undo, uint64_t content_before);

/// The selections after the last group, now that its content is this one.
void bk_undo_close(bk_undo *undo, uint64_t content_after, const bk_cursor *cursors, uint32_t count);

/// The last group ends with this content, and the selections after it are not known: redo of it
/// leaves the cursors where their anchors go.
void bk_undo_close_unknown(bk_undo *undo, uint64_t content_after);

/// Undo or redo of the group that ended with this content gave back a text that the caller knows:
/// the selections of that side, or NULL if none is known. The text may have another number than
/// then.
const bk_selection *bk_undo_side(
    const bk_undo *undo, uint64_t content_after, bool is_before, uint32_t *count);

/// Keeps the selections of these cursors, until as many as the ring has are written after them.
bk_undo_kept bk_undo_keep(bk_undo *undo, const bk_cursor *cursors, uint32_t count);

/// All of them, or NULL if they did not fit or are not there any more.
const bk_selection *bk_undo_kept_get(const bk_undo *undo, const bk_undo_kept *kept);

/// The text after the last group has this number now, and it had the other one.
void bk_undo_renumber(bk_undo *undo, uint64_t content_after, uint64_t content_now);

/// The selections of the group that goes from one content to the other, by undo or by redo, or
/// NULL if none is known. They are valid until the next change of `undo`.
const bk_selection *bk_undo_find(
    const bk_undo *undo, uint64_t content_from, uint64_t content_to, uint32_t *count);
