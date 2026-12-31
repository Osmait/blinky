// The object of a view, with only `blinky.h`: its settings, what a command leaves on the screen,
// scrolling and the widths of the letters.
#define LETTERS_MAX 64U
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LINE_BYTES UINT64_C(4) // Of `view_world_lines`.

static void it_is_made_once(void) {
    view_world self;
    view_world_open(&self, "one\ntwo", NULL);
    const blk_view_options options = view_world_options(&self);
    blk_view *other = NULL;
    TEST_CHECK(blk_view_create(&options, &other) == BLK_BUSY);
    TEST_CHECK(other == NULL);
    blk_view_destroy(self.view);
    TEST_CHECK(self.memory.alive == 2);
    // Without memory there is no view, and the editor is as it was.
    self.memory.fails_at = self.memory.allocations + 1U;
    TEST_CHECK(blk_view_create(&options, &other) == BLK_OUT_OF_MEMORY);
    self.memory.fails_at = 0;
    TEST_CHECK(view_world_run(&self, BLK_DO_DOWN, NULL) == BLK_OK);
    TEST_CHECK(blk_view_create(&options, &self.view) == BLK_OK);
    view_world_close(&self);
}

static void refused_as(view_world *self, const blk_view_options *options, blk_result expected) {
    blk_view *other = NULL;
    TEST_CHECK(blk_view_create(options, &other) == expected);
    TEST_CHECK(other == NULL);
    TEST_CHECK(self->memory.alive == 2);
}

static void refused(view_world *self, const blk_view_options *options) {
    refused_as(self, options, BLK_INVALID);
}

static void what_is_refused(void) {
    view_world self;
    view_world_open(&self, "one", NULL);
    blk_view_destroy(self.view);
    blk_view_options options = view_world_options(&self);
    options.size = (uint32_t)offsetof(blk_view_options, bidi_bytes_max) - 1U; // The first ones.
    refused(&self, &options);
    options = view_world_options(&self);
    self.settings.size = 0;
    refused(&self, &options);
    options = view_world_options(&self);
    self.settings.row_height = 0;
    refused(&self, &options);
    options = view_world_options(&self);
    self.settings.control = 0;
    refused(&self, &options);
    options = view_world_options(&self);
    self.settings.units = 1025;
    refused(&self, &options);
    options = view_world_options(&self);
    self.settings.wrap = BLK_WRAP_INHERIT;
    refused_as(&self, &options, BLK_UNSUPPORTED);
    options = view_world_options(&self);
    self.settings.width = 65536;
    refused(&self, &options);
    options = view_world_options(&self);
    self.settings.flags = 2U * BLK_VIEW_KEEPS_BREAKS;
    refused_as(&self, &options, BLK_UNSUPPORTED);
    options = view_world_options(&self);
    self.settings.break_after = (blk_piece){.text = (const uint8_t *)"\xFF", .text_bytes = 1};
    refused(&self, &options);
    options = view_world_options(&self);
    options.settings = NULL; // Nobody else knows how large a letter is.
    refused(&self, &options);
    // Not enough for the zones and the longest text.
    options = view_world_options(&self);
    options.spans_max = 64;
    refused(&self, &options);
    // The sum that the header says (#302).
    options = view_world_options(&self);
    options.zones_max = 3;
    const uint64_t bytes = bk_api_document(self.document)->limits.text_bytes_max;
    const uint32_t least = (4U * options.zones_max) + (uint32_t)(bytes / 65535U) + 6U;
    options.spans_max = least - 1U;
    refused(&self, &options);
    options.spans_max = least;
    TEST_CHECK(blk_view_create(&options, &self.view) == BLK_OK);
    blk_view_destroy(self.view);
    options = view_world_options(&self);
    options.editor = NULL;
    refused(&self, &options);
    options = view_world_options(&self);
    TEST_CHECK(blk_view_create(&options, &self.view) == BLK_OK);
    view_world_close(&self);
}

static void other_settings(void) {
    view_world self;
    view_world_open(&self, "aaaa bbbb cccc dddd eeee", NULL);
    TEST_CHECK(view_world_info(&self).rows_count == 1);
    TEST_CHECK(view_world_info(&self).wrap_column == 0);
    blk_view_settings settings = view_world_settings();
    settings.wrap = BLK_WRAP_ON;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
    blk_view_info info = view_world_info(&self);
    TEST_CHECK(info.rows_count == 2);
    TEST_CHECK(info.is_wrapping_at_width == 1);
    TEST_CHECK(info.wrap_column > 0 && info.wrap_column <= info.columns_seen);
    settings.wrap = BLK_WRAP_COLUMN;
    settings.wrap_column = 5;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
    info = view_world_info(&self);
    TEST_CHECK(info.wrap_column == 5);
    TEST_CHECK(info.is_wrapping_at_width == 0);
    TEST_CHECK(info.rows_count == 5);
    settings.row_height = 0;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_INVALID);
    TEST_CHECK(view_world_info(&self).rows_count == 5);
    // A row ends after a space, unless the app has other letters for it.
    settings = view_world_settings();
    settings.wrap = BLK_WRAP_COLUMN;
    settings.wrap_column = 6;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
    blk_frame frame = view_world_frame(&self);
    view_world_row_is(&frame, 0, "aaaa ");
    settings.break_after = (blk_piece){.text = (const uint8_t *)"x", .text_bytes = 1};
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
    frame = view_world_frame(&self);
    view_world_row_is(&frame, 0, "aaaa b");
    view_world_close(&self);
}

static void a_tab_of_the_editor(void) {
    view_world self;
    view_world_open(&self, "\tx", NULL);
    blk_view_box box = {.size = sizeof(box)};
    TEST_CHECK(blk_view_box_get(self.view, 1, 0, &box) == BLK_OK);
    TEST_CHECK(box.left == 4U * WORLD_COLUMN);
    const blk_editor_settings settings = {.size = sizeof(settings), .tab_size = 8};
    TEST_CHECK(blk_editor_settings_set(self.editor, &settings) == BLK_OK);
    TEST_CHECK(blk_view_box_get(self.view, 1, 0, &box) == BLK_OK);
    TEST_CHECK(box.left == 8U * WORLD_COLUMN);
    view_world_close(&self);
}

// Every command leaves its cursor on the screen with a row below it, also an undo of the app.
static void what_a_command_shows(void) {
    view_world self;
    view_world_open(&self, view_world_lines(100), NULL);
    TEST_CHECK(view_world_info(&self).scroll_top == 0);
    blk_editor_focus_set(self.editor, 1); // Undo gives the cursors back to who writes.
    TEST_CHECK(view_world_run(&self, BLK_DO_BOTTOM, NULL) == BLK_OK);
    TEST_CHECK(view_world_info(&self).scroll_top == 96U * WORLD_ROW);
    TEST_CHECK(view_world_run(&self, BLK_DO_TYPE, "x") == BLK_OK);
    TEST_CHECK(blk_view_scroll_set(self.view, 0, 0) == BLK_OK);
    TEST_CHECK(view_world_info(&self).scroll_top == 0);
    TEST_CHECK(view_world_run(&self, BLK_DO_TYPE, "y") == BLK_OK);
    TEST_CHECK(view_world_info(&self).scroll_top == 96U * WORLD_ROW);
    TEST_CHECK(view_world_run(&self, BLK_DO_TOP, NULL) == BLK_OK);
    TEST_CHECK(view_world_info(&self).scroll_top == 0);
    TEST_CHECK(blk_document_undo(self.document, NULL) == BLK_OK);
    TEST_CHECK(view_world_info(&self).scroll_top == 96U * WORLD_ROW);
    view_world_close(&self);
}

static blk_result page_down(view_world *self) {
    const blk_editor_command command = {
        .size = sizeof(command), .kind = BLK_DO_DOWN, .flags = BLK_HOW_PAGED};
    return blk_editor_do(self->editor, &command, NULL);
}

static void a_page_is_what_is_seen(void) {
    view_world self;
    view_world_open(&self, view_world_lines(50), NULL);
    TEST_CHECK(view_world_info(&self).page_size == 3);
    TEST_CHECK(view_world_info(&self).rows_seen == 5);
    TEST_CHECK(page_down(&self) == BLK_OK);
    blk_selection one;
    TEST_CHECK(blk_editor_selections(self.editor, &one, 1) == 1);
    TEST_CHECK(one.cursor == 3U * LINE_BYTES);
    blk_view_settings settings = view_world_settings();
    settings.height = (10U * WORLD_ROW) + 1U;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
    TEST_CHECK(view_world_info(&self).rows_seen == 10);
    TEST_CHECK(page_down(&self) == BLK_OK);
    TEST_CHECK(blk_editor_selections(self.editor, &one, 1) == 1);
    TEST_CHECK(one.cursor == 11U * LINE_BYTES);
    // The one of the editor goes first.
    const blk_editor_settings own = {.size = sizeof(own), .page_size = 1};
    TEST_CHECK(blk_editor_settings_set(self.editor, &own) == BLK_OK);
    TEST_CHECK(page_down(&self) == BLK_OK);
    TEST_CHECK(blk_editor_selections(self.editor, &one, 1) == 1);
    TEST_CHECK(one.cursor == 12U * LINE_BYTES);
    view_world_close(&self);
}

static void what_the_app_shows(void) {
    view_world self;
    view_world_open(&self, view_world_lines(100), NULL);
    const uint64_t place = 50U * LINE_BYTES;
    TEST_CHECK(blk_view_reveal(self.view, place, place, BLK_REVEAL_TOP, 0) == BLK_OK);
    TEST_CHECK(view_world_info(&self).scroll_top == 50U * WORLD_ROW);
    TEST_CHECK(blk_view_reveal(self.view, place, place, BLK_REVEAL_CENTER, 0) == BLK_OK);
    const uint64_t top = view_world_info(&self).scroll_top;
    TEST_CHECK(top > 46U * WORLD_ROW && top < 50U * WORLD_ROW);
    TEST_CHECK(blk_view_reveal(self.view, 1, 0, 0, 0) == BLK_INVALID);
    TEST_CHECK(blk_view_reveal(self.view, 0, 5000, 0, 0) == BLK_INVALID);
    TEST_CHECK(blk_view_reveal(self.view, 0, 0, 7, 0) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_view_reveal(self.view, 0, 0, 0, 8) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_view_scroll_set(self.view, UINT64_MAX, UINT64_MAX) == BLK_OK);
    TEST_CHECK(view_world_info(&self).scroll_top == 99U * WORLD_ROW);
    TEST_CHECK(view_world_info(&self).scroll_left == 0);
    view_world_close(&self);
}

static blk_letter_width letter_of(const char *text, uint32_t width) {
    blk_letter_width letter = {.text_bytes = (uint32_t)strlen(text), .width = width};
    TEST_CHECK(letter.text_bytes <= sizeof(letter.text));
    memcpy(letter.text, text, letter.text_bytes);
    return letter;
}

// Gives every letter that is missing its width, `i` narrower than the others, until there is a
// frame.
static blk_frame frame_measured(view_world *self) {
    blk_frame frame = {.size = sizeof(frame)};
    for (uint32_t turn = 0; turn < 32; turn += 1) {
        const blk_result result = blk_view_frame(self->view, &frame);
        if (result == BLK_OK) return frame;
        TEST_CHECK(result == BLK_NEEDS_WIDTHS);
        blk_letter_width letters[8];
        const uint32_t missing = blk_view_widths_missing(self->view, letters, 8);
        TEST_CHECK(missing > 0);
        const uint32_t count = missing < 8 ? missing : 8;
        for (uint32_t at = 0; at < count; at += 1) {
            TEST_CHECK(letters[at].text_bytes == 1);
            letters[at].width = letters[at].text[0] == 'i' ? 4 : 12;
        }
        TEST_CHECK(blk_view_widths_set(self->view, letters, count) == BLK_OK);
    }
    TEST_CHECK(false);
    return frame;
}

static void letters_of_the_app(void) {
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    view_world_open(&self, "iiii\nmmmm", &settings);
    blk_frame frame = {.size = sizeof(frame)};
    TEST_CHECK(blk_view_frame(self.view, &frame) == BLK_NEEDS_WIDTHS);
    TEST_CHECK(frame.rows == NULL);
    TEST_CHECK(blk_view_widths_missing(self.view, NULL, 0) > 0);
    frame = frame_measured(&self);
    TEST_CHECK(blk_view_widths_missing(self.view, NULL, 0) == 0);
    TEST_CHECK(frame.rows[0].width == 16);
    TEST_CHECK(frame.rows[1].width == 48);
    TEST_CHECK(view_world_info(&self).width == 40);
    const blk_letter_width wide = letter_of("m", 400);
    TEST_CHECK(blk_view_widths_set(self.view, &wide, 1) == BLK_OK);
    frame = view_world_frame(&self);
    TEST_CHECK(frame.rows[1].width == 1600);
    TEST_CHECK(view_world_info(&self).width == 400);
    // Another font: it asks for all of them again.
    blk_view_widths_clear(self.view);
    TEST_CHECK(blk_view_frame(self.view, &frame) == BLK_NEEDS_WIDTHS);
    frame = frame_measured(&self);
    TEST_CHECK(frame.rows[1].width == 48);
    view_world_close(&self);
}

// A frame with the loop of `docs/guide/frame.md`, where a letter is so wide. Adds how many times
// the widths were forgotten.
static blk_frame frame_with_room(view_world *self, uint32_t width, uint32_t *cleared) {
    blk_frame frame = {.size = sizeof(frame)};
    bool has_cleared = false;
    for (uint32_t turn = 0; turn < 64; turn += 1) {
        const blk_result result = blk_view_frame(self->view, &frame);
        blk_letter_width letters[64];
        const uint32_t missing = blk_view_widths_missing(self->view, letters, 64);
        const uint32_t count = missing < 64 ? missing : 64;
        for (uint32_t at = 0; at < count; at += 1) letters[at].width = width;
        TEST_CHECK(blk_view_widths_set(self->view, letters, count) == BLK_OK);
        if (result == BLK_NEEDS_WIDTHS) continue;
        TEST_CHECK(result == BLK_OK && frame.widths_left_out <= frame.left_out);
        if (frame.widths_left_out == 0 || has_cleared) return frame;
        has_cleared = true;
        *cleared += 1;
        blk_view_widths_clear(self->view);
    }
    TEST_CHECK(false);
    return frame;
}

// So many lines of so many letters, and each letter is there only once.
static const char *letters_all_different(uint32_t lines, uint32_t letters) {
    static char text[16384];
    uint32_t bytes = 0;
    for (uint32_t at = 0; at < lines * letters; at += 1) {
        const uint32_t letter = 0x4E00U + at;
        TEST_CHECK(bytes + 5U <= sizeof(text) && letter < 0x9FFFU);
        text[bytes] = (char)(0xE0U | (letter >> 12U));
        text[bytes + 1U] = (char)(0x80U | ((letter >> 6U) & 0x3FU));
        text[bytes + 2U] = (char)(0x80U | (letter & 0x3FU));
        bytes += 3;
        if (at % letters == letters - 1U) text[bytes] = '\n';
        if (at % letters == letters - 1U) bytes += 1;
    }
    text[bytes] = 0;
    return text;
}

// The table has room for 128 letters, and the text has 400: the screen goes over all of them and
// back, and each row is as wide as its letters (#814).
static void a_screen_that_goes_over_all_the_letters(void) {
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    view_world_open(&self, letters_all_different(40, 10), &settings);
    uint32_t cleared = 0;
    for (uint32_t turn = 0; turn < 80; turn += 1) {
        const uint32_t line = turn < 40 ? turn : 79U - turn;
        (void)blk_view_scroll_set(self.view, (uint64_t)line * WORLD_ROW, 0);
        const blk_frame frame = frame_with_room(&self, 7, &cleared);
        TEST_CHECK(frame.rows_count > 0 && frame.left_out == 0); // The screen has less than 128.
        for (uint32_t row = 0; row < frame.rows_count; row += 1) {
            TEST_CHECK(frame.rows[row].width == (uint64_t)frame.rows[row].bytes / 3U * 7U);
        }
    }
    TEST_CHECK(cleared > 0 && cleared < 20); // Only when the table is full.
    view_world_close(&self);
}

// Paragraphs of 110 letters that wrap, and that are not as wide as the ones without room. What the
// command had to show is on the screen after the widths were forgotten too (#817).
static void a_cursor_that_is_seen_with_the_right_widths(void) {
    static const uint32_t widths[] = {20, 30, 9}; // The usual one is 16.
    for (uint32_t width = 0; width < 3; width += 1) {
        view_world self;
        blk_view_settings settings = view_world_settings();
        settings.flags |= BLK_VIEW_MEASURES_LETTERS;
        settings.wrap = BLK_WRAP_ON;
        view_world_open(&self, letters_all_different(30, 110), &settings);
        uint32_t cleared = 0;
        (void)frame_with_room(&self, widths[width], &cleared);
        for (uint32_t turn = 0; turn < 56; turn += 1) {
            const uint32_t kind = turn % 2U == 0 ? BLK_DO_LINE_END : BLK_DO_DOWN;
            blk_result done = view_world_run(&self, kind, NULL);
            while (done == BLK_NEEDS_WIDTHS) {
                (void)frame_with_room(&self, widths[width], &cleared);
                done = view_world_run(&self, kind, NULL);
            }
            TEST_CHECK(done == BLK_OK);
            // An app may say again where the screen is, and that is no one who scrolls.
            const blk_view_info info = view_world_info(&self);
            if (turn % 4U < 2U) {
                (void)blk_view_scroll_set(self.view, info.scroll_top, info.scroll_left);
            }
            const blk_frame frame = frame_with_room(&self, widths[width], &cleared);
            TEST_CHECK(frame.cursors_count == 1);
        }
        TEST_CHECK(cleared > 10);
        view_world_close(&self);
    }
}

// Somebody who scrolls away after the command stays there.
static void a_screen_that_somebody_took_from_the_cursor(void) {
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    view_world_open(&self, letters_all_different(100, 20), &settings);
    uint32_t cleared = 0;
    (void)frame_with_room(&self, 18, &cleared);
    for (uint32_t turn = 1; turn < 20; turn += 1) {
        while (view_world_run(&self, BLK_DO_DOWN, NULL) == BLK_NEEDS_WIDTHS) {
            (void)frame_with_room(&self, 18, &cleared);
        }
        TEST_CHECK(blk_view_scroll_set(self.view, (turn * 4U + 20U) * WORLD_ROW, 0) == BLK_OK);
        const blk_frame frame = frame_with_room(&self, 18, &cleared);
        TEST_CHECK(frame.scroll_top == (turn * 4U + 20U) * WORLD_ROW);
        TEST_CHECK(frame.cursors_count == 0);
    }
    TEST_CHECK(cleared > 5);
    view_world_close(&self);
}

// The widths of the same font are forgotten and come back, so the screen stays as far to the right
// as a line that was seen before allows. And nobody finds more room there than that line takes.
static void a_screen_that_stays_to_the_right(void) {
    static char text[20000];
    memset(text, 'a', 100);
    text[100] = '\n';
    const char *letters = letters_all_different(200, 20);
    memcpy(&text[101], letters, strlen(letters) + 1U);
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    view_world_open(&self, text, &settings);
    uint32_t cleared = 0;
    (void)frame_with_room(&self, 10, &cleared);
    TEST_CHECK(view_world_info(&self).width == 250); // 100 letters of 10 units.
    TEST_CHECK(blk_view_scroll_set(self.view, 0, 200) == BLK_OK);
    for (uint32_t turn = 1; turn < 100; turn += 1) {
        const blk_view_info info = view_world_info(&self);
        TEST_CHECK(info.scroll_left == 200);
        (void)blk_view_scroll_set(self.view, turn * WORLD_ROW, info.scroll_left);
        const blk_frame frame = frame_with_room(&self, 10, &cleared);
        TEST_CHECK(frame.scroll_left == 200 && frame.scroll_top == turn * WORLD_ROW);
        TEST_CHECK(view_world_info(&self).width == 250);
    }
    TEST_CHECK(cleared > 5);
    // Another font: nobody knows how wide that line is with it.
    blk_view_widths_clear(self.view);
    TEST_CHECK(frame_with_room(&self, 10, &cleared).scroll_left < 200);
    view_world_close(&self);
}

// Rows of 20 letters of 9 units take 45 pixels. What the ones without room would take, 80, does not
// stay as the width of the text.
static void a_text_that_is_as_wide_as_its_letters(void) {
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    view_world_open(&self, letters_all_different(100, 20), &settings);
    uint32_t cleared = 0;
    for (uint32_t turn = 0; turn < 90; turn += 1) {
        (void)blk_view_scroll_set(self.view, turn * WORLD_ROW, 0);
        (void)frame_with_room(&self, 9, &cleared);
        TEST_CHECK(view_world_info(&self).width == 45);
    }
    TEST_CHECK(cleared > 5);
    view_world_close(&self);
}

static void letters_that_are_refused(void) {
    view_world self;
    view_world_open(&self, "a", NULL);
    blk_letter_width letter = letter_of("a", 9);
    TEST_CHECK(blk_view_widths_set(self.view, &letter, 1) == BLK_UNSUPPORTED);
    blk_view_settings settings = view_world_settings();
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
    TEST_CHECK(blk_view_widths_set(self.view, &letter, 1) == BLK_OK);
    TEST_CHECK(view_world_frame(&self).rows[0].width == 9);
    // If one is refused the others are as they were.
    blk_letter_width two[2] = {letter_of("a", 10), letter_of("\t", 9)};
    TEST_CHECK(blk_view_widths_set(self.view, two, 2) == BLK_INVALID);
    TEST_CHECK(view_world_frame(&self).rows[0].width == 9);
    two[1] = letter_of("b", 9);
    two[1].text_bytes = 33;
    TEST_CHECK(blk_view_widths_set(self.view, two, 2) == BLK_INVALID);
    TEST_CHECK(view_world_frame(&self).rows[0].width == 9);
    two[1] = letter_of("b", 9);
    TEST_CHECK(blk_view_widths_set(self.view, two, 2) == BLK_OK);
    TEST_CHECK(view_world_frame(&self).rows[0].width == 10);
    // With room for 128, none of these comes in.
    static blk_letter_width many[128];
    for (uint32_t at = 0; at < 128; at += 1) {
        const char text[] = {(char)(0xC4U + (at / 64U)), (char)(0x80U + (at % 64U)), '\0'};
        many[at] = letter_of(text, 5);
    }
    TEST_CHECK(blk_view_widths_set(self.view, many, 128) == BLK_LIMIT_REACHED);
    TEST_CHECK(blk_view_widths_missing(self.view, NULL, 0) == 0);
    // `a` and `b` have theirs.
    many[0] = letter_of("a", 11);
    many[1] = letter_of("b", 11);
    TEST_CHECK(blk_view_widths_set(self.view, many, 128) == BLK_OK);
    TEST_CHECK(view_world_frame(&self).rows[0].width == 11);
    letter.font = 4;
    TEST_CHECK(blk_view_widths_set(self.view, &letter, 1) == BLK_INVALID);
    view_world_close(&self);
}

// Without a width, a command does nothing and a reveal waits.
static void what_waits_for_a_width(void) {
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    settings.wrap = BLK_WRAP_ON;
    view_world_open(&self, view_world_lines(100), &settings);
    (void)frame_measured(&self);
    blk_view_widths_clear(self.view);
    const uint64_t place = 80U * LINE_BYTES;
    TEST_CHECK(blk_view_reveal(self.view, place, place, BLK_REVEAL_TOP, 0) == BLK_NEEDS_WIDTHS);
    TEST_CHECK(blk_view_scroll_set(self.view, 0, 0) == BLK_NEEDS_WIDTHS);
    TEST_CHECK(blk_view_reveal(self.view, place, place, BLK_REVEAL_TOP, 0) == BLK_NEEDS_WIDTHS);
    blk_view_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_view_info_get(self.view, &info) == BLK_NEEDS_WIDTHS);
    const blk_frame frame = frame_measured(&self);
    TEST_CHECK(frame.scroll_top == 80U * WORLD_ROW);
    view_world_row_is(&frame, 0, "080");
    view_world_close(&self);
}

// Lines of other lengths, so a guess of how many rows they have is wrong.
static const char *lines_uneven(void) {
    static char text[20001];
    test_random random = {.state = 7};
    uint32_t bytes = 0;
    while (bytes < 19800U) {
        const uint32_t letters = test_random_next(&random) % 8U == 0 ? 150U : 9U;
        for (uint32_t at = 0; at < letters; at += 1) text[bytes++] = (char)('a' + (at % 20U));
        text[bytes++] = '\n';
    }
    text[bytes] = 0;
    return text;
}

// Where the screen starts after the app gives the widths, if it asked for something without them.
static uint64_t place_after(uint64_t top, uint32_t asked) {
    static view_world self;
    blk_view_settings settings = view_world_settings();
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    settings.wrap = BLK_WRAP_ON;
    view_world_open(&self, lines_uneven(), &settings);
    (void)frame_measured(&self);
    while (blk_view_scroll_set(self.view, top, 0) == BLK_NEEDS_WIDTHS) (void)frame_measured(&self);
    (void)frame_measured(&self);
    settings.row_height = 4; // So what stays is some rows above the screen.
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
    blk_view_widths_clear(self.view);
    blk_view_info info = {.size = sizeof(info)};
    uint32_t count = 0;
    if (asked == 1) TEST_CHECK(blk_view_info_get(self.view, &info) == BLK_NEEDS_WIDTHS);
    if (asked == 2) {
        TEST_CHECK(blk_view_near(self.view, 0, NULL, 0, &count) == BLK_NEEDS_WIDTHS);
    }
    const blk_frame frame = frame_measured(&self);
    const uint64_t place = (UINT64_C(100000) * frame.rows[0].line) + frame.rows[0].row_in_line;
    view_world_close(&self);
    return place;
}

// Who only asks for something does not move the screen, also without the widths to answer (#34).
static void asking_does_not_scroll(void) {
    for (uint64_t top = 0; top < 8400U; top += 409U) {
        const uint64_t expected = place_after(top, 0);
        TEST_CHECK(place_after(top, 1) == expected);
        TEST_CHECK(place_after(top, 2) == expected);
    }
}

#define LONG_LETTERS 33000U
#define LONG_TEXT_MAX (UINT32_C(200) * 1024U)

// Many letters of 3 bytes, and then code with tabs, all in one line.
static uint32_t long_line_fill(char *text) {
    static const char code[] = "\tif (a) { b(c, d); }\t";
    uint32_t bytes = 0;
    for (uint32_t letter = 0; letter < LONG_LETTERS; letter += 1) {
        memcpy(&text[bytes], "中", 3);
        bytes += 3U;
    }
    for (uint32_t piece = 0; piece < 2000U; piece += 1) {
        memcpy(&text[bytes], code, sizeof(code) - 1U);
        bytes += (uint32_t)sizeof(code) - 1U;
    }
    TEST_CHECK(bytes < LONG_TEXT_MAX);
    text[bytes] = 0;
    return bytes;
}

// Looking for the zones of a long line counts more of it, and then its rows are others (#5).
static void the_row_of_a_place_is_not_an_old_one(void) {
    static char text[LONG_TEXT_MAX];
    const uint32_t bytes = long_line_fill(text);
    for (uint32_t width = 0; width < 60U; width += 1) {
        view_world self;
        blk_view_settings settings = view_world_settings();
        settings.wrap = BLK_WRAP_ON;
        settings.width = 100;
        view_world_open(&self, text, &settings);
        const blk_zone zone = {.size = sizeof(zone), .place = 30000, .height = 20};
        blk_mark added;
        TEST_CHECK(blk_view_zone_add(self.view, &zone, &added) == BLK_OK);
        (void)view_world_frame(&self);
        settings.width = 60U + (width * 3U);
        TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
        const uint64_t place = bytes - 500U;
        blk_view_box box = {.size = sizeof(box)};
        blk_view_box again = {.size = sizeof(again)};
        if (width % 2U == 1U) {
            TEST_CHECK(blk_view_box_get(self.view, place, 0, &box) == BLK_OK);
            TEST_CHECK(blk_view_box_get(self.view, place, 0, &again) == BLK_OK);
            TEST_CHECK(box.row == again.row);
            TEST_CHECK(box.top == again.top);
        }
        view_world_cursor(&self, place);
        TEST_CHECK(blk_view_reveal(self.view, place, place + 10U, 0, 0) == BLK_OK);
        const uint64_t top = view_world_info(&self).scroll_top;
        TEST_CHECK(blk_view_box_get(self.view, place, 0, &box) == BLK_OK);
        TEST_CHECK(box.top >= top);
        TEST_CHECK(box.top + box.height <= top + settings.height);
        view_world_close(&self);
    }
}

#define VIEWS 16U

// Each view is one of the objects that follow a document (#63).
static void sixteen_views_over_one_document(void) {
    static view_world worlds[VIEWS];
    view_world_open(&worlds[0], "one\ntwo\nthree", NULL);
    for (uint32_t at = 1; at < VIEWS; at += 1) {
        worlds[at] = (view_world){.document = worlds[0].document};
        const blk_editor_options editor = {.size = sizeof(editor),
            .cursors_max = WORLD_CURSORS_MAX,
            .allocator = app_allocator(&worlds[at].memory),
            .document = worlds[at].document};
        TEST_CHECK(blk_editor_create(&editor, &worlds[at].editor) == BLK_OK);
        const blk_view_options options = view_world_options(&worlds[at]);
        TEST_CHECK(blk_view_create(&options, &worlds[at].view) == BLK_OK);
    }
    // And as many objects of others.
    static blk_decorations *decorations[VIEWS];
    const blk_allocator allocator = app_allocator(&worlds[0].memory);
    for (uint32_t at = 0; at < VIEWS; at += 1) {
        TEST_CHECK(
            blk_decorations_create(&allocator, worlds[0].document, 1, &decorations[at]) == BLK_OK);
    }
    blk_decorations *more = NULL;
    TEST_CHECK(
        blk_decorations_create(&allocator, worlds[0].document, 1, &more) == BLK_LIMIT_REACHED);
    for (uint32_t at = 0; at < VIEWS; at += 1) {
        const blk_frame before = view_world_frame(&worlds[at]);
        view_world_row_is(&before, 0, at == 0 ? "one" : "x");
        view_world_cursor(&worlds[at], 0);
        TEST_CHECK(view_world_run(&worlds[at], BLK_DO_TYPE, "x\n") == BLK_OK);
        const blk_frame frame = view_world_frame(&worlds[at]);
        view_world_row_is(&frame, 0, "x");
    }
    for (uint32_t at = 0; at < VIEWS; at += 1) blk_decorations_destroy(decorations[at]);
    for (uint32_t at = 1; at < VIEWS; at += 1) {
        blk_view_destroy(worlds[at].view);
        blk_editor_destroy(worlds[at].editor);
        TEST_CHECK(worlds[at].memory.alive == 0);
    }
    view_world_close(&worlds[0]);
}

// A ghost text comes and goes with each key. What is before it stays where it is (#32).
static void a_hint_does_not_move_the_screen(void) {
    static char text[LONG_TEXT_MAX];
    const uint32_t bytes = long_line_fill(text);
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.wrap = BLK_WRAP_ON;
    settings.width = 100;
    view_world_open(&self, text, &settings);
    const uint64_t place = bytes - 20000U;
    view_world_cursor(&self, place);
    TEST_CHECK(blk_view_reveal(self.view, place, place, 0, 0) == BLK_OK);
    (void)view_world_frame(&self);
    while (blk_view_step(self.view) == 0) continue;
    const blk_frame frame = view_world_frame(&self);
    const uint32_t row = frame.rows[0].row_in_line;
    const uint64_t top = view_world_info(&self).scroll_top;
    for (uint32_t turn = 0; turn < 4; turn += 1) {
        const blk_hint hint = {.size = sizeof(hint),
            .start = place + 200U,
            .end = place + 200U,
            .text = {.text = (const uint8_t *)"ghost", .text_bytes = 5}};
        blk_mark added;
        TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_OK);
        TEST_CHECK(view_world_frame(&self).rows[0].row_in_line == row);
        TEST_CHECK(view_world_info(&self).scroll_top == top);
        TEST_CHECK(blk_view_hint_remove(self.view, added) == BLK_OK);
        TEST_CHECK(view_world_frame(&self).rows[0].row_in_line == row);
        TEST_CHECK(view_world_info(&self).scroll_top == top);
    }
    view_world_close(&self);
}

// More long lines on the screen than the ones that are kept: each one takes the place of another,
// so their rows may never settle (#166).
static void ten_long_lines_are_seen(void) {
    enum { LINES = 10, LINE_LETTERS = 23400 };
    static char text[(LINES * ((3 * LINE_LETTERS) + 1)) + 1];
    uint32_t seed = 7;
    size_t size = 0;
    for (uint32_t line = 0; line < LINES; line += 1) {
        for (uint32_t letter = 0; letter < LINE_LETTERS; letter += 1) {
            seed = (seed * 1103515245U) + 12345U;
            const uint32_t chance = (seed >> 16U) % 4000U;
            // Chinese letters, and some blanks so that the rows are not all of the same width.
            if (chance < 100U) {
                text[size] = ' ';
                size += 1;
                continue;
            }
            memcpy(&text[size],
                (const char[]){(char)0xE4, (char)(0x80U | (chance % 64U)), (char)0x80}, 3);
            size += 3;
        }
        text[size] = '\n';
        size += 1;
    }
    text[size] = 0;
    blk_view_settings settings = view_world_settings();
    settings.units = 1;
    settings.narrow = 1;
    settings.wide = 2;
    settings.control = 1;
    settings.row_height = 1;
    settings.wrap = BLK_WRAP_ON;
    // Where the first one went on for ever, and the second one asked for a row that was not there.
    static const struct {
        uint32_t width;
        uint32_t height;
        uint32_t part; // Of 40.
    } screens[] = {{960, 270, 14}, {2285, 300, 24}};
    for (uint32_t screen = 0; screen < 2; screen += 1) {
        view_world self;
        view_world_open(&self, text, NULL);
        settings.width = screens[screen].width;
        settings.height = screens[screen].height;
        blk_view_destroy(self.view);
        blk_view_options options = view_world_options(&self);
        self.settings = settings;
        options.rows_max = settings.height;
        TEST_CHECK(blk_view_create(&options, &self.view) == BLK_OK);
        uint64_t at = (uint64_t)size * screens[screen].part / 40U;
        while (((uint8_t)text[at] & 0xC0U) == 0x80U) at -= 1;
        TEST_CHECK(blk_view_reveal(self.view, at, at, BLK_REVEAL_CENTER, 0) == BLK_OK);
        // Not all of the letters of the second one have room.
        blk_frame frame = {.size = sizeof(frame)};
        TEST_CHECK(blk_view_frame(self.view, &frame) == BLK_OK);
        // The end of the text is on the second screen, and nothing is after it.
        TEST_CHECK(frame.rows_count > 200);
        for (uint32_t row = 1; row < frame.rows_count; row += 1) {
            TEST_CHECK(frame.rows[row].row == frame.rows[row - 1U].row + 1U);
        }
        view_world_close(&self);
    }
}

// More long lines around the screen than the view keeps.
static void many_long_lines_are_near(void) {
    static char text[(20U * 12001U) + 1U];
    memset(text, 'a', sizeof(text) - 1U);
    for (uint32_t line = 1; line <= 20U; line += 1) text[(line * 12001U) - 1U] = '\n';
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.wrap = BLK_WRAP_ON;
    settings.width = 10000U * (uint32_t)WORLD_COLUMN;
    view_world_open(&self, text, &settings);
    for (uint64_t top = 0; top < 400U; top += 70U) {
        TEST_CHECK(blk_view_scroll_set(self.view, top, 0) == BLK_OK);
        uint32_t count = 0;
        blk_range ranges[8];
        TEST_CHECK(blk_view_near(self.view, 0, ranges, 8, &count) == BLK_OK);
        TEST_CHECK(count > 0);
    }
    view_world_close(&self);
}

// A letter without room is as wide as a normal one, and each frame that has it says so (#67).
static void more_letters_than_there_is_room_for(void) {
    static view_world self;
    view_world_open(&self, "abcd\nxyzw\n\n\n\n\n\n\n", NULL);
    blk_view_destroy(self.view);
    blk_view_options options = view_world_options(&self);
    self.settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    options.letters_max = 4;
    TEST_CHECK(blk_view_create(&options, &self.view) == BLK_OK);
    // Each row is made again, so it is told again.
    for (uint32_t turn = 0; turn < 3; turn += 1) {
        const blk_frame frame = frame_measured(&self);
        TEST_CHECK(frame.rows[0].width == 48);
        TEST_CHECK(frame.rows[1].width == 32);
        TEST_CHECK(frame.left_out == 4 && frame.widths_left_out == 4);
    }
    // The app forgets the ones that are not seen any more, and then the others have room.
    TEST_CHECK(blk_view_lines_hide(self.view, 0, 1) == BLK_OK);
    TEST_CHECK(frame_measured(&self).left_out == 4);
    blk_view_widths_clear(self.view);
    const blk_frame frame = frame_measured(&self);
    TEST_CHECK(frame.rows[0].width == 48);
    TEST_CHECK(frame.left_out == 0 && frame.widths_left_out == 0);
    view_world_close(&self);
}

// Without the option nobody waits for a width, also if somebody did before (#67).
static void nothing_is_missing_without_the_option(void) {
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    view_world_open(&self, "abc", &settings);
    blk_frame frame = {.size = sizeof(frame)};
    TEST_CHECK(blk_view_frame(self.view, &frame) == BLK_NEEDS_WIDTHS);
    blk_letter_width letter;
    TEST_CHECK(blk_view_widths_missing(self.view, &letter, 1) == 3);
    settings.flags = 0;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
    TEST_CHECK(blk_view_widths_missing(self.view, &letter, 1) == 0);
    TEST_CHECK(view_world_frame(&self).rows[0].width == 24);
    settings.flags = BLK_VIEW_MEASURES_LETTERS;
    TEST_CHECK(blk_view_settings_set(self.view, &settings) == BLK_OK);
    TEST_CHECK(frame_measured(&self).rows[0].width == 36);
    view_world_close(&self);
}

static void what_nobody_saw_is_measured(void) {
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.wrap = BLK_WRAP_COLUMN;
    settings.wrap_column = 2;
    view_world_open(&self, view_world_lines(400), &settings);
    uint32_t steps = 0;
    while (blk_view_step(self.view) == 0) {
        steps += 1;
        TEST_CHECK(steps < 1000);
    }
    TEST_CHECK(view_world_info(&self).rows_count == 800);
    view_world_close(&self);
}

// The highest rows that there may be, with more lines than a text of a person has (#37).
static void a_text_as_high_as_it_can_be(void) {
    static view_world self;
    self = (view_world){.memory = {.allocations = 0}};
    const uint64_t lines = UINT64_C(17000000);
    uint8_t *text = malloc((size_t)lines);
    TEST_CHECK(text != NULL);
    memset(text, '\n', (size_t)lines);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = app_allocator(&self.memory),
        .text = text,
        .text_bytes = lines,
        .text_bytes_max = lines + 65536U};
    TEST_CHECK(blk_document_create(&document, &self.document) == BLK_OK);
    free(text);
    const blk_editor_options editor = {.size = sizeof(editor),
        .cursors_max = 1,
        .allocator = app_allocator(&self.memory),
        .document = self.document};
    TEST_CHECK(blk_editor_create(&editor, &self.editor) == BLK_OK);
    blk_view_options options = view_world_options(&self);
    self.settings.row_height = 65535;
    TEST_CHECK(blk_view_create(&options, &self.view) == BLK_OK);
    TEST_CHECK(view_world_info(&self).height >= (lines + 1U) * 65535U);
    TEST_CHECK(blk_view_reveal(self.view, lines, lines, 0, 0) == BLK_OK);
    const blk_frame frame = view_world_frame(&self);
    TEST_CHECK(frame.rows[frame.rows_count - 1U].line == lines);
    view_world_close(&self);
}

// Any number in a limit is taken or refused, and it never ends the program (#70).
static void any_limit_is_good_or_not(void) {
    static view_world self;
    view_world_open(&self, "a", NULL);
    blk_view_destroy(self.view);
    blk_view_options options = view_world_options(&self);
    uint32_t *const limits[] = {&options.spans_max, &options.zones_max, &options.tall_max,
        &options.hints_max, &options.hint_bytes_max, &options.letters_max, &options.rows_max,
        &options.text_bytes_max, &options.row_bytes_max, &options.pieces_max, &options.tokens_max,
        &options.decorations_max, &options.selections_max, &options.guides_max,
        &options.bidi_bytes_max};
    for (uint32_t index = 0; index < sizeof(limits) / sizeof(limits[0]); index += 1) {
        const uint32_t usual = *limits[index];
        for (uint32_t least = 1; least <= 9U; least += 1) {
            *limits[index] = least;
            const blk_result made = blk_view_create(&options, &self.view);
            // The spans depend on the zones, the letters of a row on its settings, and the ones
            // that are ordered are at least a row.
            const bool may_refuse = limits[index] == &options.spans_max ||
                                    limits[index] == &options.row_bytes_max ||
                                    limits[index] == &options.bidi_bytes_max;
            TEST_CHECK(made == BLK_OK || (may_refuse && made == BLK_INVALID));
            if (made == BLK_OK) blk_view_destroy(self.view);
        }
        *limits[index] = UINT32_MAX;
        TEST_CHECK(blk_view_create(&options, &self.view) == BLK_INVALID);
        *limits[index] = usual;
    }
    TEST_CHECK(blk_view_create(&options, &self.view) == BLK_OK);
    view_world_close(&self);
}

// The letters of a row of a frame, one after the other, where the row says that they are.
static uint32_t letters_check(view_world *self, const blk_frame_row *row, blk_row_letter *all) {
    uint32_t count = 0;
    TEST_CHECK(blk_view_letters(self->view, row->row, 0, all, LETTERS_MAX, &count) == BLK_OK);
    TEST_CHECK(count <= LETTERS_MAX);
    uint32_t at = 0;
    uint64_t left = row->start_width;
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(all[index].range.start == at && all[index].left == left);
        TEST_CHECK(all[index].range.end >= at && all[index].right >= left);
        at = all[index].range.end;
        left = all[index].right;
        // Asked apart, it is the same one.
        blk_row_letter one = {.left = 0};
        uint32_t same = 0;
        TEST_CHECK(blk_view_letters(self->view, row->row, index, &one, 1, &same) == BLK_OK);
        TEST_CHECK(same == count && one.range.start == all[index].range.start);
        TEST_CHECK(one.left == all[index].left && one.right == all[index].right);
    }
    TEST_CHECK(at == row->bytes && left == row->width);
    return count;
}

// Every letter but the blanks has the width that the app says, whatever is joined to it.
static blk_frame frame_of_fours(view_world *self) {
    blk_frame frame = {.size = sizeof(frame)};
    blk_result result = blk_view_frame(self->view, &frame);
    for (uint32_t turn = 0; turn < 8 && result == BLK_NEEDS_WIDTHS; turn += 1) {
        blk_letter_width letters[LETTERS_MAX];
        const uint32_t count = blk_view_widths_missing(self->view, letters, LETTERS_MAX);
        TEST_CHECK(count > 0 && count <= LETTERS_MAX);
        for (uint32_t at = 0; at < count; at += 1) letters[at].width = 4;
        TEST_CHECK(blk_view_widths_set(self->view, letters, count) == BLK_OK);
        result = blk_view_frame(self->view, &frame);
    }
    TEST_CHECK(result == BLK_OK);
    return frame;
}

// The texts of #74: an app knows where each letter is without splitting them.
static void where_each_letter_is(void) {
    static const struct {
        const char *text;
        uint32_t letters;
    } texts[] = {
        {"", 0},
        {"go \xF0\x9F\x87\xA9\xF0\x9F\x87\xB4 x", 6},
        {"\ta\tb", 4},
        {"e\xCC\x81n", 2},
        {"\xE4\xBD\xA0\xE5\xA5\xBD!", 3},
        {"\xE0\xB8\xA0\xE0\xB8\xB2\xE0\xB8\xA9\xE0\xB8\xB2\xE0\xB9\x84\xE0\xB8\x97\xE0\xB8\xA2"
         "\xE0\xB8\x97\xE0\xB8\xB5\xE0\xB9\x88\xE0\xB8\x99\xE0\xB8\xB5\xE0\xB9\x88",
            9},
    };
    blk_view_settings settings = view_world_settings();
    const uint32_t units = settings.units;
    const uint32_t count = sizeof(texts) / sizeof(texts[0]);
    for (uint32_t turn = 0; turn < 2U * count; turn += 1) {
        const uint32_t index = turn / 2U;
        const bool is_measured = turn % 2U == 1;
        settings.flags = view_world_settings().flags;
        if (is_measured) settings.flags |= BLK_VIEW_MEASURES_LETTERS;
        view_world self;
        view_world_open(&self, texts[index].text, &settings);
        const blk_frame frame = is_measured ? frame_of_fours(&self) : view_world_frame(&self);
        blk_row_letter all[LETTERS_MAX];
        TEST_CHECK(letters_check(&self, &frame.rows[0], all) == texts[index].letters);
        for (uint32_t at = 0; at < texts[index].letters; at += 1) {
            blk_view_box box = {.size = sizeof(box)};
            TEST_CHECK(blk_view_box_get(self.view, all[at].range.start, 0, &box) == BLK_OK);
            TEST_CHECK((uint64_t)box.left * units == all[at].left);
            const uint8_t first = frame.text[all[at].range.start];
            const bool is_blank = first == ' ' || first == '\t';
            if (is_measured && !is_blank) TEST_CHECK(all[at].right - all[at].left == 4);
        }
        view_world_close(&self);
    }
}

// A frame gives the first letters of a long row, and these are the same ones.
static void the_letters_of_a_row_that_is_cut(void) {
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.row_bytes_max = 5;
    view_world_open(&self,
        "ab\xE4\xBD\xA0"
        "cd\nab\xE4\xBD\xA0\xE5\xA5\xBD",
        &settings);
    const blk_frame frame = view_world_frame(&self);
    blk_row_letter all[LETTERS_MAX];
    for (uint32_t row = 0; row < 2; row += 1) {
        TEST_CHECK((frame.rows[row].flags & BLK_FRAME_ROW_IS_CUT) != 0);
        TEST_CHECK(frame.rows[row].bytes == 5);
        TEST_CHECK(letters_check(&self, &frame.rows[row], all) == 3);
    }
    view_world_close(&self);
}

// A byte of the row is not one of the text any more, and a hint with a width is one letter.
static void where_the_letters_of_a_hint_are(void) {
    view_world self;
    blk_view_settings settings = view_world_settings();
    settings.wrap = BLK_WRAP_COLUMN;
    settings.wrap_column = 8;
    view_world_open(&self, "ab cd ef gh ij", &settings);
    blk_hint hint = {.size = sizeof(hint),
        .start = 1,
        .end = 1,
        .text = {.text = (const uint8_t *)"xyz", .text_bytes = 3}};
    blk_mark added;
    TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_OK);
    hint = (blk_hint){.size = sizeof(hint), .start = 4, .end = 4, .width = 5U * settings.units};
    TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_OK);
    const blk_frame frame = view_world_frame(&self);
    TEST_CHECK(frame.rows_count > 1);
    blk_row_letter all[LETTERS_MAX];
    uint32_t empty = 0;
    for (uint32_t index = 0; index < frame.rows_count; index += 1) {
        const uint32_t count = letters_check(&self, &frame.rows[index], all);
        for (uint32_t at = 0; at < count; at += 1) {
            if (all[at].range.start < all[at].range.end) continue;
            TEST_CHECK(all[at].right - all[at].left == hint.width);
            empty += 1;
        }
    }
    TEST_CHECK(empty == 1);
    uint32_t count = 9;
    TEST_CHECK(blk_view_letters(self.view, 99, 0, all, 1, &count) == BLK_INVALID && count == 0);
    view_world_close(&self);
}

#define LONG_APART_MAX 8U
#define LONG_APART_BYTES 70000U
#define SHORT_APART 30U
#define LONG_APART_COLUMNS 99U
#define LONG_APART_WIDTH 200U

// Asks for a place in the middle of each long line, in turns.
static uint64_t boxes_ask(view_world *self, const uint64_t *places, uint32_t lines, bool paints) {
    for (uint32_t line = 0; line < lines; line += 1) {
        blk_view_box box = {.size = sizeof(box)};
        TEST_CHECK(blk_view_box_get(self->view, places[line], 0, &box) == BLK_OK);
        if (paints) (void)view_world_frame(self);
    }
    return view_world_info(self).height;
}

// Each long line is forgotten when others come, and the lines beside it kept its rows, so the text
// was higher after each question (#360). What is not walked yet of a long line is a guess, and
// each question makes it better, up to the rows that there are.
static void asking_for_boxes_does_not_grow(void) {
    static char text[(LONG_APART_MAX * (LONG_APART_BYTES + 1U + (SHORT_APART * 2U))) + 1U];
    static const uint32_t counts[] = {4, 5, LONG_APART_MAX};
    for (uint32_t index = 0; index < 3; index += 1) {
        const uint32_t lines = counts[index];
        uint64_t places[LONG_APART_MAX];
        uint32_t size = 0;
        for (uint32_t line = 0; line < lines; line += 1) {
            for (uint32_t one = 0; one < SHORT_APART; one += 1) {
                text[size++] = 'y';
                text[size++] = '\n';
            }
            places[line] = size + (LONG_APART_BYTES / 2U);
            memset(&text[size], 'x', LONG_APART_BYTES);
            size += LONG_APART_BYTES;
            text[size++] = '\n';
        }
        text[size] = 0;
        view_world self;
        blk_view_settings settings = view_world_settings();
        settings.wrap = BLK_WRAP_ON;
        settings.width = LONG_APART_WIDTH;
        view_world_open(&self, text, &settings);
        // A column of the width is free, and so is the last line.
        const uint64_t each = (LONG_APART_BYTES / LONG_APART_COLUMNS) + 1U;
        const uint64_t height = ((lines * (each + SHORT_APART)) + 1U) * WORLD_ROW;
        for (uint32_t turn = 0; turn < 8U; turn += 1) {
            const uint64_t last = boxes_ask(&self, places, lines, index == 1);
            TEST_CHECK(last <= height);
            TEST_CHECK(last + (height / 20U) >= height);
        }
        view_world_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(it_is_made_once),
        TEST_CASE(what_is_refused),
        TEST_CASE(other_settings),
        TEST_CASE(a_tab_of_the_editor),
        TEST_CASE(what_a_command_shows),
        TEST_CASE(a_page_is_what_is_seen),
        TEST_CASE(what_the_app_shows),
        TEST_CASE(letters_of_the_app),
        TEST_CASE(where_each_letter_is),
        TEST_CASE(the_letters_of_a_row_that_is_cut),
        TEST_CASE(where_the_letters_of_a_hint_are),
        TEST_CASE(a_screen_that_goes_over_all_the_letters),
        TEST_CASE(a_cursor_that_is_seen_with_the_right_widths),
        TEST_CASE(a_screen_that_somebody_took_from_the_cursor),
        TEST_CASE(a_screen_that_stays_to_the_right),
        TEST_CASE(a_text_that_is_as_wide_as_its_letters),
        TEST_CASE(letters_that_are_refused),
        TEST_CASE(what_waits_for_a_width),
        TEST_CASE(asking_does_not_scroll),
        TEST_CASE(more_letters_than_there_is_room_for),
        TEST_CASE(nothing_is_missing_without_the_option),
        TEST_CASE(the_row_of_a_place_is_not_an_old_one),
        TEST_CASE(a_hint_does_not_move_the_screen),
        TEST_CASE(sixteen_views_over_one_document),
        TEST_CASE(many_long_lines_are_near),
        TEST_CASE(ten_long_lines_are_seen),
        TEST_CASE(what_nobody_saw_is_measured),
        TEST_CASE(a_text_as_high_as_it_can_be),
        TEST_CASE(any_limit_is_good_or_not),
        TEST_CASE(asking_for_boxes_does_not_grow),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
