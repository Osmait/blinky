// What an app adds to a view, with only `blinky.h`: hidden lines, hints, zones and rows with their
// own height.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void lines_that_are_hidden(void) {
    view_world self;
    view_world_open(&self, view_world_lines(10), NULL);
    TEST_CHECK(blk_view_lines_hide(self.view, 1, 3) == BLK_OK);
    TEST_CHECK(view_world_info(&self).rows_count == 7);
    blk_frame frame = view_world_frame(&self);
    view_world_row_is(&frame, 0, "000");
    view_world_row_is(&frame, 1, "004");
    TEST_CHECK(frame.rows[1].line == 4);
    TEST_CHECK(blk_view_lines_show(self.view, 2, 1) == BLK_OK);
    frame = view_world_frame(&self);
    view_world_row_is(&frame, 1, "002");
    TEST_CHECK(blk_view_lines_hide(self.view, 0, 10) == BLK_INVALID);
    TEST_CHECK(blk_view_lines_hide(self.view, 9, 2) == BLK_INVALID);
    TEST_CHECK(blk_view_lines_hide(self.view, 10, 0) == BLK_INVALID);
    TEST_CHECK(blk_view_lines_show(self.view, 5, UINT32_MAX) == BLK_INVALID);
    view_world_close(&self);
}

static blk_hint hint_of(uint64_t place, const char *text, uint64_t bytes) {
    return (blk_hint){.size = sizeof(blk_hint),
        .start = place,
        .end = place,
        .look = 77,
        .text = {.text = (const uint8_t *)text, .text_bytes = bytes}};
}

static void hints_in_a_line(void) {
    view_world self;
    view_world_open(&self, "f(1)", NULL);
    blk_hint hint = hint_of(2, "x: ", 3);
    blk_mark added = {.index = 9};
    TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_OK);
    blk_frame frame = view_world_frame(&self);
    view_world_row_is(&frame, 0, "f(x: 1)");
    bool is_found = false;
    for (uint32_t at = 0; at < frame.pieces_count; at += 1) {
        const blk_row_piece *piece = &frame.pieces[at];
        if (piece->looks_count == 0) continue;
        TEST_CHECK(piece->range.start == 2 && piece->range.end == 5);
        TEST_CHECK(frame.looks[piece->looks] == 77);
        is_found = true;
    }
    TEST_CHECK(is_found);
    TEST_CHECK(blk_view_hint_remove(self.view, added) == BLK_OK);
    TEST_CHECK(blk_view_hint_remove(self.view, added) == BLK_NOTHING_TO_DO);
    frame = view_world_frame(&self);
    view_world_row_is(&frame, 0, "f(1)");
    view_world_close(&self);
}

// The rows of a hint are between two places that are one of the text, and the cursor is painted at
// one of them. The screen starts after its line, and it has to show that one, for who goes up into
// the hint and for an app that asks for the place.
static void a_cursor_beside_a_hint_of_rows(void) {
    static char letters[100];
    (void)memset(letters, 'h', sizeof(letters));
    const uint64_t line = 20; // The sixth one.
    for (uint32_t bytes = 3; bytes <= sizeof(letters); bytes += 7) {
        for (uint32_t column = 0; column <= 3U; column += 1) {
            view_world self;
            view_world_open(&self, view_world_lines(40), NULL);
            self.settings.wrap = BLK_WRAP_ON;
            TEST_CHECK(blk_view_settings_set(self.view, &self.settings) == BLK_OK);
            const blk_hint hint = hint_of(line + 1U, letters, bytes);
            blk_mark added;
            TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_OK);
            blk_view_box box = {.size = sizeof(box)};
            TEST_CHECK(blk_view_box_get(self.view, line + 4U, 0, &box) == BLK_OK);
            view_world_cursor(&self, line + 4U + column);
            TEST_CHECK(blk_view_scroll_set(self.view, box.top, 0) == BLK_OK);
            TEST_CHECK(view_world_info(&self).scroll_top == box.top);
            TEST_CHECK(view_world_run(&self, BLK_DO_UP, NULL) == BLK_OK);
            blk_frame frame = view_world_frame(&self);
            TEST_CHECK(frame.cursors_count == 1);
            const uint64_t top = frame.rows[frame.cursors[0].row].top;
            TEST_CHECK(top >= frame.scroll_top);
            TEST_CHECK(top + WORLD_ROW <= frame.scroll_top + self.settings.height);
            // An app asks for the place where the hint is, as when it goes to a definition.
            TEST_CHECK(blk_view_scroll_set(self.view, box.top, 0) == BLK_OK);
            const uint64_t place = line + 1U;
            TEST_CHECK(blk_view_reveal(self.view, place, place, BLK_REVEAL_NEAREST, 0) == BLK_OK);
            TEST_CHECK(blk_view_box_get(self.view, place, 0, &box) == BLK_OK);
            frame = view_world_frame(&self);
            TEST_CHECK(box.top >= frame.scroll_top);
            TEST_CHECK(box.top + box.height <= frame.scroll_top + self.settings.height);
            view_world_close(&self);
        }
    }
}

static void hints_that_are_refused(void) {
    view_world self;
    view_world_open(&self, "caf\xC3\xA9", NULL);
    blk_mark added;
    blk_hint hint = hint_of(4, "x", 1);
    TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_INVALID);
    hint = hint_of(6, "x", 1);
    TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_INVALID);
    hint = hint_of(0, "x\ny", 3);
    TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_INVALID);
    hint = hint_of(0, NULL, 0);
    TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_INVALID);
    hint = hint_of(0, "x", 1);
    hint.stops = 4;
    TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_UNSUPPORTED);
    hint = hint_of(0, "x", 1);
    hint.marks = 8;
    TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_UNSUPPORTED);
    hint = hint_of(0, "x", 1);
    hint.size = 0;
    TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_INVALID);
    hint = hint_of(0, "x", 1);
    for (uint32_t count = 0; count < 16; count += 1) {
        TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_OK);
    }
    TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_LIMIT_REACHED);
    view_world_close(&self);
}

static void zones_between_rows(void) {
    view_world self;
    view_world_open(&self, view_world_lines(10), NULL);
    const uint64_t height = view_world_info(&self).height;
    blk_zone zone = {.size = sizeof(zone), .place = 4, .height = 25, .min_width = 90, .look = 5};
    blk_mark added = {.index = 9};
    TEST_CHECK(blk_view_zone_add(self.view, &zone, &added) == BLK_OK);
    blk_frame frame = view_world_frame(&self);
    TEST_CHECK(frame.zones_count == 1);
    TEST_CHECK(frame.zones[0].zone.index == added.index && frame.zones[0].zone.age == added.age);
    TEST_CHECK(frame.zones[0].look == 5);
    TEST_CHECK(frame.zones[0].top == 2U * WORLD_ROW);
    TEST_CHECK(frame.zones[0].height == 25);
    TEST_CHECK(frame.rows[2].top == (2U * WORLD_ROW) + 25U);
    TEST_CHECK(view_world_info(&self).height == height + 25U);
    TEST_CHECK(view_world_info(&self).zones_width == 90);
    TEST_CHECK(blk_view_zone_change(self.view, added, 10) == BLK_OK);
    TEST_CHECK(blk_view_zone_change(self.view, added, 65536) == BLK_INVALID);
    TEST_CHECK(view_world_info(&self).height == height + 10U);
    TEST_CHECK(blk_view_zone_remove(self.view, added) == BLK_OK);
    TEST_CHECK(blk_view_zone_remove(self.view, added) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_view_zone_change(self.view, added, 10) == BLK_NOTHING_TO_DO);
    TEST_CHECK(view_world_info(&self).height == height);
    // Before everything, and in rows: its place is not read.
    zone.flags = BLK_ZONE_IS_FIRST | BLK_ZONE_IN_ROWS;
    zone.place = 5000;
    zone.height = BLK_ROW_PARTS * 3U / 2U;
    TEST_CHECK(blk_view_zone_add(self.view, &zone, &added) == BLK_OK);
    TEST_CHECK(blk_view_scroll_set(self.view, 0, 0) == BLK_OK);
    frame = view_world_frame(&self);
    TEST_CHECK(frame.rows[0].top == 15);
    zone.flags = 0;
    TEST_CHECK(blk_view_zone_add(self.view, &zone, &added) == BLK_INVALID);
    zone.place = 0;
    zone.flags = 16;
    TEST_CHECK(blk_view_zone_add(self.view, &zone, &added) == BLK_UNSUPPORTED);
    view_world_close(&self);
}

static void rows_with_their_height(void) {
    view_world self;
    view_world_open(&self, view_world_lines(10), NULL);
    blk_mark added = {.index = 9};
    TEST_CHECK(blk_view_tall_add(self.view, 4, 5, 2U * BLK_ROW_PARTS, &added) == BLK_OK);
    blk_frame frame = view_world_frame(&self);
    TEST_CHECK(frame.rows[1].height == 2U * WORLD_ROW);
    TEST_CHECK(frame.rows[2].top == 3U * WORLD_ROW);
    TEST_CHECK(blk_view_tall_remove(self.view, added) == BLK_OK);
    TEST_CHECK(blk_view_tall_remove(self.view, added) == BLK_NOTHING_TO_DO);
    frame = view_world_frame(&self);
    TEST_CHECK(frame.rows[1].height == WORLD_ROW);
    TEST_CHECK(blk_view_tall_add(self.view, 5, 4, BLK_ROW_PARTS, &added) == BLK_INVALID);
    TEST_CHECK(blk_view_tall_add(self.view, 4, 5, 0, &added) == BLK_INVALID);
    TEST_CHECK(blk_view_tall_add(self.view, 4, 5, UINT32_MAX, &added) == BLK_INVALID);
    view_world_close(&self);
}

// The start of a range that is hidden goes after the hint of the line above, and its end before it
// (#6).
static void a_hidden_range_beside_a_hint(void) {
    view_world self;
    view_world_open(&self, "abc\ndef\nghi", NULL);
    const blk_hint hint = hint_of(3, "hint", 4);
    blk_mark added = {.index = 9};
    TEST_CHECK(blk_view_hint_add(self.view, &hint, &added) == BLK_OK);
    TEST_CHECK(blk_view_lines_hide(self.view, 1, 1) == BLK_OK);
    TEST_CHECK(blk_view_reveal(self.view, 4, 6, 0, 0) == BLK_OK);
    TEST_CHECK(view_world_info(&self).scroll_top == 0);
    view_world_close(&self);
    // The hint takes several rows, and the start and the end are in different ones.
    blk_view_settings settings = view_world_settings();
    settings.wrap = BLK_WRAP_ON;
    view_world_open(&self, "abc\ndef\nghi", &settings);
    static const char words[] = "aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa";
    const blk_hint wide = hint_of(3, words, sizeof(words) - 1U);
    TEST_CHECK(blk_view_hint_add(self.view, &wide, &added) == BLK_OK);
    TEST_CHECK(blk_view_lines_hide(self.view, 1, 1) == BLK_OK);
    TEST_CHECK(view_world_info(&self).rows_count > 3);
    TEST_CHECK(blk_view_reveal(self.view, 4, 6, 0, 0) == BLK_OK);
    TEST_CHECK(view_world_info(&self).scroll_top == 0);
    view_world_close(&self);
}

static void at_the_start(view_world *self, const char *text, uint32_t flags) {
    const blk_edit edit = {.text = (const uint8_t *)text, .text_bytes = 5, .flags = flags};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self->document, &command, NULL) == BLK_OK);
}

// A formatter writes at the start of the file, and what is above the first line stays there (#105).
static void the_first_zone_stays_first(void) {
    view_world self;
    view_world_open(&self, "int a;\n", NULL);
    const blk_zone zone = {.size = sizeof(zone), .flags = BLK_ZONE_IS_FIRST, .height = 18};
    blk_mark first = {.index = 9};
    TEST_CHECK(blk_view_zone_add(self.view, &zone, &first) == BLK_OK);
    TEST_CHECK(view_world_frame(&self).rows[0].top == 18);
    at_the_start(&self, "// b\n", BLK_EDIT_MOVES_ANCHORS);
    blk_frame frame = view_world_frame(&self);
    TEST_CHECK(frame.zones_count == 1);
    TEST_CHECK(frame.zones[0].top == 0 && frame.zones[0].height == 18);
    TEST_CHECK(frame.rows[0].top == 18);
    blk_zone other = zone;
    other.height = 5;
    blk_mark second = {.index = 9};
    TEST_CHECK(blk_view_zone_add(self.view, &other, &second) == BLK_OK);
    TEST_CHECK(view_world_frame(&self).rows[0].top == 23);
    TEST_CHECK(blk_view_zone_change(self.view, first, 8) == BLK_OK);
    TEST_CHECK(view_world_frame(&self).rows[0].top == 13);
    TEST_CHECK(blk_view_zone_remove(self.view, first) == BLK_OK);
    frame = view_world_frame(&self);
    TEST_CHECK(frame.rows[0].top == 5 && frame.zones_count == 1);
    TEST_CHECK(blk_view_zone_remove(self.view, second) == BLK_OK);
    TEST_CHECK(view_world_frame(&self).rows[0].top == 0);
    view_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(lines_that_are_hidden),
        TEST_CASE(hints_in_a_line),
        TEST_CASE(a_cursor_beside_a_hint_of_rows),
        TEST_CASE(hints_that_are_refused),
        TEST_CASE(zones_between_rows),
        TEST_CASE(rows_with_their_height),
        TEST_CASE(a_hidden_range_beside_a_hint),
        TEST_CASE(the_first_zone_stays_first),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
