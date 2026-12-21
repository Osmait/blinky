#include "base/result.h"
#include "edit/editor.h"
#include "edit/editor_world.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct value_step {
    const char *text;
    uint32_t from;
    uint32_t to;
    bool is_next;
    const char *wanted; // NULL when nothing happens.
    uint32_t after_from;
    uint32_t after_to;
} value_step;

static void the_word_at_the_cursor_changes(void) {
    static const value_step steps[] = {
        // A cursor stays where it is if the value has one letter, and else the value is selected.
        {"a 5 b", 2, 2, true, "a 6 b", 2, 2},
        {"a 5 b", 3, 3, true, "a 6 b", 3, 3},
        {"a true b", 4, 4, true, "a false b", 2, 7},
        // The letter after the cursor goes before the word, as in Monaco.
        {"x 19", 3, 3, true, "x 110", 3, 5},
        {"x 19", 4, 4, true, "x 20", 2, 4},
        // A selection counts before the word that has its start.
        {"12", 0, 1, true, "22", 0, 1},
        {"a true", 2, 6, false, "a false", 2, 7},
        {"a true", 6, 2, false, "a false", 2, 7},
        {"private x", 0, 9, true, "public x", 0, 6},
        {"foo", 1, 1, true, NULL, 1, 1},
        {"", 0, 0, true, NULL, 0, 0},
        {"0", 0, 0, false, NULL, 0, 0},
    };
    for (uint32_t index = 0; index < sizeof(steps) / sizeof(steps[0]); index += 1) {
        const value_step *step = &steps[index];
        editor_world self;
        editor_world_open(&self, step->text, 8, 128);
        editor_world_select(&self, 0, step->from, 0, step->to);
        const bk_do command = {.kind = step->is_next ? BK_DO_VALUE_NEXT : BK_DO_VALUE_PREVIOUS};
        const bk_result result = bk_editor_do(&self.editor, &command).result;
        TEST_CHECK(result == (step->wanted == NULL ? BK_NOTHING_TO_DO : BK_OK));
        editor_world_text(&self, step->wanted == NULL ? step->text : step->wanted);
        editor_world_check(&self, 0, editor_world_range(0, step->after_from, 0, step->after_to));
        editor_world_close(&self);
    }
}

static void it_is_one_group_of_undo(void) {
    editor_world self;
    editor_world_open(&self, "1", 8, 128);
    const bk_do next = {.kind = BK_DO_VALUE_NEXT};
    TEST_CHECK(bk_editor_do(&self.editor, &next).result == BK_OK);
    TEST_CHECK(bk_editor_do(&self.editor, &next).result == BK_OK);
    editor_world_text(&self, "3");
    const bk_do undo = {.kind = BK_DO_UNDO};
    TEST_CHECK(bk_editor_do(&self.editor, &undo).result == BK_OK);
    editor_world_text(&self, "2");
    editor_world_close(&self);
}

static void a_selection_of_two_lines_has_no_value(void) {
    editor_world self;
    editor_world_open(&self, "1\n2", 8, 128);
    editor_world_select(&self, 0, 0, 1, 1);
    const bk_do next = {.kind = BK_DO_VALUE_NEXT};
    TEST_CHECK(bk_editor_do(&self.editor, &next).result == BK_NOTHING_TO_DO);
    editor_world_text(&self, "1\n2");
    editor_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_word_at_the_cursor_changes),
        TEST_CASE(it_is_one_group_of_undo),
        TEST_CASE(a_selection_of_two_lines_has_no_value),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
