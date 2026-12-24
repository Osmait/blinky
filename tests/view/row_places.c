#include "view/row_places.h"

#include "edit/rows.h"
#include "test.h"
#include "view/line_rows.h"

#include <stdbool.h>
#include <stdint.h>

static uint32_t row_start(const bk_line_rows *rows, uint32_t row) {
    TEST_CHECK(row < rows->rows_count);
    return row == 0 ? 0 : rows->cuts[row - 1U].at;
}

uint32_t row_places_bytes(const bk_line_rows *rows, uint32_t row) {
    const uint32_t start = row_start(rows, row);
    TEST_CHECK(rows->cuts[row].at >= start);
    return rows->cuts[row].at - start;
}

// The row of a byte. One where a row ends is in the next one, unless the affinity is to the left.
static bk_row_place joined_place(const bk_line_rows *rows, uint32_t joined, bk_affinity affinity) {
    TEST_CHECK(rows->rows_count > 0);
    TEST_CHECK(joined <= rows->cuts[rows->rows_count - 1U].at);
    uint32_t low = 0;
    uint32_t high = rows->rows_count - 1U;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        const uint32_t end = rows->cuts[middle].at;
        if (end < joined || (end == joined && affinity != BK_AFFINITY_LEFT)) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    const uint32_t start = row_start(rows, low);
    TEST_CHECK(joined >= start);
    return (bk_row_place){.row = low, .at = joined - start};
}

static uint32_t joined_at(const bk_line_rows *rows, bk_row_place place) {
    TEST_CHECK(place.row < rows->rows_count);
    TEST_CHECK(place.at <= row_places_bytes(rows, place.row));
    return row_start(rows, place.row) + place.at;
}

bk_row_place row_places_place(const bk_line_rows *rows, uint32_t at, bk_affinity affinity) {
    TEST_CHECK(rows->rows_count > 0);
    TEST_CHECK(at <= rows->cuts[rows->rows_count - 1U].at);
    return joined_place(rows, bk_line_rows_join(rows, at, affinity), affinity);
}

uint32_t row_places_text_at(const bk_line_rows *rows, bk_row_place place) {
    const uint32_t joined = joined_at(rows, place);
    const uint32_t at = bk_line_rows_split(rows, joined);
    TEST_CHECK(at <= joined);
    return at;
}

uint32_t row_places_hint(const bk_line_rows *rows, bk_row_place place) {
    TEST_CHECK(place.row < rows->rows_count);
    return bk_line_rows_hint_at(rows, joined_at(rows, place));
}

bk_row_place row_places_stop(const bk_line_rows *rows, bk_row_place place, bk_affinity affinity) {
    TEST_CHECK(affinity <= BK_AFFINITY_RIGHT_OF_HINT);
    TEST_CHECK(place.row < rows->rows_count);
    TEST_CHECK(place.at <= row_places_bytes(rows, place.row));
    const uint32_t joined = joined_at(rows, place);
    const uint32_t left = bk_line_rows_leave(rows, joined, affinity);
    if (left != joined) return joined_place(rows, left, affinity);
    if (affinity == BK_AFFINITY_LEFT && place.row > 0 && place.at == 0) {
        const uint32_t row = place.row - 1U;
        return (bk_row_place){.row = row, .at = row_places_bytes(rows, row)};
    }
    const bool is_end = place.at == row_places_bytes(rows, place.row);
    if (affinity == BK_AFFINITY_RIGHT && place.row + 1U < rows->rows_count && is_end) {
        return (bk_row_place){.row = place.row + 1U, .at = 0};
    }
    return place;
}
