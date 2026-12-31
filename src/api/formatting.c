// The part of `blinky.h` about formatting. `src/features/formatting.h` decides, and here is what
// the editor and its document did.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "api/pieces.h"
#include "base/app_memory.h"
#include "base/app_structs.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/spots.h"
#include "features/formatting.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FORMATTING_FLAGS (BLK_FORMATTING_ON_TYPE | BLK_FORMATTING_ON_PASTE)

_Static_assert(BLK_FORMATTING_TYPED == (uint32_t)BK_FORMATTING_CAUSE_TYPED, "the same");
_Static_assert(BLK_FORMATTING_PASTED == (uint32_t)BK_FORMATTING_CAUSE_PASTED, "the same");
_Static_assert(BLK_FORMATTING_ASKED == (uint32_t)BK_FORMATTING_CAUSE_ASKED, "the same");

// One block of the allocator of the app.
typedef struct api_formatting {
    bk_formatting inside;
    blk_allocator allocator;
    uint64_t size_bytes;
    blk_editor *editor;
    bk_selection last; // The main one, after the last command.
} api_formatting;

static api_formatting *formatting_of(blk_formatting *formatting) {
    BK_ASSERT(formatting != NULL);
    api_formatting *same = (api_formatting *)formatting;
    BK_ASSERT(same->editor != NULL);
    BK_ASSERT(same->allocator.release != NULL);
    return same;
}

static void formatting_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool moves_all) {
    (void)reader;
    (void)moves_all;
    api_formatting *self = context;
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(change->start.of[BK_SUM_BYTES] <= change->end_old.of[BK_SUM_BYTES]);
    bk_formatting_edited(&self->inside, (bk_line){change->start.of[BK_SUM_BREAKS]},
        (bk_byte){change->start.of[BK_SUM_BYTES]});
}

static void formatting_follow(void *context, const bk_reader *reader, const bk_change *change) {
    (void)reader;
    const api_formatting *self = context;
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(change->start.of[BK_SUM_BYTES] <= change->end_new.of[BK_SUM_BYTES]);
}

// The spot may be of before an edit that left its line shorter, or that put another line there: a
// whole one that was pasted. Then it is the end of the line, or the start of the letter.
static bk_byte formatting_byte(const bk_reader *reader, bk_spot spot) {
    BK_ASSERT(spot.line.at <= bk_reader_end(reader).of[BK_SUM_BREAKS]);
    const bk_line_bytes line = bk_reader_line(reader, spot.line);
    BK_ASSERT(line.start <= line.end);
    const uint64_t byte = bk_spot_byte(reader, spot);
    if (byte >= line.end) return (bk_byte){line.end};
    uint32_t place = (uint32_t)byte;
    while (place > line.start && !bk_reader_is_place(reader, place)) place -= 1;
    if (place < byte) BK_SEEN(FORMAT_IN_LETTER);
    return (bk_byte){place};
}

static bk_selection formatting_look(const api_formatting *self) {
    bk_editor *editor = bk_api_editor(self->editor);
    BK_ASSERT(!editor->is_in_sequence);
    bk_editor_follow(editor);
    BK_ASSERT(editor->cursors.count > 0);
    return bk_cursor_selection(&editor->cursors.cursors[0]);
}

static blk_result formatting_options_check(const blk_formatting_options *options) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(FORMATTING_FLAGS == 3U);
    if ((options->flags & ~FORMATTING_FLAGS) != 0) return BLK_UNSUPPORTED;
    return options->editor != NULL ? BLK_OK : BLK_INVALID;
}

blk_result blk_formatting_flags_set(blk_formatting *formatting, uint32_t flags) {
    api_formatting *self = formatting_of(formatting);
    if ((flags & ~FORMATTING_FLAGS) != 0) return BLK_UNSUPPORTED;
    self->inside.is_on_type = (flags & BLK_FORMATTING_ON_TYPE) != 0;
    self->inside.is_on_paste = (flags & BLK_FORMATTING_ON_PASTE) != 0;
    bk_formatting_cancel(&self->inside);
    BK_ASSERT(self->inside.request.cause == BK_FORMATTING_CAUSE_NONE);
    return BLK_OK;
}

uint32_t blk_formatting_flags_get(const blk_formatting *formatting) {
    BK_ASSERT(formatting != NULL);
    const bk_formatting *inside = &((const api_formatting *)formatting)->inside;
    const uint32_t flags = (inside->is_on_type ? BLK_FORMATTING_ON_TYPE : 0U) |
                           (inside->is_on_paste ? BLK_FORMATTING_ON_PASTE : 0U);
    BK_ASSERT((flags & ~FORMATTING_FLAGS) == 0);
    return flags;
}

blk_result blk_formatting_create(
    const blk_formatting_options *options, blk_formatting **formatting) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(formatting != NULL);
    blk_formatting_options own;
    blk_result known = bk_app_formatting_options_read(&own, options);
    if (known == BLK_OK) known = formatting_options_check(&own);
    if (known != BLK_OK) return known;
    if (bk_api_editor_formatting(own.editor) != NULL) return BLK_BUSY;
    if (bk_api_editor(own.editor)->is_in_sequence) return BLK_BUSY;
    bk_arena arena = bk_arena_measure();
    (void)bk_arena_take(&arena, sizeof(api_formatting), alignof(api_formatting));
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_formatting *self = bk_arena_take(&arena, sizeof(api_formatting), alignof(api_formatting));
    bk_arena_seal(&arena);
    *self = (api_formatting){
        .allocator = own.allocator, .size_bytes = arena.size_bytes, .editor = own.editor};
    const bk_follower follower = {
        .context = self, .leave = formatting_leave, .follow = formatting_follow};
    const bk_result added = bk_followers_add(bk_api_editor(own.editor)->document, &follower);
    if (added != BK_OK) {
        bk_app_memory_release(&own.allocator, self, arena.size_bytes);
        return bk_api_result(added);
    }
    self->last = formatting_look(self);
    *formatting = (blk_formatting *)self;
    bk_api_editor_formatting_set(own.editor, *formatting);
    const blk_result flagged = blk_formatting_flags_set(*formatting, own.flags);
    BK_ASSERT(flagged == BLK_OK);
    BK_ASSERT(self->inside.request.number == 0);
    return BLK_OK;
}

void blk_formatting_destroy(blk_formatting *formatting) {
    api_formatting *self = formatting_of(formatting);
    BK_ASSERT(bk_api_editor_formatting(self->editor) == formatting);
    bk_api_editor_formatting_set(self->editor, NULL);
    bk_followers_remove(bk_api_editor(self->editor)->document, self);
    BK_ASSERT(bk_api_editor_formatting(self->editor) == NULL);
    bk_app_memory_release(&self->allocator, self, self->size_bytes);
}

blk_result blk_formatting_letters_set(blk_formatting *formatting, blk_piece letters) {
    api_formatting *self = formatting_of(formatting);
    if (!bk_api_piece_is_good(&letters)) return BLK_INVALID;
    const bk_name name = bk_api_piece_name(&letters);
    return bk_formatting_letters_set(&self->inside, name) ? BLK_OK : BLK_LIMIT_REACHED;
}

void bk_api_formatting_did(
    blk_formatting *formatting, uint32_t typed_last, bool is_paste, bk_spot paste_start) {
    api_formatting *self = formatting_of(formatting);
    BK_ASSERT(typed_last == 0 || !is_paste);
    const bk_editor *editor = bk_api_editor(self->editor);
    BK_ASSERT(!editor->is_in_sequence);
    const bk_selection now = formatting_look(self);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_byte place = formatting_byte(&reader, now.place);
    // With several cursors, what the others took out may leave the text without that line.
    const bool is_start = is_paste &&
                          paste_start.line.at <= bk_reader_end(&reader).of[BK_SUM_BREAKS];
    bk_byte start = is_start ? formatting_byte(&reader, paste_start) : place;
    if (start.at > place.at) start = place;
    const bk_formatting_change change = {.typed_last = typed_last,
        .is_paste = is_paste,
        .has_moved = !bk_spot_is_same(now.anchor, self->last.anchor) ||
                     !bk_spot_is_same(now.place, self->last.place),
        .is_one_cursor = editor->cursors.count == 1U,
        .has_selection = !bk_selection_is_empty(&now),
        .start = start,
        .end = place,
        .place = place,
        .line = now.place.line};
    self->last = now;
    bk_formatting_did(&self->inside, &change);
}

blk_result blk_formatting_ask(blk_formatting *formatting, const blk_range *range) {
    api_formatting *self = formatting_of(formatting);
    const bk_editor *editor = bk_api_editor(self->editor);
    if (editor->is_in_sequence) return BLK_BUSY;
    const bk_reader reader = bk_document_reader(editor->document);
    const uint32_t bytes = bk_reader_end(&reader).of[BK_SUM_BYTES];
    const blk_range asked = range == NULL ? (blk_range){.start = 0, .end = bytes} : *range;
    if (asked.start > asked.end || asked.end > bytes) return BLK_INVALID;
    if (!bk_reader_is_place(&reader, (uint32_t)asked.start)) return BLK_INVALID;
    if (!bk_reader_is_place(&reader, (uint32_t)asked.end)) return BLK_INVALID;
    self->last = formatting_look(self);
    const bk_byte end = {(uint32_t)asked.end};
    const bk_line line = {bk_reader_place(&reader, end).of[BK_SUM_BREAKS]};
    bk_formatting_ask(&self->inside, (bk_byte){(uint32_t)asked.start}, end, line);
    BK_ASSERT(self->inside.request.cause == BK_FORMATTING_CAUSE_ASKED);
    BK_ASSERT(self->inside.request.number > 0);
    return BLK_OK;
}

void blk_formatting_cancel(blk_formatting *formatting) {
    api_formatting *self = formatting_of(formatting);
    bk_formatting_cancel(&self->inside);
    BK_ASSERT(self->inside.request.cause == BK_FORMATTING_CAUSE_NONE);
}

blk_result blk_formatting_state_get(blk_formatting *formatting, blk_formatting_state *state) {
    api_formatting *self = formatting_of(formatting);
    BK_ASSERT(state != NULL);
    const blk_result known = bk_app_formatting_state_fits(state);
    if (known != BLK_OK) return known;
    const bk_formatting_request *request = &self->inside.request;
    blk_formatting_state own = {.cause = 0};
    if (request->cause != BK_FORMATTING_CAUSE_NONE) {
        BK_ASSERT(request->number > 0);
        own = (blk_formatting_state){.request = request->number,
            .cause = (uint32_t)request->cause,
            .letter = request->letter,
            .start = request->start.at,
            .end = request->end.at};
    }
    BK_ASSERT(own.start <= own.end);
    bk_app_formatting_state_write(state, &own);
    return BLK_OK;
}

static blk_result formatting_edits_check(const blk_edit *edits, uint32_t count) {
    BK_ASSERT(edits != NULL || count == 0);
    BK_ASSERT(BLK_EDIT_MOVES_ANCHORS != 0);
    for (uint32_t index = 0; index < count; index += 1) {
        if ((edits[index].flags & ~BLK_EDIT_MOVES_ANCHORS) != 0) return BLK_UNSUPPORTED;
        if (edits[index].reserved != 0) return BLK_UNSUPPORTED;
    }
    return BLK_OK;
}

// The last place that the edits touch. They may come in any order.
static uint64_t formatting_edits_end(const blk_edit *edits, uint32_t count) {
    BK_ASSERT(edits != NULL || count == 0);
    uint64_t end = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        if (edits[index].start > end) end = edits[index].start;
        if (edits[index].end > end) end = edits[index].end;
    }
    BK_ASSERT(count > 0 || end == 0);
    return end;
}

blk_result blk_formatting_answer(blk_formatting *formatting, uint32_t request,
    const blk_edit *edits, uint32_t count, blk_editor_answer *answer) {
    api_formatting *self = formatting_of(formatting);
    if (request == 0 || (edits == NULL && count > 0)) return BLK_INVALID;
    blk_result known = formatting_edits_check(edits, count);
    if (known != BLK_OK) return known;
    known = answer == NULL ? BLK_OK : bk_app_editor_answer_fits(answer);
    if (known != BLK_OK) return known;
    if (bk_api_editor(self->editor)->is_in_sequence) return BLK_BUSY;
    const bk_formatting_request asked = self->inside.request;
    const uint64_t end = formatting_edits_end(edits, count);
    if (!bk_formatting_answer(&self->inside, request, end)) return BLK_NOTHING_TO_DO;
    BK_ASSERT(self->inside.request.cause == BK_FORMATTING_CAUSE_NONE);
    if (count == 0) return BLK_OK;
    BK_ASSERT(edits != NULL);
    const blk_result result = blk_editor_edit(self->editor, edits, count, answer);
    BK_ASSERT(self->inside.request.cause == BK_FORMATTING_CAUSE_NONE);
    // The text is as it was, so the answer is still good: the app may reserve and give it again.
    if (result != BLK_OK && result != BLK_NOTHING_TO_DO) self->inside.request = asked;
    return result;
}
