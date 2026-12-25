// The letters of each row and its hints, as Monaco has them.
#include "view/row_text.h"

#include "base/arena.h"
#include "json.h"
#include "test.h"
#include "view/line_walk.h"
#include "view/projection.h"
#include "view/recorded_rows.h"
#include "view/row_pieces.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define ROW_MAX 4096U

static recorded_rows recorded;
static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_pieces[1U << 16U];

// The hints of a row, against the ones that the list has after the decorations.
static void hints_check(const bk_view_row *row, uint32_t list) {
    bk_arena arena = bk_arena_open(memory_of_pieces, sizeof(memory_of_pieces));
    const bk_row_pieces_limits limits = {.items_max = 4, .looks_max = 16, .marks_max = 16};
    bk_row_pieces pieces = bk_row_pieces_create(&arena, &limits);
    bk_row_text_hints(&recorded.projection, row, row->bytes, &pieces);
    uint32_t found = 0;
    for (uint32_t index = 0; json_item(&recorded.record, list, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(&recorded.record, list, index);
        const uint32_t look = recorded_number(&recorded, item, 2);
        if (look < recorded.decorations_count) continue;
        TEST_CHECK(found < pieces.marks_count);
        const bk_row_mark *mark = &pieces.marks[found];
        TEST_CHECK(mark->look == look);
        TEST_CHECK(mark->range.start == recorded_number(&recorded, item, 0));
        TEST_CHECK(mark->range.end == recorded_number(&recorded, item, 1));
        const bool is_width = recorded_number(&recorded, item, 3) == 4;
        TEST_CHECK(mark->kind == (is_width ? BK_ROW_MARK_WIDTH : BK_ROW_MARK_TEXT));
        found += 1;
    }
    TEST_CHECK(found == pieces.marks_count);
}

static void the_rows_of_monaco(void) {
    static uint8_t text[ROW_MAX];
    static char expected[ROW_MAX];
    recorded_open(&recorded);
    uint32_t rows_all = 0;
    while (recorded_next(&recorded)) {
        const uint32_t rows = recorded_member(&recorded, 0, "rows");
        const uint32_t count = bk_projection_rows(&recorded.projection);
        TEST_CHECK(json_item(&recorded.record, rows, count) == JSON_NONE);
        for (uint32_t index = 0; index < count; index += 1) {
            const uint32_t item = json_item(&recorded.record, rows, index);
            TEST_CHECK(item != JSON_NONE);
            const bk_view_row row = bk_projection_row(&recorded.projection, index);
            const uint32_t bytes = bk_row_text_copy(&recorded.projection, &row, text, ROW_MAX);
            const uint32_t expected_bytes = json_text(
                &recorded.record, recorded_member(&recorded, item, "text"), expected, ROW_MAX);
            TEST_CHECK(bytes == expected_bytes && bytes == row.bytes);
            TEST_CHECK(memcmp(text, expected, bytes) == 0);
            int64_t value = 0;
            TEST_CHECK(
                json_integer(&recorded.record, recorded_member(&recorded, item, "width"), &value));
            TEST_CHECK(row.width_before == (uint64_t)value * RECORDED_NARROW);
            TEST_CHECK(
                json_integer(&recorded.record, recorded_member(&recorded, item, "blanks"), &value));
            TEST_CHECK(row.start_width == (uint64_t)value * RECORDED_NARROW);
            hints_check(&row, recorded_member(&recorded, item, "inline"));
            rows_all += 1;
        }
    }
    TEST_CHECK(rows_all > 2000);
}

// Each width, against adding the letters one by one with the widths that Monaco recorded: the ones
// of a row together are what its line has before the next one.
static void the_widths_of_the_rows(void) {
    static uint8_t text[ROW_MAX];
    recorded_open(&recorded);
    uint32_t places = 0;
    while (recorded_next(&recorded)) {
        bk_projection *projection = &recorded.projection;
        const uint32_t count = bk_projection_rows(projection);
        for (uint32_t index = 0; index < count; index += 1) {
            uint64_t next = 0;
            bk_view_row row = bk_projection_row(projection, index);
            if (!row.is_last) next = bk_projection_row(projection, index + 1U).width_before;
            row = bk_projection_row(projection, index);
            const uint32_t bytes = bk_row_text_copy(projection, &row, text, ROW_MAX);
            const bk_row_letters letters = {
                .projection = projection, .row = &row, .text = text, .bytes = bytes};
            bool is_rough = false;
            TEST_CHECK(bk_row_width_before(&letters, 0, &is_rough) == row.start_width);
            const uint64_t width = bk_row_width(&letters, &is_rough);
            if (!row.is_last && projection->hints.marks.count == 0) {
                TEST_CHECK(width == row.start_width + next - row.width_before);
            }
            uint64_t last = row.start_width;
            uint32_t at = 0;
            while (at < bytes) {
                at += bk_line_letter_bytes(&text[at], bytes - at);
                const uint64_t before = bk_row_width_before(&letters, at, &is_rough);
                TEST_CHECK(before >= last && before <= width);
                const uint32_t found = bk_row_at_width(&letters, before, &is_rough);
                TEST_CHECK(bk_row_width_before(&letters, found, &is_rough) == before);
                last = before;
                places += 1;
            }
            TEST_CHECK(!is_rough);
        }
    }
    TEST_CHECK(places > 18000);
}

// Going to the right of a row, from the last question, and also back.
static void the_widths_from_the_last_question(void) {
    static uint8_t text[ROW_MAX];
    static bk_row_letter each[ROW_MAX];
    recorded_open(&recorded);
    uint32_t places = 0;
    while (recorded_next(&recorded)) {
        bk_projection *projection = &recorded.projection;
        const uint32_t count = bk_projection_rows(projection);
        for (uint32_t index = 0; index < count; index += 1) {
            const bk_view_row row = bk_projection_row(projection, index);
            const uint32_t bytes = bk_row_text_copy(projection, &row, text, ROW_MAX);
            const bk_row_letters letters = {
                .projection = projection, .row = &row, .text = text, .bytes = bytes};
            bool is_rough = false;
            // One by one, without any fast way.
            const uint32_t count_each = bk_row_letters_copy(&letters, 0, each, ROW_MAX, &is_rough);
            const bool has_hints = projection->line.rows.hints_count > 0;
            uint32_t letter = 0;
            bk_row_near near = {.is_there = false};
            bk_row_near jumping = {.is_there = false};
            for (uint32_t at = 0; at <= bytes; at += 1) {
                const uint64_t width = bk_row_width_before(&letters, at, &is_rough);
                while (letter < count_each && each[letter].range.end <= at) letter += 1;
                const uint64_t end = letter > 0 ? each[letter - 1U].right : row.start_width;
                TEST_CHECK(width == end || has_hints);
                TEST_CHECK(bk_row_width_near(&letters, at, &near, &is_rough) == width);
                TEST_CHECK(bk_row_width_near(&letters, at, &near, &is_rough) == width);
                const uint32_t other = at * 7U % (bytes + 1U);
                const uint64_t there = bk_row_width_before(&letters, other, &is_rough);
                TEST_CHECK(bk_row_width_near(&letters, other, &jumping, &is_rough) == there);
                const uint64_t all = bk_row_width(&letters, &is_rough);
                TEST_CHECK(bk_row_width_rest(&letters, &near, &is_rough) == all);
                places += 1;
            }
            TEST_CHECK(!is_rough);
        }
    }
    TEST_CHECK(places > 18000);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_rows_of_monaco),
        TEST_CASE(the_widths_of_the_rows),
        TEST_CASE(the_widths_from_the_last_question),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
