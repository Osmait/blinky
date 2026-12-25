#define BLK_UNSTABLE
#include "large/model.h"

#include "blinky.h"
#include "blinky_large.h"
#include "large/world.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define PIECES 9U

typedef struct model {
    world world;
    const uint8_t *actions;
    uint32_t action_count;
    uint32_t at;
    // The file as it would be saved, without its mark, and its text.
    uint8_t saved[WORLD_FILE_MAX];
    uint32_t saved_bytes;
    uint8_t text[WORLD_TEXT_MAX];
    uint32_t text_bytes;
} model;

static uint32_t next_byte(model *self) {
    if (self->at >= self->action_count) return 0;
    const uint32_t byte = self->actions[self->at];
    self->at += 1;
    return byte;
}

static uint32_t next_number(model *self, uint32_t end) {
    const uint32_t high = next_byte(self);
    return ((high << 8U) | next_byte(self)) % end;
}

// Bytes that are no letter alone, but never the start of one: a page that is cut there would have
// one U+FFFD for each half.
static void file_write(model *self) {
    static const char *const pieces[PIECES] = {"word ", "\n", "\xC3\xB1", "\xF0\x9F\x98\x80",
        "a longer piece of a line", "\r\n", "\r", "\x80", "\xFF"};
    // Some files are clean, others have `\r\n` in all of their lines, and others have anything.
    static const uint32_t kinds[4][2] = {{0, 5}, {0, 9}, {0, 7}, {0, 5}};
    const uint32_t kind = next_byte(self) % 4U;
    const uint32_t count = next_number(self, 700);
    uint32_t bytes = 0;
    if (next_byte(self) % 8U == 1) {
        memcpy(self->world.file, "\xEF\xBB\xBF", 3);
        bytes = 3;
    }
    for (uint32_t index = 0; index < count; index += 1) {
        const char *piece = pieces[(index * 7U + next_byte(self)) % kinds[kind][1]];
        if (kind == 3 && piece[0] == '\n') piece = "\r\n";
        const uint32_t size = (uint32_t)strlen(piece);
        memcpy(&self->world.file[bytes], piece, size);
        bytes += size;
    }
    self->world.file_bytes = bytes;
}

static uint32_t breaks_of(const uint8_t *text, uint32_t bytes) {
    uint32_t breaks = 0;
    for (uint32_t index = 0; index < bytes; index += 1) breaks += text[index] == '\n' ? 1U : 0U;
    return breaks;
}

static void model_check(const model *self) {
    static uint8_t shown[WORLD_TEXT_MAX];
    static uint8_t before[WORLD_TEXT_MAX];
    const blk_large_info info = world_info(&self->world);
    if (info.window_end == 0) return; // Nothing was read yet.
    TEST_CHECK(info.bytes == self->saved_bytes);
    TEST_CHECK(info.window_start <= info.window_end && info.window_end <= info.bytes);
    // The document has the text of those bytes and no other.
    const uint32_t start = world_text(self->saved, (uint32_t)info.window_start, before);
    const uint32_t bytes = world_document(&self->world, shown);
    TEST_CHECK(start + bytes <= self->text_bytes);
    TEST_CHECK(memcmp(shown, &self->text[start], bytes) == 0);
    TEST_CHECK(world_text(self->saved, (uint32_t)info.window_end, before) == start + bytes);
    if (info.counted_bytes == info.bytes) {
        TEST_CHECK(info.lines == breaks_of(self->text, self->text_bytes) + 1U);
    }
}

// Whether a byte of the file and a place of the document are the same place.
static void model_place_check(model *self, uint64_t place) {
    static uint8_t before[WORLD_TEXT_MAX];
    blk_large_place_info info = {.size = sizeof(info)};
    const blk_result result = blk_large_place(self->world.large, place, &info);
    if (result == BLK_LARGE_WAITS) return;
    if (result == BLK_INVALID) return; // Inside of a letter.
    TEST_CHECK(result == BLK_OK);
    const uint32_t start = world_text(
        self->saved, (uint32_t)world_info(&self->world).window_start, before);
    const uint32_t text_at = world_text(self->saved, (uint32_t)info.byte, before);
    TEST_CHECK(text_at == start + place);
    const uint32_t line = breaks_of(self->text, text_at);
    const uint32_t first = info.is_line_known != 0 ? 0 : breaks_of(self->text, start);
    TEST_CHECK(info.line == line - first);
}

static uint64_t document_end(const model *self) {
    return blk_text_end(blk_document_text(blk_large_document(self->world.large))).byte;
}

static void act_show(model *self) {
    static uint8_t before[WORLD_TEXT_MAX];
    const uint32_t byte = next_number(self, self->saved_bytes + 2U);
    uint64_t place = 0;
    const blk_result result = blk_large_show(self->world.large, byte, &place);
    if (result == BLK_LARGE_WAITS) return;
    if (byte > self->saved_bytes) {
        TEST_CHECK(result == BLK_INVALID);
        return;
    }
    TEST_CHECK(result == BLK_OK);
    TEST_CHECK(place <= document_end(self));
    // The text before that byte ends there, or some bytes later if it is inside of a letter.
    const uint32_t start = world_text(
        self->saved, (uint32_t)world_info(&self->world).window_start, before);
    const uint32_t text_at = world_text(self->saved, byte, before);
    TEST_CHECK(start + place <= text_at);
    TEST_CHECK(text_at - (start + place) <= 9U);
    model_place_check(self, place);
}

static void act_show_line(model *self) {
    static uint8_t before[WORLD_TEXT_MAX];
    const uint32_t lines = breaks_of(self->text, self->text_bytes) + 1U;
    const uint32_t line = next_number(self, lines + 2U);
    uint64_t place = 0;
    const blk_result result = blk_large_show_line(self->world.large, line, &place);
    if (result == BLK_LARGE_WAITS || result == BLK_LARGE_NOT_COUNTED) return;
    if (line >= lines) {
        TEST_CHECK(result == BLK_INVALID);
        return;
    }
    TEST_CHECK(result == BLK_OK);
    const uint32_t start = world_text(
        self->saved, (uint32_t)world_info(&self->world).window_start, before);
    TEST_CHECK(breaks_of(self->text, start + (uint32_t)place) == line);
    TEST_CHECK(start + place == 0 || self->text[start + place - 1U] == '\n');
}

// What is on the screen stays, and there is text around it.
static void act_slide(model *self) {
    static uint8_t before[WORLD_TEXT_MAX];
    const uint64_t end = document_end(self);
    const uint64_t place = next_number(self, (uint32_t)end + 1U);
    blk_document *document = blk_large_document(self->world.large);
    blk_anchor anchor;
    if (blk_anchor_add(document, place, BLK_SIDE_AFTER, &anchor) != BLK_OK) return;
    uint64_t after = place;
    uint64_t after_end = place;
    const uint32_t start = world_text(
        self->saved, (uint32_t)world_info(&self->world).window_start, before);
    blk_result result = BLK_OK;
    uint32_t rounds = 0;
    while (result == BLK_OK) {
        result = blk_large_slide(self->world.large, &after, &after_end);
        TEST_CHECK(after == after_end);
        rounds += 1;
        TEST_CHECK(rounds < 1000);
    }
    // What follows the text by itself goes to the same place, but at the end of the document.
    uint64_t followed = 0;
    TEST_CHECK(blk_anchor_place(document, anchor, &followed) == BLK_OK);
    TEST_CHECK(place == end || followed == after);
    TEST_CHECK(blk_anchor_remove(document, anchor) == BLK_OK);
    if (world_info(&self->world).window_end == 0) {
        TEST_CHECK(result == BLK_INVALID);
        return;
    }
    const blk_large_info info = world_info(&self->world);
    const uint32_t start_after = world_text(self->saved, (uint32_t)info.window_start, before);
    TEST_CHECK(start + place == start_after + after);
    if (result == BLK_LARGE_WAITS) return;
    TEST_CHECK(result == BLK_NOTHING_TO_DO);
    TEST_CHECK(after >= 8 || info.window_start == 0);
    TEST_CHECK(document_end(self) - after >= 8 || info.window_end == info.bytes);
}

static void act_count(model *self) {
    blk_large *large = self->world.large;
    if (next_byte(self) % 2U == 0) {
        const blk_result result = blk_large_count_run(large, 1U + (next_byte(self) % 8U));
        TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO || result == BLK_LARGE_WAITS);
        return;
    }
    // Two questions before any answer, and the answers in the other order.
    blk_large_page pages[2] = {{.size = sizeof(pages[0])}, {.size = sizeof(pages[0])}};
    if (blk_large_ask(large, next_byte(self), &pages[0]) != BLK_OK) return;
    const bool has_two = blk_large_ask(large, pages[0].next, &pages[1]) == BLK_OK;
    for (uint32_t index = has_two ? 2U : 1U; index > 0; index -= 1) {
        const blk_large_page *page = &pages[index - 1U];
        blk_large_counts counts = {.size = sizeof(counts)};
        const uint8_t *bytes = &self->world.file[page->read_from];
        TEST_CHECK(blk_large_count(page, bytes, &counts) == BLK_OK);
        TEST_CHECK(blk_large_counted(large, &counts) == BLK_OK);
        TEST_CHECK(blk_large_counted(large, &counts) == BLK_NOTHING_TO_DO);
    }
}

static void model_act(model *self) {
    switch (next_byte(self) % 8U) {
    case 0:
    case 1:
        act_show(self);
        break;
    case 2:
        act_show_line(self);
        break;
    case 3:
    case 4:
        act_slide(self);
        break;
    case 5:
        act_count(self);
        break;
    case 6:
        self->world.waits = next_byte(self) % 4U;
        break;
    default: {
        const uint64_t end = document_end(self);
        if (world_info(&self->world).window_end == 0) return;
        model_place_check(self, next_number(self, (uint32_t)end + 1U));
        break;
    }
    }
}

void large_model_run(const uint8_t *actions, uint32_t action_count) {
    static model self;
    self = (model){.actions = actions, .action_count = action_count};
    file_write(&self);
    static const uint8_t mark[] = {0xEF, 0xBB, 0xBF};
    const bool has_mark = self.world.file_bytes >= 3 &&
                          memcmp(self.world.file, mark, sizeof(mark)) == 0;
    self.saved_bytes = self.world.file_bytes - (has_mark ? 3U : 0U);
    memcpy(self.saved, &self.world.file[has_mark ? 3 : 0], self.saved_bytes);
    self.text_bytes = world_text(self.saved, self.saved_bytes, self.text);
    const uint32_t page_bytes = 16U << (next_byte(&self) % 4U);
    world_open(&self.world, page_bytes, page_bytes * (4U + (next_byte(&self) % 8U)));
    self.world.waits_every = next_byte(&self) % 16U;
    if (self.world.waits_every == 1) self.world.waits_every = 0;
    while (self.at < self.action_count) {
        model_act(&self);
        model_check(&self);
    }
    world_close(&self.world);
}
