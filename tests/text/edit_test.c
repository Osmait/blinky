#include "text/edit.h"

#include "blinky.h"

#include "base/result.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/document_check.h"
#include "text/document_found.h"
#include "text/document_model.h"
#include "text/reader.h"
#include "text/room.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ACTION_BYTES 16384U
#define SEED_COUNT 150U

static void random_commands_equal_the_model(void) {
    static uint8_t actions[ACTION_BYTES];
    for (uint32_t seed = 0; seed < SEED_COUNT; seed += 1) {
        test_random random = {.state = seed};
        for (uint32_t index = 0; index < ACTION_BYTES; index += 1) {
            actions[index] = (uint8_t)test_random_next(&random);
        }
        document_model_run(actions, ACTION_BYTES);
    }
}

// What the fuzzer found once stays fixed.
static void inputs_the_fuzzer_found_equal_the_model(void) {
    for (uint32_t index = 0; index < DOCUMENT_FOUND_COUNT; index += 1) {
        const document_found *found = &document_found_inputs[index];
        document_model_run(found->bytes, found->size);
    }
}

// The text is one piece, cut in many. What each key removes is next to the last one in memory, but
// sometimes it is a whole piece, and its leaf goes away with it.
static void keys_that_delete_whole_pieces_make_one_record(void) {
    app_memory memory = {.allocations = 0};
    static char text[2001];
    (void)memset(text, 'a', sizeof(text) - 1U);
    bk_document *document = app_document(&memory, text, 20000);
    for (uint32_t at = 2; at < 600; at += 3) app_edit(document, at, at, "X");
    for (uint32_t at = 900; at > 0; at -= 1) {
        const blk_edit edit = {.start = at - 1U, .end = at};
        const bk_edit_batch batch = {
            .edits = &edit, .count = 1, .continues = at < 900, .forgets = true};
        bk_answer answer;
        TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
        document_check(document);
    }
    bk_answer undone;
    while (bk_document_undo(document, &undone) == BK_OK) document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void neighbours_in_memory_are_not_neighbours_in_the_text(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcd", 4096);
    app_edit(document, 2, 2, "X");
    static const blk_edit edits[] = {{.start = 3, .end = 5}, {.start = 0, .end = 2}};
    for (uint32_t index = 0; index < 2; index += 1) {
        const bk_edit_batch batch = {
            .edits = &edits[index], .count = 1, .continues = index > 0, .forgets = true};
        bk_answer answer;
        TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
    }
    const bk_reader after = bk_document_reader(document);
    app_text_check(&after, "X");
    bk_answer undone;
    TEST_CHECK(bk_document_undo(document, &undone) == BK_OK);
    const bk_reader before = bk_document_reader(document);
    app_text_check(&before, "abXcd");
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Monaco goes back to another text here: `docs/DIVERGENCES.md`.
static void a_line_ending_is_undone_with_the_edit_before_it(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "one\ntwo\nthree", 4096);
    const uint32_t content = document->content;
    app_edit(document, 8, 8, "NEW");
    bk_answer answer;
    TEST_CHECK(bk_document_newline_set(document, true, true, &answer) == BK_OK);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    const bk_reader before = bk_document_reader(document);
    app_text_check(&before, "one\ntwo\nthree");
    TEST_CHECK(!document->newline_is_pair);
    TEST_CHECK(document->content == content);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_NOTHING_TO_DO);
    TEST_CHECK(bk_document_redo(document, &answer) == BK_OK);
    const bk_reader after = bk_document_reader(document);
    app_text_check(&after, "one\ntwo\nNEWthree");
    TEST_CHECK(document->newline_is_pair);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// As `setEOL` of Monaco: without undo, so undo and redo keep it. `docs/DIVERGENCES.md` says where
// Monaco goes back to an older one.
static void a_line_ending_apart_is_not_undone(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "one\ntwo", 4096);
    const uint32_t content = document->content;
    bk_answer answer;
    TEST_CHECK(bk_document_newline_set(document, true, false, &answer) == BK_OK);
    bk_document_group_close(document);
    app_edit(document, 0, 0, "X");
    const uint32_t records = document->history.count;
    const uint64_t version = document->version;
    bk_document_newline_apart(document, true);
    TEST_CHECK(document->version == version);
    bk_document_newline_apart(document, false);
    TEST_CHECK(document->version == version + 1U);
    TEST_CHECK(document->changes_count == 0);
    TEST_CHECK(!document->newline_is_pair);
    TEST_CHECK(document->history.count == records);
    TEST_CHECK(bk_document_group_is_open(document));
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    TEST_CHECK(!document->newline_is_pair);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    TEST_CHECK(!document->newline_is_pair);
    TEST_CHECK(document->content == content);
    TEST_CHECK(bk_document_redo(document, &answer) == BK_OK);
    TEST_CHECK(!document->newline_is_pair);
    TEST_CHECK(bk_document_redo(document, &answer) == BK_OK);
    const bk_reader after = bk_document_reader(document);
    app_text_check(&after, "Xone\ntwo");
    TEST_CHECK(!document->newline_is_pair);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void a_command_that_changes_nothing_keeps_the_redo(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "a\r\nb", 4096);
    TEST_CHECK(document->newline_is_pair);
    app_edit(document, 0, 0, "X");
    bk_answer answer;
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    const uint64_t version = document->version;
    app_edit(document, 1, 1, "");
    app_edit(document, 1, 1, "\r"); // Half of the line break that is already there.
    TEST_CHECK(document->version == version);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_NOTHING_TO_DO);
    TEST_CHECK(bk_document_redo(document, &answer) == BK_OK);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// As an element of the undo stack of Monaco: edits join it until somebody closes it, and undo and
// redo close it.
static void a_group_stays_open_until_it_is_closed(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abc", 4096);
    TEST_CHECK(!bk_document_group_is_open(document));
    app_edit(document, 0, 0, "X");
    TEST_CHECK(bk_document_group_is_open(document));
    bk_document_group_close(document);
    TEST_CHECK(!bk_document_group_is_open(document));
    app_edit(document, 1, 1, "");
    TEST_CHECK(!bk_document_group_is_open(document));
    app_edit(document, 1, 1, "Y");
    bk_answer answer;
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    TEST_CHECK(!bk_document_group_is_open(document));
    TEST_CHECK(bk_document_redo(document, &answer) == BK_OK);
    TEST_CHECK(!bk_document_group_is_open(document));
    TEST_CHECK(bk_document_newline_set(document, true, false, &answer) == BK_OK);
    TEST_CHECK(bk_document_group_is_open(document));
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// While an editor is in the middle of a sequence, nothing changes the text, and then all goes on.
static void a_locked_document_changes_nothing(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abc", 4096);
    app_edit(document, 0, 0, "X");
    bk_document_group_close(document);
    app_edit(document, 4, 4, "Y");
    const uint64_t version = document->version;
    bk_document_lock(document);
    const blk_edit edit = {.start = 0, .end = 1, .text = (const uint8_t *)"Z", .text_bytes = 1};
    const bk_edit_batch batch = {.edits = &edit, .count = 1};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_BUSY);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_BUSY);
    TEST_CHECK(bk_document_redo(document, &answer) == BK_BUSY);
    TEST_CHECK(bk_document_newline_set(document, true, false, &answer) == BK_BUSY);
    TEST_CHECK(document->version == version);
    TEST_CHECK(!document->newline_is_pair);
    bk_document_unlock(document);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    const bk_reader reader = bk_document_reader(document);
    app_text_check(&reader, "Xabc");
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// The tests of `inverse` of `TextEdit` with letters out of the BMP: undo gives back the text.
static void undo_is_the_inverse_of_an_edit(void) {
    static const uint8_t smile[] = "\xF0\x9F\x98\x80";
    static const uint8_t clef[] = "\xF0\x9D\x84\x9E";
    static const uint8_t lines[] = "x\n\xF0\x9F\x98\x80\xF0\x9D\x84\x9E";
    static const struct {
        const char *text;
        blk_edit edits[2];
        uint32_t count;
        const char *after;
    } rows[] = {
        {"abc", {{.start = 1, .end = 1, .text = smile, .text_bytes = 4}}, 1,
            "a\xF0\x9F\x98\x80"
            "bc"},
        {"abc\ndef", {{.start = 1, .end = 5, .text = lines, .text_bytes = 10}}, 1,
            "ax\n\xF0\x9F\x98\x80\xF0\x9D\x84\x9E"
            "ef"},
        {"abcd",
            {{.start = 1, .end = 1, .text = smile, .text_bytes = 4},
                {.start = 2, .end = 3, .text = clef, .text_bytes = 4}},
            2,
            "a\xF0\x9F\x98\x80"
            "b\xF0\x9D\x84\x9E"
            "d"},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, rows[row].text, 4096);
        const bk_edit_batch batch = {.edits = rows[row].edits, .count = rows[row].count};
        bk_answer answer;
        TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
        bk_reader reader = bk_document_reader(document);
        app_text_check(&reader, rows[row].after);
        TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
        reader = bk_document_reader(document);
        app_text_check(&reader, rows[row].text);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_commands_equal_the_model),
        TEST_CASE(inputs_the_fuzzer_found_equal_the_model),
        TEST_CASE(keys_that_delete_whole_pieces_make_one_record),
        TEST_CASE(neighbours_in_memory_are_not_neighbours_in_the_text),
        TEST_CASE(a_line_ending_is_undone_with_the_edit_before_it),
        TEST_CASE(a_line_ending_apart_is_not_undone),
        TEST_CASE(a_command_that_changes_nothing_keeps_the_redo),
        TEST_CASE(a_group_stays_open_until_it_is_closed),
        TEST_CASE(a_locked_document_changes_nothing),
        TEST_CASE(undo_is_the_inverse_of_an_edit),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
