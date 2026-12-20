// Every change of a document: edits, undo and redo. Each one is done whole, or not at all.
#pragma once

#include "base/result.h"
#include "text/document.h"
#include "text/room.h"

#include <stdbool.h>
#include <stdint.h>

/// Changes the bytes from `start` to `end` for a text.
typedef struct blk_edit {
    uint64_t start;
    uint64_t end;
    const uint8_t *text; // Copied. It may be NULL if it has no bytes.
    uint64_t text_bytes;
    bool moves_anchors; // Also the ones that would stay, to the end of the new text.
} blk_edit;

/// One command.
typedef struct blk_edit_batch {
    const blk_edit
        *edits; // From the first place to the last one, and without two over the same text.
    uint32_t count;
    uint32_t tag;   // Of the app. Undo gives it back, so it can undo the same in other documents.
    bool continues; // It is undone together with the one before it.
    bool forgets;   // It may forget the oldest undo to have room, as a key has to.
} blk_edit_batch;

/// All the places are the ones of the text before the command. The last edit is done first, so in
/// `changes` every place is right at its moment.
blk_result blk_document_edit(
    blk_document *document, const blk_edit_batch *batch, blk_answer *answer);

/// Changes what is written at the end of each line when saving. It can be undone, with the command
/// before it if it `continues`.
blk_result blk_document_newline_set(
    blk_document *document, bool is_pair, bool continues, blk_answer *answer);

/// Undo and redo one group. BLK_NOTHING_TO_DO if there is none.
blk_result blk_document_undo(blk_document *document, blk_answer *answer);
blk_result blk_document_redo(blk_document *document, blk_answer *answer);
