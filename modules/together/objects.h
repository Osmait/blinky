// What `blk_together` is, for the files that have its functions.
#pragma once

#include "blinky.h"
#include "blinky_together.h"
#include "together/edits.h"
#include "together/inbox.h"
#include "together/letters.h"
#include "together/people.h"
#include "together/wire.h"

#include <stdbool.h>
#include <stdint.h>

/// An undo or a redo that is being done, which may stop in the middle. It goes from the last entry
/// to the first one.
typedef struct bk_turn {
    bool is_on;
    bool is_redo;
    uint16_t person;
    uint32_t first; // The count where it ends.
    uint32_t entry;
    uint32_t inside; // How many bytes of that entry are done.
} bk_turn;

/// What this person does.
typedef struct bk_own {
    uint32_t sent;          // How much of it was sent.
    uint32_t cursors_count; // Messages of cursors that were written.
    bool is_undoing;        // Some calls of one step, whose first entry is this one.
    uint32_t undo_entry;
} bk_own;

/// A cursor is after a letter, or at the start of the text if `person` is zero. The first end of a
/// selection is before one, so what is written there is not in it.
typedef struct bk_letter_name {
    uint64_t person;
    uint32_t count;
    uint32_t is_before; // 1 if the place is before the letter.
} bk_letter_name;

/// How the text is saved: each thing is as the last person who changed it left it. That is the one
/// with the larger count, and of two that are equal the larger person, as with the letters.
typedef struct bk_saved {
    uint64_t person; // Zero if nobody said it: then the value is zero.
    uint32_t count;
    uint32_t value;
} bk_saved;

typedef struct bk_saved_all {
    bk_saved all[BK_WIRE_SAVING_COUNT];
    uint32_t newline; // The one of the document when it was looked at the last time.
    bool is_unsent;
} bk_saved_all;

typedef struct bk_present {
    uint64_t person;
    uint32_t count; // Of its message. An older one is not taken.
    uint32_t name_bytes;
    uint32_t selections_count;
    bk_letter_name *names; // Two for each selection.
    uint8_t name[BLK_TOGETHER_NAME_BYTES_MAX];
} bk_present;

struct blk_together {
    blk_allocator allocator;
    uint64_t size_bytes; // Of this struct, which does not move.
    void *memory;        // Of the rest.
    uint64_t memory_bytes;
    blk_together_limits limits;
    blk_document *document;
    uint64_t session;
    uint16_t me;
    bk_people people;
    bk_written letters;
    bk_edits edits;
    bk_inbox inbox;
    uint32_t next; // The message that is looked at next. One that is half done, if there is.
    uint32_t idle; // How many before it, going round, wait for others since the last that joined.
    bk_turn turn;  // Of others. It is of the message that is next.
    bk_own own;
    bk_saved_all saving;
    bool has_untold; // Something of others joined, and the document does not know it.
    blk_edit *writes;
    bk_present *present;
    uint32_t present_count;
    uint32_t full;          // BK_FULL_...
    uint64_t missing_bytes; // Of the document.
};

// turn.c -----------------------------------------------------------------------------------------

/// Whether what goes from one count of a person to another can be undone: it starts with a step,
/// and ends before another one or at the end. All of it was seen.
bool bk_turn_is_good(const blk_together *together, uint16_t person, uint32_t first, uint32_t end);
bk_turn bk_turn_open(
    const blk_together *together, uint16_t person, uint32_t first, uint32_t end, bool is_redo);
/// Goes on as far as `work` reaches. When `is_on` is false it is done. If it is not, and there is
/// work left, `full` says why.
void bk_turn_go(blk_together *together, bk_turn *turn, uint32_t *work, uint32_t *full);
/// Takes back what was done of one that stopped in the middle, and no more: the letters that it did
/// not get to may need a cut, and there may be no room for it. What was done has its cuts already.
void bk_turn_back(blk_together *together, const bk_turn *turn, uint32_t end);

// show.c -----------------------------------------------------------------------------------------

/// Writes in the document what is not there yet. `is_whole` is for an undo: in one command, or
/// nothing. `only_room` does not write. BLK_LIMIT_REACHED leaves `full` and `missing_bytes`.
blk_result bk_show(blk_together *together, bool is_whole, bool only_room);
bool bk_show_is_done(const blk_together *together);
/// Tells the document that others did something, if nothing of it is seen in the text.
blk_result bk_show_untold(blk_together *together);

// own.c ------------------------------------------------------------------------------------------

/// The functions of a `blk_author`.
blk_result bk_own_fits(void *context, const blk_edit *edits, uint32_t count, uint32_t more_edits,
    uint64_t more_written, uint64_t more_deleted);
uint32_t bk_own_change(
    void *context, uint64_t start, uint64_t end, uint64_t written_bytes, uint32_t starts);
blk_result bk_own_undo(
    void *context, uint32_t first, uint32_t end, uint32_t flags, uint64_t *missing_bytes);
/// The text that the document has when the session starts, which nobody undoes.
blk_result bk_own_start(blk_together *together, uint32_t text_bytes);

// join.c -----------------------------------------------------------------------------------------

/// Whether all that a message has is here. BLK_INVALID if it says that this person did more.
blk_result bk_join_look(const blk_together *together, const uint8_t *bytes, uint32_t size);

typedef enum bk_joined {
    BK_JOINED_ALL,
    BK_JOINED_EARLY, // It needs others.
    BK_JOINED_WRONG,
    BK_JOINED_FULL,  // `full` says of what.
    BK_JOINED_FRESH, // What is here has to be written first.
    BK_JOINED_WORK,  // There is no work left.
} bk_joined;

/// Goes on with a message of the inbox, as far as `work` reaches.
bk_joined bk_join(blk_together *together, bk_message *message, uint32_t *work);

// cursors.c --------------------------------------------------------------------------------------

/// Keeps the cursors of a message, if they are newer than the ones that are here.
blk_result bk_present_take(blk_together *together, const uint8_t *bytes, uint32_t size);

// saved.c ----------------------------------------------------------------------------------------

/// When the session is created. The document of who joins gets lines that end with `\n`.
void bk_saved_open(blk_together *together, bool starts);
/// What this person changed in the document since the last time. The ones below that change
/// something begin with it, but `bk_saved_show`.
void bk_saved_look(blk_together *together);
/// Whether there is something for the others, also if nobody looked at it yet.
bool bk_saved_is_unsent(const blk_together *together);
/// Whether the document ends its lines as the session says.
bool bk_saved_is_shown(const blk_together *together);
/// Writes it in the document, or answers BLK_BUSY.
blk_result bk_saved_show(blk_together *together);
/// Writes a message and answers its size, or 0 if nobody ever said anything.
uint32_t bk_saved_write(blk_together *together, uint8_t *message, uint32_t message_max);
blk_result bk_saved_take(blk_together *together, const uint8_t *bytes, uint32_t size);
