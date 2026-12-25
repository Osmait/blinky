// An app that does anything. Whatever it asks for, the library may refuse it, but it may not stop
// the program, and what it says has to agree with a copy of the text.
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define TEXT_BYTES_MAX 65536U
#define PATTERN_BYTES_MAX 6U

typedef struct world {
    const uint8_t *data;
    size_t left;
    blk_document *document;
    blk_snapshot *snapshot;
    blk_anchor anchor;
    bool has_anchor;
    uint64_t size;
    uint8_t copy[TEXT_BYTES_MAX];
} world;

static uint32_t take(world *self) {
    if (self->left == 0) return 0;
    self->left -= 1;
    self->data += 1;
    return self->data[-1];
}

// Mostly near the text, and sometimes anywhere.
static uint64_t take_place(world *self) {
    const uint64_t near = ((uint64_t)take(self) << 8U) | take(self);
    if (near == 0xFFFF) return UINT64_MAX;
    return near % (self->size + 3U);
}

static const uint8_t *take_text(world *self, uint64_t *size) {
    const uint64_t wanted = take(self) % 40U;
    *size = wanted < self->left ? wanted : self->left;
    const uint8_t *text = self->data;
    self->data += *size;
    self->left -= (size_t)*size;
    return text;
}

static void world_copy(world *self) {
    const blk_text *text = blk_document_text(self->document);
    self->size = blk_text_end(text).byte;
    TEST_CHECK(self->size <= sizeof(self->copy));
    uint64_t copied = 0;
    TEST_CHECK(blk_text_read(text, 0, self->copy, sizeof(self->copy), &copied) == BLK_OK);
    TEST_CHECK(copied == self->size);
}

static void act_edit(world *self) {
    blk_edit edits[2] = {{.start = 0}};
    const uint32_t count = 1U + (take(self) % 2U);
    for (uint32_t index = 0; index < count; index += 1) {
        edits[index].start = take_place(self);
        edits[index].end = edits[index].start + (take(self) % 9U);
        edits[index].flags = take(self) % 3U;
        edits[index].text = take_text(self, &edits[index].text_bytes);
    }
    const blk_command command = {
        .size = sizeof(command), .flags = take(self) % 5U, .edits = edits, .count = count};
    blk_answer answer = {.size = sizeof(answer)};
    const uint64_t before = self->size;
    const blk_result result = blk_document_edit(self->document, &command, &answer);
    world_copy(self);
    if (result != BLK_OK) TEST_CHECK(self->size == before);
}

static void act_history(world *self) {
    const uint32_t kind = take(self) % 3U;
    if (kind == 0) (void)(blk_document_undo(self->document, NULL) == BLK_OK);
    if (kind == 1) (void)(blk_document_redo(self->document, NULL) == BLK_OK);
    if (kind == 2) {
        const uint32_t newline = take(self) % 3U;
        const uint32_t flags = take(self) % 3U;
        blk_document_info info = {.size = sizeof(info)};
        TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
        const uint32_t newline_before = info.newline;
        const blk_result result = blk_document_newline_set(self->document, newline, flags, NULL);
        const bool is_bad = newline > BLK_NEWLINE_CRLF || flags > BLK_COMMAND_CONTINUES;
        // Only a step of undo that has all the edits that it may have refuses it.
        const bool is_full = result == BLK_LIMIT_REACHED && flags == BLK_COMMAND_CONTINUES;
        TEST_CHECK(is_bad ? result == BLK_UNSUPPORTED : result == BLK_OK || is_full);
        TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
        TEST_CHECK(info.newline == (result == BLK_OK ? newline : newline_before));
    }
    world_copy(self);
}

static void act_places(world *self) {
    const blk_text *text = blk_document_text(self->document);
    const uint64_t byte = take_place(self);
    const uint32_t encoding = take(self) % 4U;
    blk_position position = {.line = 0};
    const blk_result result = blk_text_position_of(text, byte, encoding, &position);
    blk_place place;
    const bool is_place = blk_text_place(text, byte, &place) == BLK_OK;
    TEST_CHECK((result == BLK_OK) == (is_place && encoding < 3));
    uint64_t back = 0;
    if (result == BLK_OK) {
        TEST_CHECK(blk_text_position_find(text, position, encoding, &back) == BLK_OK);
        TEST_CHECK(back == byte);
    }
    uint64_t next = 0;
    if (blk_text_grapheme_after(text, byte, &next) == BLK_OK) {
        TEST_CHECK(is_place);
        TEST_CHECK(next > byte || next == self->size);
        TEST_CHECK(blk_text_grapheme_before(text, next, &back) == BLK_OK);
        TEST_CHECK(back <= byte);
    }
    const blk_position any = {.line = take(self), .column = take(self)};
    uint64_t start = 0;
    uint64_t end = 0;
    if (blk_text_range_find(text, any, position, encoding, &start, &end) == BLK_OK) {
        TEST_CHECK(start <= end);
        TEST_CHECK(blk_text_place(text, start, &place) == BLK_OK);
        TEST_CHECK(blk_text_place(text, end, &place) == BLK_OK);
    }
}

// The first place of a pattern in the copy, from a byte on.
static uint64_t copy_find(const world *self, const uint8_t *pattern, uint64_t size, uint64_t from) {
    for (uint64_t at = from; at + size <= self->size; at += 1) {
        if (memcmp(&self->copy[at], pattern, (size_t)size) == 0) return at;
    }
    return UINT64_MAX;
}

static void act_search(world *self) {
    const blk_text *text = blk_document_text(self->document);
    uint8_t pattern[PATTERN_BYTES_MAX];
    uint64_t size = take(self) % PATTERN_BYTES_MAX;
    const uint64_t from = take_place(self);
    for (uint64_t at = 0; at < size; at += 1) {
        pattern[at] = from + at < self->size ? self->copy[from + at] : (uint8_t)take(self);
    }
    const blk_search_options options = {.size = sizeof(options),
        .flags = take(self) % 3U,
        .pattern = pattern,
        .pattern_bytes = size,
        .separators = pattern,
        .separators_bytes = take(self) % 2U,
        .end = self->size};
    blk_search search;
    if (blk_search_open(text, &options, &search) != BLK_OK) return;
    const bool is_plain = options.flags == 0 && options.separators == NULL;
    uint64_t at = 0;
    const uint32_t work = take(self);
    for (uint32_t call = 0; call < 2U * TEXT_BYTES_MAX; call += 1) {
        blk_match match = {.start = 0};
        const uint32_t state = blk_search_next(&search, work, &match);
        if (state == BLK_SEARCH_MORE) continue;
        if (state == BLK_SEARCH_END) {
            if (is_plain) TEST_CHECK(copy_find(self, pattern, size, at) == UINT64_MAX);
            return;
        }
        TEST_CHECK(match.start >= at);
        TEST_CHECK(match.end > match.start);
        if (is_plain) TEST_CHECK(copy_find(self, pattern, size, at) == match.start);
        at = match.end;
    }
    TEST_CHECK(false); // It never ended.
}

// What is saved and opened again is the same document.
static void act_save(world *self, app_memory *memory) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    static uint8_t file[(2U * TEXT_BYTES_MAX) + 3U];
    blk_save save = {.size = sizeof(save), .newline = info.newline, .flags = take(self) % 2U};
    const blk_text *text = blk_document_text(self->document);
    const uint64_t part_bytes = 4U + take(self);
    uint64_t size = 0;
    uint64_t written = 1;
    while (written > 0) {
        const uint64_t room = sizeof(file) - size < part_bytes ? sizeof(file) - size : part_bytes;
        TEST_CHECK(blk_text_save(text, &save, &file[size], room, &written) == BLK_OK);
        size += written;
    }
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(memory),
        .text = file,
        .text_bytes = size,
        .text_bytes_max = TEXT_BYTES_MAX};
    blk_document *again = NULL;
    TEST_CHECK(blk_document_create(&options, &again) == BLK_OK);
    static uint8_t copy[TEXT_BYTES_MAX];
    TEST_CHECK(blk_text_read(blk_document_text(again), 0, copy, sizeof(copy), &written) == BLK_OK);
    // A text may start with the letter that is also a mark. Then that one goes away.
    const bool is_mark = save.flags == 0 && self->size >= 3 && self->copy[0] == 0xEF &&
                         self->copy[1] == 0xBB && self->copy[2] == 0xBF;
    const uint64_t gone = is_mark ? 3U : 0U;
    TEST_CHECK(written == self->size - gone);
    TEST_CHECK(memcmp(copy, &self->copy[gone], (size_t)written) == 0);
    TEST_CHECK(blk_document_destroy(again) == BLK_OK);
}

static void act_keep(world *self) {
    if (self->snapshot == NULL) {
        TEST_CHECK(blk_snapshot_take(self->document, &self->snapshot) == BLK_OK);
    } else {
        (void)blk_text_end(blk_snapshot_text(self->snapshot));
        blk_snapshot_release(self->snapshot);
        self->snapshot = NULL;
    }
    if (self->has_anchor) {
        uint64_t byte = 0;
        blk_place place;
        TEST_CHECK(blk_anchor_place(self->document, self->anchor, &byte) == BLK_OK);
        TEST_CHECK(blk_text_place(blk_document_text(self->document), byte, &place) == BLK_OK);
        TEST_CHECK(blk_anchor_remove(self->document, self->anchor) == BLK_OK);
        TEST_CHECK(blk_anchor_remove(self->document, self->anchor) == BLK_INVALID);
    }
    const uint64_t byte = take_place(self);
    self->has_anchor = blk_anchor_add(self->document, byte, take(self) % 3U, &self->anchor) ==
                       BLK_OK;
}

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size_bytes) {
    static world self;
    self = (world){.data = data, .left = size_bytes};
    app_memory memory = {.allocations = 0};
    uint64_t text_bytes = 0;
    const uint8_t *text = take_text(&self, &text_bytes);
    const uint32_t steps = take(&self) % 32U;
    const blk_document_options options = {.size = sizeof(options),
        .flags = BLK_DOCUMENT_REPLACES_INVALID,
        .allocator = app_allocator(&memory),
        .text = text,
        .text_bytes = text_bytes,
        .text_bytes_max = 1U + (take(&self) * 64U),
        // From 1 to 16 half of the times, and if not the usual one.
        .undo_steps_max = steps < 16U ? steps + 1U : 0U};
    if (blk_document_create(&options, &self.document) != BLK_OK) return 0;
    world_copy(&self);
    while (self.left > 0) {
        const uint32_t what = take(&self) % 16U;
        if (what < 7) act_edit(&self);
        if (what == 7 || what == 8) act_history(&self);
        if (what == 9 || what == 10) act_places(&self);
        if (what == 11 || what == 12) act_search(&self);
        if (what == 13) act_save(&self, &memory);
        if (what >= 14) act_keep(&self);
    }
    if (self.snapshot != NULL) blk_snapshot_release(self.snapshot);
    TEST_CHECK(blk_document_destroy(self.document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
    return 0;
}
