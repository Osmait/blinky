// An editor over a document that several people share. With nobody else in it, it does what it does
// without the module, and undo too. `editors.h` has others who write at any moment.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "together/desk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static const char start_text[] = "one two(three) four\n    five \xC3\xA9 six\n\n<b>seven</b>\nlast";

// The same ----------------------------------------------------------------------------------------

static void desks_are_equal(const desk *a, const desk *b) {
    static uint8_t texts[2][DESK_TEXT_MAX];
    const uint32_t size = desk_text(a, texts[0]);
    TEST_CHECK(desk_text(b, texts[1]) == size);
    TEST_CHECK(memcmp(texts[0], texts[1], size) == 0);
    blk_selection selections[2][DESK_SELECTIONS_MAX];
    const uint32_t count = blk_editor_selections(a->editor, selections[0], DESK_SELECTIONS_MAX);
    TEST_CHECK(blk_editor_selections(b->editor, selections[1], DESK_SELECTIONS_MAX) == count);
    TEST_CHECK(memcmp(selections[0], selections[1], sizeof(blk_selection) * count) == 0);
    const blk_document_info infos[2] = {desk_info(a), desk_info(b)};
    TEST_CHECK(infos[0].can_undo == infos[1].can_undo);
    TEST_CHECK(infos[0].can_redo == infos[1].can_redo);
}

static void test_alone_it_is_the_same_editor(void) {
    test_random random = {.state = 11};
    for (uint32_t session = 0; session < 40; session += 1) {
        desk alone;
        desk shared;
        desk_open(&alone, start_text, 0);
        desk_open(&shared, start_text, 5);
        const uint32_t steps = 20U + (test_random_next(&random) % 150U);
        for (uint32_t step = 0; step < steps; step += 1) {
            uint32_t numbers[DESK_NUMBERS];
            for (uint32_t at = 0; at < DESK_NUMBERS; at += 1) {
                numbers[at] = test_random_next(&random);
            }
            const blk_editor_command command = desk_command(&alone, numbers);
            const blk_result result = blk_editor_do(alone.editor, &command, NULL);
            TEST_CHECK(blk_editor_do(shared.editor, &command, NULL) == result);
            desks_are_equal(&alone, &shared);
        }
        // Every step of undo, and all of them again.
        const uint32_t kinds[2] = {BLK_DO_UNDO, BLK_DO_REDO};
        for (uint32_t turn = 0; turn < 2; turn += 1) {
            const blk_editor_command command = {.size = sizeof(command), .kind = kinds[turn]};
            blk_result result = BLK_OK;
            while (result == BLK_OK) {
                result = blk_editor_do(alone.editor, &command, NULL);
                TEST_CHECK(blk_editor_do(shared.editor, &command, NULL) == result);
                desks_are_equal(&alone, &shared);
            }
            TEST_CHECK(result == BLK_NOTHING_TO_DO);
        }
        desk_close(&alone);
        desk_close(&shared);
    }
}

// With others -------------------------------------------------------------------------------------

// A word is one step of undo also when somebody writes in the middle of it, and only it goes.
static void test_a_word_is_one_step(void) {
    desk desks[2];
    desk_open(&desks[0], "....", 5);
    desk_open(&desks[1], "", 9);
    desk_gets(&desks[1], &desks[0]);
    const char *word = "word";
    for (uint32_t index = 0; index < 4; index += 1) {
        const blk_editor_command mine = {.size = sizeof(mine),
            .kind = BLK_DO_TYPE,
            .flags = BLK_HOW_KEYBOARD | BLK_HOW_WITHOUT_TOKENS,
            .text = (const uint8_t *)&word[index],
            .text_bytes = 1};
        TEST_CHECK(blk_editor_do(desks[0].editor, &mine, NULL) == BLK_OK);
        desk_gets(&desks[1], &desks[0]);
        const blk_edit edit = {.start = 1, .end = 1, .text = (const uint8_t *)"X", .text_bytes = 1};
        const blk_command theirs = {.size = sizeof(theirs), .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(desks[1].document, &theirs, NULL) == BLK_OK);
        desk_gets(&desks[0], &desks[1]);
    }
    uint8_t text[DESK_TEXT_MAX];
    TEST_CHECK(desk_text(&desks[0], text) == 12);
    TEST_CHECK(memcmp(text, "wXXXXord....", 12) == 0);
    const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
    TEST_CHECK(blk_editor_do(desks[0].editor, &undo, NULL) == BLK_OK);
    TEST_CHECK(desk_text(&desks[0], text) == 8);
    TEST_CHECK(memcmp(text, "XXXX....", 8) == 0);
    TEST_CHECK(blk_editor_do(desks[0].editor, &undo, NULL) == BLK_NOTHING_TO_DO);
    const blk_editor_command redo = {.size = sizeof(redo), .kind = BLK_DO_REDO};
    TEST_CHECK(blk_editor_do(desks[0].editor, &redo, NULL) == BLK_OK);
    TEST_CHECK(desk_text(&desks[0], text) == 12);
    TEST_CHECK(memcmp(text, "wXXXXord....", 12) == 0);
    desk_close(&desks[0]);
    desk_close(&desks[1]);
}

// Two people delete the same line, and one of them undoes it. The line stays out, as the other one
// deleted it too, so the text is not the one of before. Nor are its selections: they do not fit.
static void test_undo_of_what_two_deleted(void) {
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        desk desks[2];
        desk_open(&desks[0], "first line\nthe line that both delete\n", 71);
        desk_open(&desks[1], "", 42);
        desk_gets(&desks[1], &desks[0]);
        const uint32_t saved = desk_info(&desks[1]).content;
        const blk_selection place = {.anchor = 20, .cursor = 20};
        for (uint32_t index = 0; index < 2; index += 1) {
            TEST_CHECK(blk_editor_select(desks[index].editor, &place, 1, NULL) == BLK_OK);
            TEST_CHECK(desk_does(&desks[index], BLK_DO_DELETE_LINES) == BLK_OK);
        }
        const blk_document_info before = desk_info(&desks[1]);
        desk_gets(&desks[1], &desks[0]);
        // What came changes nothing here, and the document is as it was.
        TEST_CHECK(desk_info(&desks[1]).content == before.content);
        TEST_CHECK(desk_info(&desks[1]).version == before.version);
        TEST_CHECK((turn == 0 ? desk_does(&desks[1], BLK_DO_UNDO)
                              : blk_document_undo(desks[1].document, NULL)) == BLK_OK);
        desk_text_is(&desks[1], "first line\n");
        TEST_CHECK(desk_info(&desks[1]).content != saved);
        TEST_CHECK(desk_does(&desks[1], BLK_DO_REDO) == BLK_OK);
        desk_text_is(&desks[1], "first line\n");
        desk_gets(&desks[0], &desks[1]);
        desk_text_is(&desks[0], "first line\n");
        desk_close(&desks[0]);
        desk_close(&desks[1]);
    }
}

// A redo does not give back a number either, when somebody deleted what was undone meanwhile.
static void test_redo_of_what_another_one_deleted(void) {
    desk desks[2];
    desk_open(&desks[0], "....", 5);
    desk_open(&desks[1], "", 9);
    desk_gets(&desks[1], &desks[0]);
    desk_types(&desks[0], "word");
    const uint32_t with_word = desk_info(&desks[0]).content;
    desk_gets(&desks[1], &desks[0]);
    const blk_edit edit = {.start = 0, .end = 4};
    const blk_command deletes = {.size = sizeof(deletes), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(desks[1].document, &deletes, NULL) == BLK_OK);
    TEST_CHECK(desk_does(&desks[0], BLK_DO_UNDO) == BLK_OK);
    desk_gets(&desks[0], &desks[1]);
    TEST_CHECK(desk_does(&desks[0], BLK_DO_REDO) == BLK_OK);
    desk_text_is(&desks[0], "....");
    TEST_CHECK(desk_info(&desks[0]).content != with_word);
    desk_close(&desks[0]);
    desk_close(&desks[1]);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_a_word_is_one_step),
        TEST_CASE(test_undo_of_what_two_deleted),
        TEST_CASE(test_redo_of_what_another_one_deleted),
        TEST_CASE(test_alone_it_is_the_same_editor),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
