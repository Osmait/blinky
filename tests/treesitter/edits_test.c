// What tree-sitter is told of each command, against a text that does the same edits one by one.
#define BLK_UNSTABLE
#include "treesitter/edits.h"

#include "blinky.h"
#include "test.h"
#include "text/app.h"
#include "treesitter/parse.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <tree_sitter/api.h>

#define TEXT_MAX 4096U
#define CURSORS_MAX 100U

typedef struct letters {
    uint8_t text[TEXT_MAX];
    uint32_t count;
} letters;

static void letters_read(letters *self, const blk_text *text) {
    self->count = 0;
    const uint64_t end = blk_text_end(text).byte;
    TEST_CHECK(end <= TEXT_MAX);
    while (self->count < end) {
        const uint8_t *chunk = NULL;
        uint64_t bytes = 0;
        TEST_CHECK(blk_text_chunk(text, self->count, &chunk, &bytes) == BLK_OK);
        (void)memcpy(&self->text[self->count], chunk, bytes);
        self->count += (uint32_t)bytes;
    }
}

static void point_check(const letters *self, uint32_t byte, TSPoint point) {
    TEST_CHECK(byte <= self->count);
    uint32_t row = 0;
    uint32_t start = 0;
    for (uint32_t at = 0; at < byte; at += 1) {
        if (self->text[at] != '\n') continue;
        row += 1;
        start = at + 1U;
    }
    TEST_CHECK(point.row == row && point.column == byte - start);
}

// Does one edit. The letters that it writes are the ones of the last text, as far from its end: the
// edits after this one are all before it.
static void letters_edit(letters *self, const TSInputEdit *edit, const letters *last) {
    static uint8_t after[TEXT_MAX];
    TEST_CHECK(edit->start_byte <= edit->old_end_byte && edit->old_end_byte <= self->count);
    point_check(self, edit->start_byte, edit->start_point);
    point_check(self, edit->old_end_byte, edit->old_end_point);
    const uint32_t rest = self->count - edit->old_end_byte;
    const uint32_t bytes = edit->new_end_byte - edit->start_byte;
    TEST_CHECK(rest + bytes <= last->count && edit->new_end_byte + rest <= TEXT_MAX);
    (void)memcpy(after, &self->text[edit->old_end_byte], rest);
    (void)memcpy(&self->text[edit->start_byte], &last->text[last->count - rest - bytes], bytes);
    (void)memcpy(&self->text[edit->new_end_byte], after, rest);
    self->count = edit->new_end_byte + rest;
    point_check(self, edit->new_end_byte, edit->new_end_point);
}

static blk_document *document_new(app_memory *memory, const char *text, uint32_t bytes) {
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(memory),
        .text = (const uint8_t *)text,
        .text_bytes = bytes,
        .text_bytes_max = TEXT_MAX,
        .undo_steps_max = 1000,
        .edits_max = CURSORS_MAX};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    return document;
}

// Does a command and adds what it did. How many edits it added.
static uint32_t command_add(
    blk_document *document, const blk_edit *list, uint32_t count, bk_ts_edits *edits) {
    static letters text;
    static letters last;
    blk_snapshot *before = NULL;
    TEST_CHECK(blk_snapshot_take(document, &before) == BLK_OK);
    letters_read(&text, blk_snapshot_text(before));
    const blk_command command = {.size = sizeof(command), .edits = list, .count = count};
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    letters_read(&last, blk_document_text(document));
    const uint32_t had = edits->count;
    if (blk_document_changes(document, NULL, 0) > 0) {
        bk_ts_edits_command(edits, document, blk_snapshot_text(before));
    }
    blk_snapshot_release(before);
    if (edits->is_lost) return 0;
    for (uint32_t index = had; index < edits->count; index += 1) {
        letters_edit(&text, &edits->list[index], &last);
    }
    TEST_CHECK(text.count == last.count && memcmp(text.text, last.text, last.count) == 0);
    return edits->count - had;
}

static uint32_t text_long(char *text) {
    uint32_t bytes = 0;
    while (bytes + 10U < 2000U) {
        // The text has its size. NOLINTNEXTLINE(bugprone-not-null-terminated-result)
        (void)memcpy(&text[bytes], bytes % 3U == 0 ? "ab\ncd efg\n" : "0123456789", 10);
        bytes += 10U;
    }
    return bytes;
}

static void random_commands(void) {
    static const char *const words[] = {"", "x", "\n", "ab\ncd", "\n\n", "one two", "y\n"};
    static char text[TEXT_MAX];
    test_random random = {.state = 274};
    uint32_t several = 0;
    for (uint32_t round = 0; round < 2000U; round += 1) {
        app_memory memory = {.alive = 0};
        blk_document *document = document_new(&memory, text, text_long(text));
        bk_ts_edits edits = {.count = 0};
        for (uint32_t step = 0; step < 3U; step += 1) {
            blk_edit list[8];
            uint32_t count = 0;
            uint64_t place = 0;
            const uint64_t end = blk_text_end(blk_document_text(document)).byte;
            const uint32_t apart = test_random_next(&random) % 2U == 0 ? 6U : 400U;
            while (count < 8U) {
                const uint64_t start = place + (test_random_next(&random) % apart);
                const uint64_t bytes = test_random_next(&random) % 6U;
                if (start + bytes >= end) break;
                const char *word = words[test_random_next(&random) % 7U];
                list[count] = (blk_edit){.start = start,
                    .end = start + bytes,
                    .text = (const uint8_t *)word,
                    .text_bytes = strlen(word)};
                count += 1;
                place = start + bytes + 1U;
            }
            if (count == 0) continue;
            if (command_add(document, list, count, &edits) > 1U) several += 1;
            TEST_CHECK(!edits.is_lost);
        }
        TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    }
    TEST_CHECK(several > 2000U);
}

// A letter at the start of each line, with so many cursors.
static uint32_t cursors_add(uint32_t cursors, bk_ts_edits *edits) {
    static char text[TEXT_MAX];
    app_memory memory = {.alive = 0};
    blk_document *document = document_new(&memory, text, text_long(text));
    blk_edit list[CURSORS_MAX];
    TEST_CHECK(cursors <= CURSORS_MAX);
    for (uint32_t index = 0; index < cursors; index += 1) {
        const uint64_t start = UINT64_C(15) * index;
        list[index] = (blk_edit){
            .start = start, .end = start, .text = (const uint8_t *)"x", .text_bytes = 1};
    }
    const uint32_t added = command_add(document, list, cursors, edits);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    return added;
}

// One for each cursor while there is room, and else one for all, which only costs time. A half is
// for the commands that come while the text is read, so that they are not lost sooner.
static void how_many_edits(void) {
    bk_ts_edits edits = {.count = 0};
    TEST_CHECK(cursors_add(1, &edits) == 1);
    edits = (bk_ts_edits){.count = 0};
    TEST_CHECK(cursors_add(32, &edits) == 32);
    TEST_CHECK(cursors_add(2, &edits) == 1);
    edits = (bk_ts_edits){.count = 0};
    TEST_CHECK(cursors_add(33, &edits) == 1);
    TEST_CHECK(cursors_add(100, &edits) == 1);
    TEST_CHECK(cursors_add(30, &edits) == 30);
    for (uint32_t more = 32; more < TS_EDITS_MAX; more += 1) {
        TEST_CHECK(cursors_add(10, &edits) == 1);
    }
    TEST_CHECK(!edits.is_lost && edits.count == TS_EDITS_MAX);
    (void)cursors_add(1, &edits);
    TEST_CHECK(edits.is_lost);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_commands),
        TEST_CASE(how_many_edits),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
