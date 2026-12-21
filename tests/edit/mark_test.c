#include "base/result.h"
#include "edit/editor.h"
#include "edit/editor_world.h"
#include "test.h"

#include <stddef.h>
#include <stdint.h>

static bk_result run(editor_world *self, bk_do_kind kind) {
    const bk_do command = {.kind = kind};
    return bk_editor_do(&self->editor, &command).result;
}

static void type(editor_world *self, const char *text, uint32_t bytes) {
    const bk_do command = {.kind = BK_DO_TYPE, .text = (const uint8_t *)text, .text_bytes = bytes};
    TEST_CHECK(bk_editor_do(&self->editor, &command).result == BK_OK);
}

static void it_selects_from_the_mark_once(void) {
    editor_world self;
    editor_world_open(&self, "one two\nthree", 8, 64);
    TEST_CHECK(run(&self, BK_DO_MARK_GO) == BK_NOTHING_TO_DO);
    TEST_CHECK(run(&self, BK_DO_MARK_SELECT) == BK_NOTHING_TO_DO);
    TEST_CHECK(run(&self, BK_DO_MARK_CANCEL) == BK_NOTHING_TO_DO);
    // The place where the selection ends is the one that counts.
    editor_world_select(&self, 0, 0, 0, 4);
    TEST_CHECK(run(&self, BK_DO_MARK_SET) == BK_OK);
    editor_world_select(&self, 1, 2, 1, 2);
    TEST_CHECK(run(&self, BK_DO_MARK_GO) == BK_OK);
    editor_world_check(&self, 0, editor_world_range(0, 4, 0, 4));
    editor_world_select(&self, 1, 2, 1, 2);
    TEST_CHECK(run(&self, BK_DO_MARK_SELECT) == BK_OK);
    editor_world_check(&self, 0, editor_world_range(0, 4, 1, 2));
    TEST_CHECK(run(&self, BK_DO_MARK_SELECT) == BK_NOTHING_TO_DO);
    editor_world_close(&self);
}

static void the_mark_follows_the_text(void) {
    editor_world self;
    editor_world_open(&self, "one two", 8, 64);
    editor_world_select(&self, 0, 4, 0, 4);
    TEST_CHECK(run(&self, BK_DO_MARK_SET) == BK_OK);
    // What is typed there goes before it.
    type(&self, "ab", 2);
    editor_world_select(&self, 0, 0, 0, 0);
    type(&self, "\n", 1);
    editor_world_select(&self, 0, 0, 0, 0);
    TEST_CHECK(run(&self, BK_DO_MARK_SELECT) == BK_OK);
    editor_world_check(&self, 0, editor_world_range(1, 6, 0, 0));
    editor_world_close(&self);
}

static void a_new_mark_takes_the_place_of_the_other(void) {
    editor_world self;
    editor_world_open(&self, "one two", 8, 64);
    const uint32_t used = self.document->anchors.count_used;
    for (uint32_t column = 0; column < 7; column += 1) {
        editor_world_select(&self, 0, column, 0, column);
        TEST_CHECK(run(&self, BK_DO_MARK_SET) == BK_OK);
        TEST_CHECK(self.document->anchors.count_used == used + 1U);
    }
    TEST_CHECK(run(&self, BK_DO_MARK_CANCEL) == BK_OK);
    TEST_CHECK(self.document->anchors.count_used == used);
    TEST_CHECK(run(&self, BK_DO_MARK_GO) == BK_NOTHING_TO_DO);
    // An editor that goes with its mark gives it back: the document can go.
    TEST_CHECK(run(&self, BK_DO_MARK_SET) == BK_OK);
    bk_editor_leave(&self.editor);
    TEST_CHECK(self.document->anchors.count_used == 0);
    editor_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(it_selects_from_the_mark_once),
        TEST_CASE(the_mark_follows_the_text),
        TEST_CASE(a_new_mark_takes_the_place_of_the_other),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
