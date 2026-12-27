#include "large/world.h"

#include "blinky.h"
#include "blinky_large.h"
#include "large/open.h"
#include "large/structs.h"
#include "test.h"
#include "text/app.h"
#include "text/source.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static blk_result world_read(
    void *context, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *read_bytes) {
    world *self = context;
    self->reads += 1;
    if (self->waits > 0) {
        self->waits -= 1;
        return BLK_LARGE_WAITS;
    }
    if (self->waits_every > 0 && self->reads % self->waits_every == 0) return BLK_LARGE_WAITS;
    TEST_CHECK(bytes > 0);
    const uint64_t left = byte < self->file_bytes ? self->file_bytes - byte : 0;
    *read_bytes = bytes < left ? bytes : left;
    if (*read_bytes > 0) memcpy(buffer, &self->file[byte], (size_t)*read_bytes);
    return BLK_OK;
}

void world_open(world *self, uint32_t page_bytes, uint32_t window_bytes) {
    const blk_large_options options = {
        .size = sizeof(options),
        .allocator = app_allocator(&self->memory),
        .read = world_read,
        .read_context = self,
        .file_bytes = self->file_bytes,
    };
    const bk_large_limits limits = {
        .page_bytes = page_bytes,
        .window_bytes = window_bytes,
        .pages_max = self->pages == 0 ? 4096U : self->pages,
        .anchors_max = 64,
        .blocks_max = self->blocks == 0 ? 512U : self->blocks,
        .records_max = self->records == 0 ? 256U : self->records,
        .undo_text_max = self->undo_text == 0 ? 2048U : self->undo_text,
        .document_more = self->more == 0 ? 1U << 20U : self->more,
    };
    TEST_CHECK(bk_large_open(&options, &limits, &self->large) == BLK_OK);
    if (self->shown == 0) return;
    // The lists have room for the usual ones.
    TEST_CHECK(self->shown <= self->large->shown_max);
    self->large->shown_max = self->shown;
}

void world_close(world *self) {
    TEST_CHECK(blk_large_destroy(self->large) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

uint32_t world_text(const uint8_t *bytes, uint32_t count, uint8_t *text) {
    if (count == 0) return 0;
    bk_source source = bk_source_open(bytes, count);
    uint32_t written = 0;
    while (!bk_source_is_done(&source)) {
        written += bk_source_write(&source, &text[written], WORLD_TEXT_MAX - written);
    }
    return written;
}

uint32_t world_document(const world *self, uint8_t *text) {
    const blk_text *shown = blk_document_text(blk_large_document(self->large));
    uint64_t copied = 0;
    TEST_CHECK(blk_text_read(shown, 0, text, WORLD_TEXT_MAX, &copied) == BLK_OK);
    TEST_CHECK(copied == blk_text_end(shown).byte);
    return (uint32_t)copied;
}

blk_large_info world_info(const world *self) {
    blk_large_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_large_info_get(self->large, &info) == BLK_OK);
    return info;
}
