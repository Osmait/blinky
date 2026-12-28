// What a message is in bytes. `docs/budgets/together.md` has its kinds.
//
//     version, kind       1 byte each
//     session             8 bytes, the lowest first
//     how many people     and the number of each one, of 8 bytes. An edit names them by their place
//     the rest            by kind
//
// The version is the one that first had the kind of the message, so an older copy still takes all
// the kinds that it knows.
//
// Any other number takes 1 to 5 bytes, of 7 bits each, the lowest first. All of them have 32 bits.
//
// What comes in is never trusted: `bk_wire_check` looks at all the form of a message. After it, the
// functions that read cannot fail.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BK_WIRE_VERSION 2U // The last one.
#define BK_WIRE_HEAD_BYTES 10U
#define BK_WIRE_NUMBER_BYTES_MAX 5U
/// In a message of edits or of cursors. One with what somebody has seen may name more.
#define BK_WIRE_PEOPLE_MAX 64U
/// The head of a message with so many people.
#define BK_WIRE_HEAD_BYTES_MAX (BK_WIRE_HEAD_BYTES + 1U + (8U * BK_WIRE_PEOPLE_MAX))
/// An edit, without the letters that it writes.
#define BK_WIRE_EDIT_BYTES_MAX (1U + (6U * BK_WIRE_NUMBER_BYTES_MAX))
#define BK_WIRE_NAME_BYTES_MAX 64U

/// The kinds. Nothing else is one.
#define BK_WIRE_WRONG 0U
#define BK_WIRE_EDITS 1U
#define BK_WIRE_SEEN 2U
#define BK_WIRE_CURSORS 3U
#define BK_WIRE_SAVING 4U // Since version 2.

/// What a message of how the text is saved has, in this order. Each one is 0 or 1.
#define BK_WIRE_SAVING_NEWLINE 0U
#define BK_WIRE_SAVING_MARK 1U
#define BK_WIRE_SAVING_COUNT 2U

/// The kinds of an edit.
#define BK_WIRE_WRITE 0U
#define BK_WIRE_DELETE 1U
#define BK_WIRE_OFF 2U // Undo.
#define BK_WIRE_ON 3U  // Redo.

/// Nobody is this one: a text that is written at the start.
#define BK_WIRE_NOBODY UINT32_MAX

typedef struct bk_wire_reader {
    const uint8_t *bytes;
    uint32_t size;
    uint32_t at;
    bool is_wrong; // It asked for something that is not there. Then everything is zero.
} bk_wire_reader;

typedef struct bk_wire_writer {
    uint8_t *bytes;
    uint32_t size;
    uint32_t at;
} bk_wire_writer;

/// People are places of the list of the message.
typedef struct bk_wire_edit {
    uint32_t kind;
    uint32_t person;
    uint32_t count; // Of the first thing that it does, in all that its person did.
    uint32_t size;  // How many bytes it writes or deletes. For undo and redo, how many things.
    // For a text, the letter that it was written after. For the other ones, the first thing.
    uint32_t other;
    uint32_t other_count;
    uint32_t key;      // Of the first byte of a text. Zero is the one after the key of that letter.
    bool starts;       // A step of undo starts here.
    bool is_after_own; // A text that goes on after the last byte of the same person, with its key.
    const uint8_t *text;
} bk_wire_edit;

/// Who changed how the text is saved the last time.
typedef struct bk_wire_saving {
    uint32_t person; // BK_WIRE_NOBODY if nobody did, and the rest is zero.
    uint32_t count;
    uint32_t value;
} bk_wire_saving;

/// How a message starts.
typedef struct bk_wire_head {
    uint32_t kind;
    uint32_t people_count;
    uint32_t people_at; // Where their numbers are.
    uint32_t body_at;
} bk_wire_head;

/// The kind of a message, or BK_WIRE_WRONG if something of its form is not good or it is of another
/// session.
uint32_t bk_wire_check(const uint8_t *bytes, uint64_t size, uint64_t session);

/// Of a message that was checked.
bk_wire_head bk_wire_head_read(const uint8_t *bytes, uint32_t size);
/// The number of one of its people.
uint64_t bk_wire_person(const uint8_t *bytes, const bk_wire_head *head, uint32_t index);

uint32_t bk_wire_read(bk_wire_reader *reader);
uint64_t bk_wire_read_long(bk_wire_reader *reader);
/// Some bytes as they are.
const uint8_t *bk_wire_read_bytes(bk_wire_reader *reader, uint32_t size);
/// The next edit of a message. The letters are the ones of the message.
bk_wire_edit bk_wire_read_edit(bk_wire_reader *reader);

bk_wire_saving bk_wire_read_saving(bk_wire_reader *reader);

void bk_wire_write(bk_wire_writer *writer, uint32_t number);
void bk_wire_write_long(bk_wire_writer *writer, uint64_t number);
void bk_wire_write_bytes(bk_wire_writer *writer, const uint8_t *bytes, uint32_t size);
void bk_wire_write_head(bk_wire_writer *writer, uint32_t kind, uint64_t session);
/// All of an edit but the letters of a text, which come after it.
void bk_wire_write_edit(bk_wire_writer *writer, const bk_wire_edit *edit);
void bk_wire_write_saving(bk_wire_writer *writer, const bk_wire_saving *saving);
