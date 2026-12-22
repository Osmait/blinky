#include "view/line_rows.h"

#include "base/assert.h"
#include "edit/rows.h"
#include "view/wrapping.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// `joined` is a byte of the line with its hints.

static uint32_t rows_start(const bk_line_rows *rows, uint32_t row) {
    BK_ASSERT(rows->rows_count > 0);
    BK_ASSERT(row < rows->rows_count);
    return row == 0 ? 0 : rows->cuts[row - 1U].at;
}

uint32_t bk_line_rows_bytes(const bk_line_rows *rows, uint32_t row) {
    const uint32_t start = rows_start(rows, row);
    BK_ASSERT(rows->cuts[row].at >= start);
    return rows->cuts[row].at - start;
}

static uint32_t hint_start(const bk_line_rows *rows, uint32_t hint) {
    BK_ASSERT(hint < rows->hints_count);
    BK_ASSERT(rows->hints[hint].at <= UINT32_MAX - rows->hints[hint].before);
    return rows->hints[hint].at + rows->hints[hint].before;
}

static uint32_t hint_end(const bk_line_rows *rows, uint32_t hint) {
    const uint32_t start = hint_start(rows, hint);
    BK_ASSERT(rows->hints[hint].bytes <= UINT32_MAX - start);
    return start + rows->hints[hint].bytes;
}

// How many hints are before a byte of the line, and the ones there if `is_after`.
static uint32_t hints_before(const bk_line_rows *rows, uint32_t at, bool is_after) {
    BK_ASSERT(rows->hints != NULL || rows->hints_count == 0);
    uint32_t low = 0;
    uint32_t high = rows->hints_count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        const uint32_t hint_at = rows->hints[middle].at;
        if (hint_at < at || (is_after && hint_at == at)) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= rows->hints_count);
    return low;
}

// The first hint that ends at `joined` or after it, by halves.
static uint32_t hints_ending_after(const bk_line_rows *rows, uint32_t joined) {
    BK_ASSERT(rows->hints != NULL || rows->hints_count == 0);
    uint32_t low = 0;
    uint32_t high = rows->hints_count;
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (hint_end(rows, middle) < joined) {
            low = middle + 1U;
        } else {
            high = middle;
        }
    }
    BK_ASSERT(low <= rows->hints_count);
    return low;
}

// The row of a byte. One where a row ends is in the next one, unless the affinity is to the left.
static bk_row_place joined_place(const bk_line_rows *rows, uint32_t joined, bk_affinity affinity) {
    BK_ASSERT(rows->rows_count > 0);
    BK_ASSERT(joined <= rows->cuts[rows->rows_count - 1U].at);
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
    const uint32_t start = rows_start(rows, low);
    BK_ASSERT(joined >= start);
    return (bk_row_place){.row = low, .at = joined - start};
}

static uint32_t joined_at(const bk_line_rows *rows, bk_row_place place) {
    BK_ASSERT(place.row < rows->rows_count);
    BK_ASSERT(place.at <= bk_line_rows_bytes(rows, place.row));
    return rows_start(rows, place.row) + place.at;
}

uint32_t bk_line_rows_join(const bk_line_rows *rows, uint32_t at, bk_affinity affinity) {
    BK_ASSERT(affinity <= BK_AFFINITY_RIGHT_OF_HINT);
    const uint32_t hints = hints_before(rows, at, affinity == BK_AFFINITY_RIGHT);
    uint32_t added = 0;
    if (hints > 0) added = rows->hints[hints - 1U].before + rows->hints[hints - 1U].bytes;
    BK_ASSERT(at <= UINT32_MAX - added);
    return at + added;
}

bk_row_place bk_line_rows_place(const bk_line_rows *rows, uint32_t at, bk_affinity affinity) {
    BK_ASSERT(rows->rows_count > 0);
    BK_ASSERT(at <= rows->cuts[rows->rows_count - 1U].at);
    return joined_place(rows, bk_line_rows_join(rows, at, affinity), affinity);
}

uint32_t bk_line_rows_text_at(const bk_line_rows *rows, bk_row_place place) {
    const uint32_t joined = joined_at(rows, place);
    const uint32_t at = bk_line_rows_split(rows, joined);
    BK_ASSERT(at <= joined);
    return at;
}

uint32_t bk_line_rows_split(const bk_line_rows *rows, uint32_t joined) {
    BK_ASSERT(rows->hints != NULL || rows->hints_count == 0);
    const uint32_t hint = hints_ending_after(rows, joined);
    BK_ASSERT(hint <= rows->hints_count);
    if (hint < rows->hints_count && hint_start(rows, hint) <= joined) return rows->hints[hint].at;
    if (hint == 0) return joined;
    const bk_row_hint *last = &rows->hints[hint - 1U];
    BK_ASSERT(joined >= last->before + last->bytes);
    return joined - last->before - last->bytes;
}

uint32_t bk_line_rows_hint(const bk_line_rows *rows, bk_row_place place) {
    BK_ASSERT(place.row < rows->rows_count);
    return bk_line_rows_hint_at(rows, joined_at(rows, place));
}

uint32_t bk_line_rows_hint_at(const bk_line_rows *rows, uint32_t joined) {
    BK_ASSERT(rows->hints != NULL || rows->hints_count == 0);
    const uint32_t hint = hints_ending_after(rows, joined);
    BK_ASSERT(hint <= rows->hints_count);
    if (hint == rows->hints_count || hint_start(rows, hint) > joined) return BK_LINE_ROWS_NO_HINT;
    BK_ASSERT(joined <= hint_end(rows, hint));
    return hint;
}

static bool hint_stops_left(const bk_row_hint *hint) {
    BK_ASSERT(hint->stops <= BK_HINT_STOPS_NONE);
    return hint->stops == BK_HINT_STOPS_LEFT || hint->stops == BK_HINT_STOPS_BOTH;
}

static bool hint_stops_right(const bk_row_hint *hint) {
    BK_ASSERT(hint->stops <= BK_HINT_STOPS_NONE);
    return hint->stops == BK_HINT_STOPS_RIGHT || hint->stops == BK_HINT_STOPS_BOTH;
}

// Without affinity, the closest side where a hint lets the cursor stop, to the left. Several hints
// may be together, and then it goes over them.
static uint32_t hint_stop(const bk_line_rows *rows, uint32_t hint, uint32_t joined) {
    BK_ASSERT(hint < rows->hints_count);
    BK_ASSERT(joined <= hint_end(rows, hint));
    const bk_row_hint *first = &rows->hints[hint];
    if (joined == hint_end(rows, hint) && hint_stops_right(first)) return joined;
    uint32_t result = hint_start(rows, hint);
    if (hint_stops_left(first)) return result;
    for (uint32_t at = hint; at > 0 && rows->hints[at - 1U].at == first->at; at -= 1) {
        const bk_row_hint *before = &rows->hints[at - 1U];
        if (hint_stops_right(before)) break;
        result -= before->bytes;
        if (hint_stops_left(before)) break;
    }
    BK_ASSERT(result <= joined);
    return result;
}

// Where to go from inside or from an end of a hint.
static uint32_t hint_leave(
    const bk_line_rows *rows, uint32_t hint, uint32_t joined, bk_affinity affinity) {
    BK_ASSERT(hint < rows->hints_count);
    BK_ASSERT(joined >= hint_start(rows, hint));
    if (affinity == BK_AFFINITY_NONE) return hint_stop(rows, hint, joined);
    // The ones that are together are one.
    const uint32_t at = rows->hints[hint].at;
    if (affinity == BK_AFFINITY_RIGHT || affinity == BK_AFFINITY_RIGHT_OF_HINT) {
        return hint_end(rows, hints_before(rows, at, true) - 1U);
    }
    return hint_start(rows, hints_before(rows, at, false));
}

uint32_t bk_line_rows_leave(const bk_line_rows *rows, uint32_t joined, bk_affinity affinity) {
    BK_ASSERT(affinity <= BK_AFFINITY_RIGHT_OF_HINT);
    const uint32_t hint = bk_line_rows_hint_at(rows, joined);
    if (hint == BK_LINE_ROWS_NO_HINT) return joined;
    BK_ASSERT(hint < rows->hints_count);
    BK_ASSERT(joined <= hint_end(rows, hint));
    return hint_leave(rows, hint, joined, affinity);
}

bk_row_place bk_line_rows_stop(const bk_line_rows *rows, bk_row_place place, bk_affinity affinity) {
    BK_ASSERT(affinity <= BK_AFFINITY_RIGHT_OF_HINT);
    BK_ASSERT(place.row < rows->rows_count);
    BK_ASSERT(place.at <= bk_line_rows_bytes(rows, place.row));
    const uint32_t joined = joined_at(rows, place);
    const uint32_t left = bk_line_rows_leave(rows, joined, affinity);
    if (left != joined) return joined_place(rows, left, affinity);
    if (affinity == BK_AFFINITY_LEFT && place.row > 0 && place.at == 0) {
        const uint32_t row = place.row - 1U;
        return (bk_row_place){.row = row, .at = bk_line_rows_bytes(rows, row)};
    }
    const bool is_end = place.at == bk_line_rows_bytes(rows, place.row);
    if (affinity == BK_AFFINITY_RIGHT && place.row + 1U < rows->rows_count && is_end) {
        return (bk_row_place){.row = place.row + 1U, .at = 0};
    }
    return place;
}
