#include "large/open.h"

#include "base/app_memory.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/pieces.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_large.h"
#include "large/history.h"
#include "large/pages.h"
#include "large/source.h"
#include "large/store.h"
#include "large/structs.h"
#include "large/window.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>

#define UNDO_STEPS (1U << 14U)

static blk_large *open_layout(bk_arena *arena, const bk_large_limits *limits) {
    blk_large *self = bk_arena_take(arena, sizeof(blk_large), alignof(blk_large));
    const uint32_t shown_max = bk_large_shown_max(limits);
    const uint32_t shown_room = bk_large_shown_room(limits);
    const bk_large_pages pages = bk_large_pages_create(arena, limits->pages_max);
    bk_large_shown *shown = bk_arena_take(
        arena, (uint64_t)shown_room * sizeof(bk_large_shown), alignof(bk_large_shown));
    bk_large_plan *plan = bk_arena_take(
        arena, (uint64_t)shown_room * sizeof(bk_large_plan), alignof(bk_large_plan));
    bk_piece *pieces = bk_arena_take(
        arena, (uint64_t)BK_LARGE_PIECES_MAX * sizeof(bk_piece), alignof(bk_piece));
    const bk_large_store store = bk_large_store_create(arena, limits->blocks_max);
    const bk_large_history history = bk_large_history_create(
        arena, limits->records_max, limits->undo_text_max);
    uint8_t *raw = bk_arena_take(arena, bk_large_raw_max(limits->page_bytes), 1);
    uint8_t *text = bk_arena_take(arena, bk_large_text_max(limits->page_bytes), 1);
    if (bk_arena_is_measuring(arena)) return NULL;
    BK_ASSERT(self != NULL);
    *self = (blk_large){
        .limits = *limits,
        .pages = pages,
        .shown = shown,
        .plan = plan,
        .shown_max = shown_max,
        .shown_room = shown_room,
        .store = store,
        .history = history,
        .pieces = {.list = pieces, .list_max = BK_LARGE_PIECES_MAX},
        .raw = raw,
        .text = text,
    };
    return self;
}

static blk_result open_document(blk_large *self) {
    const blk_document_options options = {
        .size = sizeof(options),
        .flags = BLK_DOCUMENT_REFUSES_UNDO,
        .allocator = self->allocator,
        .text_bytes_max = bk_large_document_bytes(&self->limits),
        .undo_steps_max = UNDO_STEPS,
        .anchors_max = self->limits.anchors_max,
    };
    const blk_result result = blk_document_create(&options, &self->document);
    if (result != BLK_OK) return result;
    const blk_result taken = blk_snapshot_take(self->document, &self->before);
    BK_ASSERT(taken == BLK_OK);
    return BLK_OK;
}

blk_result bk_large_open(
    const blk_large_options *options, const bk_large_limits *limits, blk_large **large) {
    BK_ASSERT(options->read != NULL);
    BK_ASSERT(options->file_bytes / limits->page_bytes < limits->pages_max);
    bk_arena arena = bk_arena_measure();
    (void)open_layout(&arena, limits);
    const bk_result taken = bk_app_memory_take(&options->allocator, &arena);
    if (taken != BK_OK) return taken == BK_INVALID ? BLK_INVALID : BLK_OUT_OF_MEMORY;
    blk_large *self = open_layout(&arena, limits);
    bk_arena_seal(&arena);
    self->allocator = options->allocator;
    self->size_bytes = arena.size_bytes;
    self->read = options->read;
    self->read_context = options->read_context;
    self->file_bytes = options->file_bytes;
    bk_large_store_clear(&self->store);
    bk_large_pages_open(&self->pages, options->file_bytes, limits->page_bytes);
    const blk_result result = open_document(self);
    if (result != BLK_OK) {
        bk_app_memory_release(&options->allocator, self, arena.size_bytes);
        return result;
    }
    *large = self;
    return BLK_OK;
}
