#include "edit/editor.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky.h"
#include "edit/cursor.h"
#include "rules/language.h"
#include "test.h"
#include "text/app.h"
#include "text/author.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/keeper.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct made {
    bk_editor editor;
    bk_document *document;
    app_memory memory;
    void *editor_memory;
    uint64_t editor_bytes;
} made;

static void made_open(made *self, const char *text, uint32_t cursors_max, uint32_t limit) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, 4096);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = cursors_max,
        .edits_max = 64,
        .text_bytes_max = 256,
        .undo_groups_max = 8,
        .undo_selections_max = 64,
        .line_bytes_max = 256,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 8,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = limit,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true,
            .is_using_tab_stops = true,
            .is_trimming = true,
            .auto_indent = BK_LEVEL_FULL}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    self->editor_bytes = arena.used_bytes;
    self->editor_memory = aligned_alloc(64, (size_t)((arena.used_bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->editor_memory != NULL);
    arena = bk_arena_open(self->editor_memory, self->editor_bytes);
    self->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
}

static void made_close(made *self) {
    bk_memory_allow(self->editor_memory, self->editor_bytes);
    free(self->editor_memory);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

static bk_spot at(uint32_t line, uint32_t column) {
    return (bk_spot){.line = {line}, .column = column};
}

static bool selects(made *self, uint32_t index, bk_spot anchor, bk_spot place) {
    static bk_selection selections[16];
    const uint32_t count = bk_editor_selections(&self->editor, selections, 16);
    if (index >= count) return false;
    return bk_spot_is_same(selections[index].anchor, anchor) &&
           bk_spot_is_same(selections[index].place, place);
}

static void spots_from_outside_are_made_valid(void) {
    made self;
    made_open(&self, "ab\n\xE4\xBD\x95x", 8, 8);
    TEST_CHECK(bk_spot_is_same(bk_editor_spot_valid(&self.editor, at(0, 9)), at(0, 2)));
    TEST_CHECK(bk_spot_is_same(bk_editor_spot_valid(&self.editor, at(7, 0)), at(1, 4)));
    TEST_CHECK(bk_spot_is_same(bk_editor_spot_valid(&self.editor, at(1, 2)), at(1, 0)));
    const bk_do move = {.kind = BK_DO_MOVE_TO, .spot = at(1, 2), .is_selecting = true};
    (void)bk_editor_do(&self.editor, &move);
    TEST_CHECK(selects(&self, 0, at(0, 0), at(1, 0)));
    made_close(&self);
}

// Column selection leaves out the short lines, and goes on from where it was.
static void columns_of_cursors(void) {
    made self;
    made_open(&self, "abcdef\nab\nabcdef\n\tx", 8, 8);
    const bk_do start = {.kind = BK_DO_COLUMN_SELECT, .spot = at(0, 0), .visible = 3};
    (void)bk_editor_do(&self.editor, &start);
    const bk_do drag = {
        .kind = BK_DO_COLUMN_SELECT, .spot = at(2, 0), .visible = 5, .is_continuing = true};
    (void)bk_editor_do(&self.editor, &drag);
    TEST_CHECK(self.editor.cursors.count == 2);
    TEST_CHECK(selects(&self, 0, at(0, 3), at(0, 5)));
    TEST_CHECK(selects(&self, 1, at(2, 3), at(2, 5)));
    const bk_do down = {.kind = BK_DO_COLUMN_DOWN};
    (void)bk_editor_do(&self.editor, &down);
    TEST_CHECK(self.editor.cursors.count == 3);
    TEST_CHECK(selects(&self, 2, at(3, 1), at(3, 2)));
    made_close(&self);
}

// More cursors than the limit leave out the last ones; the same place toggles one.
static void adding_cursors(void) {
    made self;
    made_open(&self, "a\nb\nc\nd\ne", 8, 3);
    const bk_do below = {.kind = BK_DO_ADD_DOWN};
    (void)bk_editor_do(&self.editor, &below);
    const bk_done done = bk_editor_do(&self.editor, &below);
    // Four cursors, of which the limit keeps three, and two of them are on the same place.
    TEST_CHECK(done.cursors_left_out == 1);
    TEST_CHECK(self.editor.cursors.count == 2);
    const bk_do toggle = {.kind = BK_DO_CREATE_CURSOR, .spot = at(1, 0)};
    (void)bk_editor_do(&self.editor, &toggle);
    TEST_CHECK(self.editor.cursors.count == 1);
    const bk_do again = {.kind = BK_DO_CREATE_CURSOR, .spot = at(3, 1)};
    (void)bk_editor_do(&self.editor, &again);
    TEST_CHECK(selects(&self, 1, at(3, 1), at(3, 1)));
    const bk_do all = {.kind = BK_DO_SELECT_ALL};
    (void)bk_editor_do(&self.editor, &all);
    TEST_CHECK(self.editor.cursors.count == 1);
    TEST_CHECK(selects(&self, 0, at(0, 0), at(4, 1)));
    made_close(&self);
}

// Selecting by lines grows a line at a time, also upwards.
static void lines_selected_by_dragging(void) {
    made self;
    made_open(&self, "a\nb\nc\nd", 8, 8);
    const bk_do line = {.kind = BK_DO_LINE_SELECT, .spot = at(1, 0)};
    (void)bk_editor_do(&self.editor, &line);
    TEST_CHECK(selects(&self, 0, at(1, 0), at(2, 0)));
    const bk_do down = {.kind = BK_DO_LINE_SELECT, .spot = at(2, 0), .is_selecting = true};
    (void)bk_editor_do(&self.editor, &down);
    TEST_CHECK(selects(&self, 0, at(1, 0), at(3, 0)));
    const bk_do up = {.kind = BK_DO_MOVE_TO, .spot = at(0, 0), .is_selecting = true};
    (void)bk_editor_do(&self.editor, &up);
    TEST_CHECK(selects(&self, 0, at(2, 0), at(0, 0)));
    made_close(&self);
}

static void text_is(const made *self, const char *expected) {
    const bk_reader reader = bk_document_reader(self->document);
    app_text_check(&reader, expected);
}

static void type(made *self, const char *text) {
    const bk_do command = {.kind = BK_DO_TYPE,
        .text = (const uint8_t *)text,
        .text_bytes = (uint32_t)strlen(text),
        .is_keyboard = true};
    const bk_done done = bk_editor_do(&self->editor, &command);
    TEST_CHECK(done.result == BK_OK);
}

static void run(made *self, bk_do_kind kind) {
    const bk_do command = {.kind = kind};
    (void)bk_editor_do(&self->editor, &command);
}

// Two cursors type, delete and undo. With the focus, undo gives back the saved selections;
// without it, the anchors say where the cursors go.
static void typing_and_undo(void) {
    made self;
    made_open(&self, "ab\ncd", 8, 8);
    bk_editor_focus(&self.editor, true);
    const bk_selection two[2] = {{at(0, 1), at(0, 1)}, {at(1, 1), at(1, 1)}};
    (void)bk_editor_select(&self.editor, two, 2);
    type(&self, "xy");
    text_is(&self, "axyb\ncxyd");
    run(&self, BK_DO_DELETE_LEFT);
    text_is(&self, "axb\ncxd");
    TEST_CHECK(selects(&self, 1, at(1, 2), at(1, 2)));
    run(&self, BK_DO_UNDO);
    text_is(&self, "axyb\ncxyd");
    TEST_CHECK(selects(&self, 0, at(0, 3), at(0, 3)));
    run(&self, BK_DO_UNDO);
    text_is(&self, "ab\ncd");
    TEST_CHECK(selects(&self, 1, at(1, 1), at(1, 1)));
    run(&self, BK_DO_REDO);
    TEST_CHECK(selects(&self, 0, at(0, 3), at(0, 3)));
    bk_editor_focus(&self.editor, false);
    run(&self, BK_DO_UNDO);
    TEST_CHECK(selects(&self, 0, at(0, 1), at(0, 1)));
    run(&self, BK_DO_REDO);
    // The anchors grew with what came back, and an empty cursor goes to its end.
    TEST_CHECK(selects(&self, 0, at(0, 3), at(0, 3)));
    made_close(&self);
}

// An edit of the app moves the cursors with their anchors, and a selection grows at its ends.
static void edits_of_others_move_the_cursors(void) {
    made self;
    made_open(&self, "abcdef", 8, 8);
    const bk_selection one = {at(0, 1), at(0, 3)};
    (void)bk_editor_select(&self.editor, &one, 1);
    app_edit(self.document, 0, 0, "XY");
    app_edit(self.document, 5, 5, "Z");
    TEST_CHECK(selects(&self, 0, at(0, 3), at(0, 6)));
    app_edit(self.document, 3, 3, "W");
    TEST_CHECK(selects(&self, 0, at(0, 3), at(0, 7)));
    made_close(&self);
}

// Backspace in the indentation goes back to the stop before, and a line break goes with Delete.
static void deleting_in_indentation(void) {
    made self;
    made_open(&self, "      x\ny", 8, 8);
    const bk_selection one = {at(0, 6), at(0, 6)};
    (void)bk_editor_select(&self.editor, &one, 1);
    run(&self, BK_DO_DELETE_LEFT);
    text_is(&self, "    x\ny");
    run(&self, BK_DO_DELETE_LEFT);
    text_is(&self, "x\ny");
    run(&self, BK_DO_LINE_END);
    run(&self, BK_DO_DELETE_RIGHT);
    text_is(&self, "xy");
    self.editor.settings.is_overtyping = true;
    run(&self, BK_DO_LINE_START);
    type(&self, "ab");
    text_is(&self, "ab");
    made_close(&self);
}

// Enter keeps the indentation, and the next Enter takes it away from the line it leaves blank,
// as `trimAutoWhitespace` of Monaco. Typing on that line keeps it.
static void enter_and_the_whitespace_it_leaves(void) {
    made self;
    made_open(&self, "    x", 4, 4);
    run(&self, BK_DO_LINE_END);
    type(&self, "\n");
    text_is(&self, "    x\n    ");
    TEST_CHECK(selects(&self, 0, at(1, 4), at(1, 4)));
    type(&self, "\n");
    text_is(&self, "    x\n\n    ");
    type(&self, "y");
    text_is(&self, "    x\n\n    y");
    type(&self, "\n");
    type(&self, "\n");
    text_is(&self, "    x\n\n    y\n\n    ");
    self.editor.settings.is_trimming = false;
    type(&self, "\n");
    text_is(&self, "    x\n\n    y\n\n    \n    ");
    made_close(&self);
}

// `issue #46208`: an edit of others between two of the editor is one more group of undo.
static void undo_goes_through_the_edits_of_others(void) {
    made self;
    made_open(&self, "", 8, 8);
    bk_editor_focus(&self.editor, true);
    type(&self, "Hello");
    type(&self, " ");
    type(&self, "world");
    type(&self, " ");
    text_is(&self, "Hello world ");
    run(&self, BK_DO_LEFT);
    run(&self, BK_DO_RIGHT);
    app_edit(self.document, 11, 12, "");
    TEST_CHECK(selects(&self, 0, at(0, 11), at(0, 11)));
    static const struct {
        bk_do_kind kind;
        const char *text;
    } steps[] = {{BK_DO_UNDO, "Hello world "}, {BK_DO_UNDO, "Hello world"}, {BK_DO_UNDO, "Hello"},
        {BK_DO_UNDO, ""}, {BK_DO_REDO, "Hello"}, {BK_DO_REDO, "Hello world"},
        {BK_DO_REDO, "Hello world "}, {BK_DO_REDO, "Hello world"}, {BK_DO_REDO, "Hello world"}};
    for (uint32_t step = 0; step < sizeof(steps) / sizeof(steps[0]); step += 1) {
        run(&self, steps[step].kind);
        text_is(&self, steps[step].text);
        // The cursor is always at the end of the text.
        const uint32_t end = (uint32_t)strlen(steps[step].text);
        TEST_CHECK(selects(&self, 0, at(0, end), at(0, end)));
    }
    made_close(&self);
}

// `issue #44805`: a read-only editor does not undo what others did.
static void a_read_only_editor_does_not_undo(void) {
    made self;
    made_open(&self, "", 8, 8);
    self.editor.settings.is_read_only = true;
    app_edit(self.document, 0, 0, "Hello world!");
    const bk_do undo = {.kind = BK_DO_UNDO};
    TEST_CHECK(bk_editor_do(&self.editor, &undo).result == BK_NOTHING_TO_DO);
    text_is(&self, "Hello world!");
    made_close(&self);
}

// `deleteRight` goes to where `cursorRight` goes: with `stickyTabStops`, over a whole stop.
static void delete_right_goes_over_a_stop(void) {
    made self;
    made_open(&self, "      x", 4, 4);
    self.editor.settings.is_sticky_tab_stops = true;
    run(&self, BK_DO_DELETE_RIGHT);
    text_is(&self, "  x");
    run(&self, BK_DO_DELETE_RIGHT);
    text_is(&self, " x");
    self.editor.settings.is_sticky_tab_stops = false;
    run(&self, BK_DO_DELETE_RIGHT);
    text_is(&self, "x");
    made_close(&self);
}

// `trimWhitespaceOnDelete`: a line break goes with the blanks after it, if both lines have text.
static void delete_right_trims_the_next_line(void) {
    made self;
    made_open(&self, "a\n    b\n    \nc\n\n  d", 4, 4);
    self.editor.settings.is_trimming_on_delete = true;
    run(&self, BK_DO_LINE_END);
    run(&self, BK_DO_DELETE_RIGHT);
    text_is(&self, "ab\n    \nc\n\n  d");
    run(&self, BK_DO_LINE_END);
    run(&self, BK_DO_DELETE_RIGHT); // The next one has only blanks.
    text_is(&self, "ab    \nc\n\n  d");
    const bk_selection blank = {at(2, 0), at(2, 0)};
    (void)bk_editor_select(&self.editor, &blank, 1);
    run(&self, BK_DO_DELETE_RIGHT); // This one has none.
    text_is(&self, "ab    \nc\n  d");
    made_close(&self);
}

static void others_write(made *self, uint32_t place, const char *text) {
    const blk_edit edit = {
        .start = place, .end = place, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .of_others = true};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(self->document, &batch, &answer) == BK_OK);
}

// With somebody who keeps the undo of this person, what the others write does not end a word.
static void a_word_goes_on_over_the_edits_of_others(void) {
    static keeper author;
    made self;
    made_open(&self, "ab\ncd", 8, 8);
    keeper_open(&author, self.document);
    bk_editor_focus(&self.editor, true);
    type(&self, "x");
    others_write(&self, 6, "!!");
    type(&self, "y");
    text_is(&self, "xyab\ncd!!");
    TEST_CHECK(author.starts == 1);
    run(&self, BK_DO_UNDO);
    text_is(&self, "ab\ncd!!");
    // The selections that were saved are of a text without the `!!`. This is where it changed.
    TEST_CHECK(selects(&self, 0, at(0, 0), at(0, 0)));
    const bk_selection far = {at(1, 1), at(1, 4)};
    (void)bk_editor_select(&self.editor, &far, 1);
    run(&self, BK_DO_REDO);
    text_is(&self, "xyab\ncd!!");
    TEST_CHECK(selects(&self, 0, at(0, 2), at(0, 2)));

    // Alone, undo gives them back as always.
    const bk_selection two[2] = {{at(0, 1), at(0, 3)}, {at(1, 0), at(1, 0)}};
    (void)bk_editor_select(&self.editor, two, 2);
    type(&self, "zz");
    run(&self, BK_DO_LINE_END);
    run(&self, BK_DO_UNDO);
    text_is(&self, "xyab\ncd!!");
    TEST_CHECK(selects(&self, 0, at(0, 1), at(0, 3)));
    TEST_CHECK(selects(&self, 1, at(1, 0), at(1, 0)));
    TEST_CHECK(bk_author_set(self.document, NULL) == BK_OK);
    made_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(spots_from_outside_are_made_valid),
        TEST_CASE(columns_of_cursors),
        TEST_CASE(adding_cursors),
        TEST_CASE(lines_selected_by_dragging),
        TEST_CASE(typing_and_undo),
        TEST_CASE(edits_of_others_move_the_cursors),
        TEST_CASE(deleting_in_indentation),
        TEST_CASE(enter_and_the_whitespace_it_leaves),
        TEST_CASE(undo_goes_through_the_edits_of_others),
        TEST_CASE(a_read_only_editor_does_not_undo),
        TEST_CASE(delete_right_goes_over_a_stop),
        TEST_CASE(delete_right_trims_the_next_line),
        TEST_CASE(a_word_goes_on_over_the_edits_of_others),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
