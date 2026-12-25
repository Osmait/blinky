// How long the view takes: a key and its frame, a move of the cursor, a click, and the first frame
// after another width. The protocol is the one of section 10 of PLAN.md, and what is measured is
// what E1 measured (`docs/adr/0003-view-as-spans-of-lines.md`).
//
// Usage: view_bench SCENE KIND SIZE WIDTHS PERCENT [ordered]
//
// SCENE is `bare`, with SIZE thousands of lines, `full`, which is the same with one hidden range
// and one hint for each 10 lines and one zone for each 100, or `whole`, with SIZE MiB of text. KIND
// is one of `corpus.h`, `mixed`, which is code with some lines in Chinese and with emoji, or
// `han_line`, one line in Chinese without spaces. `hebrew` has lines as wide as the screen, in
// Hebrew with some code, and `hebrew_long` the same in lines of almost 10,000 bytes. WIDTHS is
// `plain`, or `app` if each letter has a width of the app. PERCENT of the samples are taken. With
// `ordered` the view orders its rows in two directions. One process is one run. Five are needed,
// pinned to one core, while the computer does nothing else.
#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "corpus.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/rows.h"
#include "report.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/reader.h"
#include "view/cursor_rows.h"
#include "view/frame.h"
#include "view/heights.h"
#include "view/hints.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/row_order.h"
#include "view/row_text.h"
#include "view/scroll.h"
#include "view/spans.h"
#include "view/vertical.h"
#include "view/widths.h"
#include "view/wrapping.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MIB (1U << 20U)
#define COLUMNS 120U
#define ROWS 60U
#define ROW_HEIGHT 20U
#define NARROW 16U // Units of a letter. One pixel is two of them.
#define PIXEL 2U
#define ROW_BYTES_MAX 10000U
#define LETTERS_GIVEN 256U

#define SAMPLES 20000U
#define SAMPLES_FEW 200U // Of what comes after another width.
#define ROUNDS 5U
#define KEYS_IN_PLACE 50U // Then the person goes to another place.
#define STEPS_WAITED 1000U
#define LOOKS 4U
#define ZONES_IN_LINE 64U

/// How the lines wrap: the first one is the usual, and the others change one more thing each.
typedef struct look {
    const char *name;
    uint32_t columns;
    uint32_t narrow;
    uint32_t tab_size;
    uint32_t font; // Of the app: another number is another width for each letter.
} look;

static const look looks[LOOKS] = {{"opening", COLUMNS, NARROW, 4, 0},
    {"another width", 96, NARROW, 4, 0}, {"another font", 96, NARROW + 2U, 4, 1},
    {"another tab", 96, NARROW + 2U, 8, 1}};

typedef struct bench {
    report_about about;
    app_memory memory;
    bk_document *document;
    void *view_memory;
    uint64_t view_bytes;
    void *editor_memory;
    bk_editor editor;
    bk_projection projection;
    bk_scroll scroll;
    bk_frames frames;
    bk_widths widths;
    bk_cursor_rows rows;
    bk_row_order order;
    const look *seen;
    test_random random;
    uint32_t percent;
    bool is_measured; // The app gives the widths.
    bool is_one_line;
    bool is_ordered; // It has memory for rows in two directions.
} bench;

// The core --------------------------------------------------------------------------------------
// Only these functions know it. The rest is what a person does.

// As an app with the font at hand: some letters are thin, some are broad, and Han are wide.
static uint32_t letter_width(const look *seen, const bk_letter_width *letter) {
    const char first = (char)letter->text[0];
    if (letter->text[0] >= 0xE3U) return 2U * seen->narrow;
    if (letter->bytes > 1) return seen->narrow;
    if (strchr("ijl|.,:;'!", first) != NULL) return seen->narrow / 2U;
    if (strchr("mwMW@%", first) != NULL) return seen->narrow * 3U / 2U;
    return seen->narrow;
}

// Whether some were missing.
static bool core_widths_give(bench *self) {
    static bk_letter_width given[LETTERS_GIVEN];
    if (!self->is_measured) return false;
    const bk_letter_width *letter = bk_widths_missing(&self->widths, NULL);
    if (letter == NULL) return false;
    while (letter != NULL) {
        uint32_t count = 0;
        while (letter != NULL && count < LETTERS_GIVEN) {
            given[count] = *letter;
            given[count].width = letter_width(self->seen, letter);
            count += 1;
            letter = bk_widths_missing(&self->widths, letter);
        }
        TEST_CHECK(bk_projection_widths_set(&self->projection, given, count) == BK_OK);
        letter = bk_widths_missing(&self->widths, NULL);
    }
    return true;
}

static bk_row_order_rules core_order_rules(void) {
    return (bk_row_order_rules){.direction = BK_ROW_BY_TEXT,
        .row_bytes_max = ROW_BYTES_MAX,
        .width = (uint64_t)COLUMNS * NARROW};
}

static const bk_frame *core_frame(bench *self) {
    const bk_row_order_rules rules = core_order_rules();
    const bk_frame_source source = {.scroll = &self->scroll,
        .order = self->is_ordered ? &self->order : NULL,
        .order_rules = &rules};
    const bk_frame *frame = bk_frames_next(&self->frames, &source);
    while (frame == NULL) {
        TEST_CHECK(core_widths_give(self));
        frame = bk_frames_next(&self->frames, &source);
    }
    TEST_CHECK(frame->rows_count > 0);
    TEST_CHECK(frame->left_out == 0);
    return frame;
}

static bk_line_rules core_rules(bench *self) {
    static const char before[] = "([{\xE2\x80\x98\xE2\x80\x9C+";
    static const char after[] = " \t})]?|/&.,;";
    const look *seen = self->seen;
    bk_line_rules rules = {.widths = {.narrow = seen->narrow,
                               .wide = 2U * seen->narrow,
                               .control = seen->narrow,
                               .tab_size = seen->tab_size},
        .letter_widths = self->is_measured ? &self->widths : NULL,
        .indent = BK_WRAPPING_INDENT_SAME,
        .row_width = (uint64_t)seen->columns * NARROW};
    TEST_CHECK(bk_wrapping_letters_set(&rules.letters, (const uint8_t *)before, sizeof(before) - 1U,
                   (const uint8_t *)after, sizeof(after) - 1U) == BK_OK);
    return rules;
}

static void core_look_set(bench *self, const look *seen) {
    const bool is_other_font = seen->font != self->seen->font;
    self->seen = seen;
    if (is_other_font) bk_widths_clear(&self->widths);
    const bk_line_rules rules = core_rules(self);
    bk_projection_rules_set(&self->projection, &rules);
}

// The limits are the usual ones of the API, and the ones of long lines too.
static void core_view_take(bench *self, bk_arena *arena) {
    const bk_projection_limits limits = {.spans_max = 73728,
        .zones_max = 1024,
        .tall_max = 1024,
        .hints_max = 16384,
        .hint_text_max = MIB,
        .long_lines = {.parts_max = 4096,
            .part_bytes = 4096,
            .line_bytes = 8192,
            .exact_bytes = 65536,
            .step_rows = 128}};
    const bk_frame_limits frames = {
        .pieces = {.items_max = 32768, .looks_max = 32768, .marks_max = 32768},
        .rows_max = 512,
        .text_max = 512U * 1024U,
        .decorations_max = 16384,
        .zones_max = 1024,
        .selections_max = 10000,
        .tokens_max = 4096};
    self->projection = bk_projection_create(arena, &limits);
    self->scroll = bk_scroll_create(arena);
    self->frames = bk_frames_create(arena, &frames);
    self->widths = bk_widths_create(arena, 16384);
    self->order = bk_row_order_create(arena, self->is_ordered ? ROW_BYTES_MAX : 0);
}

static void core_view_open(bench *self) {
    self->seen = &looks[0];
    bk_arena arena = bk_arena_open(self->view_memory, self->view_bytes);
    core_view_take(self, &arena);
    bk_arena_seal(&arena);
    const bk_line_rules rules = core_rules(self);
    TEST_CHECK(bk_projection_attach(&self->projection, self->document, &rules) == BK_OK);
    bk_vertical_row_height_set(&self->projection, ROW_HEIGHT);
    const bk_scroll_options screen = {
        .width = COLUMNS * NARROW / PIXEL, .height = ROWS * ROW_HEIGHT, .is_cut_at_width = true};
    bk_scroll_attach(&self->scroll, &self->projection, &screen);
    const bk_frame_options options = {.row_bytes_max = ROW_BYTES_MAX, .colour_lines = 1000};
    bk_frames_attach_over(&self->frames, &self->projection, &options);
    bk_cursor_rows_open(&self->rows, &self->projection, &self->scroll);
    if (self->is_ordered) {
        const bk_row_order_rules order = core_order_rules();
        bk_row_order_start(&self->order, &self->projection, &order);
        self->rows.order = &self->order;
    }
    bk_editor_rows_set(&self->editor, &self->rows.rows);
}

static void core_view_close(bench *self) {
    bk_editor_rows_set(&self->editor, NULL);
    bk_frames_detach(&self->frames);
    bk_scroll_detach(&self->scroll);
    bk_projection_detach(&self->projection);
}

static void core_editor_open(bench *self) {
    const bk_editor_options options = {.document = self->document,
        .cursors_max = 16,
        .edits_max = 64,
        .text_bytes_max = 65536,
        .undo_groups_max = 1000,
        .undo_selections_max = 2000,
        .line_bytes_max = 65536,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 16,
        .compose_bytes_max = 1024,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 16,
            .page_size = ROWS - 2U,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true}};
    bk_arena measured = bk_arena_measure();
    self->editor = bk_editor_create(&measured, &options);
    const blk_allocator allocator = app_allocator(&self->memory);
    self->editor_memory = allocator.allocate(
        allocator.context, measured.used_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
    TEST_CHECK(self->editor_memory != NULL);
    bk_arena arena = bk_arena_open(self->editor_memory, measured.used_bytes);
    self->editor = bk_editor_create(&arena, &options);
}

static void core_open(bench *self, const corpus *text) {
    const blk_allocator allocator = app_allocator(&self->memory);
    const bk_document_options options = {.allocator = allocator,
        .limits = {.text_bytes_max = text->size_bytes + (16ULL * MIB),
            .undo_records_max = 1000,
            .edits_max = 100,
            .anchors_max = 250},
        .text = text->text,
        .text_bytes = text->size_bytes};
    TEST_CHECK(bk_document_create(&options, &self->document) == BK_OK);
    core_editor_open(self);
    bk_arena measured = bk_arena_measure();
    core_view_take(self, &measured);
    self->view_bytes = measured.used_bytes;
    self->view_memory = allocator.allocate(
        allocator.context, self->view_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
    TEST_CHECK(self->view_memory != NULL);
    core_view_open(self);
}

static void core_close(bench *self) {
    core_view_close(self);
    bk_editor_leave(&self->editor);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    free(self->view_memory);
    free(self->editor_memory);
}

static uint32_t core_bytes(const bench *self) {
    const bk_reader reader = bk_document_reader(self->document);
    return bk_reader_end(&reader).of[BK_SUM_BYTES];
}

static uint32_t core_line_start(const bench *self, uint32_t line) {
    const bk_reader reader = bk_document_reader(self->document);
    return bk_reader_locate(&reader, BK_SUM_BREAKS, line).of[BK_SUM_BYTES];
}

/// Of all the rows.
static uint64_t core_height(const bench *self) {
    return bk_vertical_height(&self->projection);
}

static void core_scroll(bench *self, uint64_t top) {
    bk_scroll_top_set(&self->scroll, top);
}

/// Measures some more lines, as an app does between two frames. False if there are none left.
static bool core_step(bench *self) {
    const bool has_more = bk_projection_step(&self->projection);
    return core_widths_give(self) || has_more;
}

static void core_hide(bench *self, uint32_t line, uint32_t lines) {
    TEST_CHECK(
        bk_projection_hide(&self->projection, (bk_line){line}, lines, BK_HIDDEN_BY_APP) == BK_OK);
}

static void core_hint_add(bench *self, uint32_t place, const char *text) {
    const bk_hint_options hint = {.mark = {.range = {.start = place, .end = place}},
        .text = (const uint8_t *)text,
        .text_bytes = (uint32_t)strlen(text)};
    bk_mark added;
    TEST_CHECK(bk_projection_hint_add(&self->projection, &hint, &added) == BK_OK);
}

static void core_zone_add(bench *self, uint32_t place, uint32_t height) {
    const bk_zone_options zone = {.place = place, .height = height};
    bk_mark added;
    TEST_CHECK(bk_vertical_zone_add(&self->projection, &zone, &added) == BK_OK);
}

/// Orders a row as for one question of an app. False if all of it goes to the right.
static bool core_row_order(bench *self, const bk_view_row *row, bool *is_rough) {
    if (!self->is_ordered) return false;
    const bk_row_order_rules rules = core_order_rules();
    bk_row_order_start(&self->order, &self->projection, &rules);
    return bk_row_order_open(&self->order, row, is_rough);
}

/// The byte of the text that is closest to a pixel of the screen.
static uint32_t core_hit(bench *self, uint32_t x, uint32_t y) {
    static uint8_t text[ROW_BYTES_MAX];
    bool is_rough = true;
    bk_view_place place = {.row = 0};
    while (is_rough) {
        is_rough = false;
        const uint64_t top = bk_scroll_top(&self->scroll);
        const uint32_t row = bk_vertical_at(&self->projection, top + y).row;
        const bk_view_row seen = bk_projection_row(&self->projection, row);
        place.row = seen.row;
        if (core_row_order(self, &seen, &is_rough)) {
            place.at = bk_row_order_at(&self->order, (uint64_t)x * PIXEL, &is_rough).at;
            if (is_rough) TEST_CHECK(core_widths_give(self));
            continue;
        }
        const uint32_t bytes = bk_row_text_copy(&self->projection, &seen, text, sizeof(text));
        const bk_row_letters letters = {
            .projection = &self->projection, .row = &seen, .text = text, .bytes = bytes};
        place.at = bk_row_at_width(&letters, (uint64_t)x * PIXEL, &is_rough);
        if (is_rough) TEST_CHECK(core_widths_give(self));
    }
    const bk_view_place stop = bk_projection_stop(&self->projection, place, BK_AFFINITY_NONE);
    return bk_projection_text_at(&self->projection, stop).at;
}

static bk_spot core_spot(const bench *self, uint32_t place) {
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t line = bk_reader_place(&reader, (bk_byte){place}).of[BK_SUM_BREAKS];
    return (bk_spot){.line = {line}, .column = place - core_line_start(self, line)};
}

static void core_cursor_put(bench *self, uint32_t place) {
    const bk_spot spot = core_spot(self, place);
    const bk_selection selection = {.anchor = spot, .place = spot};
    TEST_CHECK(bk_editor_select(&self->editor, &selection, 1).result == BK_OK);
}

static uint32_t core_cursor(const bench *self) {
    const bk_spot spot = self->editor.cursors.cursors[0].place;
    return core_line_start(self, spot.line.at) + spot.column;
}

/// Until the cursor is seen.
static void core_reveal(bench *self) {
    const uint32_t place = core_cursor(self);
    const bk_scroll_target target = {
        .range = {.start = place, .end = place}, .kind = BK_SCROLL_NEAREST, .is_cursors = true};
    bk_scroll_reveal(&self->scroll, &target);
}

static bk_result core_do(bench *self, const bk_do *command) {
    bk_done done = bk_editor_do(&self->editor, command);
    while (done.result == BK_NEEDS_WIDTHS) {
        TEST_CHECK(core_widths_give(self));
        done = bk_editor_do(&self->editor, command);
    }
    return done.result;
}

/// What a key does until the app can paint: the text, the cursor, the screen and the frame.
static void core_key(bench *self, const char *text) {
    const bk_do type = {.kind = BK_DO_TYPE,
        .is_keyboard = true,
        .text = (const uint8_t *)text,
        .text_bytes = (uint32_t)strlen(text)};
    const bk_do back = {.kind = BK_DO_DELETE_LEFT};
    const bk_result result = core_do(self, text[0] == '\0' ? &back : &type);
    // Before the first letter there is nothing to delete.
    TEST_CHECK(result == BK_OK || text[0] == '\0');
    core_reveal(self);
    (void)core_frame(self);
}

static void core_move(bench *self, bool is_up) {
    const bk_do command = {.kind = is_up ? BK_DO_UP : BK_DO_DOWN};
    const bk_result result = core_do(self, &command);
    // In the first row, or in the last one.
    TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
}

// What a person does -----------------------------------------------------------------------------

static uint32_t below(bench *self, uint32_t limit) {
    TEST_CHECK(limit > 0);
    return test_random_next(&self->random) % limit;
}

static uint32_t samples_of(const bench *self, uint32_t samples) {
    return ((samples * self->percent) + 99U) / 100U;
}

static uint32_t steps_all(bench *self) {
    uint32_t steps = 1;
    while (core_step(self)) steps += 1;
    return steps;
}

static void scroll_anywhere(bench *self) {
    const uint64_t height = core_height(self);
    const uint32_t parts = 1U << 20U;
    core_scroll(self, height * below(self, parts) / parts);
    (void)core_frame(self);
}

// To another place, with the cursor in the first half of the screen, and nothing left to measure.
static void place_change(bench *self) {
    scroll_anywhere(self);
    (void)steps_all(self);
    core_cursor_put(self,
        core_hit(self, below(self, COLUMNS * NARROW / PIXEL), below(self, ROWS * ROW_HEIGHT / 2U)));
    core_reveal(self);
    (void)core_frame(self);
}

static const char *letters_next(const bench *self, uint32_t index) {
    if (index % 5U == 4U) return "";
    // One line has to go on being one.
    if (index % 40U == 7U && !self->is_one_line) return "\n";
    return index % 9U == 0 ? "\xE4\xB8\xAD" : "a";
}

static void bench_keys(bench *self) {
    const uint32_t samples = samples_of(self, self->is_one_line ? SAMPLES / 10U : SAMPLES);
    uint64_t longest = 0;
    for (uint32_t index = 0; index < samples; index += 1) {
        if (index % KEYS_IN_PLACE == 0) place_change(self);
        const char *text = letters_next(self, index);
        const uint64_t start = report_now();
        core_key(self, text);
        const uint64_t end = report_now();
        report_add(end - start);
        (void)core_step(self);
        const uint64_t step = report_now() - end;
        longest = step > longest ? step : longest;
    }
    report_times(&self->about, "a key and its frame");
    report_value(&self->about, "the longest step after a key, us", (double)longest / 1e3);
}

static void bench_moves(bench *self) {
    const uint32_t samples = samples_of(self, self->is_one_line ? SAMPLES / 10U : SAMPLES);
    for (uint32_t index = 0; index < samples; index += 1) {
        if (index % KEYS_IN_PLACE == 0) place_change(self);
        const bool is_up = index / KEYS_IN_PLACE % 2U == 0;
        const uint64_t start = report_now();
        core_move(self, is_up);
        report_add(report_now() - start);
        core_reveal(self);
        (void)core_frame(self);
    }
    report_times(&self->about, "cursor up and down");
}

static void bench_clicks(bench *self) {
    const uint32_t samples = samples_of(self, self->is_one_line ? SAMPLES / 10U : SAMPLES);
    uint64_t sum = 0;
    for (uint32_t index = 0; index < samples; index += 1) {
        if (index % KEYS_IN_PLACE == 0) place_change(self);
        const uint32_t x = below(self, COLUMNS * NARROW / PIXEL);
        const uint32_t y = below(self, ROWS * ROW_HEIGHT);
        const uint64_t start = report_now();
        sum += core_hit(self, x, y);
        report_add(report_now() - start);
    }
    TEST_CHECK(sum > 0);
    report_times(&self->about, "a click to its place");
}

// Also without memory for it, and then it says nothing: what comes later is the same work.
static void bench_orders(bench *self) {
    const uint32_t samples = samples_of(self, SAMPLES);
    uint32_t count = 0;
    for (uint32_t index = 0; index < samples; index += 1) {
        if (index % KEYS_IN_PLACE == 0) place_change(self);
        const uint64_t down = core_height(self) * below(self, 1U << 20U) >> 20U;
        const uint32_t at = bk_vertical_at(&self->projection, down).row;
        const bk_view_row row = bk_projection_row(&self->projection, at);
        bool is_rough = false;
        const uint64_t start = report_now();
        const bool is_ordered = core_row_order(self, &row, &is_rough);
        if (self->is_ordered) report_add(report_now() - start);
        count += is_ordered ? 1U : 0U;
    }
    if (!self->is_ordered) return;
    report_times(&self->about, "the runs of a row");
    report_value(&self->about, "rows with runs, of 100", 100.0 * count / samples);
}

static void bench_scroll(bench *self) {
    const uint32_t samples = samples_of(self, self->is_one_line ? SAMPLES / 10U : SAMPLES);
    const uint32_t parts = 1U << 20U;
    for (uint32_t index = 0; index < samples; index += 1) {
        const uint64_t top = core_height(self) * below(self, parts) / parts;
        const uint64_t start = report_now();
        core_scroll(self, top);
        (void)core_frame(self);
        report_add(report_now() - start);
    }
    report_times(&self->about, "scroll anywhere and its frame");
}

// The same with 64 zones in the only line, whose rows ask for all of them.
static void bench_zones(bench *self) {
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t bytes = core_bytes(self);
    for (uint32_t index = 0; index < ZONES_IN_LINE; index += 1) {
        uint32_t place = (uint32_t)((uint64_t)bytes * index / ZONES_IN_LINE);
        while (!bk_reader_is_place(&reader, place)) place -= 1;
        core_zone_add(self, place, ROW_HEIGHT);
    }
    (void)steps_all(self);
    const uint32_t samples = samples_of(self, SAMPLES / 10U);
    for (uint32_t index = 0; index < samples; index += 1) {
        const uint64_t top = core_height(self) * index / samples;
        const uint64_t start = report_now();
        core_scroll(self, top);
        (void)core_frame(self);
        report_add(report_now() - start);
    }
    report_times(&self->about, "a frame with 64 zones in the line");
}

typedef struct screen {
    uint64_t stamps[2U * ROWS];
    uint64_t places; // Of the letters: a number that changes if some of them move.
    uint32_t rows_count;
} screen;

static uint64_t mix(uint64_t number, uint64_t more) {
    return (number ^ more) * 0x100000001B3ULL;
}

static screen screen_of(const bk_frame *frame) {
    screen seen = {.rows_count = frame->rows_count};
    TEST_CHECK(frame->rows_count <= 2U * ROWS);
    for (uint32_t index = 0; index < frame->rows_count; index += 1) {
        const bk_frame_row *row = &frame->rows[index];
        seen.stamps[index] = row->stamp;
        seen.places = mix(seen.places, row->top - frame->window.top);
        for (uint32_t at = 0; at < row->bytes; at += 1) {
            seen.places = mix(seen.places, frame->text[row->text + at]);
        }
    }
    return seen;
}

typedef struct look_result {
    uint64_t time;
    bool is_moved;   // Some letter is in another place after the rest is measured.
    bool is_painted; // Some row has another stamp then.
} look_result;

// Another look, and its first frame. Then some of the rest is measured.
static look_result look_change(bench *self, const look *next) {
    const uint64_t start = report_now();
    core_look_set(self, next);
    const bk_frame *frame = core_frame(self);
    look_result result = {.time = report_now() - start};
    const screen first = screen_of(frame);
    uint32_t steps = 0;
    while (steps < STEPS_WAITED && core_step(self)) steps += 1;
    const screen later = screen_of(core_frame(self));
    result.is_moved = first.places != later.places;
    result.is_painted = first.rows_count != later.rows_count ||
                        memcmp(first.stamps, later.stamps,
                            sizeof(first.stamps[0]) * first.rows_count) != 0;
    return result;
}

static void bench_looks(bench *self) {
    static uint64_t times[LOOKS][SAMPLES_FEW];
    const uint32_t samples = samples_of(self, SAMPLES_FEW);
    uint32_t moved = 0;
    uint32_t painted = 0;
    for (uint32_t index = 0; index < samples; index += 1) {
        core_view_close(self);
        const uint64_t start = report_now();
        core_view_open(self);
        (void)core_frame(self);
        times[0][index] = report_now() - start;
        scroll_anywhere(self);
        for (uint32_t which = 1; which < LOOKS; which += 1) {
            const look_result result = look_change(self, &looks[which]);
            times[which][index] = result.time;
            moved += result.is_moved ? 1U : 0U;
            painted += result.is_painted ? 1U : 0U;
        }
    }
    static const char *const names[LOOKS] = {"first frame after opening the view",
        "first frame after another width", "first frame after another font",
        "first frame after another tab"};
    for (uint32_t which = 0; which < LOOKS; which += 1) {
        for (uint32_t index = 0; index < samples; index += 1) report_add(times[which][index]);
        report_times(&self->about, names[which]);
    }
    const double all = (double)samples * (LOOKS - 1U);
    report_value(&self->about, "screens that moved later, of 100", 100.0 * moved / all);
    report_value(&self->about, "screens painted again later, of 100", 100.0 * painted / all);
}

static void bench_everything(bench *self) {
    const uint32_t rounds = samples_of(self, ROUNDS);
    uint64_t sum = 0;
    // A text of 100 MiB has more steps than the report has room for. The first rounds are enough
    // for the time of one of them, and all the rounds are in the sum.
    uint32_t steps = 0;
    for (uint32_t round = 0; round < rounds; round += 1) {
        core_look_set(self, &looks[1U - (round % 2U)]);
        bool has_more = true;
        while (has_more) {
            const uint64_t start = report_now();
            has_more = core_step(self);
            const uint64_t time = report_now() - start;
            sum += time;
            if (steps < REPORT_SAMPLES_MAX) report_add(time);
            steps += 1;
        }
    }
    report_times(&self->about, "one step after another width");
    report_value(
        &self->about, "everything after another width, ms", (double)sum / (1e6 * (double)rounds));
}

// The text ----------------------------------------------------------------------------------------

static corpus han_create(uint32_t size_bytes) {
    test_random random = {.state = 3};
    corpus text = {.text = malloc(size_bytes)};
    TEST_CHECK(text.text != NULL);
    while (size_bytes - text.size_bytes >= 3U) {
        const uint32_t point = 0x4E00U + (test_random_next(&random) % 5000U);
        text.text[text.size_bytes] = (uint8_t)(0xE0U | (point >> 12U));
        text.text[text.size_bytes + 1U] = (uint8_t)(0x80U | ((point >> 6U) & 0x3FU));
        text.text[text.size_bytes + 2U] = (uint8_t)(0x80U | (point & 0x3FU));
        text.size_bytes += 3U;
    }
    return text;
}

// Words in Hebrew, and one of code for each four.
static corpus hebrew_create(uint32_t lines, uint32_t letters_max) {
    static const char *const code[] = {"a[12]", "(x)", "i += 1", "\"b\"", "2026-12-25"};
    test_random random = {.state = 5};
    const uint32_t bytes = lines * ((letters_max * 2U) + 1U);
    corpus text = {.text = malloc(bytes)};
    TEST_CHECK(text.text != NULL);
    for (uint32_t line = 0; line < lines; line += 1) {
        uint32_t left = letters_max;
        while (left > 12U) {
            const uint32_t which = test_random_next(&random) % 20U;
            const uint32_t letters = which < 5U ? (uint32_t)strlen(code[which])
                                                : 2U + (test_random_next(&random) % 7U);
            if (which < 5U) memcpy(&text.text[text.size_bytes], code[which], letters);
            for (uint32_t letter = 0; letter < letters && which >= 5U; letter += 1) {
                text.text[text.size_bytes + (letter * 2U)] = 0xD7;
                const uint32_t last = 0x90U + (test_random_next(&random) % 27U);
                text.text[text.size_bytes + (letter * 2U) + 1U] = (uint8_t)last;
            }
            text.size_bytes += which < 5U ? letters : letters * 2U;
            text.text[text.size_bytes] = ' ';
            text.size_bytes += 1U;
            left -= letters + 1U;
        }
        text.text[text.size_bytes] = '\n';
        text.size_bytes += 1U;
    }
    TEST_CHECK(text.size_bytes <= bytes);
    return text;
}

// Takes a line of each one by turns. With only one kind, it takes the first lines of it.
static corpus lines_create(const char *const *names, uint32_t lines) {
    corpus from[8];
    uint32_t at[8] = {0};
    const uint32_t bytes = (lines + 100U) * 160U;
    for (uint32_t index = 0; index < 8U; index += 1)
        from[index] = corpus_create(names[index], bytes);
    corpus text = {.text = malloc(bytes)};
    TEST_CHECK(text.text != NULL);
    for (uint32_t line = 0; line < lines; line += 1) {
        const uint32_t which = line % 8U;
        const uint8_t *start = &from[which].text[at[which]];
        const uint8_t *end = memchr(start, '\n', from[which].size_bytes - at[which]);
        TEST_CHECK(end != NULL);
        const uint32_t count = (uint32_t)(end - start) + 1U;
        TEST_CHECK(count <= bytes - text.size_bytes);
        memcpy(&text.text[text.size_bytes], start, count);
        text.size_bytes += count;
        at[which] += count;
    }
    for (uint32_t index = 0; index < 8U; index += 1) corpus_destroy(&from[index]);
    return text;
}

static corpus text_create(const char *kind, uint32_t size, bool is_whole) {
    if (is_whole) {
        const uint32_t size_bytes = size * MIB;
        return strcmp(kind, "han_line") == 0 ? han_create(size_bytes)
                                             : corpus_create(kind, size_bytes);
    }
    if (strcmp(kind, "hebrew") == 0) return hebrew_create(size * 1000U, COLUMNS - 2U);
    if (strcmp(kind, "hebrew_long") == 0) return hebrew_create(size * 10U, 5200U);
    const char *names[8] = {kind, kind, kind, kind, kind, kind, kind, kind};
    if (strcmp(kind, "mixed") == 0) {
        for (uint32_t index = 0; index < 8U; index += 1) names[index] = "code";
        names[3] = "cjk";
        names[6] = "emoji";
    }
    return lines_create(names, size * 1000U);
}

// One hidden range and one hint for each 10 lines, and one zone for each 100.
static void extras_add(bench *self, uint32_t lines) {
    static const char *const hints[] = {"index: ", "value: ", "n: ", ": uint32_t"};
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t bytes = core_bytes(self);
    for (uint32_t index = 0; index < lines / 10U; index += 1) {
        uint32_t place = below(self, bytes);
        while (!bk_reader_is_place(&reader, place)) place -= 1;
        core_hint_add(self, place, hints[index % 4U]);
        core_hide(self, (index * 10U) + 4U + below(self, 3), 1U + below(self, 3));
    }
    for (uint32_t index = 0; index < lines / 100U; index += 1) {
        const uint32_t line = (index * 100U) + below(self, 100);
        core_zone_add(self, core_line_start(self, line), ROW_HEIGHT + below(self, 200));
    }
}

static const char *state_of(const char *scene, bool is_measured) {
    if (strcmp(scene, "bare") == 0) return is_measured ? "bare app" : "bare plain";
    if (strcmp(scene, "full") == 0) return is_measured ? "full app" : "full plain";
    return is_measured ? "whole app" : "whole plain";
}

int main(int argc, char **argv) {
    TEST_CHECK(argc == 6 || argc == 7);
    const bool is_whole = strcmp(argv[1], "whole") == 0;
    const bool is_full = strcmp(argv[1], "full") == 0;
    TEST_CHECK(is_whole || is_full || strcmp(argv[1], "bare") == 0);
    const uint32_t size = (uint32_t)strtoul(argv[3], NULL, 10);
    TEST_CHECK(size > 0);
    TEST_CHECK(size <= 1000);
    static bench self;
    self.is_one_line = strcmp(argv[2], "han_line") == 0 || strcmp(argv[2], "huge_line") == 0;
    self.is_measured = strcmp(argv[4], "app") == 0;
    TEST_CHECK(self.is_measured || strcmp(argv[4], "plain") == 0);
    self.percent = (uint32_t)strtoul(argv[5], NULL, 10);
    TEST_CHECK(self.percent > 0);
    TEST_CHECK(self.percent <= 100);
    self.is_ordered = argc == 7;
    if (self.is_ordered) TEST_CHECK(strcmp(argv[6], "ordered") == 0);
    self.random.state = 7;
    corpus text = text_create(argv[2], size, is_whole);
    self.about = (report_about){.kind = argv[2],
        .size_mib = (text.size_bytes + (MIB / 2U)) / MIB,
        .state = state_of(argv[1], self.is_measured)};
    core_open(&self, &text);
    corpus_destroy(&text);
    if (is_full) extras_add(&self, size * 1000U);
    const uint32_t allocations = self.memory.allocations;
    (void)steps_all(&self);
    bench_keys(&self);
    bench_moves(&self);
    bench_clicks(&self);
    bench_scroll(&self);
    bench_orders(&self);
    bench_everything(&self);
    if (self.is_one_line) bench_zones(&self);
    // Opening the view again leaves the hints, the zones and the hidden lines out.
    if (!is_full) bench_looks(&self);
    report_value(&self.about, "allocations after creation", self.memory.allocations - allocations);
    report_value(&self.about, "MiB reserved for the view", (double)self.view_bytes / MIB);
    core_close(&self);
    return 0;
}
