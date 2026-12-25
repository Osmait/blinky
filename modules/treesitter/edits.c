#include "treesitter/edits.h"

#include "base/assert.h"
#include "base/pieces.h"
#include "blinky.h"
#include "treesitter/parse.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <tree_sitter/api.h>

#define CHANGES_READ 16U // At a time.
// Each cursor may have an edit of its own up to here. The other half is for the commands that come
// while a text is read, which have at least one.
#define PIECES_MAX (TS_EDITS_MAX / 2U)

// False if it is not between two letters.
static bool point_of(const blk_text *text, uint32_t byte, TSPoint *point) {
    BK_ASSERT(point != NULL);
    blk_place place = {.byte = 0};
    if (blk_text_place(text, byte, &place) != BLK_OK) return false;
    uint64_t start = 0;
    uint64_t end = 0;
    const blk_result line = blk_text_line(text, place.line, &start, &end);
    BK_ASSERT(line == BLK_OK);
    *point = (TSPoint){.row = (uint32_t)place.line, .column = byte - (uint32_t)start};
    return true;
}

// What a command did, both as one edit and as the pieces that are different.
typedef struct edits_work {
    TSInputEdit whole;
    bk_pieces pieces;
    bk_piece list[PIECES_MAX];
    bool is_apart; // All of the pieces fit.
} edits_work;

// One more change of a command, in the text that the ones before left.
static void whole_join(TSInputEdit *edit, uint32_t start, uint32_t end_old, uint32_t end_new) {
    BK_ASSERT(start <= end_old);
    BK_ASSERT(start <= end_new);
    if (start < edit->start_byte) edit->start_byte = start;
    if (end_old > edit->new_end_byte) {
        edit->old_end_byte += end_old - edit->new_end_byte;
        edit->new_end_byte = end_old;
    }
    edit->new_end_byte = edit->new_end_byte - end_old + end_new;
}

// The changes of a command are one after the other, each one in the text that the last one left,
// and nobody has those texts any more.
static void changes_read(edits_work *work, const blk_document *document) {
    blk_change changes[CHANGES_READ];
    const uint32_t count = blk_document_changes_from(document, 0, changes, CHANGES_READ);
    BK_ASSERT(count > 0);
    // Nothing changed yet, just where the first one starts.
    const uint32_t first = (uint32_t)changes[0].start.byte;
    work->whole = (TSInputEdit){.start_byte = first, .old_end_byte = first, .new_end_byte = first};
    work->pieces = (bk_pieces){.list = work->list, .list_max = PIECES_MAX};
    work->is_apart = true;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t place = index % CHANGES_READ;
        if (index > 0 && place == 0) {
            const uint32_t same = blk_document_changes_from(document, index, changes, CHANGES_READ);
            BK_ASSERT(same == count);
        }
        const uint32_t start = (uint32_t)changes[place].start.byte;
        const uint32_t end_old = (uint32_t)changes[place].end_old.byte;
        const uint32_t end_new = (uint32_t)changes[place].end_new.byte;
        whole_join(&work->whole, start, end_old, end_new);
        work->is_apart = work->is_apart && bk_pieces_add(&work->pieces, start, end_old, end_new);
    }
}

// False if `before` is not the text before that command, so nobody knows what changed.
static bool whole_place(TSInputEdit *edit, const blk_text *before, const blk_text *now) {
    BK_ASSERT(edit->start_byte <= edit->old_end_byte);
    BK_ASSERT(edit->start_byte <= edit->new_end_byte);
    const uint64_t bytes = blk_text_end(before).byte;
    if (edit->old_end_byte > bytes) return false;
    if (bytes - edit->old_end_byte + edit->new_end_byte != blk_text_end(now).byte) return false;
    return point_of(now, edit->start_byte, &edit->start_point) &&
           point_of(before, edit->old_end_byte, &edit->old_end_point) &&
           point_of(now, edit->new_end_byte, &edit->new_end_point);
}

// One piece, when the ones after it are done and the ones before it are not: up to its start the
// text is still the one of before. It is inside of a key, and with many cursors there are many, so
// it looks for no place twice.
static bool piece_place(
    const bk_piece *piece, const blk_text *before, const blk_text *now, TSInputEdit *edit) {
    const uint32_t bytes = piece->end_new - piece->start_new;
    BK_ASSERT(piece->start_old <= piece->end_old);
    BK_ASSERT(piece->start_new <= piece->end_new);
    *edit = (TSInputEdit){.start_byte = piece->start_old,
        .old_end_byte = piece->end_old,
        .new_end_byte = piece->start_old + bytes};
    if (!point_of(before, piece->start_old, &edit->start_point)) return false;
    edit->old_end_point = edit->start_point;
    const bool is_longer = piece->end_old > piece->start_old;
    if (is_longer && !point_of(before, piece->end_old, &edit->old_end_point)) return false;
    // Its new letters are as far from its start as in the text of now.
    edit->new_end_point = edit->start_point;
    edit->new_end_point.column += bytes;
    if (bytes == 0) return true;
    blk_place from = {.byte = 0};
    blk_place to = {.byte = 0};
    if (blk_text_place(now, piece->start_new, &from) != BLK_OK) return false;
    if (blk_text_place(now, piece->end_new, &to) != BLK_OK) return false;
    if (to.line == from.line) return true;
    if (!point_of(now, piece->end_new, &edit->new_end_point)) return false;
    edit->new_end_point.row = edit->start_point.row + (uint32_t)(to.line - from.line);
    return true;
}

void bk_ts_edits_command(bk_ts_edits *edits, blk_document *document, const blk_text *before) {
    BK_ASSERT(!edits->is_lost);
    BK_ASSERT(before != NULL);
    const blk_text *now = blk_document_text(document);
    edits_work work;
    changes_read(&work, document);
    if (!whole_place(&work.whole, before, now)) {
        edits->is_lost = true;
        return;
    }
    const uint32_t had = edits->count;
    const uint32_t count = work.pieces.count;
    // From the last one, so that none moves the ones that are left.
    bool is_apart = work.is_apart && count > 1 && had + count <= PIECES_MAX;
    for (uint32_t index = count; is_apart && index > 0; index -= 1) {
        TSInputEdit edit;
        is_apart = piece_place(&work.list[index - 1U], before, now, &edit);
        if (is_apart) bk_ts_edits_add(edits, &edit);
    }
    if (is_apart) return;
    edits->count = had;
    bk_ts_edits_add(edits, &work.whole);
}
