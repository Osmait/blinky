// The part of `blinky.h` about the signatures of a function. `src/features/signatures.h` decides,
// and here is what the editor did.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "features/signatures.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FLAGS_ALL (BLK_SIGNATURES_AUTOMATIC | BLK_SIGNATURES_CYCLE)

_Static_assert(BLK_SIGNATURES_INVOKED == (uint32_t)BK_SIGNATURES_CAUSE_INVOKED, "the same");
_Static_assert(BLK_SIGNATURES_LETTER == (uint32_t)BK_SIGNATURES_CAUSE_LETTER, "the same");
_Static_assert(BLK_SIGNATURES_CHANGE == (uint32_t)BK_SIGNATURES_CAUSE_CHANGE, "the same");

// One block of the allocator of the app.
typedef struct api_signatures {
    bk_signatures inside;
    blk_allocator allocator;
    blk_editor *editor;
    uint64_t last_version; // Of the document, and of the cursors, after the last command.
    uint64_t last_hash;
} api_signatures;

static api_signatures *signatures_of(blk_signatures *signatures) {
    BK_ASSERT(signatures != NULL);
    api_signatures *same = (api_signatures *)signatures;
    BK_ASSERT(same->editor != NULL);
    BK_ASSERT(same->allocator.release != NULL);
    return same;
}

static uint64_t hash_spot(uint64_t hash, bk_spot spot) {
    const uint64_t key = ((uint64_t)spot.line.at << 32U) | spot.column;
    BK_ASSERT(key >> 32U == spot.line.at);
    BK_ASSERT((uint32_t)key == spot.column);
    return (hash ^ (hash >> 32U) ^ key) * 0x9E3779B97F4A7C15ULL;
}

// Two equal ones are, but for one in many millions, the same cursors.
static uint64_t cursors_hash(const bk_editor *editor) {
    uint64_t hash = editor->cursors.count;
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->cursors.cursors != NULL);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection one = bk_cursor_selection(&editor->cursors.cursors[index]);
        hash = hash_spot(hash_spot(hash, one.anchor), one.place);
    }
    return hash;
}

static void signatures_look(api_signatures *self) {
    bk_editor *editor = bk_api_editor(self->editor);
    BK_ASSERT(editor != NULL);
    BK_ASSERT(!editor->is_in_sequence);
    bk_editor_follow(editor);
    self->last_version = editor->document->version;
    self->last_hash = cursors_hash(editor);
}

static bool signature_letters_are_good(blk_piece piece) {
    BK_ASSERT(piece.text != NULL || piece.text_bytes == 0);
    if (piece.text_bytes > INT32_MAX) return false;
    BK_ASSERT(piece.text_bytes < UINT32_MAX);
    return bk_api_text_is_good(piece.text, piece.text_bytes);
}

static bool signatures_options_are_good(const blk_signatures_options *options) {
    BK_ASSERT(options != NULL);
    if (options->size != sizeof(*options) || (options->flags & ~FLAGS_ALL) != 0) return false;
    if (options->allocator.allocate == NULL || options->allocator.release == NULL) return false;
    BK_ASSERT(options->size > 0);
    return options->editor != NULL;
}

static void flags_put(api_signatures *self, uint32_t flags) {
    BK_ASSERT((flags & ~FLAGS_ALL) == 0);
    BK_ASSERT(self->editor != NULL);
    bk_signatures_options_set(&self->inside, (flags & BLK_SIGNATURES_AUTOMATIC) != 0,
        (flags & BLK_SIGNATURES_CYCLE) != 0);
}

blk_result blk_signatures_create(
    const blk_signatures_options *options, blk_signatures **signatures) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(signatures != NULL);
    if (!signatures_options_are_good(options)) return BLK_INVALID;
    if (bk_api_editor_signatures(options->editor) != NULL) return BLK_BUSY;
    if (bk_api_editor(options->editor)->is_in_sequence) return BLK_BUSY;
    const blk_allocator *allocator = &options->allocator;
    api_signatures *self = allocator->allocate(
        allocator->context, sizeof(*self), BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (self == NULL) return BLK_OUT_OF_MEMORY;
    *self = (api_signatures){
        .inside = bk_signatures_create(), .allocator = *allocator, .editor = options->editor};
    flags_put(self, options->flags);
    signatures_look(self);
    bk_api_editor_signatures_set(options->editor, (blk_signatures *)self);
    *signatures = (blk_signatures *)self;
    return BLK_OK;
}

void blk_signatures_destroy(blk_signatures *signatures) {
    api_signatures *self = signatures_of(signatures);
    const blk_allocator allocator = self->allocator;
    BK_ASSERT(bk_api_editor_signatures(self->editor) == signatures);
    bk_api_editor_signatures_set(self->editor, NULL);
    BK_ASSERT(bk_api_editor_signatures(self->editor) == NULL);
    allocator.release(allocator.context, self, sizeof(*self), BK_ARENA_ALIGNMENT_BYTES_MAX);
}

blk_result blk_signatures_flags_set(blk_signatures *signatures, uint32_t flags) {
    api_signatures *self = signatures_of(signatures);
    if ((flags & ~FLAGS_ALL) != 0) return BLK_INVALID;
    flags_put(self, flags);
    BK_ASSERT(self->inside.is_cycling == ((flags & BLK_SIGNATURES_CYCLE) != 0));
    return BLK_OK;
}

blk_result blk_signatures_letters_set(
    blk_signatures *signatures, blk_piece letters, blk_piece again) {
    api_signatures *self = signatures_of(signatures);
    if (!signature_letters_are_good(letters) || !signature_letters_are_good(again))
        return BLK_INVALID;
    const bk_name first = {.text = letters.text, .size = (uint32_t)letters.text_bytes};
    const bk_name second = {.text = again.text, .size = (uint32_t)again.text_bytes};
    BK_ASSERT(first.size == letters.text_bytes);
    BK_ASSERT(second.size == again.text_bytes);
    return bk_signatures_letters_set(&self->inside, first, second) ? BLK_OK : BLK_LIMIT_REACHED;
}

void bk_api_signatures_did(blk_signatures *signatures, bool is_mouse, uint32_t typed_last) {
    api_signatures *self = signatures_of(signatures);
    const uint64_t version = self->last_version;
    const uint64_t hash = self->last_hash;
    BK_ASSERT(!is_mouse || typed_last == 0);
    signatures_look(self);
    BK_ASSERT(self->last_version >= version);
    const bk_signatures_change change = {.has_text = self->last_version != version,
        .has_moved = self->last_hash != hash,
        .is_mouse = is_mouse,
        .typed_last = typed_last};
    bk_signatures_did(&self->inside, &change);
}

void blk_signatures_follow(blk_signatures *signatures) {
    api_signatures *self = signatures_of(signatures);
    BK_ASSERT(bk_api_editor_signatures(self->editor) == signatures);
    if (bk_api_editor(self->editor)->is_in_sequence) return;
    BK_ASSERT(self->last_version <= bk_api_editor(self->editor)->document->version);
    bk_api_signatures_did(signatures, false, 0);
}

void blk_signatures_tick(blk_signatures *signatures) {
    api_signatures *self = signatures_of(signatures);
    const bool was_waiting = self->inside.is_waiting;
    bk_signatures_tick(&self->inside);
    BK_ASSERT(!self->inside.is_waiting);
    BK_ASSERT(!was_waiting || bk_signatures_is_asked(&self->inside));
}

void blk_signatures_ask(blk_signatures *signatures) {
    api_signatures *self = signatures_of(signatures);
    bk_signatures_ask(&self->inside);
    BK_ASSERT(bk_signatures_is_asked(&self->inside));
    BK_ASSERT(self->inside.request.number > 0);
}

void blk_signatures_cancel(blk_signatures *signatures) {
    api_signatures *self = signatures_of(signatures);
    bk_signatures_cancel(&self->inside);
    BK_ASSERT(self->inside.seen.request == 0);
    BK_ASSERT(!bk_signatures_is_asked(&self->inside));
}

blk_result blk_signatures_state_get(blk_signatures *signatures, blk_signatures_state *state) {
    api_signatures *self = signatures_of(signatures);
    BK_ASSERT(state != NULL);
    if (state->size != sizeof(*state)) return BLK_INVALID;
    const bk_signatures *inside = &self->inside;
    *state = (blk_signatures_state){.size = sizeof(*state),
        .seen = inside->seen.request,
        .count = inside->seen.count,
        .active = inside->seen.active,
        .is_waiting = inside->is_waiting ? 1U : 0U,
        .turn = inside->turn};
    if (!bk_signatures_is_asked(inside)) return BLK_OK;
    BK_ASSERT(inside->request.number > 0);
    state->request = inside->request.number;
    state->cause = (uint32_t)inside->request.cause;
    state->letter = inside->request.letter;
    state->is_again = inside->request.is_again ? 1U : 0U;
    bk_editor *editor = bk_api_editor(self->editor);
    bk_editor_follow(editor);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_selection main = bk_cursor_selection(&editor->cursors.cursors[0]);
    const uint32_t start = bk_line_start(&reader, main.place.line).of[BK_SUM_UNITS];
    const bk_byte line = {bk_reader_line(&reader, main.place.line).start};
    const bk_byte place = {line.at + main.place.column};
    state->line = main.place.line.at;
    state->unit = bk_reader_place(&reader, place).of[BK_SUM_UNITS] - start;
    return BLK_OK;
}

blk_result blk_signatures_answer(
    blk_signatures *signatures, uint32_t request, uint32_t count, uint32_t active) {
    api_signatures *self = signatures_of(signatures);
    if (request == 0) return BLK_INVALID;
    const uint32_t best = active < count ? active : 0;
    const bool is_used = bk_signatures_answer(&self->inside, request, count, best);
    BK_ASSERT(!is_used || !bk_signatures_is_asked(&self->inside));
    BK_ASSERT(!is_used || self->inside.seen.count == count);
    return is_used ? BLK_OK : BLK_NOTHING_TO_DO;
}

void blk_signatures_select(blk_signatures *signatures, uint32_t is_next) {
    api_signatures *self = signatures_of(signatures);
    BK_ASSERT(self->inside.seen.count == 0 || self->inside.seen.active < self->inside.seen.count);
    if (is_next != 0) {
        bk_signatures_next(&self->inside);
    } else {
        bk_signatures_previous(&self->inside);
    }
    BK_ASSERT(self->inside.seen.count == 0 || self->inside.seen.active < self->inside.seen.count);
}
