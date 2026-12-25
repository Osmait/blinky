// Where the decorations and the selections are in each row, as Monaco has them.
#include "view/row_marks.h"

#include "base/units.h"
#include "json.h"
#include "test.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/reader.h"
#include "view/decorations.h"
#include "view/layers.h"
#include "view/projection.h"
#include "view/recorded_rows.h"

#include <stdbool.h>
#include <stdint.h>

static recorded_rows recorded;

typedef struct part {
    uint32_t row_first;
    uint32_t start;
    uint32_t row_last;
    uint32_t end;
} part;

static part part_read(uint32_t list) {
    return (part){.row_first = recorded_number(&recorded, list, 0),
        .start = recorded_number(&recorded, list, 1),
        .row_last = recorded_number(&recorded, list, 2),
        .end = recorded_number(&recorded, list, 3)};
}

static uint32_t line_of(uint32_t byte) {
    const bk_reader reader = bk_document_reader(recorded.document);
    return bk_reader_place(&reader, (bk_byte){byte}).of[BK_SUM_BREAKS];
}

static bool is_seen(uint32_t line) {
    return bk_projection_is_seen(&recorded.projection, (bk_line){line});
}

// What Monaco has in a row, or nothing. What starts in a hidden line starts there at the end of the
// line above, and here it does not start in any row, unless it takes whole lines.
static void part_check(
    const bk_view_row *row, bk_mark_range range, uint32_t list, const bk_row_decoration *found) {
    const part expected = part_read(list);
    const uint32_t line_first = line_of(range.start);
    const bool is_hidden = !is_seen(line_first);
    const bool is_above = is_hidden && row->line < line_first;
    const bool is_here = !is_above && row->row >= expected.row_first &&
                         row->row <= expected.row_last;
    TEST_CHECK((found != NULL) == is_here);
    if (!is_here) return;
    const bool has_start = row->row == expected.row_first;
    const bool has_end = row->row == expected.row_last;
    TEST_CHECK(found->range.start == (has_start ? expected.start : 0));
    TEST_CHECK(found->range.end == (has_end ? expected.end : row->bytes));
    const bool is_whole = (found->decoration.flags & BK_DECORATION_WHOLE_LINE) != 0;
    const bool is_start_seen = !is_hidden || is_whole;
    TEST_CHECK(((found->row_flags & BK_ROW_STARTS) != 0) == (has_start && is_start_seen));
    TEST_CHECK(((found->row_flags & BK_ROW_ENDS) != 0) == has_end);
}

static void decorations_check(const bk_view_row *row) {
    bk_row_decoration found[RECORDED_DECORATIONS_MAX];
    const bk_layers layers = {
        .decorations = &recorded.decorations, .filter = {.paint = BK_PAINT_ALL}};
    const uint32_t count = bk_row_decorations_find(
        &recorded.projection, row, &layers, 0, found, RECORDED_DECORATIONS_MAX);
    TEST_CHECK(count <= RECORDED_DECORATIONS_MAX);
    const uint32_t parts = recorded_member(&recorded, 0, "parts");
    const uint32_t decorations = recorded_member(&recorded, 0, "decorations");
    for (uint32_t index = 0; index < recorded.decorations_count; index += 1) {
        const bk_row_decoration *own = NULL;
        for (uint32_t each = 0; each < count; each += 1) {
            if (found[each].decoration.look == index) own = &found[each];
        }
        const uint32_t item = json_item(&recorded.record, decorations, index);
        const bk_mark_range range = {.start = recorded_number(&recorded, item, 0),
            .end = recorded_number(&recorded, item, 1)};
        bool is_hidden = true;
        for (uint32_t line = line_of(range.start); line <= line_of(range.end); line += 1) {
            if (is_seen(line)) is_hidden = false;
        }
        // Monaco paints them in the lines around, and here nobody sees them.
        if (is_hidden) {
            TEST_CHECK(own == NULL);
            continue;
        }
        part_check(row, range, json_item(&recorded.record, parts, index), own);
    }
}

static void selections_check(const bk_view_row *row) {
    const uint32_t list = recorded_member(&recorded, 0, "selections");
    const uint32_t ranges = recorded_member(&recorded, 0, "ranges");
    for (uint32_t index = 0; json_item(&recorded.record, list, index) != JSON_NONE; index += 1) {
        const uint32_t item = json_item(&recorded.record, list, index);
        const uint32_t one = recorded_number(&recorded, item, 0);
        const uint32_t other = recorded_number(&recorded, item, 1);
        const bk_mark_range range = {
            .start = one < other ? one : other, .end = one < other ? other : one};
        bk_row_decoration found = {.row_flags = 0};
        const bool is_found = bk_row_range_of(&recorded.projection, row, range, &found);
        if (range.start == range.end) continue;
        if (!is_seen(line_of(range.start)) || !is_seen(line_of(range.end))) continue;
        part_check(
            row, range, json_item(&recorded.record, ranges, index), is_found ? &found : NULL);
    }
}

static void the_rows_of_monaco(void) {
    recorded_open(&recorded);
    while (recorded_next(&recorded)) {
        const uint32_t count = bk_projection_rows(&recorded.projection);
        for (uint32_t index = 0; index < count; index += 1) {
            const bk_view_row row = bk_projection_row(&recorded.projection, index);
            decorations_check(&row);
            selections_check(&row);
        }
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_rows_of_monaco),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
