// Somebody else who keeps what the person of this document does, to undo it. When several people
// write in one text, the edits of the others move all the places that undo has, and may go inside
// of what it wrote, so a list of places is of no use. `docs/budgets/together.md` says why.
//
// The document still decides what a step of undo is. For each one it keeps only two counts: the
// author counts one for each byte that this person takes out or writes, in the order that they do
// it.
#pragma once

#include "base/result.h"
#include "blinky.h"
#include "text/history.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_document bk_document;

/// What `undo` of an author is asked for.
#define BK_AUTHOR_REDO 1U
#define BK_AUTHOR_IS_LAST 2U   // Of the ones of this step.
#define BK_AUTHOR_ONLY_ROOM 4U // Only whether it fits. The text does not change.

typedef struct bk_author {
    void *context;
    /// Before a command of this person, with nothing changed yet: whether the author has room for
    /// it, and for `more_edits` after it that write and delete so many bytes in all. `edits` are as
    /// the app gave them, so some may write a little less. What is not BLK_OK refuses the command.
    blk_result (*fits)(void *context, const blk_edit *edits, uint32_t count, uint32_t more_edits,
        uint64_t more_written, uint64_t more_deleted);
    /// Before each change of this person, while the old text can be read. It cannot fail. It
    /// answers what the count was: it goes up by the bytes that go out and the ones that come in.
    /// `starts`: undo may be asked to come back to here.
    uint32_t (*change)(
        void *context, uint64_t start, uint64_t end, uint64_t written_bytes, uint32_t starts);
    /// Takes back what this person did from one count to another, or does it again, with commands
    /// `of_others`. A step may take several calls, and all of it is done in the last one, or
    /// nothing if that one is refused. `missing_bytes` is for the document to grow.
    blk_result (*undo)(
        void *context, uint32_t first, uint32_t end, uint32_t flags, uint64_t *missing_bytes);
} bk_author;

typedef struct bk_authorship {
    bk_author author;       // Without functions, there is none.
    uint64_t versions;      // How many of the document were of others.
    uint64_t content;       // A number of the text before this one never comes back.
    uint64_t content_first; // The one of the text when this author came, or when the last one left.
    uint32_t forgotten;     // Where the counts end that are of a record that was forgotten.
    bool is_undoing;        // What the author writes now is of this person.
    bool is_of_others;      // During a command, whether another person did it.
    bool goes_on;           // The last record ends in the count of now.
} bk_authorship;

/// NULL takes it away. What there was to undo is forgotten. BK_BUSY in the middle of a command.
bk_result bk_author_set(bk_document *document, const bk_author *author);
bool bk_author_is_on(const bk_document *document);

/// Asks `fits`.
bk_result bk_author_fits(const bk_document *document, const blk_edit *edits, uint32_t count,
    uint32_t more_edits, uint64_t more_written, uint64_t more_deleted);

/// How many new records a command of this person needs: one, or none if it goes on with the last.
uint32_t bk_author_records(const bk_document *document, bool continues);

/// Tells a change to the author, before it is done, and puts it in a record. `opened` has the tag
/// and the flags of a new one. Answers whether there is a new one.
bool bk_author_change(
    bk_document *document, const blk_edit *edit, uint64_t written_bytes, bk_record opened);

/// After a command of others.
void bk_author_others(bk_document *document);
/// After one that changes nothing here, as the deletion of what this person deleted too. The text
/// is the same, but undo and redo will not give back any of the ones before.
void bk_author_others_unseen(bk_document *document);

/// Whether undo and redo do not give back that number of the text, as others did something after
/// it.
bool bk_author_forgets(const bk_document *document, uint64_t content);

/// Asks the author for a whole step: some records of the end of undo, or of the start of redo.
bk_result bk_author_undo(
    bk_document *document, uint32_t count, uint32_t flags, uint64_t *missing_bytes);
