// What each command shows is compared with Monaco in `tests/parity/cursor_replay.c`. Here is what
// no test of it has.
#include "edit/reveals.h"

#include "base/result.h"
#include "blinky.h"
#include "edit/editor.h"
#include "edit/editor_world.h"
#include "test.h"
#include "text/edit.h"
#include "text/room.h"

#include <stdbool.h>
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

static void an_edit_shows_the_cursors_and_no_change_shows_nothing(void) {
    editor_world self;
    editor_world_open(&self, "one two", 8, 64);
    TEST_CHECK(run(&self, BK_DO_DELETE_LEFT).reveal.what == BK_REVEAL_NOTHING);
    const bk_done typed = type(&self, "a", 1);
    TEST_CHECK(typed.reveal.what == BK_REVEAL_CURSORS);
    TEST_CHECK(!typed.reveal.is_minimal && !typed.reveal.is_centered && !typed.reveal.is_vertical);
    // All of the text is selected without going to its end.
    TEST_CHECK(run(&self, BK_DO_SELECT_ALL).reveal.what == BK_REVEAL_NOTHING);
    editor_world_close(&self);
}

static void a_command_that_fails_shows_nothing(void) {
    editor_world self;
    editor_world_open(&self, "one two", 8, 64);
    const bk_done gone = run(&self, BK_DO_MARK_GO);
    TEST_CHECK(gone.result == BK_NOTHING_TO_DO);
    TEST_CHECK(gone.reveal.what == BK_REVEAL_NOTHING);
    TEST_CHECK(run(&self, BK_DO_MARK_SET).reveal.what == BK_REVEAL_NOTHING);
    const bk_done found = run(&self, BK_DO_MARK_GO);
    TEST_CHECK(found.reveal.what == BK_REVEAL_MAIN && found.reveal.is_centered);
    editor_world_close(&self);
}

static void undo_shows_only_what_it_gives_back(void) {
    editor_world self;
    editor_world_open(&self, "one two", 8, 64);
    bk_editor_focus(&self.editor, true); // Undo gives the selections back to who writes.
    editor_world_select(&self, 0, 3, 0, 3);
    TEST_CHECK(type(&self, "a", 1).result == BK_OK);
    editor_world_select(&self, 0, 3, 0, 3);
    // The cursor is where it was before the group.
    TEST_CHECK(run(&self, BK_DO_UNDO).reveal.what == BK_REVEAL_NOTHING);
    TEST_CHECK(run(&self, BK_DO_REDO).reveal.what == BK_REVEAL_CURSORS);
    TEST_CHECK(run(&self, BK_DO_UNDO).reveal.what == BK_REVEAL_CURSORS);
    editor_world_check(&self, 0, editor_world_range(0, 3, 0, 3));
    TEST_CHECK(!self.editor.is_restored);
    editor_world_close(&self);
}

// Undo of the app, with no command of the editor: whoever shows the text knows it from here.
static void undo_of_the_app_is_told(void) {
    editor_world self;
    editor_world_open(&self, "one two", 8, 64);
    bk_editor_focus(&self.editor, true); // Undo gives the selections back to who writes.
    editor_world_select(&self, 0, 3, 0, 3);
    TEST_CHECK(type(&self, "a", 1).result == BK_OK);
    bk_answer answer;
    TEST_CHECK(bk_document_undo(self.document, &answer) == BK_OK);
    bk_editor_follow(&self.editor);
    TEST_CHECK(self.editor.is_restored);
    self.editor.is_restored = false;
    // Without the focus the selections only follow the text.
    bk_editor_focus(&self.editor, false);
    TEST_CHECK(bk_document_redo(self.document, &answer) == BK_OK);
    bk_editor_follow(&self.editor);
    TEST_CHECK(!self.editor.is_restored);
    editor_world_close(&self);
}

// Another line ending goes into the group of what was typed, so undo of both still gives back the
// selections before.
static void a_group_that_the_app_goes_on_with_is_known(void) {
    editor_world self;
    editor_world_open(&self, "one two", 8, 64);
    bk_editor_focus(&self.editor, true); // Undo gives the selections back to who writes.
    editor_world_select(&self, 0, 0, 0, 3);
    TEST_CHECK(type(&self, "a", 1).result == BK_OK);
    bk_answer answer;
    TEST_CHECK(bk_document_newline_set(self.document, true, true, &answer) == BK_OK);
    TEST_CHECK(run(&self, BK_DO_UNDO).reveal.what == BK_REVEAL_CURSORS);
    editor_world_check(&self, 0, editor_world_range(0, 0, 0, 3));
    TEST_CHECK(!self.document->newline_is_pair);
    // In a group of its own, the one of the editor stays as it was.
    TEST_CHECK(type(&self, "b", 1).result == BK_OK);
    TEST_CHECK(bk_document_newline_set(self.document, true, false, &answer) == BK_OK);
    TEST_CHECK(run(&self, BK_DO_UNDO).reveal.what == BK_REVEAL_NOTHING);
    editor_world_check(&self, 0, editor_world_range(0, 1, 0, 1));
    TEST_CHECK(run(&self, BK_DO_UNDO).reveal.what == BK_REVEAL_CURSORS);
    editor_world_check(&self, 0, editor_world_range(0, 0, 0, 3));
    editor_world_close(&self);
}

// Monaco does nothing here (`docs/DIVERGENCES.md`).
static void undo_of_a_group_without_a_change_gives_the_selections_back(void) {
    editor_world self;
    editor_world_open(&self, "one", 8, 64);
    bk_editor_focus(&self.editor, true); // Undo gives the selections back to who writes.
    editor_world_select(&self, 0, 0, 0, 3);
    TEST_CHECK(type(&self, "x", 1).result == BK_OK);
    const uint8_t text[] = "one";
    const blk_edit edit = {.start = 0, .end = 1, .text = text, .text_bytes = 3};
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .continues = true};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(self.document, &batch, &answer) == BK_OK);
    TEST_CHECK(run(&self, BK_DO_UNDO).reveal.what == BK_REVEAL_CURSORS);
    editor_world_check(&self, 0, editor_world_range(0, 0, 0, 3));
    editor_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(an_edit_shows_the_cursors_and_no_change_shows_nothing),
        TEST_CASE(a_command_that_fails_shows_nothing),
        TEST_CASE(undo_shows_only_what_it_gives_back),
        TEST_CASE(undo_of_the_app_is_told),
        TEST_CASE(a_group_that_the_app_goes_on_with_is_known),
        TEST_CASE(undo_of_a_group_without_a_change_gives_the_selections_back),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
