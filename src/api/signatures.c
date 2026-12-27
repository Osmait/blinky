// The part of `blinky.h` about the signatures of a function. `src/features/signatures.h` decides,
// and here is what the editor did.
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
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/spots.h"
#include "features/signatures.h"
#include "rules/names.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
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
    uint64_t size_bytes;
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

static void signatures_look(api_signatures *self) {
    bk_editor *editor = bk_api_editor(self->editor);
    BK_ASSERT(editor != NULL);
    BK_ASSERT(!editor->is_in_sequence);
    bk_editor_follow(editor);
    self->last_version = editor->document->version;
    self->last_hash = bk_cursors_hash(&editor->cursors, NULL);
}

static blk_result signatures_options_check(const blk_signatures_options *options) {
    BK_ASSERT(options != NULL);
    if ((options->flags & ~FLAGS_ALL) != 0) return BLK_UNSUPPORTED;
    return options->editor != NULL ? BLK_OK : BLK_INVALID;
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
    blk_signatures_options own;
    blk_result known = bk_app_signatures_options_read(&own, options);
    if (known == BLK_OK) known = signatures_options_check(&own);
    if (known != BLK_OK) return known;
    if (bk_api_editor_signatures(own.editor) != NULL) return BLK_BUSY;
    if (bk_api_editor(own.editor)->is_in_sequence) return BLK_BUSY;
    bk_arena arena = bk_arena_measure();
    (void)bk_arena_take(&arena, sizeof(api_signatures), alignof(api_signatures));
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_signatures *self = bk_arena_take(&arena, sizeof(api_signatures), alignof(api_signatures));
    bk_arena_seal(&arena);
    *self = (api_signatures){.inside = bk_signatures_create(),
        .allocator = own.allocator,
        .size_bytes = arena.size_bytes,
        .editor = own.editor};
    flags_put(self, own.flags);
    signatures_look(self);
    bk_api_editor_signatures_set(own.editor, (blk_signatures *)self);
    *signatures = (blk_signatures *)self;
    return BLK_OK;
}

void blk_signatures_destroy(blk_signatures *signatures) {
    api_signatures *self = signatures_of(signatures);
    BK_ASSERT(bk_api_editor_signatures(self->editor) == signatures);
    bk_api_editor_signatures_set(self->editor, NULL);
    BK_ASSERT(bk_api_editor_signatures(self->editor) == NULL);
    bk_app_memory_release(&self->allocator, self, self->size_bytes);
}

blk_result blk_signatures_flags_set(blk_signatures *signatures, uint32_t flags) {
    api_signatures *self = signatures_of(signatures);
    if ((flags & ~FLAGS_ALL) != 0) return BLK_UNSUPPORTED;
    flags_put(self, flags);
    BK_ASSERT(self->inside.is_cycling == ((flags & BLK_SIGNATURES_CYCLE) != 0));
    return BLK_OK;
}

uint32_t blk_signatures_flags_get(const blk_signatures *signatures) {
    BK_ASSERT(signatures != NULL);
    const bk_signatures *inside = &((const api_signatures *)signatures)->inside;
    const uint32_t flags = (inside->is_automatic ? BLK_SIGNATURES_AUTOMATIC : 0U) |
                           (inside->is_cycling ? BLK_SIGNATURES_CYCLE : 0U);
    BK_ASSERT((flags & ~FLAGS_ALL) == 0);
    return flags;
}

blk_result blk_signatures_letters_set(
    blk_signatures *signatures, blk_piece letters, blk_piece again) {
    api_signatures *self = signatures_of(signatures);
    if (!bk_api_piece_is_good(&letters) || !bk_api_piece_is_good(&again)) return BLK_INVALID;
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
    const blk_result known = bk_app_signatures_state_fits(state);
    if (known != BLK_OK) return known;
    // What was asked is of the place before the sequence, which hears of it at its end.
    if (bk_api_editor(self->editor)->is_in_sequence) return BLK_BUSY;
    const bk_signatures *inside = &self->inside;
    blk_signatures_state own = {.seen = inside->seen.request,
        .count = inside->seen.count,
        .active = inside->seen.active,
        .is_waiting = inside->is_waiting ? 1U : 0U,
        .turn = inside->turn};
    if (!bk_signatures_is_asked(inside)) {
        bk_app_signatures_state_write(state, &own);
        return BLK_OK;
    }
    BK_ASSERT(inside->request.number > 0);
    own.request = inside->request.number;
    own.cause = (uint32_t)inside->request.cause;
    own.letter = inside->request.letter;
    own.is_again = inside->request.is_again ? 1U : 0U;
    bk_editor *editor = bk_api_editor(self->editor);
    bk_editor_follow(editor);
    BK_ASSERT(editor->cursors.count > 0);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_selection main = bk_cursor_selection(&editor->cursors.cursors[0]);
    const bk_spot place = bk_spot_in_units(&reader, main.place);
    own.line = place.line.at;
    own.unit = place.column;
    bk_app_signatures_state_write(state, &own);
    return BLK_OK;
}

blk_result blk_signatures_answer(
    blk_signatures *signatures, uint32_t request, uint32_t count, uint32_t active) {
    api_signatures *self = signatures_of(signatures);
    if (request == 0) return BLK_INVALID;
    if (bk_api_editor(self->editor)->is_in_sequence) return BLK_BUSY;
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
