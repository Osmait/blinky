// The tokens of a language server, with only `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>

static uint32_t value_of_type(void *context, uint32_t type, uint32_t modifiers) {
    TEST_CHECK(context == NULL);
    return type == 9 ? BLK_PIECE_NO_TYPE : (type * 10U) + modifiers;
}

// From the numbers of a server about an older text to the pieces of a row.
static void what_a_server_says(void) {
    view_world self;
    view_world_open(&self, "é two", NULL);
    const blk_allocator allocator = app_allocator(&self.memory);
    blk_given *given = NULL;
    TEST_CHECK(blk_given_create(&allocator, self.document, 10, 0, &given) == BLK_OK);
    TEST_CHECK(blk_view_given_set(self.view, 0, given) == BLK_OK);
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self.document, &info) == BLK_OK);
    blk_snapshot *asked = NULL;
    TEST_CHECK(blk_snapshot_take(self.document, &asked) == BLK_OK);
    view_world_cursor(&self, 0);
    TEST_CHECK(view_world_run(&self, BLK_DO_TYPE, "x ") == BLK_OK);
    static const uint32_t old[] = {0, 0, 1, 9, 0, 0, 1, 1, 9, 0};
    static const uint32_t fresh[] = {0, 2, 3, 4, 2};
    blk_server_edit edit = {.start = 5, .removed = 5, .numbers = fresh, .count = 5};
    blk_server_change change = {
        .size = sizeof(change), .count = 10, .numbers = old, .edits = &edit, .edits_count = 1};
    uint32_t numbers[10];
    uint32_t count = 0;
    TEST_CHECK(blk_server_tokens_change(&change, numbers, 9, &count) == BLK_LIMIT_REACHED);
    TEST_CHECK(blk_server_tokens_change(&change, numbers, 10, &count) == BLK_OK && count == 10);
    blk_server_tokens said = {.size = sizeof(said),
        .encoding = BLK_ENCODING_UTF16,
        .numbers = numbers,
        .count = count,
        .value_of = value_of_type};
    blk_given_token tokens[2];
    uint32_t wrong = 9;
    const blk_text *text = blk_snapshot_text(asked);
    TEST_CHECK(blk_server_tokens_read(text, &said, tokens, &count, &wrong) == BLK_OK);
    TEST_CHECK(count == 1 && wrong == 0);
    TEST_CHECK(tokens[0].start == 3 && tokens[0].end == 6 && tokens[0].value == 42);
    // What an app may do wrong.
    said.reserved = 1;
    TEST_CHECK(blk_server_tokens_read(text, &said, tokens, &count, &wrong) == BLK_UNSUPPORTED);
    said.reserved = 0;
    said.encoding = 3;
    TEST_CHECK(blk_server_tokens_read(text, &said, tokens, &count, &wrong) == BLK_UNSUPPORTED);
    change.reserved = 1;
    TEST_CHECK(blk_server_tokens_change(&change, numbers, 10, &count) == BLK_UNSUPPORTED);
    change.reserved = 0;
    edit.reserved = 1;
    TEST_CHECK(blk_server_tokens_change(&change, numbers, 10, &count) == BLK_UNSUPPORTED);
    edit.reserved = 0;
    change.size = 0;
    TEST_CHECK(blk_server_tokens_change(&change, numbers, 10, &count) == BLK_INVALID);
    blk_snapshot_release(asked);
    TEST_CHECK(count == 1);
    const blk_given_answer answer = {.size = sizeof(answer),
        .count = count,
        .version = info.version,
        .end = 6,
        .tokens = tokens};
    uint32_t left_out = 9;
    TEST_CHECK(blk_given_set(given, &answer, &left_out) == BLK_OK && left_out == 0);
    const blk_frame frame = view_world_frame(&self);
    TEST_CHECK(frame.pieces_count == 2);
    TEST_CHECK(frame.pieces[0].range.end == 5 && frame.pieces[0].given[0] == BLK_PIECE_NO_TYPE);
    TEST_CHECK(frame.pieces[1].range.end == 8 && frame.pieces[1].given[0] == 42);
    TEST_CHECK(blk_view_given_set(self.view, 0, NULL) == BLK_OK);
    blk_given_destroy(given);
    view_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_a_server_says),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
