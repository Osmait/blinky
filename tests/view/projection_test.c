#include "view/projection.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "view/line_rows.h"
#include "view/line_walk.h"
#include "view/projection_model.h"
#include "view/spans.h"
#include "view/widths.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define ACTIONS 6000U
#define NARROW 16U
#define LONG_BYTES 100000U

static uint8_t actions[ACTIONS];
static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_projection[1U << 20U];
static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_widths[65536];
static app_memory memory;
static bk_widths letter_widths;
static bk_document *document;
static bk_projection projection;

static bk_line_rules rules_of(uint32_t letters) {
    return (bk_line_rules){
        .widths = {.narrow = NARROW, .wide = 2U * NARROW, .control = NARROW, .tab_size = 4},
        .row_width = (uint64_t)letters * NARROW};
}

static void projection_open(const char *text, uint32_t letters) {
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, text, 1U << 20U);
    bk_arena arena = bk_arena_open(memory_of_projection, sizeof(memory_of_projection));
    const bk_projection_limits limits = {
        .spans_max = 64, .zones_max = 4, .tall_max = 4, .hints_max = 4, .hint_text_max = 256};
    projection = bk_projection_create(&arena, &limits);
    const bk_line_rules rules = rules_of(letters);
    TEST_CHECK(bk_projection_attach(&projection, document, &rules) == BK_OK);
}

static void projection_close(void) {
    bk_projection_detach(&projection);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void random_steps_are_as_with_every_line(void) {
    for (uint32_t seed = 0; seed < 12; seed += 1) {
        test_random random = {.state = seed};
        for (uint32_t at = 0; at < ACTIONS; at += 1) {
            actions[at] = (uint8_t)(test_random_next(&random) >> 8U);
        }
        projection_model_run(actions, ACTIONS);
    }
}

// Only some of its rows are kept, so going far reads it again and stays right.
static void a_very_long_line(void) {
    static char text[LONG_BYTES + 1U];
    memset(text, 'x', LONG_BYTES);
    projection_open(text, 10);
    const uint32_t rows = LONG_BYTES / 10U;
    while (bk_projection_step(&projection)) {
    }
    TEST_CHECK(bk_projection_rows(&projection) == rows);
    const uint32_t asked[] = {
        rows - 1U, 0, 5000, BK_PROJECTION_ROWS, BK_PROJECTION_ROWS - 1U, BK_PROJECTION_ROWS};
    for (uint32_t index = 0; index < sizeof(asked) / sizeof(asked[0]); index += 1) {
        const bk_view_row row = bk_projection_row(&projection, asked[index]);
        TEST_CHECK(row.row_in_line == asked[index]);
        TEST_CHECK(row.bytes == 10);
        TEST_CHECK(row.is_last == (asked[index] == rows - 1U));
        const bk_view_place place = {.row = asked[index], .at = 3};
        TEST_CHECK(bk_projection_text_at(&projection, place).at == (asked[index] * 10U) + 3U);
        // Where two rows meet, each side is one of them.
        const bk_byte meet = {asked[index] * 10U};
        const bk_view_place right = bk_projection_place_of(&projection, meet, BK_AFFINITY_RIGHT);
        TEST_CHECK(right.row == asked[index] && right.at == 0);
        const bk_view_place left = bk_projection_place_of(&projection, meet, BK_AFFINITY_LEFT);
        TEST_CHECK(left.row == (asked[index] == 0 ? 0 : asked[index] - 1U));
        TEST_CHECK(left.at == (asked[index] == 0 ? 0U : 10U));
    }
    projection_close();
}

// Lines of so many bytes with their line break, and an empty one.
static void lines_write(char *text, uint32_t text_bytes, uint32_t line_bytes) {
    memset(text, 'x', text_bytes);
    for (uint32_t at = line_bytes; at < text_bytes; at += line_bytes) text[at - 1U] = '\n';
    text[text_bytes - 1U] = 0;
}

static void lines_are_measured_when_somebody_looks(void) {
    static char text[8001];
    lines_write(text, sizeof(text), 8);
    projection_open(text, 4);
    // Nobody measured them, so each one is as one row.
    TEST_CHECK(bk_projection_rows(&projection) == 1001);
    const bk_view_place place = bk_projection_place_of(
        &projection, (bk_byte){4000}, BK_AFFINITY_NONE);
    TEST_CHECK(place.row >= 500);
    TEST_CHECK(bk_projection_rows(&projection) > 1001);
    while (bk_projection_step(&projection)) {
    }
    TEST_CHECK(bk_projection_rows(&projection) == 2001);
    // Another width forgets them, and what was known is the best guess.
    const bk_line_rules wide = rules_of(40);
    bk_projection_rules_set(&projection, &wide);
    TEST_CHECK(bk_projection_rows(&projection) == 2001);
    while (bk_projection_step(&projection)) {
    }
    TEST_CHECK(bk_projection_rows(&projection) == 1001);
    projection_close();
}

// What the spans had to forget is measured again only around where somebody looks.
static void what_was_joined_is_measured_again(void) {
    static char text[240001];
    lines_write(text, sizeof(text), 6);
    // One of each three lines has two rows.
    for (uint32_t at = 0; at + 12U < sizeof(text); at += 18) text[at + 5U] = 'x';
    projection_open(text, 6);
    while (bk_projection_step(&projection)) {
    }
    TEST_CHECK(projection.spans.sweep_count > 0);
    const uint32_t rows = bk_projection_rows(&projection);
    const uint32_t lines = bk_spans_total(&projection.spans).lines;
    uint32_t joined = 0;
    while (joined < lines) {
        const bk_span span = bk_spans_at_line(&projection.spans, joined);
        if (span.kind == BK_SPAN_TOTAL && span.lines > BK_SPAN_MIXED_LINES_MAX) break;
        joined += span.lines;
    }
    TEST_CHECK(joined < lines);
    const uint32_t first = bk_spans_at_line(&projection.spans, joined).row;
    TEST_CHECK(bk_projection_row(&projection, first).line == joined);
    TEST_CHECK(bk_spans_at_line(&projection.spans, joined).lines <= BK_SPAN_MIXED_LINES_MAX);
    while (bk_projection_step(&projection)) {
    }
    TEST_CHECK(bk_projection_rows(&projection) == rows);
    projection_close();
}

static void a_hidden_line_goes_to_the_end_of_the_one_before(void) {
    projection_open("one\ntwo\nthree\nfour", 0);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){1}, 2) == BK_OK);
    TEST_CHECK(bk_projection_rows(&projection) == 2);
    const bk_view_place place = bk_projection_place_of(&projection, (bk_byte){9}, BK_AFFINITY_NONE);
    TEST_CHECK(place.row == 0 && place.at == 3);
    TEST_CHECK(bk_projection_row(&projection, 1).line == 3);
    // One line is always seen.
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){0}, 4) == BK_INVALID);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){0}, 1) == BK_OK);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){3}, 1) == BK_INVALID);
    TEST_CHECK(bk_projection_rows(&projection) == 1);
    // Before every line that is seen there is no row, so it is the start of the first one.
    const bk_view_place start = bk_projection_place_of(&projection, (bk_byte){2}, BK_AFFINITY_NONE);
    TEST_CHECK(start.row == 0 && start.at == 0);
    TEST_CHECK(bk_projection_show(&projection, (bk_line){0}, 4) == BK_OK);
    TEST_CHECK(bk_projection_rows(&projection) == 4);
    projection_close();
}

static void the_lines_that_are_left_are_seen(void) {
    projection_open("one\ntwo\nthree\nfour", 0);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){0}, 3) == BK_OK);
    TEST_CHECK(bk_projection_rows(&projection) == 1);
    // The only one that is seen goes away.
    app_edit(document, 2, 18, "");
    TEST_CHECK(bk_projection_is_seen(&projection, (bk_line){0}));
    TEST_CHECK(bk_projection_rows(&projection) == 1);
    projection_close();
}

static bk_letter_width letter_of(const char *text, uint32_t width) {
    bk_letter_width letter = {.width = width, .bytes = (uint8_t)strlen(text)};
    memcpy(letter.text, text, letter.bytes);
    return letter;
}

static void fonts_open(const char *text, uint32_t row_width, uint32_t letters_max) {
    projection_open(text, 0);
    bk_arena arena = bk_arena_open(memory_of_widths, sizeof(memory_of_widths));
    letter_widths = bk_widths_create(&arena, letters_max);
    bk_line_rules rules = rules_of(0);
    rules.row_width = row_width;
    rules.letter_widths = &letter_widths;
    bk_projection_rules_set(&projection, &rules);
}

static uint32_t rows_all(void) {
    while (bk_projection_step(&projection)) TEST_CHECK(!bk_projection_is_rough(&projection));
    TEST_CHECK(!bk_projection_is_rough(&projection));
    return bk_projection_rows(&projection);
}

static void widths_come_from_the_app(void) {
    fonts_open("aaaa\nbbbb\naaaa\nbbbb", 100, 4);
    // It stops at the first lines, and says all that is missing in them.
    (void)bk_projection_step(&projection);
    TEST_CHECK(bk_projection_is_rough(&projection));
    TEST_CHECK(letter_widths.missing_count == 2);
    const bk_letter_width letters[] = {letter_of("a", 25), letter_of("b", 50)};
    TEST_CHECK(bk_projection_widths_set(&projection, letters, 2) == BK_OK);
    TEST_CHECK(rows_all() == 6);
    // Another width for one that had it.
    const bk_letter_width others[] = {letter_of("a", 26), letter_of("b", 50)};
    const uint64_t version = projection.version;
    TEST_CHECK(bk_projection_widths_set(&projection, others, 2) == BK_OK);
    TEST_CHECK(projection.version != version);
    TEST_CHECK(rows_all() == 8);
    // Only the line of the text that is there now is measured again.
    app_edit(document, 5, 9, "\xC3\xB1");
    (void)bk_projection_line_rows(&projection, (bk_line){1});
    TEST_CHECK(bk_projection_is_rough(&projection));
    app_edit(document, 5, 7, "a");
    TEST_CHECK(!bk_projection_is_rough(&projection));
    TEST_CHECK(rows_all() == 7);
    // With other rules nothing that was measured counts.
    app_edit(document, 0, 1, "\xC3\xB1");
    (void)bk_projection_line_rows(&projection, (bk_line){0});
    TEST_CHECK(bk_projection_is_rough(&projection));
    const bk_line_rules rules = rules_of(1);
    bk_projection_rules_set(&projection, &rules);
    TEST_CHECK(!bk_projection_is_rough(&projection));
    TEST_CHECK(rows_all() == 13);
    projection_close();
}

static void a_width_that_cannot_be(void) {
    fonts_open("ab", 100, 2);
    bk_letter_width letters[] = {letter_of("a", 100), letter_of("bb", 1), letter_of("b", 1)};
    TEST_CHECK(bk_projection_widths_set(&projection, letters, 3) == BK_INVALID);
    letters[1] = letter_of("c", 1);
    letters[1].font = BK_FONTS;
    TEST_CHECK(bk_projection_widths_set(&projection, letters, 3) == BK_INVALID);
    letters[1].font = BK_FONT_BOLD;
    // The last one has no room, so it is as wide as without fonts, and nobody asks for it.
    TEST_CHECK(bk_projection_widths_set(&projection, letters, 3) == BK_LIMIT_REACHED);
    TEST_CHECK(rows_all() == 2);
    TEST_CHECK(letter_widths.left_out > 0);
    projection_close();
}

// From the first to the last there are too many lines to go over them.
static void rough_lines_far(uint32_t first, uint32_t second) {
    static char text[60001];
    lines_write(text, sizeof(text), 6);
    text[0] = 'a';
    text[59990] = 'b';
    fonts_open(text, 100, 8);
    const bk_letter_width x = letter_of("x", 10);
    TEST_CHECK(bk_projection_widths_set(&projection, &x, 1) == BK_OK);
    (void)bk_projection_place_of(&projection, (bk_byte){first}, BK_AFFINITY_NONE);
    (void)bk_projection_place_of(&projection, (bk_byte){second}, BK_AFFINITY_NONE);
    TEST_CHECK(letter_widths.missing_count == 2);
    const bk_letter_width letters[] = {letter_of("a", 90), letter_of("b", 90)};
    TEST_CHECK(bk_projection_widths_set(&projection, letters, 2) == BK_OK);
    TEST_CHECK(rows_all() == 10004);
    projection_close();
}

static void rough_lines_that_are_far(void) {
    rough_lines_far(0, 59990);
    rough_lines_far(59990, 0);
}

static void ask_for_a_row_that_is_not_there(void) {
    projection_open("one", 0);
    (void)bk_projection_row(&projection, 1);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(ask_for_a_row_that_is_not_there, "row < bk_projection_rows(projection)");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_steps_are_as_with_every_line),
        TEST_CASE(a_very_long_line),
        TEST_CASE(lines_are_measured_when_somebody_looks),
        TEST_CASE(what_was_joined_is_measured_again),
        TEST_CASE(a_hidden_line_goes_to_the_end_of_the_one_before),
        TEST_CASE(the_lines_that_are_left_are_seen),
        TEST_CASE(widths_come_from_the_app),
        TEST_CASE(a_width_that_cannot_be),
        TEST_CASE(rough_lines_that_are_far),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
