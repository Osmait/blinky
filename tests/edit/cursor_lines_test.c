// What each command leaves is compared with Monaco in thousands of sessions (`oracle/README.md`).
// Here is what a person does with them, and what happens when the cursors do not fit.
#include "base/result.h"
#include "edit/editor.h"
#include "edit/editor_world.h"
#include "edit/reveals.h"
#include "rules/language.h"
#include "test.h"

#include <stddef.h>
#include <stdint.h>

static bk_done run(editor_world *self, bk_do_kind kind) {
    const bk_do command = {.kind = kind};
    return bk_editor_do(&self->editor, &command);
}

static bk_done type(editor_world *self, const char *text, uint32_t bytes) {
    const bk_do command = {.kind = BK_DO_TYPE, .text = (const uint8_t *)text, .text_bytes = bytes};
    return bk_editor_do(&self->editor, &command);
}

static void a_cursor_goes_to_the_end_of_each_line(void) {
    editor_world self;
    editor_world_open(&self, "one\n\nthree\nfour", 8, 64);
    editor_world_select(&self, 0, 1, 2, 2);
    TEST_CHECK(run(&self, BK_DO_ADD_LINE_ENDS).cursors_left_out == 0);
    TEST_CHECK(self.editor.cursors.count == 3);
    editor_world_check(&self, 0, editor_world_range(0, 3, 0, 3));
    editor_world_check(&self, 1, editor_world_range(1, 0, 1, 0));
    editor_world_check(&self, 2, editor_world_range(2, 2, 2, 2));
    // A selection that ends at the start of a line has no cursor there.
    editor_world_select(&self, 2, 0, 3, 0);
    (void)run(&self, BK_DO_ADD_LINE_ENDS);
    TEST_CHECK(self.editor.cursors.count == 1);
    editor_world_check(&self, 0, editor_world_range(2, 5, 2, 5));
    // And without any selection, nothing changes.
    (void)run(&self, BK_DO_ADD_LINE_ENDS);
    editor_world_check(&self, 0, editor_world_range(2, 5, 2, 5));
    editor_world_close(&self);
}

// The columns are in units of UTF-16, and shorter lines give their end.
static void the_same_columns_go_to_an_end_of_the_text(void) {
    editor_world self;
    editor_world_open(&self, "abcdef\n\xC3\xB1\xC3\xB1\xC3\xB1\xC3\xB1\nab\nabcd", 8, 64);
    editor_world_select(&self, 1, 2, 1, 6);
    TEST_CHECK(run(&self, BK_DO_ADD_TO_BOTTOM).reveal.what == BK_REVEAL_NOTHING);
    TEST_CHECK(self.editor.cursors.count == 3);
    editor_world_check(&self, 0, editor_world_range(1, 2, 1, 6));
    editor_world_check(&self, 1, editor_world_range(2, 1, 2, 2));
    editor_world_check(&self, 2, editor_world_range(3, 1, 3, 3));
    editor_world_select(&self, 1, 6, 1, 2);
    (void)run(&self, BK_DO_ADD_TO_TOP);
    TEST_CHECK(self.editor.cursors.count == 2);
    editor_world_check(&self, 0, editor_world_range(1, 2, 1, 6));
    editor_world_check(&self, 1, editor_world_range(0, 1, 0, 3));
    editor_world_close(&self);
}

static void the_farthest_ones_are_left_out(void) {
    editor_world self;
    editor_world_open(&self, "a\nb\nc\nd\ne\nf\ng", 8, 64);
    editor_world_select(&self, 0, 0, 6, 1);
    TEST_CHECK(run(&self, BK_DO_ADD_LINE_ENDS).cursors_left_out == 7U - EDITOR_WORLD_CURSORS);
    TEST_CHECK(self.editor.cursors.count == EDITOR_WORLD_CURSORS);
    editor_world_check(&self, 3, editor_world_range(3, 1, 3, 1));
    editor_world_select(&self, 6, 0, 6, 0);
    TEST_CHECK(run(&self, BK_DO_ADD_TO_TOP).cursors_left_out == 7U - EDITOR_WORLD_CURSORS);
    editor_world_check(&self, 3, editor_world_range(3, 0, 3, 0));
    editor_world_close(&self);
}

static void another_cursor_is_the_main_one(void) {
    editor_world self;
    editor_world_open(&self, "a\nb\nc", 8, 64);
    editor_world_select(&self, 0, 0, 0, 1);
    (void)run(&self, BK_DO_ADD_TO_BOTTOM);
    TEST_CHECK(run(&self, BK_DO_NEXT_CURSOR).reveal.what == BK_REVEAL_SELECTION);
    editor_world_check(&self, 0, editor_world_range(1, 0, 1, 1));
    editor_world_check(&self, 2, editor_world_range(0, 0, 0, 1));
    (void)run(&self, BK_DO_PREVIOUS_CURSOR);
    (void)run(&self, BK_DO_PREVIOUS_CURSOR);
    editor_world_check(&self, 0, editor_world_range(2, 0, 2, 1));
    // Nobody writes in this editor, and Monaco does not turn its cursors either.
    self.editor.settings.is_read_only = true;
    TEST_CHECK(run(&self, BK_DO_NEXT_CURSOR).result == BK_NOTHING_TO_DO);
    editor_world_check(&self, 0, editor_world_range(2, 0, 2, 1));
    TEST_CHECK(run(&self, BK_DO_ADD_TO_TOP).result == BK_OK);
    editor_world_close(&self);
}

// Cursors in other lines do not end the group of undo, and another main cursor does.
static void what_is_typed_goes_on_in_its_group(void) {
    editor_world self;
    editor_world_open(&self, "a\nb", 8, 64);
    editor_world_select(&self, 0, 1, 0, 1);
    (void)type(&self, "x", 1);
    (void)run(&self, BK_DO_ADD_TO_BOTTOM);
    (void)type(&self, "y", 1);
    editor_world_text(&self, "axy\nby");
    (void)run(&self, BK_DO_UNDO);
    editor_world_text(&self, "a\nb");
    editor_world_select(&self, 0, 1, 0, 1);
    (void)type(&self, "x", 1);
    (void)run(&self, BK_DO_NEXT_CURSOR);
    (void)type(&self, "y", 1);
    (void)run(&self, BK_DO_UNDO);
    editor_world_text(&self, "ax\nb");
    editor_world_close(&self);
}

static void a_line_breaks_after_the_cursor(void) {
    editor_world self;
    editor_world_open(&self, "  one two", 8, 64);
    self.editor.settings.auto_indent = BK_LEVEL_KEEP;
    editor_world_select(&self, 0, 5, 0, 6);
    TEST_CHECK(run(&self, BK_DO_LINE_BREAK).reveal.what == BK_REVEAL_CURSORS);
    editor_world_text(&self, "  one\n  two");
    editor_world_check(&self, 0, editor_world_range(0, 5, 0, 5));
    editor_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_cursor_goes_to_the_end_of_each_line),
        TEST_CASE(the_same_columns_go_to_an_end_of_the_text),
        TEST_CASE(the_farthest_ones_are_left_out),
        TEST_CASE(another_cursor_is_the_main_one),
        TEST_CASE(what_is_typed_goes_on_in_its_group),
        TEST_CASE(a_line_breaks_after_the_cursor),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
