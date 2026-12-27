#include "language/bracket_match.h"

#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "edit/colours.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/reveals.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "language/bracket_find.h"
#include "language/bracket_guides.h"
#include "language/bracket_world.h"
#include "rules/grammar.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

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

#define TEXT_MAX 2000U
#define FOUND_MAX 1000U

// All that somebody sees of the brackets of a text.
typedef struct seen {
    char text[TEXT_MAX + 1U];
    bk_bracket_mark marks[FOUND_MAX];
    bk_bracket_guide guides[FOUND_MAX];
    uint32_t marks_count;
    uint32_t guides_count;
    uint32_t known;
} seen;

static void see(bracket_world *world, seen *to) {
    static bk_bracket_pair pairs[FOUND_MAX];
    const bk_reader reader = bk_document_reader(world->document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    TEST_CHECK(size <= TEXT_MAX);
    TEST_CHECK(bk_reader_copy(&reader, (bk_byte){0}, (uint8_t *)to->text, size) == size);
    to->text[size] = 0;
    bk_bracket_found_marks marks = {.marks = to->marks, .max = FOUND_MAX};
    bk_bracket_find_marks(&world->pairs, (bk_bracket_range){.end = size}, false, &marks);
    const bk_bracket_guides_options options = {.line_last = bk_line_count(&reader) - 1U,
        .active = BK_INDEX_NONE,
        .has_inactive = true,
        .across = BK_BRACKET_ACROSS_ALL};
    bk_bracket_found_pairs room = {.pairs = pairs, .max = FOUND_MAX};
    bk_bracket_found_guides guides = {.guides = to->guides, .max = FOUND_MAX};
    bk_bracket_guides(&world->pairs, &options, &room, &guides);
    TEST_CHECK(!marks.has_more && !guides.has_more);
    to->marks_count = marks.count;
    to->guides_count = guides.count;
    to->known = world->colours.known;
}

static void see_the_same(const seen *one, const seen *other) {
    TEST_CHECK(strcmp(one->text, other->text) == 0);
    TEST_CHECK(one->known == other->known);
    TEST_CHECK(one->marks_count == other->marks_count);
    for (uint32_t index = 0; index < one->marks_count; index += 1) {
        const bk_bracket_mark *mark = &one->marks[index];
        const bk_bracket_mark *same = &other->marks[index];
        TEST_CHECK(mark->at.start == same->at.start && mark->at.kind == same->at.kind);
        TEST_CHECK(mark->level == same->level);
    }
    TEST_CHECK(one->guides_count == other->guides_count);
    for (uint32_t index = 0; index < one->guides_count; index += 1) {
        const bk_bracket_guide *guide = &one->guides[index];
        const bk_bracket_guide *same = &other->guides[index];
        TEST_CHECK(guide->line == same->line && guide->visible == same->visible);
        TEST_CHECK(guide->from == same->from && guide->to == same->to);
    }
}

// Lines of any kind, some of them long.
static void any_text(test_random *random, char *text) {
    static const char *const pieces[] = {"(", ")", "[", "]", "{", "}", "(a)", "[7]", "f(x)", "\n",
        "\n    ", "\t", " ", "x", "é", "/", "*", "'", "`", "${", "//", "/*", "*/", "\"", "if",
        "\\"};
    // Most of them have only code, where nearly no cut changes a colour.
    const uint32_t some = test_random_next(random) % 4U == 0 ? 26U : 15U;
    const uint32_t most = 20U + (test_random_next(random) % 660U);
    uint32_t size = 0;
    while (size < most) {
        const char *piece = pieces[test_random_next(random) % some];
        for (uint32_t at = 0; piece[at] != 0; at += 1) text[size++] = piece[at];
    }
    text[size] = 0;
}

// As many cursors as `count` in any place, and what is around them goes.
static bk_result remove_some(test_random *random, uint32_t count) {
    static bk_selection cursors[WORLD_CURSORS_MAX];
    const bk_reader reader = bk_document_reader(self.document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    TEST_CHECK(count <= WORLD_CURSORS_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        uint32_t byte = test_random_next(random) % (size + 1U);
        while (!bk_reader_is_place(&reader, byte)) byte -= 1U;
        const bk_spot spot = bk_spot_at(&reader, byte);
        cursors[index] = (bk_selection){.anchor = spot, .place = spot};
    }
    TEST_CHECK(bk_editor_select(&self.editor, cursors, count).result == BK_OK);
    return run(BK_BRACKET_REMOVE).result;
}

// Between two commands: a letter, or somebody asks for the colours of a line.
static void do_other_things(test_random *random) {
    const bk_reader reader = bk_document_reader(self.document);
    const uint32_t line = test_random_next(random) % bk_line_count(&reader);
    if (test_random_next(random) % 2U == 0) {
        const bk_spot spot = {.line = {line}};
        const bk_selection start = {.anchor = spot, .place = spot};
        TEST_CHECK(bk_editor_select(&self.editor, &start, 1).result == BK_OK);
        type_letter("(");
        return;
    }
    const bk_token *first = NULL;
    uint32_t lines = UINT32_MAX;
    uint32_t count = 0;
    TEST_CHECK(bk_colours_line(&self.colours, line, &lines, &first, &count));
}

// The lines are read once and then only near each cut. With `are_signs` false, each one is read
// again after each pair, and both have to find the same pairs. So does who opens the text then.
static void not_read_again(uint32_t seed) {
    static char text[TEXT_MAX + 1U];
    static seen answers[3];
    test_random random = {.state = seed};
    uint32_t quick = 0;
    for (uint32_t round = 0; round < 100U; round += 1) {
        any_text(&random, text);
        const uint32_t count = 1U + (test_random_next(&random) % WORLD_CURSORS_MAX);
        bk_result results[2][3];
        test_random after = random;
        for (uint32_t way = 0; way < 2U; way += 1) {
            open_text(text);
            self.languages->bracket_kinds.lists[0].are_signs = way == 0;
            after = random;
            for (uint32_t turn = 0; turn < 3U; turn += 1) {
                results[way][turn] = remove_some(&after, turn == 0 ? count : 1U + (count / 8U));
                if (way == 0 && self.colours.cut_line != BK_INDEX_NONE) quick += 1;
                // As an app does between two commands. Typing asks if the colours are right.
                TEST_CHECK(bracket_world_run(&self));
                if (turn < 2U) do_other_things(&after);
            }
            see(&self, &answers[way]);
            bracket_world_close(&self);
        }
        random = after;
        for (uint32_t turn = 0; turn < 3U; turn += 1) {
            TEST_CHECK(results[0][turn] == results[1][turn]);
        }
        see_the_same(&answers[0], &answers[1]);
        open_text(answers[0].text);
        see(&self, &answers[2]);
        see_the_same(&answers[0], &answers[2]);
        bracket_world_close(&self);
    }
    TEST_CHECK(quick > 100U);
}

static void what_is_not_read_again_is_the_same_0(void) {
    not_read_again(515);
}

static void what_is_not_read_again_is_the_same_1(void) {
    not_read_again(516);
}

static void what_is_not_read_again_is_the_same_2(void) {
    not_read_again(517);
}

static void what_is_not_read_again_is_the_same_3(void) {
    not_read_again(518);
}

// What is left is as in a new world with the same text.
static void see_as_new(void) {
    static seen answers[2];
    see(&self, &answers[0]);
    bracket_world_close(&self);
    open_text(answers[0].text);
    see(&self, &answers[1]);
    see_the_same(&answers[0], &answers[1]);
}

// The only line with less indentation has the same as the others without its first bracket, and the
// guide of the pair around all of them moves.
static void the_first_bracket_of_a_line_changes_its_indentation(void) {
    static const char line[] = "      (a)(a)(a)(a)\n";
    static char text[TEXT_MAX + 1U];
    static seen before;
    uint32_t size = 0;
    for (uint32_t at = 0; at < 10U; at += 1) text[size++] = "        {\n"[at];
    for (uint32_t each = 0; each < 81U; each += 1) {
        for (uint32_t at = 0; line[at] != 0; at += 1) text[size++] = line[at];
        if (each == 40U) text[size - (sizeof(line) - 1U)] = '(';
        if (each == 40U) text[size - 4U] = 'a'; // Its last `)` closes that one.
    }
    for (uint32_t at = 0; at < 9U; at += 1) text[size++] = "        }"[at];
    text[size] = 0;
    open_text(text);
    see(&self, &before);
    TEST_CHECK(before.marks_count > 600U);
    const bk_spot spot = {.line = {41}};
    const bk_selection cursor = {.anchor = spot, .place = spot};
    TEST_CHECK(bk_editor_select(&self.editor, &cursor, 1).result == BK_OK);
    TEST_CHECK(run(BK_BRACKET_REMOVE).result == BK_OK);
    TEST_CHECK(self.colours.cut_line == 41U);
    see_as_new();
    bracket_world_close(&self);
}

// Somebody reads another line between two commands, and it goes to the same memory. The second pair
// makes a comment of what follows it.
static void another_line_is_read_between_two_cuts(void) {
    open_text("(a) /(*b) (c)\na y(zb) (c)");
    put(1, 1);
    TEST_CHECK(run(BK_BRACKET_REMOVE).result == BK_OK);
    TEST_CHECK(self.colours.cut_line == 0);
    const bk_token *first = NULL;
    uint32_t lines = UINT32_MAX;
    uint32_t count = 0;
    TEST_CHECK(bk_colours_line(&self.colours, 1, &lines, &first, &count));
    put(4, 4);
    TEST_CHECK(run(BK_BRACKET_REMOVE).result == BK_OK);
    TEST_CHECK(bracket_world_run(&self));
    TEST_CHECK(bracket_world_count(&self) == 0);
    text_is("a /*b (c)\na y(zb) (c)");
    see_as_new();
    bracket_world_close(&self);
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
        TEST_CASE(what_is_not_read_again_is_the_same_0),
        TEST_CASE(what_is_not_read_again_is_the_same_1),
        TEST_CASE(what_is_not_read_again_is_the_same_2),
        TEST_CASE(what_is_not_read_again_is_the_same_3),
        TEST_CASE(the_first_bracket_of_a_line_changes_its_indentation),
        TEST_CASE(another_line_is_read_between_two_cuts), TEST_CASE(showing),
        TEST_CASE(with_many_cursors)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
