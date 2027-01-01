// Several people in one document. What each one does goes to the others in messages, and all the
// copies end with the same text, whatever comes late, repeated or in another order. Undo takes back
// only what the person of this copy did.
//
// It has no network: it gives bytes, and it takes bytes. The app sends the ones of
// `blk_together_send` to everybody, and gives the ones that come to `blk_together_receive`. Nobody
// has to put them in order, so a server only has to pass them on. But each one is given whole and
// alone, as it does not say where it ends: in a file, or through TCP, the app writes the size of
// each one before it. `docs/guide/together.md` shows it all. It is a library of its own, and
// everything here may still change: it needs `BLK_UNSTABLE`.
//
// The document stays the one of the app: it edits, undoes and has editors as always. The calls are
// of the thread of the document.
#ifndef BLINKY_TOGETHER_H
#define BLINKY_TOGETHER_H

#include "blinky.h"

#ifdef BLK_UNSTABLE

#ifdef __cplusplus
extern "C" {
#endif

typedef struct blk_together blk_together;

// Its limits. Zero is the usual one. All the memory comes when it is created, and more of it only
// with `blk_together_reserve`.
typedef struct blk_together_limits {
    uint32_t size; // sizeof(blk_together_limits)
    // Letters in a row of one person, also the ones that were deleted: 65,536, of 64 bytes.
    uint32_t runs_max;
    // Texts, deletions and undos that do not go on from the one before: 65,536, of 32 bytes.
    uint32_t edits_max;
    // Letters that somebody deleted, once each: 1 MiB. What this person writes at once has to fit
    // too, as its undo keeps it.
    uint32_t kept_bytes_max;
    uint32_t inbox_bytes_max; // Messages that wait: 1 MiB.
    uint32_t messages_max;    // How many of them: 1,024.
    // The places that are written at once: 16,384, of 40 bytes. A command of this person, and the
    // undo of a step, may not have more.
    uint32_t writes_max;
    // Who ever wrote: 256. No more than 65,000. Each time that somebody opens the session and
    // writes is one more, so one that is kept in a file gets there: see `blk_together_reserve`.
    uint32_t people_max;
    uint32_t present_max;    // Whose cursors there are: 32.
    uint32_t selections_max; // Of each one: 64. The others are left out.
    // No limit is more than 2,147,483,647, and neither are the selections of everybody:
    // `present_max` times `selections_max`. With more it is BLK_INVALID.
} blk_together_limits;

// The text that the document has starts the session. Without it, the document is empty, and the
// text comes from the others.
#define BLK_TOGETHER_STARTS 1U

typedef struct blk_together_options {
    uint32_t size;  // sizeof(blk_together_options)
    uint32_t flags; // BLK_TOGETHER_...
    blk_allocator allocator;
    blk_document *document;            // It lives longer. Nobody else is its author.
    const blk_together_limits *limits; // NULL is the usual ones.
    // The number of this document for everybody who edits it. Messages of another are refused.
    uint64_t session;
    // The number of who writes here, never zero. It is a new one each time that a session is
    // opened, at random: two copies with the same one break the text of all.
    uint64_t person;
} blk_together_options;

// What there was to undo is forgotten. BLK_INVALID if the document has text without
// BLK_TOGETHER_STARTS, and BLK_BUSY in the middle of a sequence of an editor. BLK_LIMIT_REACHED if
// that text has no room in the limits.
blk_result blk_together_create(const blk_together_options *options, blk_together **together);

// The document stays with its text, and with nothing to undo. BLK_BUSY in the middle of a sequence.
blk_result blk_together_destroy(blk_together *together);

// Asks for a larger block, takes everything there, and gives the old one back. A limit of zero
// stays as it is. BLK_INVALID if one is smaller than now, and BLK_BUSY in the middle of an undo.
// BLK_OUT_OF_MEMORY if the app has no such block, and then it goes on with the one that it has.
blk_result blk_together_reserve(blk_together *together, const blk_together_limits *limits);

// Which limit something reached.
#define BLK_TOGETHER_FULL_NONE 0U
#define BLK_TOGETHER_FULL_RUNS 1U
#define BLK_TOGETHER_FULL_EDITS 2U
#define BLK_TOGETHER_FULL_KEPT 3U
#define BLK_TOGETHER_FULL_PEOPLE 4U
#define BLK_TOGETHER_FULL_INBOX 5U
#define BLK_TOGETHER_FULL_MESSAGES 6U
#define BLK_TOGETHER_FULL_WRITES 7U   // One command, or the undo of a step, with more places.
#define BLK_TOGETHER_FULL_DOCUMENT 8U // `blk_document_reserve` makes room.
// Somebody did 4,294,967,295 things, or that much was written. Only a new session helps.
#define BLK_TOGETHER_FULL_COUNT 9U
#define BLK_TOGETHER_FULL_PRESENT 10U

typedef struct blk_together_info {
    uint32_t size; // sizeof(blk_together_info)
    uint32_t full; // BLK_TOGETHER_FULL_...: of the last thing that was refused.
    uint32_t runs;
    uint32_t runs_max;
    uint32_t edits;
    uint32_t edits_max;
    uint32_t kept_bytes;
    uint32_t kept_bytes_max;
    uint32_t inbox_bytes;
    uint32_t inbox_bytes_max;
    uint32_t messages; // That wait.
    uint32_t messages_max;
    uint32_t people;
    uint32_t people_max;
    uint32_t present;
    uint32_t present_max;
    uint32_t has_unsent; // Something for `blk_together_send`.
    uint32_t has_unseen; // Something that is not in the document yet, or only a part of an undo.
    uint64_t reserved_bytes;
    // How the text is saved, for everybody: see `blk_together_mark_set`.
    uint32_t newline;    // BLK_NEWLINE_..., as in the document.
    uint32_t has_mark;   // With a byte order mark: BLK_SAVE_MARK.
    uint32_t writes_max; // Places that are written at once.
    uint32_t reserved;   // Zero.
} blk_together_info;

blk_result blk_together_info_get(const blk_together *together, blk_together_info *info);

// How the lines end and whether the file has a byte order mark are of the session too, so everybody
// saves the same bytes. The last person who changes one of them decides, and both start as the ones
// of the document with BLK_TOGETHER_STARTS. The document of who joins gets how its lines end from
// the others, and before that they end with `\n`.
//
// To change how the lines end, the app calls `blk_document_newline_set` as always, and the next
// call of this module sees it. A document has no way to change its mark, so it is this one: whoever
// saves reads `has_mark` of the info, and not the one of the document. BLK_NOTHING_TO_DO if it is
// so already, and BLK_LIMIT_REACHED if it was changed 4,294,967,295 times.
blk_result blk_together_mark_set(blk_together *together, uint32_t has_mark);

// Messages ----------------------------------------------------------------------------------------

// The least room that a message may be given.
#define BLK_TOGETHER_MESSAGE_BYTES_MIN 1024U

#define BLK_TOGETHER_MESSAGE_WRONG 0U // Or of another session.
#define BLK_TOGETHER_MESSAGE_EDITS 1U
#define BLK_TOGETHER_MESSAGE_SEEN 2U
#define BLK_TOGETHER_MESSAGE_CURSORS 3U
// How the text is saved. A version from before it was here answers BLK_UNSUPPORTED to it, and
// takes all the others.
#define BLK_TOGETHER_MESSAGE_SAVING 4U

// What a message is, BLK_TOGETHER_MESSAGE_... It looks at all of its form.
uint32_t blk_together_message_kind(
    const blk_together *together, const uint8_t *message, uint64_t message_bytes);

// What this person did and was not sent yet, as much as fits. BLK_NOTHING_TO_DO if there is
// nothing. The app calls it until then. Nobody asks it again for what it gave: if a message may be
// lost, `blk_together_seen` finds it.
blk_result blk_together_send(
    blk_together *together, uint8_t *message, uint64_t message_max, uint64_t *message_bytes);

// Takes a message of edits, of cursors or of how the text is saved, which is copied. What changes
// the document waits for `blk_together_step`.
// BLK_NOTHING_TO_DO if all of it is here already. BLK_LIMIT_REACHED if there is no room:
// `blk_together_step` makes it, and the app gives the same message again after that.
// BLK_UNSUPPORTED if a later version wrote it: the app goes on without it. BLK_INVALID if it is
// wrong, or if it says that this person did what they did not.
blk_result blk_together_receive(
    blk_together *together, const uint8_t *message, uint64_t message_bytes, uint32_t tag);

typedef struct blk_together_answer {
    uint32_t size;    // sizeof(blk_together_answer)
    uint32_t is_more; // There is more to do now.
    uint32_t waiting; // How many messages need others that did not come.
    // BLK_TOGETHER_FULL_...: with BLK_LIMIT_REACHED, and with BLK_SNAPSHOT_HOLDS_MEMORY and
    // BLK_OUT_OF_MEMORY, that are always of the document.
    uint32_t full;
    uint32_t tag;           // With BLK_INVALID: the one of the message that was wrong.
    uint32_t changed;       // The text changed, or how its lines end.
    uint64_t missing_bytes; // For the document to grow. With a snapshot, so as not to wait for it.
} blk_together_answer;

// Joins what came, and writes it in the document. `work` is how much it does at most: an edit is
// two, and 100 of them take less than a millisecond. Zero is 100. BLK_LIMIT_REACHED if there is no
// room: nothing is lost, and after a reserve it goes on. BLK_SNAPSHOT_HOLDS_MEMORY if the document
// would have room without its snapshots: it goes on after they are released, or after a reserve of
// `missing_bytes` in the document. BLK_INVALID if a message made no sense: it is dropped, and the
// others go on. BLK_BUSY while an editor is in the middle of a sequence.
blk_result blk_together_step(blk_together *together, uint32_t work, blk_together_answer *answer);

// Drops the messages that wait for others. The app asks for what is missing with
// `blk_together_seen`.
void blk_together_forget_waiting(blk_together *together);

// How much of what each one did is here. It goes to another copy, which answers with
// `blk_together_missing`. BLK_LIMIT_REACHED if it may not fit, and `message_bytes` is the room that
// is always enough: some bytes more than what it writes then.
blk_result blk_together_seen(
    const blk_together *together, uint8_t *message, uint64_t message_max, uint64_t *message_bytes);

// Writes the edits that another copy does not have, by the message with what it has seen, as much
// as fits. With an empty one it is all of them, for somebody who comes, or to keep the session in a
// file, each message after its size: to open it, the app gives them to `blk_together_receive` one
// by one, with a step when there is no room. One that is larger than `inbox_bytes_max` is never
// taken. How the text is saved goes last, and always if somebody said it, as `seen` does not have
// it. `*from` starts at zero, and it is called until BLK_NOTHING_TO_DO. BLK_INVALID if `seen` is
// wrong.
blk_result blk_together_missing(blk_together *together, blk_piece seen, uint64_t *from,
    uint8_t *message, uint64_t message_max, uint64_t *message_bytes);

// Cursors -----------------------------------------------------------------------------------------

#define BLK_TOGETHER_NAME_BYTES_MAX 64U

typedef struct blk_together_cursors {
    uint32_t size;  // sizeof(blk_together_cursors)
    uint32_t count; // Of the selections.
    const blk_selection *selections;
    const uint8_t *name; // To paint with them. BLK_TOGETHER_NAME_BYTES_MAX at most.
    uint64_t name_bytes;
} blk_together_cursors;

// Writes a message with the selections of this person. The next one that the others get takes its
// place. Its places are of the text of now, so what this person did goes before, with
// `blk_together_send`. The selections that do not fit, or that nobody would keep, are left out.
// BLK_LIMIT_REACHED if the name is longer than BLK_TOGETHER_NAME_BYTES_MAX.
blk_result blk_together_cursors_write(blk_together *together, const blk_together_cursors *cursors,
    uint8_t *message, uint64_t message_max, uint64_t *message_bytes);

typedef struct blk_together_present {
    uint32_t size; // sizeof(blk_together_present)
    uint32_t name_bytes;
    uint64_t person;
    // Until the next `blk_together_receive`, `blk_together_reserve`, `blk_together_gone` or
    // `blk_together_destroy`. No other call moves it.
    const uint8_t *name;
    uint64_t selections; // How many there are.
} blk_together_present;

// Whose cursors there are, from zero on. BLK_NOTHING_TO_DO after the last one.
blk_result blk_together_present_get(
    const blk_together *together, uint32_t index, blk_together_present *present);

// The selections of one of them, in the text of now. The ones next to letters that did not come
// yet are left out. What somebody else writes at an end of a selection is not in it, as in the
// editor of its owner. Answers how many there are.
uint32_t blk_together_selections(const blk_together *together, uint32_t index,
    blk_selection *selections, uint32_t selections_max);

// Somebody left. Their edits stay. BLK_NOTHING_TO_DO if there are no cursors of them.
blk_result blk_together_gone(blk_together *together, uint64_t person);

#ifdef __cplusplus
}
#endif
#endif // BLK_UNSTABLE
#endif // BLINKY_TOGETHER_H
