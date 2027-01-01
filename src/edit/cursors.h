// The cursors of one editor. The first is the primary one. After each command they are joined
// where they overlap, as `CursorCollection.normalize` of Monaco does.
#pragma once

#include "base/arena.h"
#include "edit/cursor.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_cursors {
    bk_cursor *cursors; // The first `count` are the cursors now.
    bk_cursor *next;    // Where a command writes the cursors that it makes, before taking them.
    uint32_t *order;    // Room to sort them.
    // Room to mark the ones that joined another, or, while a command runs, the ones that were not
    // between two letters before it.
    uint8_t *is_gone;
    uint32_t count;
    uint32_t next_count;
    uint32_t next_dropped; // Cursors that did not fit in `next`.
    uint32_t count_max;
    uint32_t last_added; // The index of the cursor added last.
} bk_cursors;

bk_cursors bk_cursors_create(bk_arena *arena, uint32_t count_max);

/// One cursor at the start of the text.
void bk_cursors_reset(bk_cursors *cursors);

/// Starts a list of new cursors.
void bk_cursors_next_start(bk_cursors *cursors);

/// Adds a cursor to the new list, unless it is full.
void bk_cursors_next_add(bk_cursors *cursors, bk_cursor cursor);

/// Starts a list with `each` cursors, one or two, for each one that there is, where the full list
/// of `bk_cursors_next_add` would have them. Every one has to be put, in any order: the one of
/// `bk_cursors_order` reads each line once, however the app gave the cursors.
void bk_cursors_next_each(bk_cursors *cursors, uint32_t each);
void bk_cursors_next_put(bk_cursors *cursors, uint32_t at, bk_cursor cursor);

/// The new list becomes the cursors, with at most `limit` of them. Answers how many were left out,
/// with the ones that did not fit.
uint32_t bk_cursors_take(bk_cursors *cursors, uint32_t limit);

/// `order` gets the cursors from the first place to the last, as `Range.compareRangesUsingStarts`
/// sorts them, and in their order when they are at the same place.
void bk_cursors_order(bk_cursors *cursors);

/// Changes the number of cursors as `setStates` of Monaco: new ones go at the end and are the last
/// added; the ones that go are the last ones. Their contents are the business of whoever calls.
void bk_cursors_resize(bk_cursors *cursors, uint32_t count);

/// Joins the cursors that overlap, or touch if one of them is empty. The one that was there first
/// stays, with both selections.
void bk_cursors_join(bk_cursors *cursors);

/// A number for the places of all of them, to know whether one moved. With a text, their columns
/// are in units of UTF-16.
uint64_t bk_cursors_hash(const bk_cursors *cursors, const bk_reader *in_units);

/// The index of the cursor added last, or zero.
uint32_t bk_cursors_last_added(const bk_cursors *cursors);
