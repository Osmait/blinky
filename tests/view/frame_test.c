#include "edit/rows.h"
#include "view/frame.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/colours.h"
#include "edit/cursor.h"
#include "edit/tokens.h"
#include "json.h"
#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/reader.h"
#include "view/decorations.h"
#include "view/frame_found.h"
#include "view/frame_model.h"
#include "view/hints.h"
#include "view/line_walk.h"
#include "view/model_counts.h"
#include "view/projection.h"
#include "view/recorded_rows.h"
#include "view/row_marks.h"
#include "view/row_order.h"
#include "view/row_pieces.h"
#include "view/scroll.h"
#include "view/vertical.h"
#include "view/widths.h"
#include "view/wrapping.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ACTIONS 6000U
#define ROW_HEIGHT 20U
#define ROWS_MAX 32U

typedef struct view {
    app_memory memory;
    bk_languages *languages;
    bk_document *document;
    bk_projection projection;
    bk_scroll scroll;
    bk_decorations decorations;
    bk_colours colours;
    bk_frames frames;
    bk_frame_options options;
    bk_selection selection;
    uint64_t stamps[ROWS_MAX]; // Of the last frame.
    uint32_t stamps_count;
} view;

static uint8_t actions[ACTIONS];
static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_view[4U << 20U];
static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_widths[16384];

static const bk_frame_limits limits_usual = {
    .pieces = {.items_max = 1000, .looks_max = 1000, .marks_max = 64},
    .rows_max = ROWS_MAX,
    .text_max = 4096,
    .decorations_max = 64,
    .zones_max = 2,
    .selections_max = 8,
    .tokens_max = 256};

static void view_open(view *self, const char *text, const bk_frame_limits *limits) {
    *self = (view){.options = {.row_bytes_max = 1000, .colour_lines = UINT32_MAX}};
    const blk_grammar *grammars[] = {blk_grammar_typescript()};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 1, &self->languages) == BK_OK);
    const bk_name name = {.text = (const uint8_t *)"typescript", .size = 10};
    bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
    const bk_projection_limits projection = {.spans_max = 64,
        .zones_max = 4,
        .tall_max = 2,
        .hints_max = 4,
        .hint_text_max = 256,
        // Only the test with a long line has one of these.
        .long_lines = {.parts_max = 64,
            .part_bytes = 64,
            .line_bytes = 128,
            .exact_bytes = 256,
            .step_rows = 4}};
    self->projection = bk_projection_create(&arena, &projection);
    self->scroll = bk_scroll_create(&arena);
    self->decorations = bk_decorations_create(&arena, 16);
    const bk_colours_limits colours = {.lines_max = 200, .tokens_max = 256, .command_lines = 1000};
    self->colours = bk_colours_create(&arena, self->languages, &colours);
    self->frames = bk_frames_create(&arena, limits);
    bk_arena_seal(&arena);
    self->document = app_document(&self->memory, text, 65536);
    const bk_line_rules rules = {
        .widths = {.narrow = 10, .wide = 20, .control = 10, .tab_size = 4}};
    TEST_CHECK(bk_projection_attach(&self->projection, self->document, &rules) == BK_OK);
    bk_vertical_row_height_set(&self->projection, ROW_HEIGHT);
    const bk_scroll_options screen = {.width = 1000, .height = 10U * ROW_HEIGHT};
    bk_scroll_attach(&self->scroll, &self->projection, &screen);
    TEST_CHECK(bk_decorations_attach(&self->decorations, self->document) == BK_OK);
    bk_colours_open(&self->colours, self->document, bk_languages_find(self->languages, name));
    TEST_CHECK(bk_frames_attach(&self->frames, self->document, &self->options) == BK_OK);
}

static void view_close(view *self) {
    bk_frames_detach(&self->frames);
    bk_decorations_detach(&self->decorations, self->document);
    bk_scroll_detach(&self->scroll);
    bk_projection_detach(&self->projection);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    bk_languages_destroy(self->languages);
}

static const bk_frame *view_frame(view *self) {
    const bk_frame_source source = {.scroll = &self->scroll,
        .decorations = &self->decorations,
        .colours = &self->colours,
        .selections = &self->selection,
        .selections_count = 1,
        .affinity = BK_AFFINITY_RIGHT};
    return bk_frames_next(&self->frames, &source);
}

static void stamps_keep(view *self, const bk_frame *frame) {
    TEST_CHECK(frame->rows_count <= ROWS_MAX);
    self->stamps_count = frame->rows_count;
    for (uint32_t row = 0; row < frame->rows_count; row += 1) {
        self->stamps[row] = frame->rows[row].stamp;
    }
}

// Whether a row of the frame is as one of the frame before.
static bool is_same(const view *self, const bk_frame *frame, uint32_t row, uint32_t before) {
    TEST_CHECK(row < frame->rows_count);
    TEST_CHECK(before < self->stamps_count);
    return frame->rows[row].stamp == self->stamps[before];
}

static uint32_t row_type(const bk_frame *frame, uint32_t row) {
    TEST_CHECK(frame->rows[row].pieces_count > 0);
    return frame->pieces.items[frame->rows[row].pieces].token;
}

static void random_steps_are_as_made_from_nothing(void) {
    for (uint32_t seed = 0; seed < 12; seed += 1) {
        test_random random = {.state = seed};
        for (uint32_t at = 0; at < ACTIONS; at += 1) {
            actions[at] = (uint8_t)(test_random_next(&random) >> 8U);
        }
        frame_model_run(actions, ACTIONS, NULL);
    }
}

static void random_steps_in_two_directions(void) {
    model_counts counts = {.steps = 0};
    for (uint32_t seed = 50; seed < 62; seed += 1) {
        test_random random = {.state = seed};
        for (uint32_t at = 0; at < ACTIONS; at += 1) {
            actions[at] = (uint8_t)(test_random_next(&random) >> 8U);
        }
        frame_model_order_run(actions, ACTIONS, &counts);
    }
    TEST_CHECK(model_counts_of(&counts, "compared: rows in two directions") > 500);
}

// What the fuzzer found once stays fixed.
static void inputs_the_fuzzer_found_are_as_made_from_nothing(void) {
    for (uint32_t index = 0; index < FRAME_FOUND_COUNT; index += 1) {
        const frame_found *found = &frame_found_inputs[index];
        frame_model_run(found->bytes, found->size, NULL);
    }
}

static void only_what_changes_has_another_stamp(void) {
    static view self;
    view_open(&self, "let a;\nlet b;\n\nlet c;\nlet d;\nlet e;", &limits_usual);
    stamps_keep(&self, view_frame(&self));
    const bk_frame *frame = view_frame(&self);
    for (uint32_t row = 0; row < 6; row += 1) TEST_CHECK(is_same(&self, frame, row, row));
    // A letter.
    app_edit(self.document, 11, 12, "x");
    frame = view_frame(&self);
    for (uint32_t row = 0; row < 6; row += 1) {
        TEST_CHECK(is_same(&self, frame, row, row) == (row != 1));
    }
    stamps_keep(&self, frame);
    // A line break at the end of a line: only the new row is another one.
    app_edit(self.document, 13, 13, "\n");
    frame = view_frame(&self);
    TEST_CHECK(frame->rows_count == 7);
    TEST_CHECK(is_same(&self, frame, 1, 1));
    for (uint32_t row = 3; row < 7; row += 1) TEST_CHECK(is_same(&self, frame, row, row - 1U));
    stamps_keep(&self, frame);
    // Without two lines, the ones below only move, and nothing is seen in the one that is left.
    app_edit(self.document, 13, 15, "");
    frame = view_frame(&self);
    TEST_CHECK(frame->rows_count == 5);
    TEST_CHECK(is_same(&self, frame, 1, 1));
    for (uint32_t row = 2; row < 5; row += 1) TEST_CHECK(is_same(&self, frame, row, row + 2U));
    view_close(&self);
}

// A row is written once if one mark is over some of its pieces, and it stays with little room
// (#35).
static void a_mark_over_two_pieces_stays(void) {
    static view self;
    bk_frame_limits limits = limits_usual;
    limits.pieces.looks_max = 4;
    limits.pieces.marks_max = 1;
    view_open(&self, "let a\nlet b\nlet c\nlet d", &limits);
    const bk_decoration_options look = {
        .range = {.start = 0, .end = 23}, .decoration = {.look = 7, .paint = BK_PAINT_TEXT}};
    bk_mark added;
    TEST_CHECK(bk_decorations_add(&self.decorations, &look, &added) == BK_OK);
    stamps_keep(&self, view_frame(&self));
    for (uint32_t time = 0; time < 3; time += 1) {
        const bk_frame *frame = view_frame(&self);
        TEST_CHECK(frame->left_out == 0);
        TEST_CHECK(frame->pieces.looks_count == 4);
        TEST_CHECK(frame->rows[0].pieces_count > 1);
        for (uint32_t row = 0; row < 4; row += 1) TEST_CHECK(is_same(&self, frame, row, row));
    }
    view_close(&self);
}

// A row that is cut stays only with room for all that it may have (#33).
static void a_row_that_is_cut_stays(void) {
    static view self;
    static char text[8192];
    memset(text, 'a', sizeof(text) - 1U);
    for (uint32_t line = 1; line < 5; line += 1) text[(size_t)line * 1500U] = '\n';
    bk_frame_limits limits = limits_usual;
    limits.text_max = 5000;
    view_open(&self, text, &limits);
    for (uint32_t time = 0; time < 3; time += 1) {
        const bk_frame *frame = view_frame(&self);
        TEST_CHECK(frame->left_out == 0);
        TEST_CHECK(frame->rows[1].bytes == 1000);
        TEST_CHECK((frame->rows[1].flags & BK_FRAME_ROW_IS_CUT) != 0);
        TEST_CHECK(time == 0 || is_same(&self, frame, 1, 1));
        stamps_keep(&self, frame);
    }
    // One more row takes some room of all the other ones, which is told, and keeps its letter.
    app_edit(self.document, 0, 0, "b\n");
    const bk_frame *frame = view_frame(&self);
    TEST_CHECK(frame->left_out == 5);
    TEST_CHECK(frame->rows[0].bytes == 1);
    for (uint32_t row = 1; row < 6; row += 1) {
        TEST_CHECK(frame->rows[row].bytes > 900 && frame->rows[row].bytes < 1000);
    }
    // And they are whole again.
    app_edit(self.document, 0, 2, "");
    TEST_CHECK(view_frame(&self)->rows[4].bytes == 1000);
    view_close(&self);
}

// What is after the cut of a row is not on the screen, and does not take the room of the rows below
// (#167).
static void nothing_is_after_a_cut(void) {
    static view self;
    static char text[10000];
    memset(text, 'a', sizeof(text) - 1U);
    for (uint32_t line = 1; line < 4; line += 1) text[(size_t)line * 2500U] = '\n';
    view_open(&self, text, &limits_usual);
    // In each line, some that are seen and more that are not.
    for (uint32_t line = 0; line < 4; line += 1) {
        static const uint32_t places[] = {100, 995, 1000, 1500};
        for (uint32_t index = 0; index < 4; index += 1) {
            const uint32_t start = (line * 2500U) + 1U + places[index];
            const bk_decoration_options options = {.range = {.start = start, .end = start + 10U},
                .decoration = {.look = index, .order = (int32_t)index, .paint = BK_PAINT_BACK}};
            bk_mark added;
            TEST_CHECK(bk_decorations_add(&self.decorations, &options, &added) == BK_OK);
        }
    }
    self.selection = (bk_selection){
        .anchor = {.line = {1}, .column = 990}, .place = {.line = {1}, .column = 2000}};
    const bk_frame *frame = view_frame(&self);
    TEST_CHECK(frame->rows_count == 4);
    TEST_CHECK(frame->left_out == 0);
    TEST_CHECK(frame->decorations_count == 8);
    for (uint32_t row = 0; row < 4; row += 1) {
        const bk_frame_row *made = &frame->rows[row];
        TEST_CHECK(made->bytes == 1000 && made->decorations_count == 2);
        const bk_row_decoration *last = &frame->decorations[made->decorations + 1U];
        TEST_CHECK(last->range.start >= 995 && last->range.end == 1000);
        // It goes on after the cut.
        TEST_CHECK(last->row_flags == BK_ROW_STARTS);
    }
    TEST_CHECK(frame->selections_count == 1);
    TEST_CHECK(frame->selections[0].range.start == 990 && frame->selections[0].range.end == 1000);
    TEST_CHECK(frame->selections[0].row_flags == BK_ROW_STARTS);
    TEST_CHECK(frame->cursors_count == 0);
    // At the cut it is after the last letter.
    self.selection = (bk_selection){
        .anchor = {.line = {1}, .column = 1000}, .place = {.line = {1}, .column = 1000}};
    frame = view_frame(&self);
    TEST_CHECK(frame->cursors_count == 1 && frame->cursors[0].at == 1000);
    view_close(&self);
}

// The last row of a line is the last one of what takes the whole line, also if it is cut.
static void a_whole_line_ends_in_a_cut(void) {
    static view self;
    static char text[2001];
    memset(text, 'a', sizeof(text) - 1U);
    view_open(&self, text, &limits_usual);
    const bk_decoration_options options = {.range = {.start = 1500, .end = 1600},
        .decoration = {.look = 7, .paint = BK_PAINT_BACK, .flags = BK_DECORATION_WHOLE_LINE}};
    bk_mark added;
    TEST_CHECK(bk_decorations_add(&self.decorations, &options, &added) == BK_OK);
    const bk_frame *frame = view_frame(&self);
    TEST_CHECK(frame->decorations_count == 1);
    TEST_CHECK(frame->decorations[0].range.start == 0 && frame->decorations[0].range.end == 1000);
    TEST_CHECK(frame->decorations[0].row_flags == (BK_ROW_STARTS | BK_ROW_ENDS));
    view_close(&self);
}

// A row without room for its pieces is not kept as if it had none.
static void what_has_no_room_is_told_again(void) {
    static view self;
    bk_frame_limits limits = limits_usual;
    limits.pieces.items_max = 2;
    view_open(&self, "a\nb\nc", &limits);
    for (uint32_t time = 0; time < 3; time += 1) {
        const bk_frame *frame = view_frame(&self);
        TEST_CHECK(frame->rows_count == 3);
        TEST_CHECK(frame->rows[2].pieces_count == 0);
        TEST_CHECK(frame->left_out == 1);
        TEST_CHECK(time == 0 || is_same(&self, frame, 2, 2));
        stamps_keep(&self, frame);
    }
    view_close(&self);
}

// Writes a list of numbers with more pieces than a row may have, and the end of its line.
static uint32_t list_write(char *text, uint32_t numbers) {
    uint32_t size = 0;
    for (uint32_t index = 0; index < numbers; index += 1) {
        text[size] = (char)('0' + (index % 10U));
        text[size + 1U] = ',';
        size += 2U;
    }
    text[size] = '\n';
    text[size + 1U] = 0;
    return size + 1U;
}

// The first rows do not leave the ones below without letters nor pieces (#159). The first one has
// the cursor, so it has all of its letters.
static void each_row_has_its_part(void) {
    static view self;
    static char text[10001];
    uint32_t size = 0;
    for (uint32_t line = 0; line < 9; line += 1) {
        // One of them is short.
        size += list_write(&text[size], line == 4 ? 3 : 480);
    }
    bk_frame_limits limits = limits_usual;
    limits.tokens_max = 1000;
    view_open(&self, text, &limits);
    for (uint32_t time = 0; time < 4; time += 1) {
        // What the last row that was made leaves here is not touched if none is made.
        self.frames.tokens.count = 777;
        const bk_frame *frame = view_frame(&self);
        TEST_CHECK(frame->left_out > 0);
        TEST_CHECK(frame->rows_count == 10);
        for (uint32_t row = 0; row < 9; row += 1) {
            const bk_frame_row *made = &frame->rows[row];
            const bk_frame_row *other = &frame->rows[row == 0 ? 0 : 1];
            TEST_CHECK(made->bytes == (row == 4 ? 6 : other->bytes));
            TEST_CHECK(made->pieces_count == (row == 4 ? 6 : frame->rows[0].pieces_count));
            TEST_CHECK(time == 0 || is_same(&self, frame, row, row));
            const bk_row_piece *last = &frame->pieces.items[made->pieces + made->pieces_count - 1U];
            TEST_CHECK(last->range.end == made->bytes);
        }
        TEST_CHECK(frame->rows[0].bytes == 960);
        TEST_CHECK(frame->rows[1].bytes > 400);
        TEST_CHECK(frame->rows[0].pieces_count > 100);
        TEST_CHECK((self.frames.tokens.count == 777) == (time > 0));
        stamps_keep(&self, frame);
    }
    // One long row alone has all of its pieces: 256 tokens are the limit of the colours here.
    app_edit(self.document, 961, size, "a\nb\nc\n");
    const bk_frame *frame = view_frame(&self);
    TEST_CHECK(frame->left_out == 0);
    TEST_CHECK(frame->rows[0].bytes == 960);
    TEST_CHECK(frame->rows[0].pieces_count == 256);
    view_close(&self);
}

#define RIGHT_ROWS 9U
#define RIGHT_BYTES 882U
#define RIGHT_COLUMNS 100U // Of the screen.
#define RIGHT_STEP 13U     // Columns.
#define RIGHT_STEPS ((RIGHT_BYTES - RIGHT_COLUMNS) / RIGHT_STEP)

static uint32_t right_types[RIGHT_STEPS + 1U][RIGHT_ROWS][RIGHT_COLUMNS];

// Keeps the colour of each letter on the screen, or compares it.
static void right_colours(const bk_frame *frame, uint32_t step, bool is_kept) {
    const uint32_t left = step * RIGHT_STEP;
    for (uint32_t row = 0; row < RIGHT_ROWS; row += 1) {
        const bk_frame_row *made = &frame->rows[row];
        TEST_CHECK(made->bytes == RIGHT_BYTES);
        uint32_t end = 0;
        for (uint32_t index = 0; index < made->pieces_count; index += 1) {
            const bk_row_piece *piece = &frame->pieces.items[made->pieces + index];
            TEST_CHECK(piece->range.start == end);
            end = piece->range.end;
            for (uint32_t at = piece->range.start; at < end; at += 1) {
                if (at < left || at >= left + RIGHT_COLUMNS) continue;
                uint32_t *type = &right_types[step][row][at - left];
                if (is_kept) *type = piece->token;
                TEST_CHECK(*type == piece->token);
            }
        }
        TEST_CHECK(end == RIGHT_BYTES);
    }
}

// With more pieces than there is room for, what is on the screen has its colours at every column,
// and not only the start of each row (#223).
static void a_screen_at_the_right_has_its_colours(void) {
    static view self;
    static const char statement[] = "longname = 12345678; ";
    static char text[(RIGHT_ROWS * (RIGHT_BYTES + 1U)) + 1U];
    uint32_t size = 0;
    for (uint32_t row = 0; row < RIGHT_ROWS; row += 1) {
        for (uint32_t at = 0; at < RIGHT_BYTES; at += 1) {
            // Each row starts at another letter of it.
            text[size++] = statement[(at + (row * 5U)) % (sizeof(statement) - 1U)];
        }
        text[size++] = '\n';
    }
    text[size] = 0;
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        bk_frame_limits limits = limits_usual;
        limits.tokens_max = 1000;
        limits.text_max = 16384;
        if (turn == 0) limits.pieces.items_max = 4000;
        view_open(&self, text, &limits);
        for (uint32_t step = 0; step <= RIGHT_STEPS; step += 1) {
            (void)view_frame(&self); // The width of the rows is known after the first one.
            bk_scroll_widest_set(&self.scroll, RIGHT_BYTES * 10U);
            bk_scroll_left_set(&self.scroll, (uint64_t)step * RIGHT_STEP * 10U);
            const bk_frame *frame = view_frame(&self);
            TEST_CHECK((frame->left_out > 0) == (turn > 0));
            right_colours(frame, step, turn == 0);
            // The same place again makes nothing.
            stamps_keep(&self, frame);
            self.frames.tokens.count = 777;
            frame = view_frame(&self);
            TEST_CHECK(self.frames.tokens.count == 777);
            for (uint32_t row = 0; row < RIGHT_ROWS; row += 1) {
                TEST_CHECK(is_same(&self, frame, row, row));
            }
        }
        view_close(&self);
    }
}

// Without the width of a letter there is no frame, and the last one is still there.
static void a_frame_waits_for_the_widths(void) {
    static view self;
    view_open(&self, "aaaa\naaaa", &limits_usual);
    bk_arena arena = bk_arena_open(memory_of_widths, sizeof(memory_of_widths));
    bk_widths letter_widths = bk_widths_create(&arena, 64);
    const bk_frame *last = view_frame(&self);
    TEST_CHECK(last->rows_count == 2);
    stamps_keep(&self, last);
    bk_line_rules rules = self.projection.rules;
    rules.row_width = 100;
    rules.letter_widths = &letter_widths;
    bk_projection_rules_set(&self.projection, &rules);
    TEST_CHECK(view_frame(&self) == NULL);
    TEST_CHECK(view_frame(&self) == NULL);
    TEST_CHECK(last->rows_count == 2 && is_same(&self, last, 1, 1));
    const bk_letter_width letter = {.text = "a", .bytes = 1, .width = 50};
    TEST_CHECK(bk_projection_widths_set(&self.projection, &letter, 1) == BK_OK);
    const bk_frame *frame = view_frame(&self);
    TEST_CHECK(frame != NULL && frame != last);
    TEST_CHECK(frame->rows_count == 4);
    view_close(&self);
}

// The letters of a row may move while it is as wide as before: with other fonts, other sizes or
// other hints. The app only asks where they are for another stamp.
static void letters_that_move_have_another_stamp(void) {
    static view self;
    view_open(&self, "im\xE6\xBC\xA2x\x01", &limits_usual);
    bk_line_rules rules = self.projection.rules;
    for (uint32_t turn = 0; turn < 4; turn += 1) {
        // The first one changes nothing.
        const bool is_other = turn > 1;
        rules.widths.narrow = is_other ? 13 : 10;
        rules.widths.wide = is_other ? 11 : 20;
        if (turn == 3) rules.widths.tab_size = 2;
        bk_projection_rules_set(&self.projection, &rules);
        const bk_frame *frame = view_frame(&self);
        if (turn > 0) TEST_CHECK(is_same(&self, frame, 0, 0) == (turn == 1));
        stamps_keep(&self, frame);
    }
    bk_arena arena = bk_arena_open(memory_of_widths, sizeof(memory_of_widths));
    bk_widths letter_widths = bk_widths_create(&arena, 64);
    rules.letter_widths = &letter_widths;
    bk_projection_rules_set(&self.projection, &rules);
    for (uint32_t turn = 0; turn < 4; turn += 1) {
        // The same ones again, others with the same sum, and the first ones after forgetting all.
        const bool is_other = turn == 2;
        if (turn == 3) {
            bk_widths_clear(&letter_widths);
            bk_projection_rules_set(&self.projection, &rules);
        }
        const bk_letter_width letters[] = {{.text = "i", .bytes = 1, .width = is_other ? 9 : 5},
            {.text = "m", .bytes = 1, .width = is_other ? 5 : 9},
            {.text = "x", .bytes = 1, .width = 7},
            {.text = "\xE6\xBC\xA2", .bytes = 3, .width = 20}};
        TEST_CHECK(bk_projection_widths_set(&self.projection, letters, 4) == BK_OK);
        const bk_frame *frame = view_frame(&self);
        TEST_CHECK(frame != NULL);
        TEST_CHECK(is_same(&self, frame, 0, 0) == (turn == 1));
        stamps_keep(&self, frame);
    }
    for (uint32_t turn = 0; turn < 4; turn += 1) {
        // The same ones again, and then each one as wide as the other was. One has no letters.
        bk_mark marks[2];
        for (uint32_t index = 0; index < 2; index += 1) {
            const bk_hint_options hint = {.mark = {.range = {.start = 1 + index, .end = 1 + index}},
                .text = (const uint8_t *)"x",
                .text_bytes = index,
                .width = (index == 1) == (turn < 2) ? 10 : 30};
            TEST_CHECK(bk_projection_hint_add(&self.projection, &hint, &marks[index]) == BK_OK);
        }
        const bk_frame *frame = view_frame(&self);
        TEST_CHECK(is_same(&self, frame, 0, 0) == (turn == 1 || turn == 3));
        stamps_keep(&self, frame);
        for (uint32_t index = 0; index < 2; index += 1) {
            bk_projection_hint_remove(&self.projection, marks[index]);
        }
    }
    view_close(&self);
}

// The rows of a long line that nobody walked are a guess, and the right ones come without an edit.
static void a_guess_gives_its_place_to_the_right_rows(void) {
    static view self;
    static char text[2101];
    for (uint32_t at = 0; at < 2100; at += 1)
        text[at] = at % 7U == 6 ? ' ' : (char)('a' + at % 26U);
    view_open(&self, text, &limits_usual);
    bk_line_rules rules = self.projection.rules;
    rules.row_width = 100;
    TEST_CHECK(bk_wrapping_letters_set(
                   &rules.letters, (const uint8_t *)"(", 1, (const uint8_t *)" ", 1) == BK_OK);
    bk_projection_rules_set(&self.projection, &rules);
    const bk_view_place place = bk_projection_place_of(
        &self.projection, (bk_byte){1100}, BK_AFFINITY_NONE);
    bk_scroll_top_set(&self.scroll, (uint64_t)place.row * ROW_HEIGHT);
    bool was_moved = false;
    bool is_going_on = true;
    while (is_going_on) {
        const bk_frame *frame = view_frame(&self);
        TEST_CHECK(frame->rows_count == 10);
        for (uint32_t index = 0; index < frame->rows_count; index += 1) {
            const bk_frame_row *row = &frame->rows[index];
            const uint32_t start = bk_projection_row(&self.projection, row->row).joined;
            TEST_CHECK(memcmp(&frame->text[row->text], &text[start], row->bytes) == 0);
            was_moved = was_moved || start % 7U != 0;
        }
        is_going_on = bk_projection_step(&self.projection);
        if (is_going_on) continue;
        // Now each row has a word.
        frame = view_frame(&self);
        for (uint32_t index = 0; index < frame->rows_count; index += 1) {
            const bk_frame_row *row = &frame->rows[index];
            TEST_CHECK(row->bytes == 7 && frame->text[row->text + 6U] == ' ');
        }
    }
    TEST_CHECK(was_moved);
    view_close(&self);
}

// Each row is a word of eight bytes, and the first one has a letter of two. So the rows of the
// guess are cut at the right places, but there is one column less before them, and a tab in one of
// them is wider than it was.
static void a_guess_gives_its_place_to_the_right_width(void) {
    static view self;
    static char text[2049];
    for (uint32_t at = 0; at < 2048; at += 1) text[at] = at % 8U == 7 ? ' ' : 'x';
    text[0] = '\xC3';
    text[1] = '\xA9';
    const uint32_t row = 140;
    text[(row * 8U) + 3U] = '\t';
    view_open(&self, text, &limits_usual);
    bk_line_rules rules = self.projection.rules;
    const uint64_t narrow = rules.widths.narrow;
    rules.row_width = 12U * narrow;
    TEST_CHECK(bk_wrapping_letters_set(
                   &rules.letters, (const uint8_t *)"(", 1, (const uint8_t *)" ", 1) == BK_OK);
    bk_projection_rules_set(&self.projection, &rules);
    while (bk_projection_step(&self.projection)) continue;
    TEST_CHECK(bk_projection_rows(&self.projection) == 256);
    // The number of rows that there were is the guess for another width.
    rules.row_width += 1;
    bk_projection_rules_set(&self.projection, &rules);
    bk_scroll_top_set(&self.scroll, (uint64_t)row * ROW_HEIGHT);
    const bk_frame_row *first = view_frame(&self)->rows;
    TEST_CHECK(first->row == row && first->bytes == 8 && first->width == 8U * narrow);
    while (bk_projection_step(&self.projection)) continue;
    first = view_frame(&self)->rows;
    TEST_CHECK(first->row == row && first->bytes == 8 && first->width == 9U * narrow);
    view_close(&self);
}

static uint32_t below(test_random *random, uint32_t count) {
    return (test_random_next(random) >> 8U) % count;
}

// Finding a cursor may count a part of its line that was a guess, and then the rows that are
// already made are other ones. The frame has all of them as they are after it.
static void a_guess_moves_no_row_of_the_same_frame(void) {
    static view self;
    static char text[601];
    test_random random = {.state = 5};
    for (uint32_t turn = 0; turn < 100; turn += 1) {
        for (uint32_t at = 0; at < 600; at += 1) text[at] = below(&random, 8) == 0 ? '\t' : 'x';
        text[0] = '\n';
        view_open(&self, text, &limits_usual);
        bk_line_rules rules = self.projection.rules;
        rules.row_width = 100;
        bk_projection_rules_set(&self.projection, &rules);
        // Without heights of their own the rows are found in another way.
        bk_mark tall;
        const bk_mark_range range = {.start = 0, .end = 0};
        if (turn % 2U == 0) {
            TEST_CHECK(bk_vertical_tall_add(&self.projection, range, 2, &tall) == BK_OK);
        }
        for (uint32_t edit = 0; edit < 8; edit += 1) {
            const uint32_t place = 1U + below(&random, 300);
            app_edit(self.document, place, place + (edit % 2U), edit % 3U == 0 ? "\t" : "xx");
            if (edit % 4U == 0)
                bk_scroll_top_set(&self.scroll, (uint64_t)below(&random, 80) * ROW_HEIGHT);
            const uint32_t aside = below(&random, 3);
            self.selection.place = (bk_spot){.line = {1}, .column = below(&random, 500)};
            self.selection.anchor = self.selection.place;
            const bk_frame_source source = {.scroll = &self.scroll,
                .selections = &self.selection,
                .asides = &aside,
                .selections_count = 1};
            const bk_frame *frame = bk_frames_next(&self.frames, &source);
            TEST_CHECK(frame->rows_count > 0);
            for (uint32_t index = 0; index < frame->rows_count; index += 1) {
                const bk_frame_row *row = &frame->rows[index];
                const bk_view_row now = bk_projection_row(&self.projection, row->row);
                TEST_CHECK(row->width_before == now.width_before && row->bytes == now.bytes);
            }
        }
        view_close(&self);
    }
}

// Lines that took many rows take one after the wrap changes. Their rows are a guess until somebody
// asks for them, and the frame is the one that asks for the ones in the middle of the screen.
static void a_guess_with_rows_that_are_not_there(void) {
    static view self;
    static char text[4001];
    for (uint32_t bytes = 40; bytes <= 400; bytes += 90) {
        for (uint32_t first = 0; first < 40; first += 1) {
            for (uint32_t at = 0; at < 4000; at += 1) text[at] = at % bytes == 0 ? '\n' : 'a';
            view_open(&self, text, &limits_usual);
            bk_line_rules rules = self.projection.rules;
            rules.row_width = 10U * (uint64_t)rules.widths.narrow;
            bk_projection_rules_set(&self.projection, &rules);
            while (bk_projection_step(&self.projection)) continue;
            (void)view_frame(&self);
            rules.row_width = first % 2U == 0 ? 0 : 1000U * (uint64_t)rules.widths.narrow;
            bk_projection_rules_set(&self.projection, &rules);
            bk_scroll_top_set(&self.scroll, 3U * (uint64_t)first * ROW_HEIGHT);
            const bk_frame *frame = view_frame(&self);
            TEST_CHECK(frame->rows_count > 0);
            for (uint32_t index = 0; index < frame->rows_count; index += 1) {
                const bk_frame_row *row = &frame->rows[index];
                const bk_view_row now = bk_projection_row(&self.projection, row->row);
                TEST_CHECK(now.row == row->row && now.line == row->line);
                TEST_CHECK(row->bytes == now.bytes);
            }
            view_close(&self);
        }
    }
}

static void rows_that_move_with_the_screen_are_the_same(void) {
    static view self;
    view_open(&self, "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14", &limits_usual);
    stamps_keep(&self, view_frame(&self));
    TEST_CHECK(self.stamps_count == 10);
    bk_scroll_top_set(&self.scroll, (uint64_t)3U * ROW_HEIGHT);
    const bk_frame *frame = view_frame(&self);
    TEST_CHECK(frame->rows_count == 10);
    for (uint32_t row = 0; row < 7; row += 1) TEST_CHECK(is_same(&self, frame, row, row + 3U));
    // The cursor is not a part of its row.
    stamps_keep(&self, frame);
    self.selection.place = (bk_spot){.line = {4}, .column = 1};
    frame = view_frame(&self);
    TEST_CHECK(frame->cursors_count == 1);
    TEST_CHECK(frame->cursors[0].row == 1 && frame->cursors[0].at == 1);
    for (uint32_t row = 0; row < 10; row += 1) TEST_CHECK(is_same(&self, frame, row, row));
    view_close(&self);
}

static void colours_come_when_there_is_time(void) {
    static view self;
    view_open(&self, "let a;\nlet b;\nlet c;", &limits_usual);
    self.options.colour_lines = 1;
    bk_frames_options_set(&self.frames, &self.options);
    const bk_frame *frame = view_frame(&self);
    TEST_CHECK(frame->is_late);
    const uint32_t keyword = row_type(frame, 0);
    TEST_CHECK(keyword != BK_INDEX_NONE);
    TEST_CHECK(row_type(frame, 1) == keyword);
    TEST_CHECK((frame->rows[1].flags & BK_FRAME_ROW_IS_LATE) == 0);
    TEST_CHECK((frame->rows[2].flags & BK_FRAME_ROW_IS_LATE) != 0);
    TEST_CHECK(row_type(frame, 2) == BK_INDEX_NONE);
    frame = view_frame(&self);
    TEST_CHECK(!frame->is_late);
    TEST_CHECK((frame->rows[2].flags & BK_FRAME_ROW_IS_LATE) == 0);
    TEST_CHECK(row_type(frame, 2) == keyword);
    // After an edit above, the rows have the colours that they had until the right ones are known.
    stamps_keep(&self, frame);
    app_edit(self.document, 0, 0, "/*");
    self.options.colour_lines = 0;
    self.frames.options.colour_lines = 0;
    frame = view_frame(&self);
    TEST_CHECK(frame->is_late);
    TEST_CHECK(row_type(frame, 0) != keyword);
    TEST_CHECK(is_same(&self, frame, 1, 1) && is_same(&self, frame, 2, 2));
    self.frames.options.colour_lines = 100;
    frame = view_frame(&self);
    TEST_CHECK(!frame->is_late);
    TEST_CHECK(row_type(frame, 2) == row_type(frame, 0));
    view_close(&self);
}

static bool is_hidden_over(view *self, uint32_t start, uint32_t end, uint32_t flags) {
    const bk_decoration_options options = {.range = {.start = start, .end = end},
        .decoration = {.look = 7, .paint = BK_PAINT_TEXT, .flags = (uint8_t)flags}};
    bk_mark added;
    TEST_CHECK(bk_decorations_add(&self->decorations, &options, &added) == BK_OK);
    const bk_frame *frame = view_frame(self);
    TEST_CHECK(frame->decorations_count == 1);
    const bool is_hidden = (frame->decorations[0].row_flags & BK_ROW_IS_HIDDEN) != 0;
    bk_decorations_remove(&self->decorations, added);
    return is_hidden;
}

static void what_is_not_painted_over_comments(void) {
    static view self;
    view_open(&self, "a /* b */ 'c' d", &limits_usual);
    TEST_CHECK(is_hidden_over(&self, 3, 5, BK_DECORATION_HIDE_IN_COMMENT));
    // From the start of the comment, what is before it has nothing to say.
    TEST_CHECK(is_hidden_over(&self, 2, 5, BK_DECORATION_HIDE_IN_COMMENT));
    TEST_CHECK(!is_hidden_over(&self, 1, 5, BK_DECORATION_HIDE_IN_COMMENT));
    TEST_CHECK(!is_hidden_over(&self, 3, 5, BK_DECORATION_HIDE_IN_STRING));
    TEST_CHECK(is_hidden_over(&self, 10, 12, BK_DECORATION_HIDE_IN_STRING));
    TEST_CHECK(!is_hidden_over(&self, 3, 5, 0));
    view_close(&self);
}

static void what_does_not_fit_is_counted(void) {
    static view self;
    bk_frame_limits limits = limits_usual;
    limits.rows_max = 3;
    limits.text_max = 14;
    limits.decorations_max = 1;
    view_open(&self, "let a;\nlet b;\nlet c;\nlet d;", &limits);
    const bk_decoration_options options = {
        .range = {.start = 0, .end = 3}, .decoration = {.look = 7, .paint = BK_PAINT_BACK}};
    bk_mark added;
    TEST_CHECK(bk_decorations_add(&self.decorations, &options, &added) == BK_OK);
    TEST_CHECK(bk_decorations_add(&self.decorations, &options, &added) == BK_OK);
    const bk_frame *frame = view_frame(&self);
    TEST_CHECK(frame->rows_count == 3);
    TEST_CHECK(frame->decorations_count == 1);
    // Each row has its part of the 14 letters.
    for (uint32_t row = 0; row < 3; row += 1) {
        TEST_CHECK(frame->rows[row].bytes == 4);
        TEST_CHECK((frame->rows[row].flags & BK_FRAME_ROW_IS_CUT) != 0);
    }
    // A row, the letters of the other ones, and a decoration.
    TEST_CHECK(frame->left_out == 5);
    // The row that had no room may have it now.
    stamps_keep(&self, frame);
    app_edit(self.document, 0, 4, "");
    frame = view_frame(&self);
    TEST_CHECK(frame->rows[2].bytes == 6);
    TEST_CHECK((frame->rows[2].flags & BK_FRAME_ROW_IS_CUT) == 0);
    view_close(&self);
}

// The lexer forgets the states that nobody has when it needs their room.
static void colours_that_need_room(void) {
    static const char *const nested = "`${\n`${\n`${\n`${\n`${\n`${\nlet a;";
    static view self;
    view_open(&self, "let a;", &limits_usual);
    app_edit(self.document, 0, 0, nested);
    const bk_frame *frame = view_frame(&self);
    const uint32_t keyword = row_type(frame, 6);
    TEST_CHECK(keyword != BK_INDEX_NONE);
    bk_lexer_table *states = &self.colours.lexer.lines_table;
    states->count_max = states->count_top;
    const uint64_t epoch = self.colours.epoch;
    app_edit(self.document, 0, 30, "/*\nb*/let a;\n`${{\nlet a;");
    frame = view_frame(&self);
    TEST_CHECK(self.colours.epoch > epoch);
    TEST_CHECK(!frame->is_late && frame->left_out == 0);
    TEST_CHECK(row_type(frame, 3) == keyword);
    view_close(&self);

    // A line without room for the state after it has no colours, and the others have theirs: the
    // text has as many states as fit after its first line.
    view_open(&self, "let a;", &limits_usual);
    states->count_max = 2;
    app_edit(self.document, 0, 0, nested);
    uint32_t lines = 100;
    TEST_CHECK(bk_colours_run(&self.colours, &lines));
    for (uint32_t turn = 0; turn < 200; turn += 1) {
        frame = view_frame(&self);
        TEST_CHECK(!frame->is_late && frame->left_out == 5);
        TEST_CHECK(frame->rows_count == 7);
        TEST_CHECK(row_type(frame, 0) != row_type(frame, 1));
        for (uint32_t row = 1; row < 6; row += 1) {
            TEST_CHECK(row_type(frame, row) == row_type(frame, 1));
            TEST_CHECK((frame->rows[row].flags & BK_FRAME_ROW_IS_LATE) == 0);
        }
        TEST_CHECK(row_type(frame, 6) == keyword);
        for (uint32_t row = 0; turn > 0 && row < 7; row += 1) {
            TEST_CHECK(is_same(&self, frame, row, row));
        }
        stamps_keep(&self, frame);
    }
    view_close(&self);
}

// Whether a decoration starts in hidden lines, or all of it is there if it takes whole lines.
// Monaco paints it in the line above.
static bool is_start_hidden(const recorded_rows *recorded, uint32_t look) {
    if (look >= recorded->decorations_count) return false;
    const uint32_t list = recorded_member(recorded, 0, "decorations");
    const uint32_t item = json_item(&recorded->record, list, look);
    const bool is_whole = (recorded_number(recorded, item, 2) & RECORDED_WHOLE) != 0;
    const bk_reader reader = bk_document_reader(recorded->document);
    const bk_byte start = {recorded_number(recorded, item, 0)};
    const bk_byte end = {recorded_number(recorded, item, is_whole ? 1 : 0)};
    const uint32_t last = bk_reader_place(&reader, end).of[BK_SUM_BREAKS];
    for (uint32_t line = bk_reader_place(&reader, start).of[BK_SUM_BREAKS]; line <= last;
        line += 1) {
        if (bk_projection_is_seen(&recorded->projection, (bk_line){line})) return false;
    }
    return true;
}

static bool piece_has(const bk_frame *frame, const bk_row_piece *piece, uint32_t look) {
    for (uint32_t index = 0; index < piece->looks_count; index += 1) {
        if (frame->pieces.looks[piece->looks + index] == look) return true;
    }
    return false;
}

// Whether the list of Monaco has a look over a byte of the row, or a mark of a kind at it.
static bool list_has(
    const recorded_rows *recorded, uint32_t list, uint32_t look, uint32_t kind, uint32_t at) {
    for (uint32_t index = 0; json_item(&recorded->record, list, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(&recorded->record, list, index);
        if (recorded_number(recorded, item, 2) != look) continue;
        if (recorded_number(recorded, item, 3) != kind) continue;
        const uint32_t start = recorded_number(recorded, item, 0);
        const uint32_t end = recorded_number(recorded, item, 1);
        if (kind == 0 ? at >= start && at < end : at == start) return true;
    }
    return false;
}

static void row_looks_check(
    const recorded_rows *recorded, const bk_frame *frame, uint32_t row, uint32_t list) {
    static const uint32_t flags[] = {0, BK_PIECE_BEFORE, BK_PIECE_AFTER, 0, BK_PIECE_WIDTH};
    const bk_frame_row *own = &frame->rows[row];
    for (uint32_t look = 0; look < recorded->decorations_count + 4U; look += 1) {
        if (is_start_hidden(recorded, look)) continue;
        for (uint32_t at = 0; at <= own->bytes; at += 1) {
            bool is_over = false;
            bool has[5] = {false};
            for (uint32_t index = 0; index < own->pieces_count; index += 1) {
                const bk_row_piece *piece = &frame->pieces.items[own->pieces + index];
                if (!piece_has(frame, piece, look)) continue;
                const uint32_t start = piece->range.start;
                const uint32_t end = piece->range.end;
                if (at >= start && at < end) is_over = true;
                if ((piece->flags & BK_PIECE_AFTER) != 0 && at == end) has[2] = true;
                if ((piece->flags & BK_PIECE_BEFORE) != 0 && at == start) has[1] = true;
                if ((piece->flags & BK_PIECE_WIDTH) != 0 && at == start) has[4] = true;
            }
            for (uint32_t kind = 1; kind < 5; kind += 1) {
                if (flags[kind] == 0) continue;
                if (list_has(recorded, list, look, kind, at)) TEST_CHECK(has[kind]);
            }
            if (list_has(recorded, list, look, 0, at)) TEST_CHECK(is_over);
            const bool is_mark = has[1] || has[2] || has[4];
            if (is_over && !is_mark) TEST_CHECK(list_has(recorded, list, look, 0, at));
        }
    }
}

static void the_looks_of_monaco(void) {
    static recorded_rows recorded;
    recorded_open(&recorded);
    while (recorded_next(&recorded)) {
        bk_arena arena = bk_arena_open(memory_of_view, sizeof(memory_of_view));
        bk_scroll scroll = bk_scroll_create(&arena);
        bk_frames frames = bk_frames_create(&arena, &limits_usual);
        const bk_scroll_options screen = {.width = 1000, .height = 30U * ROW_HEIGHT};
        bk_vertical_row_height_set(&recorded.projection, ROW_HEIGHT);
        bk_scroll_attach(&scroll, &recorded.projection, &screen);
        const bk_frame_options options = {.row_bytes_max = 1000};
        TEST_CHECK(bk_frames_attach(&frames, recorded.document, &options) == BK_OK);
        const bk_frame_source source = {.scroll = &scroll, .decorations = &recorded.decorations};
        const bk_frame *frame = bk_frames_next(&frames, &source);
        TEST_CHECK(frame->left_out == 0 && !frame->is_late);
        const uint32_t rows = recorded_member(&recorded, 0, "rows");
        for (uint32_t row = 0; row < frame->rows_count; row += 1) {
            const uint32_t item = json_item(&recorded.record, rows, row);
            row_looks_check(&recorded, frame, row, recorded_member(&recorded, item, "inline"));
        }
        bk_frames_detach(&frames);
        bk_scroll_detach(&scroll);
    }
}

// Rows that go from right to left, in the middle of the screen, where they are taken without
// looking at their lines.
static void a_row_from_right_to_left_follows_the_screen(void) {
    static view self;
    view_open(&self, "a;\nb;\nc;\n\xD7\x90 d;\ne;", &limits_usual);
    alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) static uint8_t memory_of_order[65536];
    bk_arena arena = bk_arena_open(memory_of_order, sizeof(memory_of_order));
    bk_row_order order = bk_row_order_create(&arena, 1000);
    bk_row_order_rules rules = {.decorations = &self.decorations,
        .filter = self.options.filter,
        .colours = &self.colours,
        .direction = BK_ROW_FROM_RIGHT,
        .row_bytes_max = self.options.row_bytes_max,
        .width = 1000};
    const bk_frame_source source = {.scroll = &self.scroll,
        .decorations = &self.decorations,
        .colours = &self.colours,
        .order = &order,
        .order_rules = &rules};
    const uint32_t both = BK_FRAME_ROW_IS_ORDERED | BK_FRAME_ROW_FROM_RIGHT;
    const bk_frame *frame = bk_frames_next(&self.frames, &source);
    TEST_CHECK((frame->rows[2].flags & both) == both);
    TEST_CHECK(frame->rows[2].start_width == 980 && frame->rows[2].width == 1000);
    TEST_CHECK(frame->widest == 40);
    stamps_keep(&self, frame);
    frame = bk_frames_next(&self.frames, &source);
    for (uint32_t row = 0; row < 5; row += 1) TEST_CHECK(is_same(&self, frame, row, row));
    rules.width = 500;
    frame = bk_frames_next(&self.frames, &source);
    for (uint32_t row = 0; row < 5; row += 1) {
        TEST_CHECK(frame->rows[row].width == 500);
        TEST_CHECK(!is_same(&self, frame, row, row));
    }
    // Only the line that has them, although the decoration paints nothing.
    rules.direction = BK_ROW_FROM_LEFT;
    stamps_keep(&self, bk_frames_next(&self.frames, &source));
    const bk_decoration_options options = {
        .range = {.start = 7, .end = 7}, .decoration = {.flags = BK_DECORATION_FROM_RIGHT}};
    bk_mark mark;
    TEST_CHECK(bk_decorations_add(&self.decorations, &options, &mark) == BK_OK);
    frame = bk_frames_next(&self.frames, &source);
    TEST_CHECK(is_same(&self, frame, 1, 1) && !is_same(&self, frame, 2, 2));
    TEST_CHECK((frame->rows[2].flags & both) == both);
    TEST_CHECK((frame->rows[3].flags & both) == BK_FRAME_ROW_IS_ORDERED);
    bk_decorations_remove(&self.decorations, mark);
    frame = bk_frames_next(&self.frames, &source);
    TEST_CHECK((frame->rows[2].flags & both) == 0);
    TEST_CHECK(is_same(&self, frame, 3, 3));
    view_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_steps_are_as_made_from_nothing),
        TEST_CASE(random_steps_in_two_directions),
        TEST_CASE(a_row_from_right_to_left_follows_the_screen),
        TEST_CASE(inputs_the_fuzzer_found_are_as_made_from_nothing),
        TEST_CASE(the_looks_of_monaco),
        TEST_CASE(only_what_changes_has_another_stamp),
        TEST_CASE(nothing_is_after_a_cut),
        TEST_CASE(a_whole_line_ends_in_a_cut),
        TEST_CASE(what_has_no_room_is_told_again),
        TEST_CASE(each_row_has_its_part),
        TEST_CASE(a_screen_at_the_right_has_its_colours),
        TEST_CASE(a_frame_waits_for_the_widths),
        TEST_CASE(letters_that_move_have_another_stamp),
        TEST_CASE(a_guess_gives_its_place_to_the_right_rows),
        TEST_CASE(a_guess_gives_its_place_to_the_right_width),
        TEST_CASE(a_guess_moves_no_row_of_the_same_frame),
        TEST_CASE(a_guess_with_rows_that_are_not_there),
        TEST_CASE(rows_that_move_with_the_screen_are_the_same),
        TEST_CASE(colours_come_when_there_is_time),
        TEST_CASE(what_is_not_painted_over_comments),
        TEST_CASE(what_does_not_fit_is_counted),
        TEST_CASE(a_mark_over_two_pieces_stays),
        TEST_CASE(a_row_that_is_cut_stays),
        TEST_CASE(colours_that_need_room),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
