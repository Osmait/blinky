#include "language/bracket_match.h"

#include "base/result.h"
#include "blinky.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/reveals.h"
#include "language/bracket_world.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

static bracket_world self;

static void open_text(const char *text) {
    bracket_world_open(&self, text, 1000);
    TEST_CHECK(bracket_world_run(&self));
}

static bk_spot at(uint32_t column) {
    return (bk_spot){.line = {0}, .column = column};
}

static void put(uint32_t anchor, uint32_t place) {
    const bk_selection selection = {.anchor = at(anchor), .place = at(place)};
    TEST_CHECK(bk_editor_select(&self.editor, &selection, 1).result == BK_OK);
}

static bk_done run(bk_bracket_do what) {
    return bk_bracket_match_do(&self.match, &self.pairs, &self.editor, what);
}

static bool selects(uint32_t index, uint32_t anchor, uint32_t place) {
    bk_selection selections[4];
    const uint32_t count = bk_editor_selections(&self.editor, selections, 4);
    if (index >= count) return false;
    return bk_spot_is_same(selections[index].anchor, at(anchor)) &&
           bk_spot_is_same(selections[index].place, at(place));
}

static void text_is(const char *expected) {
    const bk_reader reader = bk_document_reader(self.document);
    app_text_check(&reader, expected);
}

// `Jump to next bracket`, and issue #183.
static void jumping(void) {
    open_text("var x = (3 + (5-7)); y();");
    put(15, 15);
    const uint32_t stops[] = {17, 13, 17};
    for (uint32_t index = 0; index < 3U; index += 1) {
        const bk_done done = run(BK_BRACKET_JUMP);
        TEST_CHECK(done.result == BK_OK);
        TEST_CHECK(done.reveal.what == BK_REVEAL_RANGE);
        TEST_CHECK(done.reveal.range.place.column == stops[index]);
        TEST_CHECK(selects(0, stops[index], stops[index]));
    }
    // From the start of the selection, and to the next one if there is none around it.
    put(24, 20);
    TEST_CHECK(run(BK_BRACKET_JUMP).result == BK_OK);
    TEST_CHECK(selects(0, 22, 22));
    // Without any, what was selected is not.
    put(25, 25);
    TEST_CHECK(run(BK_BRACKET_JUMP).result == BK_OK);
    TEST_CHECK(selects(0, 25, 25));
    bracket_world_close(&self);
}

static void selecting(void) {
    open_text("var x = (3 + (5-7)); y();");
    put(8, 8);
    TEST_CHECK(run(BK_BRACKET_SELECT).result == BK_OK);
    TEST_CHECK(selects(0, 8, 19));
    // From the closing one, backwards.
    put(19, 19);
    TEST_CHECK(run(BK_BRACKET_SELECT).result == BK_OK);
    TEST_CHECK(selects(0, 19, 8));
    put(15, 15);
    TEST_CHECK(run(BK_BRACKET_INSIDE).result == BK_OK);
    TEST_CHECK(selects(0, 14, 17));
    put(20, 20);
    TEST_CHECK(run(BK_BRACKET_SELECT).result == BK_OK);
    TEST_CHECK(selects(0, 22, 24));
    put(25, 25);
    TEST_CHECK(run(BK_BRACKET_SELECT).result == BK_NOTHING_TO_DO);
    TEST_CHECK(selects(0, 25, 25));
    bracket_world_close(&self);
}

static void removing(void) {
    open_text("var x = (3 + (5-7)); y();");
    put(15, 15);
    self.editor.settings.is_read_only = true;
    TEST_CHECK(run(BK_BRACKET_REMOVE).result == BK_NOTHING_TO_DO);
    self.editor.settings.is_read_only = false;
    TEST_CHECK(run(BK_BRACKET_REMOVE).result == BK_OK);
    text_is("var x = (3 + 5-7); y();");
    TEST_CHECK(run(BK_BRACKET_REMOVE).result == BK_OK);
    text_is("var x = 3 + 5-7; y();");
    TEST_CHECK(run(BK_BRACKET_REMOVE).result == BK_NOTHING_TO_DO);
    text_is("var x = 3 + 5-7; y();");
    // Each one is undone alone.
    const bk_do undo = {.kind = BK_DO_UNDO};
    TEST_CHECK(bk_editor_do(&self.editor, &undo).result == BK_OK);
    text_is("var x = (3 + 5-7); y();");
    TEST_CHECK(bk_editor_do(&self.editor, &undo).result == BK_OK);
    text_is("var x = (3 + (5-7)); y();");
    bracket_world_close(&self);
}

// Each cursor looks where it was, also in a line that is shorter now.
static void removing_with_two_cursors(void) {
    open_text("(a) (b)");
    const bk_selection two[] = {{at(1), at(1)}, {at(7), at(7)}};
    TEST_CHECK(bk_editor_select(&self.editor, two, 2).result == BK_OK);
    TEST_CHECK(run(BK_BRACKET_REMOVE).result == BK_OK);
    text_is("a b");
    bracket_world_close(&self);
}

// What the first one takes out makes a comment of the rest, and the second one sees it.
static void removing_what_changes_the_colours(void) {
    open_text("/(*)\n(b)");
    const bk_spot below = {.line = {1}, .column = 3};
    const bk_selection two[] = {{at(1), at(1)}, {below, below}};
    TEST_CHECK(bk_editor_select(&self.editor, two, 2).result == BK_OK);
    TEST_CHECK(run(BK_BRACKET_REMOVE).result == BK_OK);
    text_is("/*\n(b)");
    bracket_world_close(&self);
}

static void type_letter(const char *letter) {
    const bk_do type = {
        .kind = BK_DO_TYPE, .is_keyboard = true, .text = (const uint8_t *)letter, .text_bytes = 1};
    TEST_CHECK(bk_editor_do(&self.editor, &type).result == BK_OK);
}

// What was typed before it and after it is not of its group of undo.
static void removing_has_its_own_undo(void) {
    open_text("((a))");
    put(2, 2);
    type_letter("x");
    TEST_CHECK(run(BK_BRACKET_REMOVE).result == BK_OK);
    TEST_CHECK(run(BK_BRACKET_REMOVE).result == BK_OK);
    type_letter("y");
    text_is("xya");
    const char *const before[] = {"xa", "(xa)", "((xa))", "((a))"};
    for (uint32_t index = 0; index < 4U; index += 1) {
        const bk_do undo = {.kind = BK_DO_UNDO};
        TEST_CHECK(bk_editor_do(&self.editor, &undo).result == BK_OK);
        text_is(before[index]);
    }
    // An edit of the app just after it goes to a group of its own too.
    TEST_CHECK(run(BK_BRACKET_REMOVE).result == BK_OK);
    const blk_edit edit = {.start = 0, .end = 0, .text = (const uint8_t *)"z", .text_bytes = 1};
    const bk_do edits = {.kind = BK_DO_EDITS, .edits = &edit, .edits_count = 1};
    TEST_CHECK(bk_editor_do(&self.editor, &edits).result == BK_OK);
    text_is("z(a)");
    const bk_do undo = {.kind = BK_DO_UNDO};
    TEST_CHECK(bk_editor_do(&self.editor, &undo).result == BK_OK);
    text_is("(a)");
    bracket_world_close(&self);
}

#define MANY 30U // The document has 64 anchors.

// With many cursors, undo has room for the selections of the last pairs only, and the ones before
// go another way. The text, the cursors and the groups of undo are the same.
static void removing_with_many_cursors(void) {
    static char text[(4U * MANY) + 1U];
    for (uint32_t at = 0; at < sizeof(text) - 1U; at += 1) text[at] = "(a)\n"[at % 4U];
    static bk_selection cursors[MANY];
    static bk_selection after[2][MANY];
    for (uint32_t turn = 0; turn < 2U; turn += 1) {
        open_text(text);
        TEST_CHECK(self.editor.undo.selections_max < MANY * MANY);
        for (uint32_t line = 0; line < MANY; line += 1) {
            const bk_spot spot = {.line = {line}, .column = 1U + (line % 2U)};
            cursors[line] = (bk_selection){.anchor = spot, .place = spot};
        }
        // One cursor after the other, or all of them.
        const uint32_t step = turn == 0 ? 1U : MANY;
        for (uint32_t first = 0; first < MANY; first += step) {
            TEST_CHECK(bk_editor_select(&self.editor, &cursors[first], step).result == BK_OK);
            const bk_done done = run(BK_BRACKET_REMOVE);
            TEST_CHECK(done.result == BK_OK);
            TEST_CHECK(done.reveal.what == BK_REVEAL_NOTHING);
            TEST_CHECK(bk_editor_selections(&self.editor, &after[turn][first], step) == step);
        }
        const bk_reader reader = bk_document_reader(self.document);
        TEST_CHECK(bk_reader_end(&reader).of[BK_SUM_BYTES] == 2U * MANY);
        const bk_do undo = {.kind = BK_DO_UNDO};
        for (uint32_t pair = 1; pair <= MANY; pair += 1) {
            TEST_CHECK(bk_editor_do(&self.editor, &undo).result == BK_OK);
            const bk_reader now = bk_document_reader(self.document);
            const uint32_t size = bk_reader_end(&now).of[BK_SUM_BYTES];
            TEST_CHECK(size == 2U * (MANY + pair));
        }
        text_is(text);
        bracket_world_close(&self);
    }
    for (uint32_t index = 0; index < MANY; index += 1) {
        TEST_CHECK(bk_spot_is_same(after[0][index].place, after[1][index].place));
        TEST_CHECK(bk_spot_is_same(after[0][index].anchor, after[1][index].anchor));
    }
}

static void showing(void) {
    open_text("a(b(c)d)");
    static bk_bracket_shown shown[BK_BRACKET_SHOWN_MAX];
    put(1, 1);
    TEST_CHECK(bk_bracket_match_show(&self.pairs, &self.editor, BK_BRACKET_SHOW_NEVER, shown) == 0);
    TEST_CHECK(bk_bracket_match_show(&self.pairs, &self.editor, BK_BRACKET_SHOW_NEAR, shown) == 1);
    TEST_CHECK(shown[0].open.start == 1 && shown[0].close.start == 7 && shown[0].has_ruler);
    put(0, 0);
    TEST_CHECK(
        bk_bracket_match_show(&self.pairs, &self.editor, BK_BRACKET_SHOW_ALWAYS, shown) == 0);
    bracket_world_close(&self);
    open_text("(  b  )");
    put(3, 3);
    TEST_CHECK(bk_bracket_match_show(&self.pairs, &self.editor, BK_BRACKET_SHOW_NEAR, shown) == 0);
    TEST_CHECK(
        bk_bracket_match_show(&self.pairs, &self.editor, BK_BRACKET_SHOW_ALWAYS, shown) == 1);
    TEST_CHECK(shown[0].open.start == 0 && shown[0].close.start == 6 && !shown[0].has_ruler);
    put(3, 4);
    TEST_CHECK(
        bk_bracket_match_show(&self.pairs, &self.editor, BK_BRACKET_SHOW_ALWAYS, shown) == 0);
    bracket_world_close(&self);
}

static void with_many_cursors(void) {
    static char text[WORLD_CURSORS_MAX + 2U];
    for (uint32_t index = 0; index < WORLD_CURSORS_MAX; index += 1) text[index] = 'a';
    text[0] = '(';
    text[WORLD_CURSORS_MAX] = ')';
    open_text(text);
    static bk_selection selections[WORLD_CURSORS_MAX];
    static bk_bracket_shown shown[BK_BRACKET_SHOWN_MAX];
    // From the last one to the first.
    for (uint32_t index = 0; index < 101U; index += 1) {
        selections[index] = (bk_selection){.anchor = at(110U - index), .place = at(110U - index)};
    }
    TEST_CHECK(bk_editor_select(&self.editor, selections, 101).result == BK_OK);
    TEST_CHECK(
        bk_bracket_match_show(&self.pairs, &self.editor, BK_BRACKET_SHOW_ALWAYS, shown) == 0);
    TEST_CHECK(bk_editor_select(&self.editor, selections, 100).result == BK_OK);
    TEST_CHECK(
        bk_bracket_match_show(&self.pairs, &self.editor, BK_BRACKET_SHOW_ALWAYS, shown) == 100);
    // Without room for the selections, nothing changes.
    bk_bracket_match small = self.match;
    small.count_max = 99;
    TEST_CHECK(bk_bracket_match_do(&small, &self.pairs, &self.editor, BK_BRACKET_JUMP).result ==
               BK_LIMIT_REACHED);
    TEST_CHECK(bk_editor_selections(&self.editor, selections, 1) == 100);
    bracket_world_close(&self);
}

int main(void) {
    const test_case cases[] = {TEST_CASE(jumping), TEST_CASE(selecting), TEST_CASE(removing),
        TEST_CASE(removing_with_two_cursors), TEST_CASE(removing_what_changes_the_colours),
        TEST_CASE(removing_has_its_own_undo), TEST_CASE(removing_with_many_cursors),
        TEST_CASE(showing), TEST_CASE(with_many_cursors)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
