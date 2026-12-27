// All that was ever done, in an order in which it can be done: what an edit speaks of is always
// before it. It is what somebody who does not have it gets, and what undo looks at.
//
// Each person did some things in a row, with a count for each one: a byte that is written, a byte
// that is deleted, an undo. An entry is some of them that go together. The ones of a person are a
// list that goes back, with jumps, so any count is found in a few steps.
#pragma once

#include "base/arena.h"
#include "together/people.h"

#include <stdbool.h>
#include <stdint.h>

/// The kinds, as in a message.
#define BK_ENTRY_WRITE 0U
#define BK_ENTRY_DELETE 1U
#define BK_ENTRY_OFF 2U
#define BK_ENTRY_ON 3U

#define BK_ENTRY_STARTS 1U // A step of undo starts here.
#define BK_ENTRY_IS_OFF 2U // A deletion that was undone.
// Of a text that is added, and not kept: its key is the next one of the letter before it, which is
// the last one of the same person. So who wrote it had to see nothing after that letter.
#define BK_ENTRY_IN_A_ROW 4U

typedef struct bk_entry {
    uint32_t count; // Of the first thing.
    uint32_t size;  // Bytes, or for an undo, how many things it undoes. It counts as one thing.
    uint32_t other_count; // The letter before a text, the first one deleted, or the first undone.
    uint32_t before;      // The one of the same person, or BK_ENTRY_NONE.
    uint32_t jump;        // One further back, or itself if there is none.
    uint32_t depth;       // How many there are before.
    uint16_t person;
    uint16_t other; // BK_PERSON_NONE if a text was written at the start.
    uint8_t kind;
    uint8_t flags;
    uint16_t reserved;
} bk_entry;

typedef struct bk_edits {
    bk_entry *all;
    uint32_t count;
    uint32_t count_max;
    uint64_t added; // How many times something was added.
} bk_edits;

bk_edits bk_edits_create(bk_arena *arena, uint32_t count_max);

bool bk_entry_is_turn(const bk_entry *entry);
/// The count after its last thing.
uint32_t bk_entry_end(const bk_entry *entry);

/// Puts what a person did at the end, or makes their last entry longer. Its count is the next one
/// of that person, who has seen it from now on. There is a place for one more.
void bk_edits_add(bk_edits *edits, bk_people *people, const bk_entry *added);

/// The entry of a person that has a count, which was seen.
uint32_t bk_edits_find(
    const bk_edits *edits, const bk_people *people, uint16_t person, uint32_t count);

/// Takes the last one out, which was not made longer: an undo.
void bk_edits_take_back(bk_edits *edits, bk_people *people);
