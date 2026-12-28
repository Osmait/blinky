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
    TEST_CHECK(memcmp(text, "wXXXordX....", 12) == 0);
    const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
    TEST_CHECK(blk_editor_do(desks[0].editor, &undo, NULL) == BLK_OK);
    TEST_CHECK(desk_text(&desks[0], text) == 8);
    TEST_CHECK(memcmp(text, "XXXX....", 8) == 0);
    TEST_CHECK(blk_editor_do(desks[0].editor, &undo, NULL) == BLK_NOTHING_TO_DO);
    const blk_editor_command redo = {.size = sizeof(redo), .kind = BLK_DO_REDO};
    TEST_CHECK(blk_editor_do(desks[0].editor, &redo, NULL) == BLK_OK);
    TEST_CHECK(desk_text(&desks[0], text) == 12);
    TEST_CHECK(memcmp(text, "wXXXordX....", 12) == 0);
    desk_close(&desks[0]);
    desk_close(&desks[1]);
}

// Two people type in the same place, as in a document that both just opened. A message goes after
// each few keys, and then who came first is the first one, or the one with the larger number.
static void test_words_typed_at_once_are_whole(void) {
    static const char *const words[2] = {"hello there!", "GOOD MORNING"};
    const uint32_t size = (uint32_t)strlen(words[0]);
    TEST_CHECK(strlen(words[1]) == size);
    for (uint32_t keys = 0; keys < 5; keys += 1) {
        desk desks[2];
        desk_open(&desks[0], "", 71);
        desk_open(&desks[1], "", 42);
        for (uint32_t at = 0; at < size; at += 1) {
            for (uint32_t index = 0; index < 2; index += 1) {
                const char key[2] = {words[index][at], 0};
                desk_types(&desks[index], key);
                if (keys == 0) desk_gets(&desks[1U - index], &desks[index]);
            }
            if (keys == 0 || (at + 1U) % keys != 0) continue;
            desk_gets(&desks[0], &desks[1]);
            desk_gets(&desks[1], &desks[0]);
        }
        desk_gets(&desks[0], &desks[1]);
        desk_gets(&desks[1], &desks[0]);
        for (uint32_t index = 0; index < 2; index += 1) {
            desk_text_is(
                &desks[index], keys == 0 ? "GOOD MORNINGhello there!" : "hello there!GOOD MORNING");
            desk_close(&desks[index]);
        }
    }
}

static void desk_writes(const desk *self, uint64_t start, uint64_t end, const char *text) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self->document, &command, NULL) == BLK_OK);
}

static void desk_selection_is(const desk *self, uint64_t anchor, uint64_t cursor) {
    blk_selection now = {.anchor = 0};
    TEST_CHECK(blk_editor_selections(self->editor, &now, 1) == 1);
    TEST_CHECK(now.anchor == anchor);
    TEST_CHECK(now.cursor == cursor);
}

// A selection has the letters that were selected, and not what another one writes at its ends. What
// the app writes in the same document goes in, as in Monaco.
static void test_a_selection_does_not_take_what_others_write(void) {
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        const bool is_forward = turn == 0;
        desk desks[2];
        desk_open(&desks[0], "the name", 71);
        desk_open(&desks[1], "", 42);
        desk_gets(&desks[1], &desks[0]);
        const blk_selection name = {.anchor = is_forward ? 4 : 8, .cursor = is_forward ? 8 : 4};
        TEST_CHECK(blk_editor_select(desks[0].editor, &name, 1, NULL) == BLK_OK);
        desk_writes(&desks[1], 8, 8, " of my dog");
        desk_writes(&desks[1], 4, 4, "old ");
        desk_gets(&desks[0], &desks[1]);
        desk_selection_is(&desks[0], is_forward ? 8 : 12, is_forward ? 12 : 8);
        // One of the app and one of another person, and the editor sees both at once.
        desk_writes(&desks[0], 12, 12, "s");
        desk_writes(&desks[1], 12, 12, "!");
        desk_gets(&desks[0], &desks[1]);
        desk_selection_is(&desks[0], is_forward ? 8 : 13, is_forward ? 13 : 8);
        desk_text_is(&desks[0], "the old names! of my dog");
        desk_types(&desks[0], "age");
        desk_text_is(&desks[0], "the old age! of my dog");
        desk_gets(&desks[1], &desks[0]);
        desk_text_is(&desks[1], "the old age! of my dog");
        desk_close(&desks[0]);
        desk_close(&desks[1]);
    }
}

// Another person sees in a selection what its owner has in it.
static void test_others_see_the_selection_of_its_owner(void) {
    static const struct {
        blk_selection selected;
        uint32_t start; // Where the other one writes `XY`.
        uint32_t end;
        blk_selection wanted; // For both.
    } rows[] = {{{4, 7}, 4, 4, {6, 9}}, {{7, 4}, 4, 4, {9, 6}}, {{0, 11}, 0, 0, {2, 13}},
        {{4, 7}, 7, 7, {4, 7}}, {{7, 4}, 7, 7, {7, 4}}, {{5, 5}, 5, 5, {5, 5}},
        {{0, 0}, 0, 0, {0, 0}}, {{0, 11}, 11, 11, {0, 11}}, {{11, 11}, 11, 11, {11, 11}},
        {{4, 7}, 3, 4, {5, 8}}, {{4, 7}, 7, 8, {4, 7}}};
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        desk desks[2];
        desk_open(&desks[0], "foo bar baz", 71);
        desk_open(&desks[1], "", 42);
        desk_gets(&desks[1], &desks[0]);
        TEST_CHECK(blk_editor_select(desks[0].editor, &rows[row].selected, 1, NULL) == BLK_OK);
        desk_shows(&desks[0], &desks[1]);
        desk_writes(&desks[1], rows[row].start, rows[row].end, "XY");
        desk_gets(&desks[0], &desks[1]);
        const blk_selection wanted = rows[row].wanted;
        desk_selection_is(&desks[0], wanted.anchor, wanted.cursor);
        const blk_selection seen = desk_sees(&desks[1]);
        TEST_CHECK(seen.anchor == wanted.anchor && seen.cursor == wanted.cursor);
        desk_close(&desks[0]);
        desk_close(&desks[1]);
    }
}

// A text that was replaced comes back in its place, and not after what another one wrote behind the
// new one. Also if it was deleted first, letter by letter or at once, and the new one typed later.
static void test_undo_gives_back_a_text_in_its_place(void) {
    static const struct {
        const char *start;
        struct {
            uint32_t start;
            uint32_t end;
            const char *text;
        } steps[4];     // With NULL there are no more.
        uint32_t place; // Where the other one writes, and what.
        const char *written;
        const char *between;
        const char *wanted;
    } rows[] = {
        {"let foo;", {{4, 7, "bar"}}, 7, " = 1", "let bar = 1;", "let foo = 1;"},
        {"let foo;", {{4, 7, ""}, {4, 4, "bar"}}, 7, " = 1", "let bar = 1;", "let foo = 1;"},
        {"let foo;", {{6, 7, ""}, {5, 6, ""}, {4, 5, ""}, {4, 4, "bar"}}, 7, " = 1", "let bar = 1;",
            "let foo = 1;"},
        {"let foo;", {{4, 5, ""}, {4, 5, ""}, {4, 5, ""}, {4, 4, "bar"}}, 7, " = 1", "let bar = 1;",
            "let foo = 1;"},
        {"let foo;", {{4, 7, "bar"}}, 4, "my ", "let my bar;", "let my foo;"},
        {"let foo", {{4, 7, "bar"}}, 7, "!", "let bar!", "let foo!"},
        {"one\ntwo\nend", {{0, 7, "ONE\nTWO"}}, 7, "\nthree", "ONE\nTWO\nthree\nend",
            "one\ntwo\nthree\nend"},
    };
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        desk desks[2];
        desk_open(&desks[0], rows[row].start, 71);
        desk_open(&desks[1], "", 42);
        desk_gets(&desks[1], &desks[0]);
        for (uint32_t step = 0; step < 4 && rows[row].steps[step].text != NULL; step += 1) {
            desk_writes(&desks[0], rows[row].steps[step].start, rows[row].steps[step].end,
                rows[row].steps[step].text);
        }
        desk_gets(&desks[1], &desks[0]);
        desk_writes(&desks[1], rows[row].place, rows[row].place, rows[row].written);
        desk_gets(&desks[0], &desks[1]);
        desk_text_is(&desks[0], rows[row].between);
        while (desk_info(&desks[0]).can_undo != 0) {
            TEST_CHECK(blk_document_undo(desks[0].document, NULL) == BLK_OK);
        }
        desk_gets(&desks[1], &desks[0]);
        desk_text_is(&desks[0], rows[row].wanted);
        desk_text_is(&desks[1], rows[row].wanted);
        while (desk_info(&desks[0]).can_redo != 0) {
            TEST_CHECK(blk_document_redo(desks[0].document, NULL) == BLK_OK);
        }
        desk_text_is(&desks[0], rows[row].between);
        desk_close(&desks[0]);
        desk_close(&desks[1]);
    }
}

// Another one writes over all that was selected.
static void test_a_selection_that_goes_away_is_a_cursor(void) {
    desk desks[2];
    desk_open(&desks[0], "the name", 71);
    desk_open(&desks[1], "", 42);
    desk_gets(&desks[1], &desks[0]);
    const blk_selection name = {.anchor = 8, .cursor = 4};
    TEST_CHECK(blk_editor_select(desks[0].editor, &name, 1, NULL) == BLK_OK);
    desk_writes(&desks[1], 4, 8, "age");
    desk_gets(&desks[0], &desks[1]);
    desk_text_is(&desks[0], "the age");
    blk_selection now = {.anchor = 0};
    TEST_CHECK(blk_editor_selections(desks[0].editor, &now, 1) == 1);
    TEST_CHECK(now.anchor == now.cursor);
    desk_types(&desks[0], "x");
    desk_gets(&desks[1], &desks[0]);
    uint8_t text[DESK_TEXT_MAX];
    TEST_CHECK(desk_text(&desks[1], text) == 8); // Nothing of the other one went away.
    desk_close(&desks[0]);
    desk_close(&desks[1]);
}

// Who goes back to a place of a snippet writes over it, and not over what another one wrote after.
static void test_a_place_of_a_snippet_does_not_take_what_others_write(void) {
    desk desks[2];
    desk_open(&desks[0], ".", 71);
    desk_open(&desks[1], "", 42);
    desk_gets(&desks[1], &desks[0]);
    const char *text = "f(${1:one}, ${2:two})$0";
    const blk_snippet snippet = {.size = sizeof(snippet),
        .flags = BLK_SNIPPET_WITHOUT_TOKENS,
        .text = {.text = (const uint8_t *)text, .text_bytes = strlen(text)}};
    TEST_CHECK(blk_editor_snippet(desks[0].editor, &snippet, NULL) == BLK_OK);
    desk_gets(&desks[1], &desks[0]);
    desk_writes(&desks[1], 5, 5, "+1");
    desk_writes(&desks[1], 2, 2, "-");
    desk_gets(&desks[0], &desks[1]);
    desk_selection_is(&desks[0], 3, 6);
    TEST_CHECK(desk_does(&desks[0], BLK_DO_SNIPPET_NEXT) == BLK_OK);
    TEST_CHECK(desk_does(&desks[0], BLK_DO_SNIPPET_PREVIOUS) == BLK_OK);
    desk_selection_is(&desks[0], 3, 6);
    desk_types(&desks[0], "a");
    desk_text_is(&desks[0], "f(-a+1, two).");
    desk_close(&desks[0]);
    desk_close(&desks[1]);
}

// The names of a tag that change together, and what another one writes after one is not of the
// name.
static void test_a_linked_name_does_not_take_what_others_write(void) {
    for (uint32_t index = 0; index < 2; index += 1) {
        desk desks[2];
        desk_open(&desks[0], "<div></div>", 71);
        desk_open(&desks[1], "", 42);
        desk_gets(&desks[1], &desks[0]);
        const blk_selection cursor = {.anchor = 4, .cursor = 4};
        TEST_CHECK(blk_editor_select(desks[0].editor, &cursor, 1, NULL) == BLK_OK);
        const blk_range names[2] = {{.start = 1, .end = 4}, {.start = 7, .end = 10}};
        TEST_CHECK(blk_editor_link(desks[0].editor, names, 2, NULL, NULL) == BLK_OK);
        desk_writes(&desks[1], 4, 4, "-1");
        desk_gets(&desks[0], &desks[1]);
        desk_text_is(&desks[0], "<div-1></div>");
        desk_types(&desks[0], "s");
        desk_text_is(&desks[0], "<divs-1></divs>");
        // One of the names goes away, and somebody writes there: they are not the same any more.
        desk_gets(&desks[1], &desks[0]);
        const uint64_t start = index == 0 ? 1 : 10;
        desk_writes(&desks[1], start, start + 4U, "p");
        desk_gets(&desks[0], &desks[1]);
        desk_types(&desks[0], "xy");
        desk_text_is(&desks[0], index == 0 ? "<xyp-1></divs>" : "<divsxy-1></p>");
        TEST_CHECK(blk_editor_linked(desks[0].editor, NULL, 0) == 0);
        desk_close(&desks[0]);
        desk_close(&desks[1]);
    }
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
        TEST_CASE(test_words_typed_at_once_are_whole),
        TEST_CASE(test_a_selection_does_not_take_what_others_write),
        TEST_CASE(test_others_see_the_selection_of_its_owner),
        TEST_CASE(test_undo_gives_back_a_text_in_its_place),
        TEST_CASE(test_a_selection_that_goes_away_is_a_cursor),
        TEST_CASE(test_a_place_of_a_snippet_does_not_take_what_others_write),
        TEST_CASE(test_a_linked_name_does_not_take_what_others_write),
        TEST_CASE(test_undo_of_what_two_deleted),
        TEST_CASE(test_redo_of_what_another_one_deleted),
        TEST_CASE(test_alone_it_is_the_same_editor),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
