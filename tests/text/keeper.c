#include "text/keeper.h"

#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "test.h"
#include "text/author.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static uint32_t keeper_copy(keeper *self, uint32_t start, uint32_t size) {
    TEST_CHECK(size <= KEEPER_TEXTS_MAX - self->texts_bytes);
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t at = self->texts_bytes;
    TEST_CHECK(bk_reader_copy(&reader, (bk_byte){start}, &self->texts[at], size) == size);
    self->texts_bytes += size;
    return at;
}

static blk_result keeper_fits(void *context, const blk_edit *edits, uint32_t count,
    uint32_t more_edits, uint64_t more_written, uint64_t more_deleted) {
    keeper *self = context;
    TEST_CHECK(edits != NULL || count == 0);
    self->asked += 1;
    self->more_edits = more_edits;
    self->more_written = more_written;
    self->more_deleted = more_deleted;
    return self->refuses;
}

static uint32_t keeper_add(
    void *context, uint64_t start, uint64_t end, uint64_t written_bytes, bool starts) {
    keeper *self = context;
    TEST_CHECK(self->changes_count < KEEPER_CHANGES_MAX);
    const uint32_t removed_bytes = (uint32_t)(end - start);
    const uint32_t before = self->count;
    self->changes[self->changes_count] = (keeper_change){.count = before,
        .start = (uint32_t)start,
        .removed_bytes = removed_bytes,
        .written_bytes = (uint32_t)written_bytes,
        .removed = keeper_copy(self, (uint32_t)start, removed_bytes)};
    self->changes_count += 1;
    self->count += removed_bytes + (uint32_t)written_bytes;
    self->starts += starts ? 1U : 0U;
    return before;
}

static void keeper_play(keeper *self, keeper_change *one, bool is_redo) {
    if (!is_redo) one->written = keeper_copy(self, one->start, one->written_bytes);
    // The document takes no text that is in its own memory, and this is not.
    const blk_edit edit = {.start = one->start,
        .end = one->start + (is_redo ? one->removed_bytes : one->written_bytes),
        .text = &self->texts[is_redo ? one->written : one->removed],
        .text_bytes = is_redo ? one->written_bytes : one->removed_bytes};
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .of_others = true};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(self->document, &batch, &answer) == BK_OK);
}

static blk_result keeper_undo(
    void *context, uint32_t first, uint32_t end, uint32_t flags, uint64_t *missing_bytes) {
    keeper *self = context;
    TEST_CHECK(first < end);
    TEST_CHECK(end <= self->count);
    if (self->refuses != BLK_OK) *missing_bytes = 77;
    if (self->refuses != BLK_OK || (flags & BK_AUTHOR_ONLY_ROOM) != 0) return self->refuses;
    const bool is_redo = (flags & BK_AUTHOR_REDO) != 0;
    uint32_t from = 0;
    while (self->changes[from].count < first) from += 1;
    TEST_CHECK(self->changes[from].count == first);
    uint32_t to = from;
    while (to < self->changes_count && self->changes[to].count < end) to += 1;
    for (uint32_t step = from; step < to; step += 1) {
        keeper_play(self, &self->changes[is_redo ? step : from + to - 1U - step], is_redo);
    }
    if ((flags & BK_AUTHOR_IS_LAST) != 0) self->count += 1; // Undo counts too.
    return BLK_OK;
}

void keeper_open(keeper *self, bk_document *document) {
    self->document = document;
    self->changes_count = 0;
    self->count = 5;
    self->texts_bytes = 0;
    self->refuses = BLK_OK;
    self->asked = 0;
    self->starts = 0;
    const bk_author author = {
        .context = self, .fits = keeper_fits, .change = keeper_add, .undo = keeper_undo};
    TEST_CHECK(bk_author_set(document, &author) == BK_OK);
}
