// The undo of the whole file. What changed is written with places that never move: the number of a
// page, and how many bytes of text there are before it in the pages with that number. So the window
// may be anywhere when somebody undoes it.
//
// Two rings, one of records and one of text, and both have a limit. The oldest step goes away when
// something new does not fit.
#pragma once

#include "base/arena.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_LARGE_RECORD_STARTS 1U // The first one of a step.
/// The pages from `number` to `at` went away whole.
#define BK_LARGE_RECORD_GONE 2U
/// The lines of that page end with `\r\n`. It says so by itself while it has some line.
#define BK_LARGE_RECORD_PAIRS 4U

typedef struct bk_large_record {
    uint32_t number;
    uint32_t at;
    uint32_t old_bytes;
    uint32_t new_bytes;
    uint32_t text_at; // In the ring: the old text, and the new one after it.
    uint32_t flags;
} bk_large_record;

typedef struct bk_large_history {
    bk_large_record *records;
    uint8_t *text;
    uint32_t records_max;
    uint32_t text_max;
    uint32_t first;
    uint32_t count;
    uint32_t done; // Of `count`, the ones that undo may take out. The others are for redo.
    uint32_t text_end;
    bool is_saved; // The file was saved after the last record.
    // What the last step has, when `done` was `step_end`: a step may have all of the records, and
    // each part of it asks whether there is room.
    uint32_t step_end;
    uint32_t step_records;
    uint64_t step_text;
} bk_large_history;

bk_large_history bk_large_history_create(bk_arena *arena, uint32_t records_max, uint32_t text_max);

void bk_large_history_clear(bk_large_history *history);

/// `index` goes from the oldest one, up to `count`.
const bk_large_record *bk_large_history_at(const bk_large_history *history, uint32_t index);

/// What could be redone cannot be any more.
void bk_large_history_cut(bk_large_history *history);

/// Takes a place for a record, with room for its text, and puts it at the end. False if something
/// has to go away before. The flags are the ones of `record`, and its `text_at` is written.
bool bk_large_history_add(bk_large_history *history, const bk_large_record *record, uint8_t **text);

/// Forgets the oldest step. False, and nothing happens, if there is only one, or none.
bool bk_large_history_drop(bk_large_history *history);

/// Whether so many records with so much text fit in one step. If it `goes_on`, with what the last
/// one has.
bool bk_large_history_fits(
    const bk_large_history *history, uint32_t records, uint64_t text_bytes, bool goes_on);

/// The same for what goes on, or not, with the last step. If the file was saved and there is no
/// more room in that step, another one starts, and `*goes_on` says it: whoever deletes or replaces
/// in all of the file saves to go on.
bool bk_large_history_takes(
    const bk_large_history *history, uint32_t records, uint64_t text_bytes, bool *goes_on);
