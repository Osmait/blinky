// The tests of `linkedEditing.test.ts` of Monaco, one row for each, and what is only here.
#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/editor_world.h"
#include "edit/links.h"
#include "edit/spots.h"
#include "test.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define RANGES_MAX EDITOR_WORLD_LINKS
#define STEPS_MAX 8U

static bool is_letter(uint8_t byte) {
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z');
}

// The first run of letters up to the last one that the test wants, as `/[a-yA-Y]+/`.
static uint64_t first_word(void *context, const uint8_t *text, uint64_t text_bytes) {
    const uint8_t last = *(const uint8_t *)context;
    uint64_t start = 0;
    while (start < text_bytes && (!is_letter(text[start]) || (text[start] | 32U) > last)) {
        start += 1;
    }
    uint64_t end = start;
    while (end < text_bytes && is_letter(text[end]) && (text[end] | 32U) <= last) end += 1;
    return end - start;
}

// The provider of those tests: every whole word that is the one of the cursor.
static bk_result provide(editor_world *self, uint8_t *last) {
    uint8_t text[EDITOR_WORLD_TEXT] = {0};
    const bk_reader reader = bk_document_reader(self->document);
    const uint64_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    (void)bk_reader_copy(&reader, (bk_byte){0}, text, size);
    bk_selection selection = {0};
    (void)bk_editor_selections(&self->editor, &selection, 1);
    const uint64_t place = bk_spot_byte(&reader, selection.place);
    uint64_t start = place;
    while (start > 0 && is_letter(text[start - 1U])) start -= 1;
    uint64_t end = place;
    while (end < size && is_letter(text[end])) end += 1;
    bk_link ranges[RANGES_MAX] = {{0}};
    uint32_t count = 0;
    for (uint64_t at = 0; end > start && at + (end - start) <= size; at += 1) {
        const uint64_t to = at + (end - start);
        const bool is_whole = (at == 0 || !is_letter(text[at - 1U])) && !is_letter(text[to]);
        if (!is_whole || memcmp(&text[at], &text[start], (size_t)(end - start)) != 0) continue;
        TEST_CHECK(count < RANGES_MAX);
        ranges[count] = (bk_link){.start = at, .end = to};
        count += 1;
    }
    return bk_links_set(&self->editor, ranges, count, last == NULL ? NULL : first_word, last);
}

static bk_result run(editor_world *self, bk_do_kind kind, const char *text) {
    const bk_do command = {.kind = kind,
        .text = (const uint8_t *)text,
        .text_bytes = text == NULL ? 0 : (uint32_t)strlen(text),
        .word = BK_WORD_START,
        .is_spacing = true,
        .is_keyboard = kind == BK_DO_TYPE};
    return bk_editor_do(&self->editor, &command).result;
}

typedef struct link_step {
    bk_do_kind kind; // BK_DO_MOVE_TO puts the cursor from `column` to `to`, from 1 as Monaco.
    uint32_t column;
    uint32_t to;
    const char *text;
} link_step;

typedef struct link_case {
    const char *name;
    link_step steps[STEPS_MAX];
    const char *expected;
    uint8_t word_last; // Of the pattern of the provider, or zero.
} link_case;

#define AT(place) {BK_DO_MOVE_TO, place, place, NULL}
#define SELECT(from, to) {BK_DO_MOVE_TO, from, to, NULL}
#define TYPE(letters) {BK_DO_TYPE, 1, 1, letters}
#define PASTE(letters) {BK_DO_PASTE, 1, 1, letters}
#define RUN(kind) {kind, 1, 1, NULL}
#define UNDO RUN(BK_DO_UNDO)

static const link_case cases[] = {
    {"Simple insert - initial", {AT(2), TYPE("i")}, "<iooo></iooo>", 0},
    {"Simple insert - middle", {AT(3), TYPE("i")}, "<oioo></oioo>", 0},
    {"Simple insert - end", {AT(5), TYPE("i")}, "<oooi></oooi>", 0},
    {"Simple insert end - initial", {AT(8), TYPE("i")}, "<iooo></iooo>", 0},
    {"Simple insert end - middle", {AT(9), TYPE("i")}, "<oioo></oioo>", 0},
    {"Simple insert end - end", {AT(11), TYPE("i")}, "<oooi></oooi>", 0},
    {"Simple insert - out of boundary", {AT(1), TYPE("i")}, "i<ooo></ooo>", 0},
    {"Simple insert - out of boundary 2", {AT(6), TYPE("i")}, "<ooo>i</ooo>", 0},
    {"Simple insert - out of boundary 3", {AT(7), TYPE("i")}, "<ooo><i/ooo>", 0},
    {"Simple insert - out of boundary 4", {AT(12), TYPE("i")}, "<ooo></ooo>i", 0},
    {"Continuous insert", {AT(2), TYPE("i"), TYPE("i")}, "<iiooo></iiooo>", 0},
    // The two `Quick inserts` of Monaco type before it writes the others; here nothing is between.
    {"Quick inserts", {AT(2), TYPE("ij"), TYPE("k")}, "<ijkooo></ijkooo>", 0},
    {"Quick inserts in closing tag", {AT(8), TYPE("ij"), TYPE("k")}, "<ijkooo></ijkooo>", 0},
    {"Insert - move - insert", {AT(2), TYPE("i"), AT(4), TYPE("i")}, "<ioioo></ioioo>", 0},
    {"Insert - move - insert outside region", {AT(2), TYPE("i"), AT(7), TYPE("i")},
        "<iooo>i</iooo>", 0},
    {"Selection insert - simple", {AT(2), SELECT(2, 3), TYPE("i")}, "<ioo></ioo>", 0},
    {"Selection insert - whole", {AT(2), SELECT(2, 5), TYPE("i")}, "<i></i>", 0},
    {"Selection insert - across boundary", {AT(2), SELECT(1, 3), TYPE("i")}, "ioo></oo>", 0},
    {"Breakout - type space", {AT(5), TYPE(" ")}, "<ooo ></ooo>", 0},
    {"Breakout - type space then undo", {AT(5), TYPE(" "), UNDO}, "<ooo></ooo>", 0},
    {"Breakout - type space in middle", {AT(4), TYPE(" ")}, "<oo o></ooo>", 0},
    {"Breakout - paste content starting with space", {AT(5), PASTE(" i=\"i\"")},
        "<ooo i=\"i\"></ooo>", 0},
    {"Breakout - paste content starting with space then undo", {AT(5), PASTE(" i=\"i\""), UNDO},
        "<ooo></ooo>", 0},
    {"Breakout - paste content starting with space in middle", {AT(4), PASTE(" i")},
        "<oo io></ooo>", 0},
    {"Breakout with stop pattern - insert", {AT(2), TYPE("i")}, "<iooo></iooo>", 'y'},
    {"Breakout with stop pattern - insert stop char", {AT(2), TYPE("z")}, "<zooo></ooo>", 'y'},
    {"Breakout with stop pattern - paste char", {AT(2), PASTE("z")}, "<zooo></ooo>", 'y'},
    {"Breakout with stop pattern - paste string", {AT(2), PASTE("zo")}, "<zoooo></ooo>", 'y'},
    {"Breakout with stop pattern - insert at end", {AT(5), TYPE("z")}, "<oooz></ooo>", 'y'},
    {"Breakout with stop pattern - insert stop char, respos", {AT(2), TYPE("i")}, "<iooo></ooo>",
        'e'},
    {"Delete - left char", {AT(5), RUN(BK_DO_DELETE_LEFT)}, "<oo></oo>", 0},
    {"Quick deletes",
        {AT(5), RUN(BK_DO_DELETE_LEFT), RUN(BK_DO_DELETE_LEFT), RUN(BK_DO_DELETE_LEFT)}, "<></>",
        0},
    {"Delete - left char then undo", {AT(5), RUN(BK_DO_DELETE_LEFT), UNDO}, "<ooo></ooo>", 0},
    {"Delete - left word", {AT(5), RUN(BK_DO_WORD_DELETE_LEFT)}, "<></>", 0},
    {"Delete - left word then undo", {AT(5), RUN(BK_DO_WORD_DELETE_LEFT), UNDO, UNDO},
        "<ooo></ooo>", 0},
    {"Delete - left all then undo twice", {AT(5), RUN(BK_DO_DELETE_ALL_LEFT), UNDO, UNDO},
        "<ooo></ooo>", 0},
    {"Delete - selection", {AT(5), SELECT(2, 3), RUN(BK_DO_DELETE_LEFT)}, "<oo></oo>", 0},
    {"Delete - selection across boundary", {AT(3), SELECT(1, 3), RUN(BK_DO_DELETE_LEFT)},
        "oo></oo>", 0},
    {"Undo/redo - simple undo", {AT(2), TYPE("i"), UNDO, UNDO}, "<ooo></ooo>", 0},
    {"Undo/redo - simple undo/redo", {AT(2), TYPE("i"), UNDO, RUN(BK_DO_REDO)}, "<iooo></iooo>", 0},
    // Not in Monaco. One undo takes back both, also after a command that closed its group.
    {"One undo", {AT(2), TYPE("i"), UNDO}, "<ooo></ooo>", 0},
    {"One undo of a word", {AT(5), RUN(BK_DO_WORD_DELETE_LEFT), UNDO}, "<ooo></ooo>", 0},
};

static void as_the_tests_of_monaco(void) {
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const link_case *one = &cases[index];
        uint8_t last = one->word_last;
        editor_world self;
        editor_world_open(&self, "<ooo></ooo>", 8, 64);
        for (uint32_t at = 0; at < STEPS_MAX && one->steps[at].column > 0; at += 1) {
            const link_step *step = &one->steps[at];
            if (step->kind == BK_DO_MOVE_TO) {
                editor_world_select(&self, 0, step->column - 1U, 0, step->to - 1U);
                TEST_CHECK(provide(&self, last == 0 ? NULL : &last) != BK_INVALID);
            } else {
                TEST_CHECK(run(&self, step->kind, step->text) != BK_INVALID);
            }
        }
        editor_world_text(&self, one->expected);
        editor_world_close(&self);
    }
}

// `Multiline insert`.
static void over_two_lines(void) {
    editor_world self;
    editor_world_open(&self, "<ooo>\n</ooo>", 8, 64);
    editor_world_select(&self, 0, 1, 0, 1);
    TEST_CHECK(provide(&self, NULL) == BK_OK);
    TEST_CHECK(run(&self, BK_DO_TYPE, "i") == BK_OK);
    editor_world_text(&self, "<iooo>\n</iooo>");
    editor_world_check(&self, 0, editor_world_range(0, 2, 0, 2));
    // A line break in the first one is no word.
    TEST_CHECK(run(&self, BK_DO_TYPE, "\n") == BK_OK);
    TEST_CHECK(self.editor.links.count == 0);
    editor_world_text(&self, "<i\nooo>\n</iooo>");
    editor_world_close(&self);
}

// `Edits outside the reference range refresh linked editing`: Monaco asks again by itself. Here the
// ranges end, as they are not the same any more, and what was written outside goes nowhere.
static void edits_outside(void) {
    editor_world self;
    editor_world_open(&self, "<ooo></ooo>", 8, 64);
    editor_world_select(&self, 0, 1, 0, 1);
    TEST_CHECK(provide(&self, NULL) == BK_OK);
    const blk_edit edit = {
        .start = 7, .end = 10, .text = (const uint8_t *)"other", .text_bytes = 5};
    const bk_do edits = {.kind = BK_DO_EDITS, .edits = &edit, .edits_count = 1};
    TEST_CHECK(bk_editor_do(&self.editor, &edits).result == BK_OK);
    editor_world_text(&self, "<ooo></other>");
    TEST_CHECK(self.editor.links.count == 0);
    TEST_CHECK(run(&self, BK_DO_TYPE, "e") == BK_OK);
    editor_world_text(&self, "<eooo></other>");
    TEST_CHECK(run(&self, BK_DO_UNDO, NULL) == BK_OK);
    TEST_CHECK(provide(&self, NULL) == BK_OK);
    TEST_CHECK(self.editor.links.count == 1);
    TEST_CHECK(run(&self, BK_DO_TYPE, "i") == BK_OK);
    editor_world_text(&self, "<iooo></other>");
    editor_world_close(&self);
}

static void ranges_end(void) {
    editor_world self;
    editor_world_open(&self, "a b a", 8, 64);
    const bk_link ranges[] = {{4, 5}, {0, 1}};
    TEST_CHECK(bk_links_set(&self.editor, ranges, 2, NULL, NULL) == BK_OK);
    // The one of the cursor goes first.
    TEST_CHECK(bk_links_range(&self.editor, 0).start == 0);
    TEST_CHECK(bk_links_range(&self.editor, 1).end == 5);
    // Another cursor, or out of there.
    TEST_CHECK(run(&self, BK_DO_RIGHT, NULL) == BK_OK);
    TEST_CHECK(self.editor.links.count == 2);
    TEST_CHECK(run(&self, BK_DO_RIGHT, NULL) == BK_OK);
    TEST_CHECK(self.editor.links.count == 0);
    TEST_CHECK(bk_links_set(&self.editor, ranges, 2, NULL, NULL) == BK_NOTHING_TO_DO);
    editor_world_select(&self, 0, 5, 0, 5);
    TEST_CHECK(bk_links_set(&self.editor, ranges, 2, NULL, NULL) == BK_OK);
    const bk_selection both[] = {editor_world_range(0, 5, 0, 5), editor_world_range(0, 0, 0, 0)};
    (void)bk_editor_select(&self.editor, both, 2);
    TEST_CHECK(self.editor.links.count == 0);
    TEST_CHECK(bk_links_set(&self.editor, ranges, 2, NULL, NULL) == BK_NOTHING_TO_DO);
    // More than fit.
    editor_world_select(&self, 0, 0, 0, 0);
    bk_link many[RANGES_MAX + 1U] = {{0}};
    TEST_CHECK(bk_links_set(&self.editor, many, RANGES_MAX + 1U, NULL, NULL) == BK_LIMIT_REACHED);
    TEST_CHECK(self.editor.links.count == 0);
    // Two that overlap cannot be written: what was typed stays, and the ranges go.
    const bk_link over[] = {{0, 1}, {2, 5}, {3, 5}};
    TEST_CHECK(bk_links_set(&self.editor, over, 3, NULL, NULL) == BK_OK);
    TEST_CHECK(run(&self, BK_DO_TYPE, "x") == BK_OK);
    TEST_CHECK(self.editor.links.count == 0);
    editor_world_text(&self, "xa b a");
    editor_world_close(&self);
}

// Letters of several bytes that share some of them, and only what changed is written.
static void letters_of_several_bytes(void) {
    editor_world self;
    editor_world_open(&self, "é è", 8, 64);
    const bk_link ranges[] = {{0, 2}, {3, 5}};
    TEST_CHECK(bk_links_set(&self.editor, ranges, 2, NULL, NULL) == BK_OK);
    TEST_CHECK(run(&self, BK_DO_TYPE, "ñ") == BK_OK);
    editor_world_text(&self, "ñé ñé");
    editor_world_check(&self, 0, editor_world_range(0, 2, 0, 2));
    editor_world_close(&self);
}

typedef struct others_case {
    const char *text;
    bk_link ranges[2]; // The cursor is at the end of the first one.
    blk_edit edit;     // Of the app, or of another window.
    uint32_t left;     // How many ranges there are after it.
    const char *typed; // The text after it and an `x`.
} others_case;

// What others change in one of the ranges ends them, and what they change out of them does not.
static void others_change_a_range(void) {
#define EDIT(from, to, letters)                                                                    \
    {.start = (from),                                                                              \
        .end = (to),                                                                               \
        .text = (const uint8_t *)(letters),                                                        \
        .text_bytes = sizeof(letters) - 1U}
    static const others_case rows[] = {
        {"<ul>a</ul> end", {{1, 3}, {7, 9}}, EDIT(5, 10, ""), 0, "<ulx>a end"},
        {"<ul>a</ul> end", {{1, 3}, {7, 9}}, EDIT(7, 9, ""), 0, "<ulx>a</> end"},
        {"<ul>a</ul> end", {{1, 3}, {7, 9}}, EDIT(7, 9, "ol"), 0, "<ulx>a</ol> end"},
        {"<ul>a</ul> end", {{1, 3}, {7, 9}}, EDIT(8, 8, "o"), 0, "<ulx>a</uol> end"},
        {"<ul>a</ul> end", {{1, 3}, {7, 9}}, EDIT(1, 2, ""), 0, "<lx>a</ul> end"},
        {"<ul>a</ul> end", {{1, 3}, {7, 9}}, EDIT(4, 5, "bc"), 2, "<ulx>bc</ulx> end"},
        {"<ul>a</ul> end", {{1, 3}, {7, 9}}, EDIT(0, 0, "- "), 2, "- <ulx>a</ulx> end"},
        {"<ul>a</ul> end", {{1, 3}, {7, 9}}, EDIT(9, 9, " "), 0, "<ulx>a</ul > end"},
    };
#undef EDIT
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        const others_case *row = &rows[index];
        editor_world self;
        editor_world_open(&self, row->text, 8, 64);
        editor_world_select(&self, 0, 3, 0, 3);
        TEST_CHECK(bk_links_set(&self.editor, row->ranges, 2, NULL, NULL) == BK_OK);
        const bk_edit_batch batch = {.edits = &row->edit, .count = 1};
        bk_answer answer = {0};
        TEST_CHECK(bk_document_edit(self.document, &batch, &answer) == BK_OK);
        bk_editor_follow(&self.editor);
        TEST_CHECK(self.editor.links.count == row->left);
        TEST_CHECK(run(&self, BK_DO_TYPE, "x") == BK_OK);
        editor_world_text(&self, row->typed);
        editor_world_close(&self);
    }
}

// Several changes of others before the editor looks, and the last one is not of a range.
static void others_change_a_range_and_go_on(void) {
    editor_world self;
    editor_world_open(&self, "<ul>a</ul> end", 8, 64);
    editor_world_select(&self, 0, 3, 0, 3);
    const bk_link ranges[] = {{1, 3}, {7, 9}};
    TEST_CHECK(bk_links_set(&self.editor, ranges, 2, NULL, NULL) == BK_OK);
    const blk_edit edits[] = {{.start = 5, .end = 10},
        {.start = 6, .end = 6, .text = (const uint8_t *)"the ", .text_bytes = 4}};
    for (uint32_t index = 0; index < 2; index += 1) {
        const bk_edit_batch batch = {.edits = &edits[index], .count = 1};
        bk_answer answer = {0};
        TEST_CHECK(bk_document_edit(self.document, &batch, &answer) == BK_OK);
    }
    TEST_CHECK(run(&self, BK_DO_TYPE, "x") == BK_OK);
    editor_world_text(&self, "<ulx>a the end");
    editor_world_close(&self);
}

// The line of one name goes over the line of the other one, which is written again.
static void a_line_of_a_name_moves(void) {
    editor_world self;
    editor_world_open(&self, "<ul>\n</ul>\nend", 8, 64);
    editor_world_select(&self, 0, 3, 0, 3);
    const bk_link ranges[] = {{1, 3}, {7, 9}};
    TEST_CHECK(bk_links_set(&self.editor, ranges, 2, NULL, NULL) == BK_OK);
    const bk_do down = {.kind = BK_DO_MOVE_LINES, .is_down = true};
    TEST_CHECK(bk_editor_do(&self.editor, &down).result == BK_OK);
    editor_world_text(&self, "</ul>\n<ul>\nend");
    TEST_CHECK(self.editor.links.count == 0);
    TEST_CHECK(run(&self, BK_DO_TYPE, "x") == BK_OK);
    editor_world_text(&self, "</ul>\n<ulx>\nend");
    editor_world_close(&self);
}

/// Undo writes nothing: a step of before the ranges came goes back alone, and can be done again.
typedef struct undone_case {
    const char *text;
    uint32_t place;    // Of the cursor, for the first command.
    bk_do_kind kind;   // It is of before the ranges.
    const char *typed; // By it.
    bool is_undone;    // Before the ranges too, so what comes after them is a redo.
    bk_link ranges[2];
    const char *linked; // The text when they come.
    const char *after;  // The text after the undo, or after the redo.
} undone_case;

static void an_undo_writes_in_no_other(void) {
    static const undone_case rows[] = {
        {"<div>x</>", 8, BK_DO_TYPE, "div", false, {{8, 11}, {1, 4}}, "<div>x</div>", "<div>x</>"},
        {"foo x\n x", 6, BK_DO_PASTE, "foo", false, {{0, 3}, {6, 9}}, "foo x\nfoo x", "foo x\n x"},
        {"ab x ab", 2, BK_DO_TYPE, "c", true, {{0, 2}, {5, 7}}, "ab x ab", "abc x ab"},
        {"abc x ab", 2, BK_DO_DELETE_RIGHT, NULL, false, {{0, 2}, {5, 7}}, "ab x ab", "abc x ab"},
    };
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        const undone_case *row = &rows[index];
        editor_world self;
        editor_world_open(&self, row->text, 8, 64);
        const bk_reader reader = bk_document_reader(self.document);
        const bk_spot at = bk_spot_at(&reader, row->place);
        const bk_selection place = {.anchor = at, .place = at};
        (void)bk_editor_select(&self.editor, &place, 1);
        TEST_CHECK(run(&self, row->kind, row->typed) == BK_OK);
        if (row->is_undone) TEST_CHECK(run(&self, BK_DO_UNDO, NULL) == BK_OK);
        editor_world_text(&self, row->linked);
        TEST_CHECK(bk_links_set(&self.editor, row->ranges, 2, NULL, NULL) == BK_OK);
        TEST_CHECK(self.editor.links.count == 2);
        const bk_do_kind first = row->is_undone ? BK_DO_REDO : BK_DO_UNDO;
        const bk_do_kind then = row->is_undone ? BK_DO_UNDO : BK_DO_REDO;
        for (uint32_t turn = 0; turn < 2; turn += 1) {
            TEST_CHECK(run(&self, first, NULL) == BK_OK);
            editor_world_text(&self, row->after);
            TEST_CHECK(self.editor.links.count == 0); // They are not the same any more.
            TEST_CHECK(run(&self, then, NULL) == BK_OK);
            editor_world_text(&self, row->linked);
        }
        editor_world_close(&self);
    }
}

int main(void) {
    static const test_case tests[] = {
        TEST_CASE(as_the_tests_of_monaco),
        TEST_CASE(over_two_lines),
        TEST_CASE(edits_outside),
        TEST_CASE(ranges_end),
        TEST_CASE(letters_of_several_bytes),
        TEST_CASE(others_change_a_range),
        TEST_CASE(others_change_a_range_and_go_on),
        TEST_CASE(a_line_of_a_name_moves),
        TEST_CASE(an_undo_writes_in_no_other),
    };
    return test_run(tests, sizeof(tests) / sizeof(tests[0]));
}
