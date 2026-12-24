#include "view/long_lines.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/reader.h"
#include "view/hints.h"
#include "view/line_opening.h"
#include "view/line_walk.h"
#include "view/wrapping.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// The model of `projection_test.c` changes these lines in every way. Here is what they cost, which
// is why they are in parts, and the cases that it seldom gets to.

#define TEXT_BYTES 60000U
#define NARROW 16U
#define PART_BYTES 1024U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_lines[1U << 20U];
static char text[TEXT_BYTES + 1U];
static app_memory memory;
static bk_document *document;
static bk_long_lines lines;
static bk_line_rules rules;
static bk_hints hints;
static bk_reader reader;

static bk_line_source source_open(void) {
    reader = bk_document_reader(document);
    return line_opening(&rules, &reader, &hints, (bk_line){0});
}

static bk_long_line *line_open(uint32_t parts_max) {
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, text, 1U << 20U);
    bk_arena arena = bk_arena_open(memory_of_lines, sizeof(memory_of_lines));
    const bk_long_limits limits = {.parts_max = parts_max,
        .part_bytes = PART_BYTES,
        .line_bytes = 2048,
        .exact_bytes = 4096,
        .step_rows = 32};
    lines = bk_long_lines_create(&arena, &limits);
    hints = bk_hints_create(&arena, 4, 256);
    rules = (bk_line_rules){
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4},
        .row_width = 80ULL * NARROW};
    TEST_CHECK(bk_wrapping_letters_set(
                   &rules.letters, (const uint8_t *)"(", 1, (const uint8_t *)" ,;\t", 4) == BK_OK);
    const bk_line_source source = source_open();
    TEST_CHECK(bk_long_lines_has(&lines, &source));
    bk_long_line *own = bk_long_lines_oldest(&lines);
    bk_long_lines_open(&lines, own, &source, 0, 0);
    return own;
}

static void line_close(void) {
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// An edit that adds or removes letters of the only line.
static void line_edit(uint32_t at, uint32_t removed, const char *added) {
    const bk_long_change change = {
        .start = at, .end_old = at + removed, .end_new = at + (uint32_t)strlen(added)};
    app_edit(document, at, at + removed, added);
    bk_long_lines_change(&lines, &change);
}

// A hint that comes, or the same one that goes.
static void hint_change(uint32_t at, uint32_t bytes, bk_mark *hint, bool is_going) {
    static const uint8_t words[] = "a hint: with words ";
    TEST_CHECK(bytes < sizeof(words));
    if (is_going) {
        bk_hints_remove(&hints, *hint);
    } else {
        const bk_hint_options options = {.mark = {.range = {.start = at, .end = at}},
            .text = words,
            .text_bytes = bytes,
            .width = bytes == 0 ? NARROW : 0};
        TEST_CHECK(bk_hints_add(&hints, &options, hint) == BK_OK);
    }
    const bk_long_change change = {.start = at,
        .end_old = at,
        .end_new = at,
        .hints = is_going ? -1 : 1,
        .hint_bytes = is_going ? -(int32_t)bytes : (int32_t)bytes};
    bk_long_lines_change(&lines, &change);
}

// Every part against a walk of all the line.
static void line_check(const bk_long_line *own) {
    const bk_line_source source = source_open();
    TEST_CHECK(bk_long_line_is_exact(own));
    TEST_CHECK(own->text_bytes == source.end - source.start);
    bk_line_walk walk = bk_line_walk_begin(&source);
    bk_wrapping_cut cut = {.at = 0};
    uint32_t rows = 0;
    uint32_t part = 0;
    do {
        if (part < own->count && own->starts[part] == cut.at) {
            TEST_CHECK(own->widths[part] == cut.width);
            TEST_CHECK(bk_long_line_rows_before(own, part) == rows);
            part += 1;
        }
        rows += 1;
    } while (bk_line_walk_next(&source, &walk, UINT32_MAX, &cut));
    TEST_CHECK(part == own->count);
    TEST_CHECK(own->rows == rows);
}

static uint32_t steps_until_right(bk_long_line *own) {
    const bk_line_source source = source_open();
    uint32_t steps = 0;
    do {
        bk_long_line_step(own, &source, 1);
        steps += 1;
    } while (!bk_long_line_is_exact(own));
    return steps;
}

static void words_write(void) {
    test_random random = {.state = 7};
    for (uint32_t at = 0; at < TEXT_BYTES; at += 1) {
        const uint32_t kind = test_random_next(&random) % 6U;
        text[at] = kind == 0 ? ' ' : (char)('a' + kind);
    }
    text[TEXT_BYTES] = 0;
}

// Between words the rows after an edit are soon the same ones, and the others are not read.
static void an_edit_reads_only_what_is_close(void) {
    words_write();
    bk_long_line *own = line_open(256);
    TEST_CHECK(steps_until_right(own) == own->count);
    line_check(own);
    test_random random = {.state = 3};
    uint32_t steps = 0;
    for (uint32_t turn = 0; turn < 200; turn += 1) {
        const uint32_t at = test_random_next(&random) % (TEXT_BYTES - 8U);
        static const char *const words[] = {"x", "word ", "", " a b"};
        line_edit(at, turn % 5U, words[turn % 4U]);
        steps += steps_until_right(own);
        line_check(own);
    }
    // One part, and sometimes a few more.
    TEST_CHECK(steps < 200U * 4U);
    line_close();
}

// It is an edit without letters: what is far is not read again (#32).
static void a_hint_reads_only_what_is_close(void) {
    words_write();
    bk_long_line *own = line_open(256);
    TEST_CHECK(bk_marks_attach(&hints.marks, document) == BK_OK);
    (void)steps_until_right(own);
    test_random random = {.state = 5};
    bk_mark kept;
    hint_change(TEXT_BYTES / 2U, 6, &kept, false);
    (void)steps_until_right(own);
    line_check(own);
    uint32_t steps = 0;
    for (uint32_t turn = 0; turn < 200; turn += 1) {
        const uint32_t at = turn % 9U == 0 ? TEXT_BYTES / 2U
                                           : test_random_next(&random) % TEXT_BYTES;
        bk_mark hint;
        hint_change(at, turn % 19U, &hint, false);
        steps += steps_until_right(own);
        line_check(own);
        hint_change(at, turn % 19U, &hint, true);
        steps += steps_until_right(own);
        line_check(own);
    }
    TEST_CHECK(steps < 400U * 4U);
    bk_marks_detach(&hints.marks, document);
    line_close();
}

// Without words every row after an edit is another one, and a step only has some of them.
static void without_words_it_goes_on_in_steps(void) {
    memset(text, 'x', TEXT_BYTES);
    text[TEXT_BYTES] = 0;
    bk_long_line *own = line_open(256);
    (void)steps_until_right(own);
    line_check(own);
    TEST_CHECK(own->rows == TEXT_BYTES / 80U);
    line_edit(100, 0, "x");
    TEST_CHECK(!bk_long_line_is_exact(own));
    // The ones that are far start where they did, so they are only one letter away.
    TEST_CHECK(own->starts[own->count - 1U] % 80U == 1);
    TEST_CHECK(steps_until_right(own) > own->count / 2U);
    line_check(own);
    line_close();
}

// A tab after an edit is not as wide as before, but the next one of the line starts where it did.
static void a_tab_after_an_edit(void) {
    words_write();
    for (uint32_t at = 5000; at < TEXT_BYTES; at += 5000) text[at] = '\t';
    bk_long_line *own = line_open(256);
    (void)steps_until_right(own);
    for (uint32_t turn = 0; turn < 12; turn += 1) {
        line_edit(1000U + (turn * 4000U), 0, "xyz  ");
        (void)steps_until_right(own);
        line_check(own);
    }
    line_close();
}

// Text that comes in one time is cut in parts too, which are longer when there is no more room.
static void a_line_that_grows(void) {
    words_write();
    text[3000] = 0;
    bk_long_line *own = line_open(16);
    (void)steps_until_right(own);
    static char more[TEXT_BYTES + 1U];
    memset(more, 'y', TEXT_BYTES);
    for (uint32_t at = 7; at < TEXT_BYTES; at += 8) more[at] = ' ';
    line_edit(1500, 0, more);
    (void)steps_until_right(own);
    TEST_CHECK(own->part_bytes > PART_BYTES);
    TEST_CHECK(own->count > 4 && own->count <= 16);
    line_check(own);
    line_edit(1000, TEXT_BYTES, "");
    (void)steps_until_right(own);
    line_check(own);
    line_close();
}

// A part is cut when there are three in it, and not with one letter less.
static void a_part_that_grows(void) {
    static char more[TEXT_BYTES + 1U];
    for (uint32_t missing = 0; missing < 2; missing += 1) {
        words_write();
        text[3000] = 0;
        bk_long_line *own = line_open(16);
        (void)steps_until_right(own);
        const uint32_t count = own->count;
        const uint32_t rest = own->text_bytes - own->texts[count - 1U];
        TEST_CHECK(rest < 2U * PART_BYTES);
        const uint32_t added = (3U * PART_BYTES) - missing - rest;
        memset(more, 'y', added);
        more[added] = 0;
        line_edit(own->text_bytes, 0, more);
        (void)steps_until_right(own);
        TEST_CHECK(own->count == (missing == 0 ? count + 2U : count));
        line_check(own);
        line_close();
    }
}

// Somebody looks at the end of a line that nobody read. Only what is there is read.
static void a_part_in_the_middle(void) {
    for (uint32_t at = 0; at < TEXT_BYTES; at += 3) memcpy(&text[at], "\xE5\xAD\x97", 3);
    text[TEXT_BYTES] = 0;
    bk_long_line *own = line_open(256);
    const bk_line_source source = source_open();
    const bk_long_goal goal = {.joined = 30000};
    const uint32_t part = bk_long_line_part(own, &source, &goal);
    TEST_CHECK(own->starts[part] <= 30000 && own->starts[part] > 30000U - (2U * PART_BYTES));
    TEST_CHECK(own->starts[part] % 3U == 0);
    TEST_CHECK((own->flags[part] & BK_LONG_PART_COUNTED) != 0);
    TEST_CHECK(own->exact == 0);
    const bk_line_walk walk = bk_long_line_walk(own, &source, part);
    TEST_CHECK(walk.wrapping.row_start == own->starts[part]);
    // A row past the end is the last one.
    const bk_long_goal last = {.row = UINT32_MAX, .is_row = true};
    TEST_CHECK(bk_long_line_part(own, &source, &last) == own->count - 1U);
    (void)steps_until_right(own);
    line_check(own);
    line_close();
}

static void lines_that_move(void) {
    words_write();
    bk_long_line *own = line_open(256);
    own->line = 10;
    bk_long_lines_change(&lines, &(bk_long_change){.line = 3, .lines_added = 4});
    TEST_CHECK(own->line == 14);
    bk_long_lines_change(&lines, &(bk_long_change){.line = 2, .lines_removed = 5});
    TEST_CHECK(own->line == 9);
    bk_long_lines_change(&lines, &(bk_long_change){.line = 10, .lines_removed = 5});
    TEST_CHECK(bk_long_lines_find(&lines, 9) == own);
    TEST_CHECK(bk_long_lines_find(&lines, 14) == NULL);
    // It is cut in two.
    bk_long_lines_change(&lines, &(bk_long_change){.line = 9, .lines_added = 1});
    TEST_CHECK(bk_long_lines_find(&lines, 9) == NULL);
    line_close();
}

static void ask_for_rows_of_an_edited_line(void) {
    words_write();
    bk_long_line *own = line_open(256);
    line_edit(10, 0, "x");
    const bk_line_source source = source_open();
    (void)bk_long_line_part(own, &source, &(bk_long_goal){.row = 0, .is_row = true});
}

// A line that comes back exact leaves before one that comes back as a guess.
static void which_one_leaves(void) {
    (void)memset(text, 'a', 8000);
    text[8000] = '\0';
    bk_long_line *guess = line_open(64);
    const bk_line_source source = source_open();
    bk_long_line *others[BK_LONG_LINES - 1U];
    for (uint32_t index = 0; index + 1U < BK_LONG_LINES; index += 1) {
        others[index] = bk_long_lines_oldest(&lines);
        TEST_CHECK(others[index] != guess);
        bk_long_lines_open(&lines, others[index], &source, index + 1U, 0);
    }
    TEST_CHECK(bk_long_lines_oldest(&lines) == guess);
    others[2]->text_bytes = 4096;
    TEST_CHECK(bk_long_lines_oldest(&lines) == others[2]);
    others[1]->text_bytes = 3000;
    TEST_CHECK(bk_long_lines_oldest(&lines) == others[1]);
    bk_long_line_clear(guess);
    TEST_CHECK(bk_long_lines_oldest(&lines) == guess);
    line_close();
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(ask_for_rows_of_an_edited_line, "!own->is_edited");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(an_edit_reads_only_what_is_close),
        TEST_CASE(a_hint_reads_only_what_is_close),
        TEST_CASE(without_words_it_goes_on_in_steps),
        TEST_CASE(a_tab_after_an_edit),
        TEST_CASE(a_line_that_grows),
        TEST_CASE(a_part_that_grows),
        TEST_CASE(a_part_in_the_middle),
        TEST_CASE(lines_that_move),
        TEST_CASE(which_one_leaves),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
