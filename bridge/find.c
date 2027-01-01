// The box of find over an editor. Each call goes to its end, as an app of another language has one
// answer for each question.
#include "bridge.h"
#include "check.h"
#include "inside.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define FIND_WORK 1000000U
#define FIND_REST 20000U // Of each time, less than a millisecond.
#define FIND_TURNS 35U   // A document grows 31 times at most.

static blk_result finding_make(blk_bridge_editor *self) {
    const blk_finding_options options = {.size = sizeof(options),
        .allocator = blk_bridge_allocator,
        .selections_max = self->owner->cursors_max,
        .looks = {
            .match = {.look = BLK_BRIDGE_LOOK_FOUND, .paint = BLK_PAINT_BACK | BLK_PAINT_RULER},
            .current = {
                .look = BLK_BRIDGE_LOOK_FOUND_CURRENT, .order = 1, .paint = BLK_PAINT_BACK}}};
    const blk_result result = blk_finding_create(&options, &self->finding);
    if (result != BLK_OK) self->finding = NULL;
    return result;
}

static blk_result finding_open(blk_bridge_editor *self) {
    if (self->is_finding) return BLK_OK;
    blk_result result = self->finding == NULL ? finding_make(self) : BLK_OK;
    if (result == BLK_OK) result = blk_finding_open(self->finding, self->editor);
    if (result != BLK_OK) return result;
    if (self->view != NULL) blk_view_finding_set(self->view->view, self->finding);
    self->is_finding = true;
    self->found_version = blk_bridge_document_info(self->owner).version;
    return BLK_OK;
}

static void finding_end(blk_bridge_editor *self) {
    while (blk_finding_step(self->finding, FIND_WORK) == 0) continue;
}

// Starts to search the text as it is now, if it is another one. BLK_BUSY if it has to end first.
static blk_result finding_start(blk_bridge_editor *self) {
    const uint64_t version = blk_bridge_document_info(self->owner).version;
    if (version == self->found_version) return BLK_OK;
    const blk_result result = blk_finding_do(self->finding, BLK_FINDING_SEARCH, 0);
    if (result == BLK_OK) self->found_version = version;
    return result;
}

// The matches of the text as it is now.
static blk_result finding_refresh(blk_bridge_editor *self) {
    finding_end(self);
    const blk_result result = finding_start(self);
    finding_end(self);
    return result;
}

bool blk_bridge_find_rest(blk_bridge_editor *self) {
    if (!self->is_finding) return true;
    const bool is_started = finding_start(self) != BLK_BUSY;
    return blk_finding_step(self->finding, FIND_REST) != 0 && is_started;
}

blk_result blk_bridge_find_ask(
    blk_bridge_editor *self, uint32_t flags, blk_piece text, blk_piece replacement) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner));
    blk_result result = finding_open(self);
    if (result != BLK_OK) return result;
    const blk_finding_asked asked = {
        .size = sizeof(asked), .flags = flags, .text = text, .replacement = replacement};
    result = blk_finding_change(self->finding, &asked);
    return result == BLK_NOTHING_TO_DO ? BLK_OK : result;
}

blk_result blk_bridge_find(
    blk_bridge_editor *self, uint32_t flags, blk_piece text, blk_piece replacement) {
    const blk_result result = blk_bridge_find_ask(self, flags, text, replacement);
    return result == BLK_OK ? finding_refresh(self) : result;
}

blk_result blk_bridge_find_do(blk_bridge_editor *self, uint32_t command, uint32_t index) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner));
    if (!self->is_finding) return BLK_NOTHING_TO_DO;
    blk_result result = finding_refresh(self);
    for (uint32_t turn = 0; turn < FIND_TURNS && result == BLK_OK; turn += 1) {
        result = blk_finding_do(self->finding, command, index);
        if (result != BLK_OK) return result;
        finding_end(self);
        // After it replaces something, it searches again by itself.
        self->found_version = blk_bridge_document_info(self->owner).version;
        blk_finding_state state = {.size = sizeof(state)};
        result = blk_finding_get(self->finding, &state);
        if (result != BLK_OK || state.result == BLK_OK) return result;
        result = state.result;
        if (state.missing_bytes == 0) return result;
        if (!blk_bridge_document_grow(self->owner, state.missing_bytes)) return result;
        result = BLK_OK;
    }
    return result == BLK_OK ? BLK_LIMIT_REACHED : result;
}

blk_result blk_bridge_find_state(blk_bridge_editor *self, blk_finding_state *state) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner));
    if (!self->is_finding) return BLK_NOTHING_TO_DO;
    const blk_result result = finding_refresh(self);
    return result == BLK_OK ? blk_finding_get(self->finding, state) : result;
}

blk_result blk_bridge_find_now(const blk_bridge_editor *self, blk_finding_state *state) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner));
    if (!self->is_finding) return BLK_NOTHING_TO_DO;
    const blk_result result = blk_finding_get(self->finding, state);
    const bool is_old = blk_bridge_document_info(self->owner).version != self->found_version;
    if (is_old) state->flags |= BLK_FINDING_IS_BUSY;
    return result;
}

blk_result blk_bridge_find_match(blk_bridge_editor *self, uint32_t index, blk_range *places) {
    const blk_bridge_text text = blk_bridge_document_text(self->owner);
    if (!self->is_finding) return BLK_NOTHING_TO_DO;
    blk_range match = {.start = 0};
    blk_result result = blk_finding_match(self->finding, index, &match);
    if (result == BLK_OK) result = blk_bridge_text_count(&text, match.start, &places->start);
    return result == BLK_OK ? blk_bridge_text_count(&text, match.end, &places->end) : result;
}

blk_result blk_bridge_find_matches(blk_bridge_editor *self, blk_bridge_bytes *matches) {
    const blk_bridge_text text = blk_bridge_document_text(self->owner);
    if (!self->is_finding) return BLK_NOTHING_TO_DO;
    blk_result result = finding_refresh(self);
    for (uint32_t index = 0; result == BLK_OK; index += 1) {
        blk_range match = {.start = 0};
        blk_range places = {.start = 0};
        if (blk_finding_match(self->finding, index, &match) != BLK_OK) return BLK_OK;
        result = blk_bridge_text_count(&text, match.start, &places.start);
        if (result == BLK_OK) result = blk_bridge_text_count(&text, match.end, &places.end);
        if (!blk_bridge_bytes_grow(matches, sizeof(places))) return BLK_OUT_OF_MEMORY;
        (void)memcpy(&matches->items[matches->used], &places, sizeof(places));
        matches->used += sizeof(places);
    }
    return result;
}

void blk_bridge_find_end(blk_bridge_editor *self) {
    BLK_BRIDGE_CHECK(blk_bridge_is_inside(self->owner));
    if (!self->is_finding) return;
    if (self->view != NULL) blk_view_finding_set(self->view->view, NULL);
    blk_finding_close(self->finding);
    self->is_finding = false;
}
