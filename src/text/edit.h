// Every change of a document: edits, undo and redo. Each one is done whole, or not at all.
#pragma once

#include "blinky.h"

#include "base/result.h"
#include "text/document.h"
#include "text/room.h"

#include <stdbool.h>
#include <stdint.h>

/// One command.
typedef struct bk_edit_batch {
    const blk_edit
        *edits; // From the first place to the last one, and without two over the same text.
    uint32_t count;
    uint32_t tag;   // Of the app. Undo gives it back, so it can undo the same in other documents.
    bool continues; // It is undone together with the one before it.
    bool forgets;   // It may forget the oldest undo to have room, as a key has to.
    bool is_clean;  // `bk_edits_clean` has seen them.
    // It is not of this person: undo does not know it, and what can be done again stays. Only with
    // somebody who keeps what this person does: `text/author.h`.
    bool of_others;
} bk_edit_batch;

/// A carriage return before the end of a line is half of a break of two bytes, as servers of the
/// LSP send it, and not one more line: it leaves those texts, for who needs to know before what
/// each edit writes.
void bk_edits_clean(const bk_document *document, blk_edit *edits, uint32_t count);

/// Whether some letters are in the memory of the document, which moves them while it makes room. No
/// edit may write them.
bool bk_document_has_text(const bk_document *document, const uint8_t *text, uint64_t text_bytes);

/// All the places are the ones of the text before the command. The last edit is done first, so in
/// `changes` every place is right at its moment.
bk_result bk_document_edit(bk_document *document, const bk_edit_batch *batch, bk_answer *answer);

/// Makes room for a command, and for some more edits after it, and does nothing else. After BK_OK
/// all of them fit.
bk_result bk_document_edit_room(bk_document *document, const bk_edit_batch *batch,
    uint32_t more_edits, uint32_t more_bytes, bk_answer *answer);

/// Adds to `all` some edits that go in later, without the text that they write. Their places are
/// the ones of the text of now, from left to right.
void bk_document_edits_count(
    const bk_document *document, const blk_edit *edits, uint32_t count, bk_room *all);

/// The same for many edits that go in later, in several commands that are undone together. `all`
/// has what they are in all: `bk_document_edits_count` counted each one.
bk_result bk_document_edits_room(bk_document *document, const bk_room *all, bk_answer *answer);

/// The same for undo or redo, with what the other one needs after it.
bk_result bk_document_undo_room(bk_document *document, bool is_redo, bk_answer *answer);

/// Until it is called again with false, `changes` keeps the ones of every edit, each one at its own
/// moment, as one command that makes several. From `changes_first` they are the ones of the last.
void bk_document_gather(bk_document *document, bool is_gathering);

/// Whether the last group of undo stays: a command that would have to forget it is refused. For who
/// makes several edits that go back together if one of them does not fit.
void bk_document_keep(bk_document *document, bool is_keeping);

/// What was undone cannot be done again.
void bk_document_redo_forget(bk_document *document);

/// Changes what is written at the end of each line when saving. It can be undone, with the command
/// before it if it `continues`.
bk_result bk_document_newline_set(
    bk_document *document, bool is_pair, bool continues, bk_answer *answer);
/// The same when somebody else changed it: undo does not know it, and what can be done again stays.
/// BK_INVALID without an author, and BK_BUSY in the middle of a command.
bk_result bk_document_newline_of_others(bk_document *document, bool is_pair);

/// Whether the last group of undo still takes edits, as an element of Monaco that nobody closed. An
/// edit that changes something opens it, and undo and redo close it. Editors read it to know if
/// their next edit `continues`.
bool bk_document_group_is_open(const bk_document *document);
void bk_document_group_close(bk_document *document);
/// `popStackElement`: the last group takes edits again, if there is one to undo.
void bk_document_group_open(bk_document *document);

/// The number of the content that undo of the last group gives back. False if there is none. It
/// goes over the edits of the group.
bool bk_document_group_content(const bk_document *document, uint64_t *content);

/// What was written since the content of a number, to ask later whether a person took it back. The
/// number alone does not say it: after an edit of others, undo never gives it back.
typedef struct bk_step {
    uint64_t content;
    uint32_t count; // Of an author, with `is_of_author`: the first one of its record.
    uint8_t mark;
    bool is_of_author;
    bool has_record; // If not, there was no room to undo it, or it wrote no text.
} bk_step;

/// Just after it was written. `mark` is a flag of its record that says what it is, so two that wait
/// at once are not taken for one another.
bk_step bk_document_step(bk_document *document, uint64_t content, uint8_t mark);

/// Whether it was taken back. It still was if something else was written there later, and it was
/// not if the undo of it was forgotten.
bool bk_document_is_taken_back(const bk_document *document, const bk_step *step);

/// Whether it is the last one that undo would take back: nobody opened another one after it.
bool bk_document_is_last_step(const bk_document *document, const bk_step *step);

/// Undo and redo one group. BK_NOTHING_TO_DO if there is none.
bk_result bk_document_undo(bk_document *document, bk_answer *answer);
bk_result bk_document_redo(bk_document *document, bk_answer *answer);
