#include "edit/editor.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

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
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = limit,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true}};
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

static bool selects(const made *self, uint32_t index, bk_spot anchor, bk_spot place) {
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

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(spots_from_outside_are_made_valid),
        TEST_CASE(columns_of_cursors),
        TEST_CASE(adding_cursors),
        TEST_CASE(lines_selected_by_dragging),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
