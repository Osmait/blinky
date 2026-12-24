#include "edit/rows.h"
#include "view/escapes.h"
#include "view/projection.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/marks.h"
#include "text/reader.h"
#include "text/room.h"
#include "view/heights.h"
#include "view/hints.h"
#include "view/line_walk.h"
#include "view/long_lines.h"
#include "view/projection_model.h"
#include "view/spans.h"
#include "view/vertical.h"
#include "view/widths.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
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

// The random sessions are most of the time of this program, so CMake runs it in parts, each with
// some seeds.
static void part_read(uint32_t *part, uint32_t *parts) {
    *part = 0;
    *parts = 1;
    const char *asked = getenv("BLINKY_TEST_PART");
    if (asked == NULL) return;
    TEST_CHECK(asked[0] >= '0' && asked[0] < asked[2]);
    TEST_CHECK(asked[1] == '/' && asked[2] <= '9' && asked[3] == 0);
    *part = (uint32_t)(asked[0] - '0');
    *parts = (uint32_t)(asked[2] - '0');
}

static void session_run(uint32_t seed, bool has_commands, uint32_t count) {
    TEST_CHECK(count <= ACTIONS);
    test_random random = {.state = seed};
    for (uint32_t at = 0; at < count; at += 1) {
        actions[at] = (uint8_t)(test_random_next(&random) >> 8U);
    }
    // In each six of them there are all the kinds of long lines.
    actions[0] = 0;
    if (has_commands) actions[0] = seed % 12U < 6 ? 6 : 12; // Without heights, or with them.
    actions[1] = (uint8_t)(seed % 6U);
    projection_model_run(actions, count, NULL);
}

static void random_steps_are_as_with_every_line(void) {
    uint32_t part = 0;
    uint32_t parts = 0;
    part_read(&part, &parts);
    for (uint32_t seed = part; seed < 36U; seed += parts) {
        session_run(seed, false, ACTIONS);
    }
}

static void random_commands_are_as_with_every_line(void) {
    uint32_t part = 0;
    uint32_t parts = 0;
    part_read(&part, &parts);
    for (uint32_t seed = part; seed < 48; seed += parts) session_run(seed, true, ACTIONS / 4U);
}

// Lines of so many bytes with their line break, and an empty one.
static void lines_write(char *text, uint32_t text_bytes, uint32_t line_bytes) {
    memset(text, 'x', text_bytes);
    for (uint32_t at = line_bytes; at < text_bytes; at += line_bytes) text[at - 1U] = '\n';
    text[text_bytes - 1U] = 0;
}

// The second row of the last line, found from the row that has it.
static void last_line_check(void) {
    const bk_byte byte = {713};
    const bk_view_place place = bk_projection_place_of(&projection, byte, BK_AFFINITY_NONE);
    const bk_view_row row = bk_projection_row(&projection, place.row);
    TEST_CHECK(row.line == 4);
    TEST_CHECK(row.row_in_line == 1);
    TEST_CHECK(bk_projection_text_at(&projection, place).at == byte.at);
}

// What was found for a row is kept, and has to be forgotten when the lines before it change.
static void a_change_before_what_was_found(void) {
    static char text[1024];
    memset(text, 'x', sizeof(text) - 1U);
    // Of 40 rows, 1, 30, 1 and 2, so the first two share a span, and the others another one.
    static const uint32_t ends[] = {399, 401, 700, 702};
    for (uint32_t at = 0; at < 4; at += 1) text[ends[at]] = '\n';
    text[720] = 0;
    projection_open(text, 10);
    bk_vertical_row_height_set(&projection, 20);
    while (bk_projection_step(&projection)) continue;
    TEST_CHECK(bk_projection_row(&projection, 72).line == 4);
    // A zone takes its line out of the span, and the rows of both are a guess.
    bk_mark zone;
    const bk_zone_options options = {.place = 400, .height = 10};
    TEST_CHECK(bk_vertical_zone_add(&projection, &options, &zone) == BK_OK);
    last_line_check();
    projection_close();

    // The first line was not measured, and a height of its own measures it.
    projection_open(text, 10);
    bk_vertical_row_height_set(&projection, 20);
    (void)bk_projection_place_of(&projection, (bk_byte){402}, BK_AFFINITY_NONE);
    last_line_check();
    bk_mark tall;
    const bk_mark_range range = {.start = 0, .end = 5};
    TEST_CHECK(bk_vertical_tall_add(&projection, range, BK_ROW_PARTS * 2U, &tall) == BK_OK);
    last_line_check();
    projection_close();
}

// A document with long lines, in parts of 256 bytes, whose rows are a guess until steps count them.
static void long_open(const char *text, uint32_t letters) {
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, text, 1U << 20U);
    bk_arena arena = bk_arena_open(memory_of_projection, sizeof(memory_of_projection));
    const bk_projection_limits limits = {.spans_max = 64,
        .zones_max = 4,
        .tall_max = 4,
        .hints_max = 4,
        .hint_text_max = 256,
        .long_lines = {.parts_max = 64,
            .part_bytes = 256,
            .line_bytes = 1000,
            .exact_bytes = 2000,
            .step_rows = 32}};
    projection = bk_projection_create(&arena, &limits);
    const bk_line_rules rules = rules_of(letters);
    TEST_CHECK(bk_projection_attach(&projection, document, &rules) == BK_OK);
}

// Two of them are looked at in turns, with more others than the ones that are known together.
static void many_long_lines(void) {
    static char text[LONG_BYTES + 1U];
    const uint32_t line_bytes = LONG_BYTES / 10U;
    lines_write(text, sizeof(text), line_bytes);
    long_open(text, 7);
    for (uint32_t turn = 0; turn < 40; turn += 1) {
        const uint32_t byte = ((turn * 7U) % 10U * line_bytes) + (turn * 211U);
        const bk_view_place place = bk_projection_place_of(
            &projection, (bk_byte){byte}, BK_AFFINITY_NONE);
        TEST_CHECK(bk_projection_text_at(&projection, place).at == byte);
        // An edit in it, and then somebody looks at another one before it is right.
        if (turn % 3U == 0) app_edit(document, byte, byte, "word ");
        if (turn % 3U == 0) app_edit(document, byte, byte + 5U, "");
        (void)bk_projection_step(&projection);
    }
    while (bk_projection_step(&projection)) continue;
    // After the last line break there is one more line, which is empty.
    const uint32_t rows = (10U * ((line_bytes - 1U + 6U) / 7U)) + 1U;
    TEST_CHECK(bk_projection_rows(&projection) == rows);
    projection_close();
}

// With another width, looking for the zone of a line counts some of its rows, and then there are
// less of them than when somebody asked for a height.
static void a_zone_in_a_line_that_gets_shorter(void) {
    static char text[2501];
    memset(text, 'x', sizeof(text) - 1U);
    long_open(text, 5);
    bk_vertical_row_height_set(&projection, 10);
    bk_mark zone;
    const bk_zone_options options = {.place = 700, .height = 15};
    TEST_CHECK(bk_vertical_zone_add(&projection, &options, &zone) == BK_OK);
    const bk_line_rules narrow = rules_of(5);
    const bk_line_rules wide = rules_of(20);
    for (uint32_t row = 0; row < 500; row += 25) {
        bk_projection_rules_set(&projection, &narrow);
        while (bk_projection_step(&projection)) continue;
        TEST_CHECK(bk_projection_rows(&projection) == 500);
        bk_projection_rules_set(&projection, &wide);
        const bk_vertical_spot spot = bk_vertical_at(&projection, row * 10ULL);
        TEST_CHECK(spot.row < bk_projection_rows(&projection));
        if (spot.zone != BK_NO_ZONE) continue;
        const bk_box box = bk_vertical_row(&projection, spot.row);
        TEST_CHECK(box.top == spot.box.top && box.height == spot.box.height);
    }
    projection_close();
}

// Over what is there, without a zero after it.
static void letter_put(char *place, const char *letter) {
    for (uint32_t at = 0; letter[at] != 0; at += 1) place[at] = letter[at];
}

// The last part of a line was looked at when it was a guess, and the zone is in the part before.
// Looking for the zone counts that part, which leaves the last one for later with as many rows as
// it had. So the row at the end is asked for again, though the line has the same rows.
static void a_zone_that_counts_the_part_before(void) {
    static char text[2136];
    memset(text, 'x', sizeof(text) - 1U);
    letter_put(&text[105], "\xE4\xBD\xA0");
    letter_put(&text[1621], "\xE4\xBD\xA0");
    text[2081] = '\t';
    for (uint32_t steps = 0; steps < 9; steps += 1) {
        long_open(text, 3);
        bk_vertical_row_height_set(&projection, 10);
        bk_mark zone;
        const bk_zone_options options = {.place = 1553, .height = 15};
        TEST_CHECK(bk_vertical_zone_add(&projection, &options, &zone) == BK_OK);
        (void)bk_projection_place_of(&projection, (bk_byte){2101}, BK_AFFINITY_NONE);
        for (uint32_t step = 0; step < steps; step += 1) (void)bk_projection_step(&projection);
        const bk_vertical_spot spot = bk_vertical_at(&projection, 1U << 20U);
        TEST_CHECK(spot.zone == BK_NO_ZONE && spot.row < bk_projection_rows(&projection));
        const bk_box box = bk_vertical_row(&projection, spot.row);
        TEST_CHECK(box.top == spot.box.top && box.height == spot.box.height);
        projection_close();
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

static bk_projection other;

// What is known of a long line, and the rows of it that are loaded.
static void long_line_compare(void) {
    const bk_long_line *left = &projection.long_lines.lines[0];
    const bk_long_line *right = &other.long_lines.lines[0];
    TEST_CHECK(left->count == right->count);
    TEST_CHECK(left->rows == right->rows);
    TEST_CHECK(left->exact == right->exact);
    for (uint32_t part = 0; part < left->count; part += 1) {
        TEST_CHECK(left->starts[part] == right->starts[part]);
        TEST_CHECK(left->rows_of[part] == right->rows_of[part]);
        TEST_CHECK(left->flags[part] == right->flags[part]);
    }
    TEST_CHECK(bk_projection_rows(&projection) == bk_projection_rows(&other));
    TEST_CHECK(projection.measures == other.measures);
    TEST_CHECK(projection.line.first == other.line.first);
    TEST_CHECK(projection.line.rows.rows_count == other.line.rows.rows_count);
}

// Who looks for a place does not load the first row if it is of no use. It is as if it did.
static void the_first_row_is_left_out(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_other[1U << 20U];
    static char text[LONG_BYTES + 1U];
    test_random random = {.state = 5};
    for (uint32_t at = 0; at < LONG_BYTES; at += 1) {
        text[at] = test_random_next(&random) % 6U == 0 ? ' ' : 'x';
    }
    memory = (app_memory){.allocations = 0};
    document = app_document(&memory, text, 1U << 20U);
    const bk_projection_limits limits = {.spans_max = 64,
        .zones_max = 4,
        .tall_max = 4,
        .hints_max = 4,
        .hint_text_max = 256,
        .long_lines = {.parts_max = 256,
            .part_bytes = 512,
            .line_bytes = 1000,
            .exact_bytes = 2000,
            .step_rows = 32}};
    bk_arena arena = bk_arena_open(memory_of_projection, sizeof(memory_of_projection));
    projection = bk_projection_create(&arena, &limits);
    arena = bk_arena_open(memory_of_other, sizeof(memory_of_other));
    other = bk_projection_create(&arena, &limits);
    const bk_line_rules rules = rules_of(20);
    TEST_CHECK(bk_projection_attach(&projection, document, &rules) == BK_OK);
    TEST_CHECK(bk_projection_attach(&other, document, &rules) == BK_OK);
    for (uint32_t turn = 0; turn < 60; turn += 1) {
        // Often where the rows that go with the first one end.
        const uint32_t near = turn % 3U == 0 ? LONG_BYTES : 4000U;
        const bk_byte byte = {test_random_next(&random) % near};
        const bk_affinity affinity = (bk_affinity)(turn % 5U % 4U);
        app_edit(document, byte.at, byte.at + (turn % 3U), turn % 2U == 0 ? "x" : "wo d");
        (void)bk_projection_place_of(&other, (bk_byte){0}, BK_AFFINITY_NONE);
        const bk_view_place expected = bk_projection_place_of(&other, byte, affinity);
        const bk_view_place found = bk_projection_place_of(&projection, byte, affinity);
        TEST_CHECK(found.row == expected.row);
        TEST_CHECK(found.at == expected.at);
        long_line_compare();
        if (turn % 7U != 0) continue;
        TEST_CHECK(bk_projection_step(&projection) == bk_projection_step(&other));
    }
    bk_projection_detach(&other);
    projection_close();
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
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){1}, 2, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_projection_rows(&projection) == 2);
    const bk_view_place place = bk_projection_place_of(&projection, (bk_byte){9}, BK_AFFINITY_NONE);
    TEST_CHECK(place.row == 0 && place.at == 3);
    TEST_CHECK(bk_projection_row(&projection, 1).line == 3);
    // One line is always seen.
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){0}, 4, BK_HIDDEN_BY_APP) == BK_INVALID);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){0}, 1, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){3}, 1, BK_HIDDEN_BY_APP) == BK_INVALID);
    TEST_CHECK(bk_projection_rows(&projection) == 1);
    // Before every line that is seen there is no row, so it is the start of the first one.
    const bk_view_place start = bk_projection_place_of(&projection, (bk_byte){2}, BK_AFFINITY_NONE);
    TEST_CHECK(start.row == 0 && start.at == 0);
    TEST_CHECK(bk_projection_show(&projection, (bk_line){0}, 4, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_projection_rows(&projection) == 4);
    projection_close();
}

static void the_lines_that_are_left_are_seen(void) {
    projection_open("one\ntwo\nthree\nfour", 0);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){0}, 3, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_projection_rows(&projection) == 1);
    // The only one that is seen goes away.
    app_edit(document, 2, 18, "");
    TEST_CHECK(bk_projection_is_seen(&projection, (bk_line){0}));
    TEST_CHECK(bk_projection_rows(&projection) == 1);
    projection_close();
}

typedef struct hidden_edit {
    uint32_t start;
    uint32_t end;
    const char *text; // NULL to undo.
} hidden_edit;

typedef struct hidden_case {
    const char *name; // Of the test of `viewModelImpl.test.ts`.
    const char *text;
    uint32_t hidden[5][2]; // The first line, and how many.
    hidden_edit edits[3];
    uint32_t hidden_count;
    uint32_t edits_count;
    uint32_t rows; // Before the edits, and after them. Zero if Monaco only wants some.
    uint32_t rows_after;
} hidden_case;

#define FOOBAR "    foobar: function() {\n        this.foobar();\n    },\n"

static const hidden_case hidden_cases[] = {
    {"issue #40926", "foo = {\n" FOOBAR FOOBAR FOOBAR "}", {{2, 1}, {5, 1}, {8, 1}},
        {{172, 172, "\n    "}, {117, 117, "\n    "}, {62, 62, "\n    "}}, 3, 3, 8, 11},
    {"issue #21073", "", {{0}}, {{0, 0, "0\n1\n2\n3\n4\n5\n6\n7\n8\n9"}}, 0, 1, 1, 10},
    {"issue #44805: a newer model", "", {{0}},
        {{0, 0, "\ninsert1\ninsert2\ninsert3"}, {0, 0, NULL}}, 0, 2, 1, 1},
    {"replacing the only visible line", "line1\nline2\nline3", {{0, 1}, {2, 1}},
        {{6, 11, "new content"}}, 2, 1, 1, 0},
    {"the only visible line is the last one", "line1\nline2\nline3", {{0, 2}}, {{11, 17, ""}}, 1, 1,
        1, 0},
    {"the only visible line is in the middle", "line1\nline2\nline3\nline4\nline5",
        {{0, 2}, {3, 2}}, {{11, 18, ""}}, 2, 1, 1, 0},
    {"between two hidden areas", "line1\nline2\nline3\nline4\nline5\nline6\nline7\nline8",
        {{0, 5}, {6, 2}}, {{30, 46, ""}}, 2, 1, 1, 0},
    {"multiple visible lines", "hidden1\nhidden2\nvisible1\nvisible2\nhidden3\nhidden4",
        {{0, 2}, {4, 2}}, {{15, 34, ""}}, 2, 1, 2, 0},
    {"hidden areas from multiple sources", "0\n1\n2\n3\n4\n5\n6\n7\n8\n9",
        {{0, 8}, {1, 2}, {4, 2}, {7, 2}}, {{0}}, 4, 0, 1, 1},
    {"tab size change", "line1\nline2\nline3", {{0, 2}},
        {{6, 6, "x\n"}, {8, 8, "y\n"}, {10, 21, ""}}, 1, 3, 1, 0},
    {"issue #3662", "int main() {\n\tprintf(\"Hello\");\n}\nint main() {\n\tprintf(\"Hello\");\n}",
        {{0, 3}, {4, 2}}, {{0}}, 2, 0, 1, 1},
};

// Every place of the text is in some row, and every place of a row is in a line that is seen.
static void rows_check(void) {
    const uint32_t rows = bk_projection_rows(&projection);
    TEST_CHECK(rows > 0);
    const bk_reader reader = bk_document_reader(document);
    const uint32_t bytes = bk_reader_end(&reader).of[BK_SUM_BYTES];
    for (uint32_t byte = 0; byte <= bytes; byte += 1) {
        const bk_view_place place = bk_projection_place_of(
            &projection, (bk_byte){byte}, BK_AFFINITY_NONE);
        TEST_CHECK(place.row < rows);
        const bk_view_row row = bk_projection_row(&projection, place.row);
        TEST_CHECK(place.at <= row.bytes);
        TEST_CHECK(bk_projection_is_seen(&projection, (bk_line){row.line}));
    }
    for (uint32_t index = 0; index < rows; index += 1) {
        const bk_view_row row = bk_projection_row(&projection, index);
        for (uint32_t at = 0; at <= row.bytes; at += 1) {
            const bk_view_place place = {.row = index, .at = at};
            const bk_byte byte = bk_projection_text_at(&projection, place);
            const bk_view_place back = bk_projection_place_of(&projection, byte, BK_AFFINITY_NONE);
            TEST_CHECK(back.row == index && back.at == at);
        }
    }
}

static void hidden_lines_as_in_monaco(void) {
    for (uint32_t index = 0; index < sizeof(hidden_cases) / sizeof(hidden_cases[0]); index += 1) {
        const hidden_case *one = &hidden_cases[index];
        projection_open(one->text, 0);
        for (uint32_t area = 0; area < one->hidden_count; area += 1) {
            const uint32_t *lines = one->hidden[area];
            TEST_CHECK(bk_projection_hide(
                           &projection, (bk_line){lines[0]}, lines[1], BK_HIDDEN_BY_APP) == BK_OK);
        }
        TEST_CHECK(bk_projection_rows(&projection) == one->rows);
        for (uint32_t edit = 0; edit < one->edits_count; edit += 1) {
            const hidden_edit *change = &one->edits[edit];
            bk_answer answer;
            if (change->text != NULL) {
                app_edit(document, change->start, change->end, change->text);
            } else {
                TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
            }
            rows_check();
        }
        const uint32_t rows = bk_projection_rows(&projection);
        TEST_CHECK(one->rows_after == 0 || rows == one->rows_after);
        bk_line_rules rules = rules_of(0);
        rules.widths.tab_size = 8;
        bk_projection_rules_set(&projection, &rules);
        TEST_CHECK(bk_projection_rows(&projection) == rows);
        rows_check();
        projection_close();
    }
}

// `normalizePosition with multiple touching injected text`: "just so", "bar", "bz", "me text".
static void a_cursor_between_two_hints(void) {
    projection_open("just some text", 0);
    static const char *const texts[] = {"bar", "bz"};
    for (uint32_t index = 0; index < 2; index += 1) {
        const bk_hint_options hint = {.mark = {.range = {.start = 7, .end = 7}},
            .text = (const uint8_t *)texts[index],
            .text_bytes = (uint32_t)strlen(texts[index])};
        bk_mark added;
        TEST_CHECK(bk_projection_hint_add(&projection, &hint, &added) == BK_OK);
    }
    static const uint32_t places[] = {7, 8, 10, 11, 12};
    static const uint32_t stops[] = {7, 7, 10, 10, 12};
    for (uint32_t index = 0; index < 5; index += 1) {
        const bk_view_place place = {.row = 0, .at = places[index]};
        TEST_CHECK(bk_projection_stop(&projection, place, BK_AFFINITY_NONE).at == stops[index]);
        TEST_CHECK(bk_projection_stop(&projection, place, BK_AFFINITY_LEFT).at == 7);
        TEST_CHECK(bk_projection_stop(&projection, place, BK_AFFINITY_RIGHT).at == 12);
    }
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

// Measures all of it, with every letter as wide as another one.
static void even_measure(void) {
    while (bk_projection_step(&projection)) {
        const bk_letter_width *missing = bk_widths_missing(&letter_widths, NULL);
        if (missing == NULL) continue;
        bk_letter_width letter = *missing;
        letter.width = NARROW;
        TEST_CHECK(bk_projection_widths_set(&projection, &letter, 1) == BK_OK);
    }
}

// A row starts with a letter that has accents enough for four parts. The walk of its part has read
// all of it, so an edit in the middle of the letter is a change of that part.
static void a_letter_longer_than_a_part(void) {
    static char text[3001];
    memset(text, 'x', sizeof(text) - 1U);
    for (uint32_t at = 802; at < 2002; at += 2) letter_put(&text[at], "\xCC\x81");
    for (uint32_t steps = 0; steps < 8; steps += 1) {
        long_open(text, 9);
        bk_arena arena = bk_arena_open(memory_of_widths, sizeof(memory_of_widths));
        letter_widths = bk_widths_create(&arena, 8);
        bk_line_rules rules = rules_of(9);
        rules.letter_widths = &letter_widths;
        bk_projection_rules_set(&projection, &rules);
        even_measure();
        bk_projection_rules_set(&projection, &rules);
        for (uint32_t step = 0; step < steps; step += 1) (void)bk_projection_step(&projection);
        app_edit(document, 1402, 1404, "yz");
        even_measure();
        const uint32_t rows = bk_projection_rows(&projection);
        const uint32_t start = bk_projection_row(&projection, rows - 2U).joined;
        bk_projection_rules_set(&projection, &rules);
        TEST_CHECK(rows_all() == rows);
        TEST_CHECK(bk_projection_row(&projection, rows - 2U).joined == start);
        projection_close();
    }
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

// Every place of every row goes to a byte of the text with its side, and back.
static void a_side_is_kept_with_its_place(void) {
    projection_open("aaaa bbbb cccc", 5);
    const bk_hint_options hint = {
        .mark = {.range = {.start = 7, .end = 7}}, .text = (const uint8_t *)"int", .text_bytes = 3};
    bk_mark added;
    TEST_CHECK(bk_projection_hint_add(&projection, &hint, &added) == BK_OK);
    TEST_CHECK(bk_projection_row(&projection, 0).bytes == 5);
    // Now that its line is measured.
    const uint32_t rows = bk_projection_rows(&projection);
    uint32_t sides = 0;
    for (uint32_t index = 0; index < bk_projection_rows(&projection); index += 1) {
        const bk_view_row row = bk_projection_row(&projection, index);
        for (uint32_t at = 0; at <= row.bytes; at += 1) {
            const bk_view_place place = {.row = index, .at = at};
            const bk_byte byte = bk_projection_text_at(&projection, place);
            const uint32_t aside = bk_projection_aside(&projection, place);
            const bk_view_place back = bk_projection_place_aside(&projection, byte, aside);
            TEST_CHECK(back.row == index && back.at == at);
            const bk_view_place usual = bk_projection_place_of(&projection, byte, BK_AFFINITY_NONE);
            TEST_CHECK((aside == 0) == (usual.row == index && usual.at == at));
            sides += aside == 0 ? 0U : 1U;
        }
    }
    TEST_CHECK(rows >= 3 && sides >= 5);
    // Without the hint, its sides are of no use.
    bk_projection_hint_remove(&projection, added);
    const bk_view_place usual = bk_projection_place_of(&projection, (bk_byte){7}, BK_AFFINITY_NONE);
    for (uint32_t aside = 2; aside < 40; aside += 1) {
        const bk_view_place place = bk_projection_place_aside(&projection, (bk_byte){7}, aside);
        TEST_CHECK(place.row == usual.row && place.at == usual.at);
    }
    projection_close();
}

static void the_closest_line_that_is_seen(void) {
    projection_open("0\n1\n2\n3\n4", 0);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){0}, 2, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){3}, 1, BK_HIDDEN_BY_APP) == BK_OK);
    static const uint32_t down[] = {2, 2, 2, 4, 4};
    static const uint32_t up[] = {UINT32_MAX, UINT32_MAX, 2, 2, 4};
    for (uint32_t line = 0; line < 5; line += 1) {
        TEST_CHECK(bk_projection_line_seen(&projection, line, false) == down[line]);
        TEST_CHECK(bk_projection_line_seen(&projection, line, true) == up[line]);
    }
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){4}, 1, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_projection_line_seen(&projection, 3, false) == UINT32_MAX);
    projection_close();
}

// It measures a few KiB at a time, so some more than the lines around, but not the whole text.
static void only_the_lines_around_are_measured(void) {
    static char text[80001];
    lines_write(text, sizeof(text), 8);
    projection_open(text, 4);
    TEST_CHECK(bk_projection_rows(&projection) == 10001);
    const uint64_t measures = projection.measures;
    bk_projection_measure(&projection, (bk_line){5000}, 3);
    TEST_CHECK(projection.measures > measures);
    const uint32_t rows = bk_projection_rows(&projection);
    TEST_CHECK(rows >= 10001 + 7);
    TEST_CHECK(rows <= 10001 + 2048);
    // What is around is known now, so asking again measures nothing.
    const uint64_t again = projection.measures;
    bk_projection_measure(&projection, (bk_line){5000}, 3);
    TEST_CHECK(projection.measures == again);
    for (uint32_t line = 4997; line <= 5003; line += 1) {
        TEST_CHECK(bk_projection_line_rows(&projection, (bk_line){line}) == 2);
    }
    TEST_CHECK(projection.measures == again);
    bk_projection_measure(&projection, (bk_line){0}, UINT32_MAX);
    TEST_CHECK(bk_projection_rows(&projection) == 20001);
    projection_close();
}

// The lines around are the ones that are seen: a fold in between does not count.
static void hidden_lines_are_not_around(void) {
    static char text[80001];
    lines_write(text, sizeof(text), 8);
    projection_open(text, 4);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){2000}, 3000, BK_HIDDEN_BY_APP) == BK_OK);
    TEST_CHECK(bk_projection_hide(&projection, (bk_line){5001}, 3000, BK_HIDDEN_BY_APP) == BK_OK);
    bk_projection_measure(&projection, (bk_line){5000}, 3);
    const uint64_t measures = projection.measures;
    static const uint32_t around[] = {1997, 1998, 1999, 5000, 8001, 8002, 8003};
    for (uint32_t at = 0; at < 7; at += 1) {
        const bk_byte start = {around[at] * 8U};
        const bk_view_place place = bk_projection_place_of(&projection, start, BK_AFFINITY_NONE);
        TEST_CHECK(bk_projection_row(&projection, place.row).line == around[at]);
    }
    TEST_CHECK(projection.measures == measures);
    projection_close();
}

static void ask_for_a_row_that_is_not_there(void) {
    projection_open("one", 0);
    (void)bk_projection_row(&projection, 1);
}

// Where to cut after a `\n` that is written says nothing if no line wraps, so nobody reads them for
// it (#187).
static void nobody_looks_for_escapes_without_wrapping(void) {
    // Of a short line nothing is kept.
    static char text[5001];
    memset(text, 'a', sizeof(text) - 1U);
    static const char start[] = {'"', 'o', 'n', 'e', '\\', 'n', '"'};
    memcpy(text, start, sizeof(start));
    projection_open(text, 100);
    bk_line_rules rules = projection.rules;
    rules.is_cutting_escaped = true;
    rules.row_width = 0;
    bk_projection_rules_set(&projection, &rules);
    TEST_CHECK(bk_projection_row(&projection, 0).is_last);
    TEST_CHECK(!bk_escapes_has_line(&projection.escapes, 0));
    // When they wrap, the answer is the one of the line.
    rules.row_width = 1000;
    bk_projection_rules_set(&projection, &rules);
    TEST_CHECK(bk_projection_row(&projection, 0).bytes == 6);
    TEST_CHECK(bk_escapes_has_line(&projection.escapes, 0));
    projection_close();
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(ask_for_a_row_that_is_not_there, "row < bk_projection_rows(projection)");
}

// The rows that were counted are kept by line, and each of these changes some of them.
static void counted_rows_are_forgotten(void) {
    projection_open("one\nabcdefghijkl\nthree\nabcdef\n", 5);
    while (bk_projection_step(&projection)) continue;
    TEST_CHECK(rows_all() == 1 + 3 + 1 + 2 + 1);
    // The same lines, one of them longer, and then a line more before the others.
    app_edit(document, 6, 6, "-----");
    TEST_CHECK(rows_all() == 1 + 4 + 1 + 2 + 1);
    app_edit(document, 0, 0, "abcdefg\n");
    TEST_CHECK(rows_all() == 2 + 1 + 4 + 1 + 2 + 1);
    app_edit(document, 0, 8, "");
    TEST_CHECK(rows_all() == 1 + 4 + 1 + 2 + 1);
    const bk_line_rules wider = rules_of(10);
    bk_projection_rules_set(&projection, &wider);
    TEST_CHECK(rows_all() == 1 + 2 + 1 + 1 + 1);
    projection_close();
}

// What was in the memory before does not matter.
static void the_memory_may_have_anything(void) {
    static char text[600];
    lines_write(text, sizeof(text), 2);
    bk_memory_allow(memory_of_projection, sizeof(memory_of_projection));
    memset(memory_of_projection, 0xFF, sizeof(memory_of_projection));
    projection_open(text, 5);
    TEST_CHECK(rows_all() == 300);
    projection_close();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_steps_are_as_with_every_line),
        TEST_CASE(random_commands_are_as_with_every_line),
        TEST_CASE(a_change_before_what_was_found),
        TEST_CASE(a_very_long_line),
        TEST_CASE(many_long_lines),
        TEST_CASE(the_first_row_is_left_out),
        TEST_CASE(a_zone_in_a_line_that_gets_shorter),
        TEST_CASE(a_zone_that_counts_the_part_before),
        TEST_CASE(lines_are_measured_when_somebody_looks),
        TEST_CASE(what_was_joined_is_measured_again),
        TEST_CASE(counted_rows_are_forgotten),
        TEST_CASE(the_memory_may_have_anything),
        TEST_CASE(a_hidden_line_goes_to_the_end_of_the_one_before),
        TEST_CASE(the_lines_that_are_left_are_seen),
        TEST_CASE(hidden_lines_as_in_monaco),
        TEST_CASE(a_cursor_between_two_hints),
        TEST_CASE(a_letter_longer_than_a_part),
        TEST_CASE(widths_come_from_the_app),
        TEST_CASE(a_width_that_cannot_be),
        TEST_CASE(rough_lines_that_are_far),
        TEST_CASE(a_side_is_kept_with_its_place),
        TEST_CASE(the_closest_line_that_is_seen),
        TEST_CASE(only_the_lines_around_are_measured),
        TEST_CASE(hidden_lines_are_not_around),
        TEST_CASE(nobody_looks_for_escapes_without_wrapping),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
