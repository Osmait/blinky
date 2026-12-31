// The lines that stay at the top of a view, with only `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LOW_ROW 20U // Of the test with rows that are lower.

typedef struct sticky_world {
    view_world world;
    blk_document_indents *indents;
    blk_folds *folds;
    blk_sticky *sticky;
} sticky_world;

// Lines:                    0  1   2    3    4   5   6  7  8  9  10
static const char text[] = "a\n b\n  c\n  d\n  e\n f\n g\nh\ni\nj\nk";

static blk_sticky_options options_usual(sticky_world *self) {
    return (blk_sticky_options){.size = sizeof(blk_sticky_options),
        .allocator = app_allocator(&self->world.memory),
        .view = self->world.view};
}

static void world_open_text(sticky_world *self, const char *shown, uint32_t wrap) {
    blk_view_settings settings = view_world_settings();
    settings.height = (uint32_t)(8U * WORLD_ROW); // Two lines are a quarter.
    settings.wrap = wrap;
    view_world_open(&self->world, shown, &settings);
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .language = BLK_LANGUAGE_UNKNOWN,
        .allocator = app_allocator(&self->world.memory),
        .document = self->world.document};
    TEST_CHECK(blk_document_indents_create(&indents, &self->indents) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(self->world.editor, self->indents) == BLK_OK);
    const blk_folds_options folds = {.size = sizeof(folds),
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor};
    TEST_CHECK(blk_folds_create(&folds, &self->folds) == BLK_OK);
    uint32_t state = BLK_FOLDS_MORE;
    for (uint32_t step = 0; step < 100U && state == BLK_FOLDS_MORE; step += 1) {
        TEST_CHECK(blk_folds_step(self->folds, &state) == BLK_OK);
    }
    const blk_sticky_options options = options_usual(self);
    TEST_CHECK(blk_sticky_create(&options, &self->sticky) == BLK_OK);
}

static void world_open(sticky_world *self) {
    world_open_text(self, text, BLK_WRAP_OFF);
}

static void world_close(sticky_world *self) {
    blk_sticky_destroy(self->sticky);
    if (self->folds != NULL) blk_folds_destroy(self->folds);
    TEST_CHECK(blk_editor_indents_set(self->world.editor, NULL) == BLK_OK);
    blk_document_indents_destroy(self->indents);
    view_world_close(&self->world);
}

static blk_frame lines_at(sticky_world *self, uint64_t top, uint32_t *ends) {
    TEST_CHECK(blk_view_scroll_set(self->world.view, top, 0) == BLK_OK);
    const blk_frame seen = view_world_frame(&self->world);
    TEST_CHECK(seen.scroll_top == top);
    blk_frame frame = {.size = sizeof(frame)};
    TEST_CHECK(blk_sticky_frame(self->sticky, &frame, ends) == BLK_OK);
    TEST_CHECK(frame.scroll_top == top);
    TEST_CHECK(frame.left_out == 0);
    return frame;
}

static void they_go_over_the_view(void) {
    static sticky_world self;
    world_open(&self);
    uint32_t ends[BLK_STICKY_MAX];
    TEST_CHECK(lines_at(&self, 0, ends).rows_count == 0);
    // Line 2 is the first one that is seen, and it is inside of `a` and of `b`.
    blk_frame frame = lines_at(&self, 2U * WORLD_ROW, ends);
    TEST_CHECK(frame.rows_count == 2);
    view_world_row_is(&frame, 0, "a");
    view_world_row_is(&frame, 1, " b");
    TEST_CHECK(frame.rows[0].top == 2U * WORLD_ROW);
    TEST_CHECK(frame.rows[1].top == 3U * WORLD_ROW);
    TEST_CHECK(ends[0] == 6);
    TEST_CHECK(ends[1] == 4);
    TEST_CHECK(frame.cursors_count == 0);
    // They are the same ones a little below: nothing has to be painted again.
    const uint64_t stamp = frame.rows[1].stamp;
    frame = lines_at(&self, (2U * WORLD_ROW) + 5U, ends);
    TEST_CHECK(frame.rows_count == 2);
    TEST_CHECK(frame.rows[1].stamp == stamp);
    // `b` ends in line 4, which is going out: it goes up.
    frame = lines_at(&self, (3U * WORLD_ROW) + 4U, NULL);
    TEST_CHECK(frame.rows_count == 2);
    TEST_CHECK(frame.rows[1].top == 4U * WORLD_ROW);
    world_close(&self);
}

// With a larger font in the first line, all of its letters are seen, and the next one is under it.
static void one_with_its_own_height(void) {
    static sticky_world self;
    world_open(&self);
    blk_mark tall;
    TEST_CHECK(blk_view_tall_add(self.world.view, 0, 1, BLK_ROW_PARTS * 5U / 2U, &tall) == BLK_OK);
    const uint32_t own = (uint32_t)(WORLD_ROW * 5U / 2U);
    const uint64_t top = own + WORLD_ROW; // Where `c` starts.
    const blk_frame frame = lines_at(&self, top, NULL);
    TEST_CHECK(frame.rows_count == 2);
    TEST_CHECK(frame.rows[0].top == top && frame.rows[0].height == own);
    // `b` goes up with its last line, which is the third one of the screen.
    TEST_CHECK(frame.rows[1].top == top + (2U * WORLD_ROW));
    TEST_CHECK(frame.rows[1].height == WORLD_ROW);
    const blk_frame before = lines_at(&self, WORLD_ROW, NULL);
    TEST_CHECK(before.rows_count == 2);
    TEST_CHECK(before.rows[0].top == WORLD_ROW && before.rows[0].height == own);
    TEST_CHECK(before.rows[1].top == WORLD_ROW + own && before.rows[1].height == WORLD_ROW);
    world_close(&self);
}

static void they_follow_the_text_and_the_folds(void) {
    static sticky_world self;
    world_open(&self);
    TEST_CHECK(lines_at(&self, 2U * WORLD_ROW, NULL).rows_count == 2);
    const blk_edit edit = {.start = 1, .end = 1, .text = (const uint8_t *)"!", .text_bytes = 1};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
    const blk_frame frame = lines_at(&self, 2U * WORLD_ROW, NULL);
    view_world_row_is(&frame, 0, "a!");
    // Without folds there are none.
    blk_folds_destroy(self.folds);
    self.folds = NULL;
    TEST_CHECK(lines_at(&self, 2U * WORLD_ROW, NULL).rows_count == 0);
    world_close(&self);
}

// Until the steps of the folds, a key that joins the first lines of two leaves both in one line.
static void two_that_start_in_one_line_are_one(void) {
    static const uint32_t kinds[] = {BLK_DO_DELETE_RIGHT, BLK_DO_DELETE_LINES, BLK_DO_JOIN_LINES};
    static const char shown[] = "a\n b\n  c\n   d\n   e\n   f\n   g\n   h\n   i\n   j\n   k\n   l";
    for (uint32_t index = 0; index < sizeof(kinds) / sizeof(kinds[0]); index += 1) {
        for (uint32_t top = 0; top < 4U * WORLD_ROW; top += 1) {
            static sticky_world self;
            world_open_text(&self, shown, BLK_WRAP_OFF);
            view_world_cursor(&self.world, 1); // The end of `a`.
            TEST_CHECK(view_world_run(&self.world, kinds[index], NULL) == BLK_OK);
            const blk_frame frame = lines_at(&self, top, NULL);
            for (uint32_t row = 1; row < frame.rows_count; row += 1) {
                TEST_CHECK(frame.rows[row].line > frame.rows[row - 1U].line);
            }
            world_close(&self);
        }
    }
}

static void what_is_asked_is_checked(void) {
    static sticky_world self;
    world_open(&self);
    blk_sticky *other = NULL;
    blk_sticky_options options = options_usual(&self);
    options.lines_max = BLK_STICKY_MAX + 1U;
    TEST_CHECK(blk_sticky_create(&options, &other) == BLK_INVALID);
    options = options_usual(&self);
    options.view = NULL;
    TEST_CHECK(blk_sticky_create(&options, &other) == BLK_INVALID);
    options = options_usual(&self);
    self.world.memory.fails_at = self.world.memory.allocations + 1U;
    TEST_CHECK(blk_sticky_create(&options, &other) == BLK_OUT_OF_MEMORY);
    self.world.memory.fails_at = 0;
    options.lines_max = 1;
    TEST_CHECK(blk_sticky_create(&options, &other) == BLK_OK);
    blk_frame frame = {.size = 1};
    TEST_CHECK(blk_sticky_frame(other, &frame, NULL) == BLK_INVALID);
    TEST_CHECK(lines_at(&self, 2U * WORLD_ROW, NULL).rows_count == 2);
    frame.size = sizeof(frame);
    TEST_CHECK(blk_sticky_frame(other, &frame, NULL) == BLK_OK);
    TEST_CHECK(frame.rows_count == 1);
    blk_sticky_destroy(other);
    world_close(&self);
}

// The app hides the first line of a block, as an editor of differences does: that line has no row
// to stay at the top (#79).
static void one_that_is_hidden(void) {
    static sticky_world self;
    world_open(&self);
    TEST_CHECK(blk_view_lines_hide(self.world.view, 1, 2) == BLK_OK);
    blk_frame frame = lines_at(&self, WORLD_ROW, NULL);
    TEST_CHECK(frame.rows_count == 1);
    view_world_row_is(&frame, 0, "a");
    TEST_CHECK(blk_view_lines_show(self.world.view, 0, 10) == BLK_OK);
    // One inside of the hidden one is still there.
    TEST_CHECK(blk_view_lines_hide(self.world.view, 0, 1) == BLK_INVALID ||
               lines_at(&self, WORLD_ROW, NULL).rows_count > 0);
    world_close(&self);
}

// Far away, the lines where the blocks start are measured now, and what is below them moves.
static void after_a_jump(void) {
    static char letters[60000];
    uint32_t size = 0;
    for (uint32_t method = 0; method < 4; method += 1) {
        for (uint32_t line = 0; line < 120; line += 1) {
            // Wrapped in five rows, and the first one of each method in less of them.
            const uint32_t columns = line == 0 ? 90U : 98U;
            letters[size] = ' ';
            letters[size + 1U] = line == 0 ? 'm' : ' ';
            for (uint32_t at = 2; at < columns; at += 1) letters[size + at] = 'x';
            letters[size + columns] = '\n';
            size += columns + 1U;
        }
    }
    letters[size] = 0;
    static sticky_world self;
    uint32_t moved = 0;
    for (uint32_t jump = 1; jump < 40; jump += 1) {
        world_open_text(&self, letters, BLK_WRAP_ON);
        TEST_CHECK(blk_view_scroll_set(self.world.view, UINT64_C(500) * jump, 0) == BLK_OK);
        const blk_frame seen = view_world_frame(&self.world);
        blk_frame frame = {.size = sizeof(frame)};
        TEST_CHECK(blk_sticky_frame(self.sticky, &frame, NULL) == BLK_OK);
        if (frame.rows_count > 0) TEST_CHECK(frame.rows[0].top == frame.scroll_top);
        moved += frame.scroll_top != seen.scroll_top ? 1U : 0U;
        world_close(&self);
    }
    TEST_CHECK(moved > 0);
}

// Gives each letter its width until there is a frame.
static blk_frame frame_measured(blk_view *view) {
    blk_frame frame = {.size = sizeof(frame)};
    while (blk_view_frame(view, &frame) == BLK_NEEDS_WIDTHS) {
        blk_letter_width letters[8];
        const uint32_t missing = blk_view_widths_missing(view, letters, 8);
        TEST_CHECK(missing > 0);
        const uint32_t count = missing < 8 ? missing : 8;
        for (uint32_t at = 0; at < count; at += 1) letters[at].width = 12;
        TEST_CHECK(blk_view_widths_set(view, letters, count) == BLK_OK);
    }
    TEST_CHECK(frame.rows_count > 0);
    return frame;
}

// Which row is the first one after the widths come, if somebody asked for these lines before.
static uint32_t row_after(uint64_t top, bool is_asking) {
    static sticky_world self;
    static char wrapped[8001];
    uint32_t bytes = 0;
    for (uint32_t line = 0; line < 80; line += 1) {
        const uint32_t letters = line % 3U == 0 ? 90U : 5U;
        for (uint32_t at = 0; at < letters; at += 1) wrapped[bytes++] = at == 0 ? ' ' : 'a';
        wrapped[bytes++] = '\n';
    }
    wrapped[bytes] = 0;
    world_open_text(&self, wrapped, BLK_WRAP_ON);
    blk_view_settings settings = view_world_settings();
    settings.height = (uint32_t)(8U * WORLD_ROW);
    settings.wrap = BLK_WRAP_ON;
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    TEST_CHECK(blk_view_settings_set(self.world.view, &settings) == BLK_OK);
    (void)frame_measured(self.world.view);
    TEST_CHECK(blk_view_scroll_set(self.world.view, top, 0) == BLK_OK);
    (void)frame_measured(self.world.view);
    settings.row_height = 4;
    TEST_CHECK(blk_view_settings_set(self.world.view, &settings) == BLK_OK);
    blk_view_widths_clear(self.world.view);
    blk_frame frame = {.size = sizeof(frame)};
    if (is_asking) {
        TEST_CHECK(blk_sticky_frame(self.sticky, &frame, NULL) == BLK_NEEDS_WIDTHS);
    }
    frame = frame_measured(self.world.view);
    const uint32_t row = (frame.rows[0].line * 100U) + frame.rows[0].row_in_line;
    world_close(&self);
    return row;
}

// Without the widths they answer nothing, and the screen stays where it was (#34).
static void they_do_not_scroll(void) {
    for (uint64_t top = 9; top < 1500U; top += 101U) {
        TEST_CHECK(row_after(top, true) == row_after(top, false));
    }
}

// Blocks one inside of another, each one with a first line of so many letters, and after them some
// short lines of the last one.
#define NESTED_MAX 8U
#define NESTED_SHORT 40U

static const char *nested_text(uint32_t blocks, uint32_t letters) {
    static char shown[(NESTED_MAX * 400016U) + (NESTED_SHORT * 16U)];
    uint32_t size = 0;
    TEST_CHECK(blocks <= NESTED_MAX);
    TEST_CHECK(letters <= 400000);
    for (uint32_t block = 0; block < blocks; block += 1) {
        memset(&shown[size], ' ', block);
        size += block;
        shown[size] = (char)('A' + block);
        memset(&shown[size + 1U], 'x', letters);
        size += letters + 1U;
        shown[size++] = '\n';
    }
    for (uint32_t line = 0; line < NESTED_SHORT; line += 1) {
        memset(&shown[size], ' ', blocks);
        size += blocks;
        shown[size++] = 'y';
        shown[size++] = '\n';
    }
    shown[size] = 0;
    return shown;
}

// The projection keeps four lines of more than 64 KB. With more of them, looking at one makes a
// guess of another, and the rows below it get other numbers (#359).
static void the_first_lines_are_very_long(void) {
    static const uint32_t letters[] = {30000, 70000, 400000};
    static sticky_world self;
    for (uint32_t index = 0; index < sizeof(letters) / sizeof(letters[0]); index += 1) {
        for (uint32_t blocks = 3; blocks <= NESTED_MAX; blocks += 1) {
            if (letters[index] == 400000 && blocks != 5 && blocks != NESTED_MAX) continue;
            const char *shown = nested_text(blocks, letters[index]);
            world_open_text(&self, shown, BLK_WRAP_ON);
            blk_view_settings settings = view_world_settings();
            settings.height = (uint32_t)(31U * WORLD_ROW); // Eight lines are a quarter.
            settings.wrap = BLK_WRAP_ON;
            TEST_CHECK(blk_view_settings_set(self.world.view, &settings) == BLK_OK);
            blk_sticky_destroy(self.sticky);
            blk_sticky_options options = options_usual(&self);
            options.lines_max = BLK_STICKY_MAX;
            TEST_CHECK(blk_sticky_create(&options, &self.sticky) == BLK_OK);
            const uint64_t place = strlen(shown) - ((uint64_t)(blocks + 2U) * 20U);
            TEST_CHECK(
                blk_view_reveal(self.world.view, place, place, BLK_REVEAL_CENTER, 0) == BLK_OK);
            (void)view_world_frame(&self.world);
            blk_frame frame = {.size = sizeof(frame)};
            TEST_CHECK(blk_sticky_frame(self.sticky, &frame, NULL) == BLK_OK);
            TEST_CHECK(frame.rows_count == blocks);
            for (uint32_t row = 0; row < blocks; row += 1) {
                TEST_CHECK(frame.rows[row].line == row);
                TEST_CHECK(frame.rows[row].row_in_line == 0);
                TEST_CHECK(frame.text[frame.rows[row].text + row] == (uint8_t)('A' + row));
                TEST_CHECK(frame.rows[row].top == frame.scroll_top + (row * WORLD_ROW));
            }
            world_close(&self);
        }
    }
}

// A block of four lines at the start whose rows have a height of their own, at a pixel. The row
// that stays has it too, and goes up with the end of the block, and no more than to the start of
// everything (#264).
static void low_block_check(
    sticky_world *self, uint32_t rows, uint32_t own, uint32_t space, uint64_t top) {
    const uint64_t end = space + ((uint64_t)rows * own);
    TEST_CHECK(blk_view_scroll_set(self->world.view, top, 0) == BLK_OK);
    TEST_CHECK(view_world_frame(&self->world).scroll_top == top);
    blk_frame frame = {.size = sizeof(frame)};
    TEST_CHECK(blk_sticky_frame(self->sticky, &frame, NULL) == BLK_OK);
    if (top <= space || top > end) { // There it is just over the screen.
        TEST_CHECK(frame.rows_count == 0);
        return;
    }
    TEST_CHECK(frame.rows_count == 1);
    TEST_CHECK(frame.rows[0].line == 0);
    TEST_CHECK(frame.rows[0].height == own);
    TEST_CHECK(frame.rows[0].top == (top < end - own ? top : end - own));
}

static void the_rows_of_a_block_have_their_height(void) {
    static const uint32_t percents[] = {100, 90, 250, 50, 20};
    static const uint32_t spaces[] = {0, 3, 30};
    for (uint32_t index = 0; index < 30U; index += 1) {
        const uint32_t percent = percents[index % 5U];
        const uint32_t space = spaces[index / 10U];
        const bool is_folded = index % 10U < 5U;
        static sticky_world self;
        world_open_text(&self, "a\n b\n c\n d\ne\nf\ng\nh\ni\nj\nk\nl\nm\nn\no\np", BLK_WRAP_OFF);
        blk_view_settings settings = view_world_settings();
        settings.row_height = LOW_ROW;
        settings.height = 8U * LOW_ROW;
        settings.space_top = space;
        TEST_CHECK(blk_view_settings_set(self.world.view, &settings) == BLK_OK);
        blk_mark tall;
        TEST_CHECK(blk_view_tall_add(
                       self.world.view, 0, 9, BLK_ROW_PARTS * percent / 100U, &tall) == BLK_OK);
        const blk_folds_command fold = {
            .size = sizeof(fold), .kind = BLK_FOLDS_DO_FOLD_ALL, .levels = 1};
        if (is_folded) TEST_CHECK(blk_folds_do(self.folds, &fold) == BLK_OK);
        const uint32_t own = LOW_ROW * percent / 100U;
        const uint32_t rows = is_folded ? 1 : 4;
        for (uint64_t top = 0; top < space + (rows * own) + LOW_ROW; top += 1) {
            low_block_check(&self, rows, own, space, top);
        }
        world_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(they_go_over_the_view),
        TEST_CASE(one_with_its_own_height),
        TEST_CASE(they_follow_the_text_and_the_folds),
        TEST_CASE(two_that_start_in_one_line_are_one),
        TEST_CASE(what_is_asked_is_checked),
        TEST_CASE(one_that_is_hidden),
        TEST_CASE(after_a_jump),
        TEST_CASE(they_do_not_scroll),
        TEST_CASE(the_first_lines_are_very_long),
        TEST_CASE(the_rows_of_a_block_have_their_height),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
