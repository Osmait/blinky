// The brackets of a document, as an app uses them: only with `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/brackets_world.h"
#include "api/view_world.h"
#include "test.h"

#include <stddef.h>
#include <stdint.h>

static blk_document_brackets_info info_of(const brackets_world *self) {
    blk_document_brackets_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_brackets_info_get(self->brackets, &info) == BLK_OK);
    return info;
}

static void the_pairs_of_a_text(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "a({b}, '(' );\n[x");
    blk_bracket_pair pair;
    TEST_CHECK(blk_document_brackets_pair(self.brackets, BLK_BRACKET_BESIDE, 1, &pair) == BLK_OK);
    TEST_CHECK(pair.open.start == 1 && pair.open.end == 2 && pair.is_closed == 1);
    TEST_CHECK(pair.close.start == 11 && pair.close.end == 12 && pair.end == 12);
    TEST_CHECK(pair.level == 0 && pair.level_same == 0);
    TEST_CHECK(
        blk_document_brackets_pair(self.brackets, BLK_BRACKET_ENCLOSING, 4, &pair) == BLK_OK);
    TEST_CHECK(pair.open.start == 2 && pair.level == 1 && pair.level_same == 0);
    // Nothing closes the last one, and the one in the string is no bracket.
    TEST_CHECK(blk_document_brackets_pair(self.brackets, BLK_BRACKET_AROUND, 15, &pair) == BLK_OK);
    TEST_CHECK(pair.open.start == 14 && pair.is_closed == 0);
    TEST_CHECK(pair.close.start == pair.end && pair.close.end == pair.end);
    TEST_CHECK(blk_document_brackets_pair(self.brackets, BLK_BRACKET_BESIDE, 14, &pair) ==
               BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_document_brackets_pair(self.brackets, BLK_BRACKET_ENCLOSING, 0, &pair) ==
               BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_document_brackets_pair(self.brackets, 3, 0, &pair) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_document_brackets_pair(self.brackets, 0, 17, &pair) == BLK_INVALID);
    blk_range bracket;
    TEST_CHECK(blk_document_brackets_next(self.brackets, 5, 0, &bracket) == BLK_OK);
    TEST_CHECK(bracket.start == 11 && bracket.end == 12);
    TEST_CHECK(blk_document_brackets_next(self.brackets, 11, 1, &bracket) == BLK_OK);
    TEST_CHECK(bracket.start == 4 && bracket.end == 5);
    TEST_CHECK(blk_document_brackets_next(self.brackets, 0, 1, &bracket) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_document_brackets_next(self.brackets, 0, 2, &bracket) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_document_brackets_next(self.brackets, 17, 0, &bracket) == BLK_INVALID);
    brackets_world_close(&self);
}

static void what_a_double_click_selects(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "f(a, 'b c');");
    blk_editor *editor = self.world.editor;
    blk_range block = {.start = 0};
    TEST_CHECK(blk_editor_block(editor, 2, &block) == BLK_OK);
    TEST_CHECK(block.start == 2 && block.end == 10);
    block = (blk_range){.start = 0};
    TEST_CHECK(blk_editor_block(editor, 10, &block) == BLK_OK);
    TEST_CHECK(block.start == 2 && block.end == 10);
    TEST_CHECK(blk_editor_block(editor, 6, &block) == BLK_OK);
    TEST_CHECK(block.start == 6 && block.end == 9);
    TEST_CHECK(blk_editor_block(editor, 3, &block) == BLK_NOTHING_TO_DO);
    TEST_CHECK(block.start == 6 && block.end == 9);
    TEST_CHECK(blk_editor_block(editor, 13, &block) == BLK_INVALID);
    // Without brackets there are still strings.
    TEST_CHECK(blk_editor_brackets_set(editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_block(editor, 2, &block) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_editor_block(editor, 9, &block) == BLK_OK);
    brackets_world_close(&self);
}

static void what_is_known(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "(\n)\nx");
    const blk_document_brackets_info before = info_of(&self);
    TEST_CHECK(before.lines_known == 3 && before.is_full == 0);
    view_world_cursor(&self.world, 5);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_TYPE, "y") == BLK_OK);
    brackets_world_run(&self);
    TEST_CHECK(info_of(&self).version == before.version);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_TYPE, "]") == BLK_OK);
    brackets_world_run(&self);
    TEST_CHECK(info_of(&self).version > before.version);
    blk_document_brackets_info info = {.size = 1};
    TEST_CHECK(blk_document_brackets_info_get(self.brackets, &info) == BLK_INVALID);
    // Without a language there are no brackets, and with it they come back.
    blk_bracket_pair pair;
    TEST_CHECK(blk_document_colours_language_set(self.colours, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    brackets_world_run(&self);
    TEST_CHECK(blk_document_brackets_pair(self.brackets, 0, 0, &pair) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_document_colours_language_set(self.colours, 0) == BLK_OK);
    brackets_world_run(&self);
    TEST_CHECK(blk_document_brackets_pair(self.brackets, 0, 0, &pair) == BLK_OK);
    brackets_world_close(&self);
}

static void wrong_options(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "()");
    blk_document_brackets *other = NULL;
    blk_document_brackets_options options = brackets_world_options(&self);
    TEST_CHECK(blk_document_brackets_create(&options, &other) == BLK_BUSY);
    options.colours = NULL;
    options.languages = self.languages;
    options.language = 1;
    TEST_CHECK(blk_document_brackets_create(&options, &other) == BLK_INVALID);
    options.language = 0;
    options.size -= 1U;
    TEST_CHECK(blk_document_brackets_create(&options, &other) == BLK_INVALID);
    options.size += 1U;
    // Without colours every bracket is one.
    TEST_CHECK(blk_document_brackets_create(&options, &other) == BLK_OK);
    TEST_CHECK(blk_document_brackets_run(other, 0) == 0);
    TEST_CHECK(blk_document_brackets_run(other, 9) == 1);
    blk_bracket_pair pair;
    TEST_CHECK(blk_document_brackets_pair(other, BLK_BRACKET_BESIDE, 0, &pair) == BLK_OK);
    blk_document_brackets_destroy(other);
    // The ones of another document are not for this editor.
    static view_world second;
    view_world_open(&second, "()", NULL);
    TEST_CHECK(blk_editor_brackets_set(second.editor, self.brackets) == BLK_INVALID);
    view_world_close(&second);
    brackets_world_close(&self);
}

static void no_memory_for_them(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "()");
    blk_document_brackets_options options = brackets_world_options(&self);
    options.colours = NULL;
    options.languages = self.languages;
    self.world.memory.fails_at = self.world.memory.allocations + 1U;
    blk_document_brackets *other = NULL;
    TEST_CHECK(blk_document_brackets_create(&options, &other) == BLK_OUT_OF_MEMORY);
    self.world.memory.fails_at = 0;
    TEST_CHECK(other == NULL);
    brackets_world_close(&self);
}

static blk_selection selection_of(const brackets_world *self) {
    blk_selection selections[WORLD_CURSORS_MAX];
    TEST_CHECK(blk_editor_selections(self->world.editor, selections, WORLD_CURSORS_MAX) == 1);
    return selections[0];
}

static void the_commands(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "f(a, [b]);");
    view_world_cursor(&self.world, 1);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_BRACKET_JUMP, NULL) == BLK_OK);
    TEST_CHECK(selection_of(&self).cursor == 8 && selection_of(&self).anchor == 8);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_BRACKET_SELECT, NULL) == BLK_OK);
    const blk_selection all = selection_of(&self);
    TEST_CHECK(all.anchor + all.cursor == 10 && (all.anchor == 1 || all.cursor == 1));
    view_world_cursor(&self.world, 6);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_BRACKET_SELECT_INSIDE, NULL) == BLK_OK);
    const blk_selection inside = selection_of(&self);
    TEST_CHECK(inside.anchor + inside.cursor == 13);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_BRACKET_REMOVE, NULL) == BLK_OK);
    const blk_frame frame = view_world_frame(&self.world);
    view_world_row_is(&frame, 0, "f(a, b);");
    TEST_CHECK(view_world_run(&self.world, BLK_DO_LINE_BREAK + 1U, NULL) == BLK_UNSUPPORTED);
    // Without brackets there is nothing to do.
    TEST_CHECK(blk_editor_brackets_set(self.world.editor, NULL) == BLK_OK);
    TEST_CHECK(view_world_run(&self.world, BLK_DO_BRACKET_JUMP, NULL) == BLK_NOTHING_TO_DO);
    brackets_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_pairs_of_a_text),
        TEST_CASE(what_a_double_click_selects),
        TEST_CASE(what_is_known),
        TEST_CASE(wrong_options),
        TEST_CASE(no_memory_for_them),
        TEST_CASE(the_commands),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
