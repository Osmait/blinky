#include "text/edit.h"

#include "base/result.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/document_check.h"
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

// The text is one piece, cut in many. What each key removes is next to the last one in memory, but
// sometimes it is a whole piece, and its leaf goes away with it.
static void keys_that_delete_whole_pieces_make_one_record(void) {
    app_memory memory = {.allocations = 0};
    static char text[2001];
    (void)memset(text, 'a', sizeof(text) - 1U);
    ed_document *document = app_document(&memory, text, 20000);
    for (uint32_t at = 2; at < 600; at += 3) app_edit(document, at, at, "X");
    for (uint32_t at = 900; at > 0; at -= 1) {
        const ed_edit edit = {.start = at - 1U, .end = at};
        const ed_edit_batch batch = {
            .edits = &edit, .count = 1, .continues = at < 900, .forgets = true};
        ed_answer answer;
        TEST_CHECK(ed_document_edit(document, &batch, &answer) == ED_OK);
        document_check(document);
    }
    ed_answer undone;
    while (ed_document_undo(document, &undone) == ED_OK) document_check(document);
    TEST_CHECK(ed_document_destroy(document) == ED_OK);
}

static void neighbours_in_memory_are_not_neighbours_in_the_text(void) {
    app_memory memory = {.allocations = 0};
    ed_document *document = app_document(&memory, "abcd", 4096);
    app_edit(document, 2, 2, "X");
    static const ed_edit edits[] = {{.start = 3, .end = 5}, {.start = 0, .end = 2}};
    for (uint32_t index = 0; index < 2; index += 1) {
        const ed_edit_batch batch = {
            .edits = &edits[index], .count = 1, .continues = index > 0, .forgets = true};
        ed_answer answer;
        TEST_CHECK(ed_document_edit(document, &batch, &answer) == ED_OK);
    }
    const ed_reader after = ed_document_reader(document);
    app_text_check(&after, "X");
    ed_answer undone;
    TEST_CHECK(ed_document_undo(document, &undone) == ED_OK);
    const ed_reader before = ed_document_reader(document);
    app_text_check(&before, "abXcd");
    TEST_CHECK(ed_document_destroy(document) == ED_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_commands_equal_the_model),
        TEST_CASE(keys_that_delete_whole_pieces_make_one_record),
        TEST_CASE(neighbours_in_memory_are_not_neighbours_in_the_text),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
