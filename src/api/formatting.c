// The part of `blinky.h` about formatting. `src/features/formatting.h` decides, and here is what
// the editor and its document did.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "features/formatting.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/reader.h"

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
    bk_formatting_edited(&self->inside, (bk_line){change->end_old.of[BK_SUM_BREAKS]});
}

static void formatting_follow(void *context, const bk_reader *reader, const bk_change *change) {
    (void)reader;
    const api_formatting *self = context;
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(change->start.of[BK_SUM_BYTES] <= change->end_new.of[BK_SUM_BYTES]);
}

static bk_byte formatting_byte(const bk_reader *reader, bk_spot spot) {
    BK_ASSERT(spot.line.at <= bk_reader_end(reader).of[BK_SUM_BREAKS]);
    const bk_line_bytes line = bk_reader_line(reader, spot.line);
    BK_ASSERT(line.start <= line.end);
    const uint32_t size = line.end - line.start;
    const bk_byte byte = {line.start + (spot.column < size ? spot.column : size)};
    BK_ASSERT(byte.at <= line.end);
    return byte;
}

static bk_selection formatting_look(const api_formatting *self) {
    bk_editor *editor = bk_api_editor(self->editor);
    BK_ASSERT(!editor->is_in_sequence);
    bk_editor_follow(editor);
    BK_ASSERT(editor->cursors.count > 0);
    return bk_cursor_selection(&editor->cursors.cursors[0]);
}

static bool formatting_options_are_good(const blk_formatting_options *options) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(FORMATTING_FLAGS == 3U);
    if (options->size != sizeof(*options)) return false;
    if ((options->flags & ~FORMATTING_FLAGS) != 0) return false;
    if (options->allocator.allocate == NULL || options->allocator.release == NULL) return false;
    BK_ASSERT(options->size > 0);
    return options->editor != NULL;
}

blk_result blk_formatting_flags_set(blk_formatting *formatting, uint32_t flags) {
    api_formatting *self = formatting_of(formatting);
    if ((flags & ~FORMATTING_FLAGS) != 0) return BLK_INVALID;
    self->inside.is_on_type = (flags & BLK_FORMATTING_ON_TYPE) != 0;
    self->inside.is_on_paste = (flags & BLK_FORMATTING_ON_PASTE) != 0;
    bk_formatting_cancel(&self->inside);
    BK_ASSERT(self->inside.request.cause == BK_FORMATTING_CAUSE_NONE);
    return BLK_OK;
}

blk_result blk_formatting_create(
    const blk_formatting_options *options, blk_formatting **formatting) {
    BK_ASSERT(formatting != NULL);
    if (!formatting_options_are_good(options)) return BLK_INVALID;
    if (bk_api_editor_formatting(options->editor) != NULL) return BLK_BUSY;
    if (bk_api_editor(options->editor)->is_in_sequence) return BLK_BUSY;
    const blk_allocator *allocator = &options->allocator;
    api_formatting *self = allocator->allocate(
        allocator->context, sizeof(*self), BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (self == NULL) return BLK_OUT_OF_MEMORY;
    *self = (api_formatting){.allocator = *allocator, .editor = options->editor};
    const bk_follower follower = {
        .context = self, .leave = formatting_leave, .follow = formatting_follow};
    const bk_result added = bk_followers_add(bk_api_editor(options->editor)->document, &follower);
    if (added != BK_OK) {
        allocator->release(allocator->context, self, sizeof(*self), BK_ARENA_ALIGNMENT_BYTES_MAX);
        return bk_api_result(added);
    }
    self->last = formatting_look(self);
    *formatting = (blk_formatting *)self;
    bk_api_editor_formatting_set(options->editor, *formatting);
    const blk_result flagged = blk_formatting_flags_set(*formatting, options->flags);
    BK_ASSERT(flagged == BLK_OK);
    BK_ASSERT(self->inside.request.number == 0);
    return BLK_OK;
}

void blk_formatting_destroy(blk_formatting *formatting) {
    api_formatting *self = formatting_of(formatting);
    const blk_allocator allocator = self->allocator;
    BK_ASSERT(bk_api_editor_formatting(self->editor) == formatting);
    bk_api_editor_formatting_set(self->editor, NULL);
    bk_followers_remove(bk_api_editor(self->editor)->document, self);
    BK_ASSERT(bk_api_editor_formatting(self->editor) == NULL);
    allocator.release(allocator.context, self, sizeof(*self), BK_ARENA_ALIGNMENT_BYTES_MAX);
}

blk_result blk_formatting_letters_set(blk_formatting *formatting, blk_piece letters) {
    api_formatting *self = formatting_of(formatting);
    if (letters.text == NULL && letters.text_bytes > 0) return BLK_INVALID;
    if (letters.text_bytes > INT32_MAX) return BLK_INVALID;
    if (!bk_api_text_is_good(letters.text, letters.text_bytes)) return BLK_INVALID;
    const bk_name name = {.text = letters.text, .size = (uint32_t)letters.text_bytes};
    BK_ASSERT(name.size == letters.text_bytes);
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
    if (state->size != sizeof(*state)) return BLK_INVALID;
    const bk_formatting_request *request = &self->inside.request;
    *state = (blk_formatting_state){.size = sizeof(*state)};
    if (request->cause == BK_FORMATTING_CAUSE_NONE) return BLK_OK;
    BK_ASSERT(request->number > 0);
    state->request = request->number;
    state->cause = (uint32_t)request->cause;
    state->letter = request->letter;
    state->start = request->start.at;
    state->end = request->end.at;
    BK_ASSERT(state->start <= state->end);
    return BLK_OK;
}

blk_result blk_formatting_answer(blk_formatting *formatting, uint32_t request,
    const blk_edit *edits, uint32_t count, blk_editor_answer *answer) {
    api_formatting *self = formatting_of(formatting);
    if (request == 0 || (edits == NULL && count > 0)) return BLK_INVALID;
    if (answer != NULL && answer->size != sizeof(*answer)) return BLK_INVALID;
    if (bk_api_editor(self->editor)->is_in_sequence) return BLK_BUSY;
    if (!bk_formatting_answer(&self->inside, request)) return BLK_NOTHING_TO_DO;
    BK_ASSERT(self->inside.request.cause == BK_FORMATTING_CAUSE_NONE);
    if (count == 0) return BLK_OK;
    BK_ASSERT(edits != NULL);
    const bk_do command = {.kind = BK_DO_EDITS, .edits = edits, .edits_count = count};
    const blk_result result = bk_api_editor_edits(self->editor, &command, answer);
    BK_ASSERT(self->inside.request.cause == BK_FORMATTING_CAUSE_NONE);
    return result;
}
