#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "rules/language.h"
#include "test.h"
#include "text/anchors.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include "blinky.h"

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

static void text_is(const made *self, const char *expected) {
    const bk_reader reader = bk_document_reader(self->document);
    app_text_check(&reader, expected);
}

static bk_result edits(made *self, const blk_edit *list, uint32_t count, const bk_selection *after,
    uint32_t after_count) {
    const bk_do command = {.kind = BK_DO_EDITS,
        .edits = list,
        .edits_count = count,
        .selections = after,
        .selections_count = after_count};
    return bk_editor_do(&self->editor, &command).result;
}

static void run(made *self, bk_do_kind kind) {
    const bk_do command = {.kind = kind};
    (void)bk_editor_do(&self->editor, &command);
}

// Without selections after, the cursors go where their anchors go, and so does redo; undo gives
// back the selections before. Monaco: issue #15761.
static void the_cursors_follow_the_edits(void) {
    made self;
    made_open(&self, "hello", 8, 8);
    bk_editor_focus(&self.editor, true);
    const bk_selection one = {at(0, 3), at(0, 3)};
    (void)bk_editor_select(&self.editor, &one, 1);
    const blk_edit star = {.start = 0,
        .end = 0,
        .text = (const uint8_t *)"*",
        .text_bytes = 1,
        .flags = BLK_EDIT_MOVES_ANCHORS};
    TEST_CHECK(edits(&self, &star, 1, NULL, 0) == BK_OK);
    text_is(&self, "*hello");
    TEST_CHECK(selects(&self, 0, at(0, 4), at(0, 4)));
    run(&self, BK_DO_UNDO);
    text_is(&self, "hello");
    TEST_CHECK(selects(&self, 0, at(0, 3), at(0, 3)));
    run(&self, BK_DO_REDO);
    text_is(&self, "*hello");
    TEST_CHECK(selects(&self, 0, at(0, 4), at(0, 4)));
    // Redo starts from where the cursor is now, as nothing was saved.
    run(&self, BK_DO_UNDO);
    const bk_selection end = {at(0, 5), at(0, 5)};
    (void)bk_editor_select(&self.editor, &end, 1);
    run(&self, BK_DO_REDO);
    text_is(&self, "*hello");
    TEST_CHECK(selects(&self, 0, at(0, 6), at(0, 6)));
    made_close(&self);
}

// The selections after are the ones given, also when nothing changed; and edits join the group of
// undo that is open, as `pushEditOperations` does.
static void the_selections_after_are_given(void) {
    made self;
    made_open(&self, "abc", 8, 8);
    bk_editor_focus(&self.editor, true);
    const bk_selection end = {at(0, 3), at(0, 3)};
    (void)bk_editor_select(&self.editor, &end, 1);
    const bk_do typing = {.kind = BK_DO_TYPE, .text = (const uint8_t *)"d", .text_bytes = 1};
    (void)bk_editor_do(&self.editor, &typing);
    const blk_edit two[2] = {
        {.start = 0, .end = 1, .text = (const uint8_t *)"X", .text_bytes = 1},
        {.start = 2, .end = 2, .text = (const uint8_t *)"Y", .text_bytes = 1},
    };
    const bk_selection given = {at(0, 1), at(0, 2)};
    TEST_CHECK(edits(&self, two, 2, &given, 1) == BK_OK);
    text_is(&self, "XbYcd");
    TEST_CHECK(selects(&self, 0, at(0, 1), at(0, 2)));
    run(&self, BK_DO_UNDO);
    text_is(&self, "abc");
    TEST_CHECK(selects(&self, 0, at(0, 3), at(0, 3)));
    run(&self, BK_DO_REDO);
    TEST_CHECK(selects(&self, 0, at(0, 1), at(0, 2)));
    const blk_edit none = {.start = 1, .end = 1};
    const bk_selection start = {at(0, 0), at(0, 0)};
    TEST_CHECK(edits(&self, &none, 1, &start, 1) == BK_NOTHING_TO_DO);
    TEST_CHECK(selects(&self, 0, at(0, 0), at(0, 0)));
    made_close(&self);
}

// Edits that overlap are refused, and nothing changes.
static void edits_that_overlap_are_invalid(void) {
    made self;
    made_open(&self, "abc", 8, 8);
    const blk_edit two[2] = {{.start = 0, .end = 2}, {.start = 1, .end = 3}};
    TEST_CHECK(edits(&self, two, 2, NULL, 0) == BK_INVALID);
    text_is(&self, "abc");
    made_close(&self);
}

// A read-only editor edits nothing, as `_executeCursorEdit`, `executeEdits` and undo of Monaco, but
// its cursors still move. Each kind of command is tried.
static void a_read_only_editor_edits_nothing(void) {
    made self;
    made_open(&self, "ab\ncd", 8, 8);
    const bk_do typing = {.kind = BK_DO_TYPE, .text = (const uint8_t *)"x", .text_bytes = 1};
    TEST_CHECK(bk_editor_do(&self.editor, &typing).result == BK_OK);
    self.editor.settings.is_read_only = true;
    const blk_edit star = {.start = 0, .end = 0, .text = (const uint8_t *)"*", .text_bytes = 1};
    TEST_CHECK(edits(&self, &star, 1, NULL, 0) == BK_NOTHING_TO_DO);
    for (uint32_t kind = BK_DO_TYPE; kind <= BK_DO_EDITS; kind += 1) {
        // These only select, as in Monaco, where a read-only editor still has them.
        const bool is_move = kind == BK_DO_CURSOR_UNDO || kind == BK_DO_CURSOR_REDO ||
                             (kind >= BK_DO_ADD_NEXT_MATCH && kind <= BK_DO_SELECT_MATCHES) ||
                             (kind >= BK_DO_MARK_SET && kind <= BK_DO_DROP_NOTHING) ||
                             (kind >= BK_DO_SCREEN_TOP && kind <= BK_DO_ADD_TO_TOP);
        if (is_move || kind == BK_DO_EDITS) continue;
        const bk_do command = {.kind = (bk_do_kind)kind,
            .text = (const uint8_t *)"y",
            .text_bytes = 1,
            .count = 1,
            .edits = &star,
            .edits_count = 1};
        TEST_CHECK(bk_editor_do(&self.editor, &command).result == BK_NOTHING_TO_DO);
        text_is(&self, "xab\ncd");
    }
    const bk_do right = {.kind = BK_DO_RIGHT, .count = 1};
    TEST_CHECK(bk_editor_do(&self.editor, &right).result == BK_OK);
    TEST_CHECK(selects(&self, 0, at(0, 2), at(0, 2)));
    self.editor.settings.is_read_only = false;
    run(&self, BK_DO_UNDO);
    text_is(&self, "ab\ncd");
    made_close(&self);
}

// An edit that changes nothing is left out, and the edit before it does not take its flags.
static void an_empty_edit_moves_no_anchors(void) {
    made self;
    made_open(&self, "abc", 8, 8);
    bk_anchor anchor;
    TEST_CHECK(bk_anchor_add(self.document, 1, BK_SIDE_BEFORE, &anchor) == BK_OK);
    const blk_edit list[] = {
        {.start = 1, .end = 1, .text = (const uint8_t *)"x", .text_bytes = 1},
        {.start = 2, .end = 2, .flags = BLK_EDIT_MOVES_ANCHORS},
    };
    TEST_CHECK(edits(&self, list, 2, NULL, 0) == BK_OK);
    text_is(&self, "axbc");
    TEST_CHECK(bk_anchor_place(self.document, anchor).at == 1);
    bk_anchor_remove(self.document, anchor);
    made_close(&self);
}

// Undo of the text leaves no older cursors to go back to. In Monaco it leaves the ones of the text
// that it took out.
static void an_undo_leaves_no_cursors_before_it(void) {
    made self;
    made_open(&self, "abc", 8, 8);
    const bk_do typed = {.kind = BK_DO_TYPE, .text = (const uint8_t *)"x", .text_bytes = 1};
    TEST_CHECK(bk_editor_do(&self.editor, &typed).result == BK_OK);
    run(&self, BK_DO_UNDO);
    text_is(&self, "abc");
    TEST_CHECK(selects(&self, 0, at(0, 0), at(0, 0)));
    run(&self, BK_DO_CURSOR_UNDO);
    TEST_CHECK(selects(&self, 0, at(0, 0), at(0, 0)));
    made_close(&self);
}

// Replacing matches that are empty with nothing writes nothing, and leaves one cursor. It is the
// one added last too (#362).
static void one_cursor_is_left_when_nothing_is_replaced(void) {
    static const struct {
        bk_do_kind kind;
        bk_selection after;
    } lasts[] = {
        {BK_DO_LAST_MOVE_TO, {{{0}, 0}, {{1}, 3}}},
        {BK_DO_LAST_LINE_SELECT, {{{1}, 0}, {{1}, 7}}},
        {BK_DO_LAST_WORD_SELECT, {{{1}, 0}, {{1}, 3}}},
    };
    for (uint32_t index = 0; index < sizeof(lasts) / sizeof(lasts[0]); index += 1) {
        made self;
        made_open(&self, "abc\nabc def", 8, 8);
        const bk_selection two[] = {{at(0, 0), at(0, 0)}, {at(1, 1), at(1, 1)}};
        (void)bk_editor_select(&self.editor, two, 2);
        const blk_edit starts[] = {{.start = 0, .end = 0}, {.start = 4, .end = 4}};
        const bk_do replace = {.kind = BK_DO_REPLACE_MATCHES, .edits = starts, .edits_count = 2};
        TEST_CHECK(bk_editor_do(&self.editor, &replace).result == BK_NOTHING_TO_DO);
        TEST_CHECK(self.editor.cursors.count == 1);
        const bk_do last = {.kind = lasts[index].kind, .spot = at(1, 3)};
        TEST_CHECK(bk_editor_do(&self.editor, &last).result == BK_OK);
        TEST_CHECK(self.editor.cursors.count == 1);
        TEST_CHECK(selects(&self, 0, lasts[index].after.anchor, lasts[index].after.place));
        text_is(&self, "abc\nabc def");
        made_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_cursors_follow_the_edits),
        TEST_CASE(the_selections_after_are_given),
        TEST_CASE(edits_that_overlap_are_invalid),
        TEST_CASE(a_read_only_editor_edits_nothing),
        TEST_CASE(an_empty_edit_moves_no_anchors),
        TEST_CASE(an_undo_leaves_no_cursors_before_it),
        TEST_CASE(one_cursor_is_left_when_nothing_is_replaced),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
