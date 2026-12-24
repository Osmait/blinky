#include "view/reader_page.h"

#include "base/assert.h"
#include "base/units.h"
#include "edit/rows.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/projection.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// With more long lines than are kept, each one that is measured may take the place of another one,
// and it would never end.
#define TURNS_MAX 32U

// Where a page starts, or the end of the text if there are not so many.
static uint32_t page_start(bk_projection *projection, uint64_t page, uint32_t page_rows) {
    const uint64_t row = page * page_rows;
    BK_ASSERT(page_rows > 0);
    if (row >= bk_projection_rows(projection)) {
        const bk_reader reader = bk_document_reader(projection->document);
        return bk_reader_end(&reader).of[BK_SUM_BYTES];
    }
    BK_ASSERT(row < UINT32_MAX);
    if (row == 0) return 0;
    return bk_projection_text_at(projection, (bk_view_place){.row = (uint32_t)row}).at;
}

static uint32_t row_of(bk_projection *projection, uint32_t byte) {
    const uint32_t row = bk_projection_place_of(projection, (bk_byte){byte}, BK_AFFINITY_NONE).row;
    BK_ASSERT(row < bk_projection_rows(projection));
    return row;
}

// Looking for where a page starts may measure lines that were a guess, and then the page is not
// around the selection any more. These keep it inside.
static uint32_t least(uint32_t one, uint32_t other) {
    return one < other ? one : other;
}
static uint32_t most(uint32_t one, uint32_t other) {
    return one > other ? one : other;
}

static bk_reader_page page_try(
    bk_projection *projection, bk_mark_range selection, uint32_t page_rows) {
    // Looking for a place measures its line, and then the rows after it have other numbers.
    (void)row_of(projection, selection.start);
    const uint32_t row_last = row_of(projection, selection.end);
    const uint32_t row_first = row_of(projection, selection.start);
    const uint32_t first = row_first / page_rows;
    const uint32_t last = row_last / page_rows;
    bk_reader_page page = {.rows_before = row_first - (first * page_rows)};
    page.text.start = least(page_start(projection, first, page_rows), selection.start);
    page.text.end = most(page_start(projection, (uint64_t)last + 1U, page_rows), selection.end);
    page.skipped = (bk_mark_range){.start = selection.end, .end = selection.end};
    if (last > first + 1U) {
        const uint32_t from = page_start(projection, (uint64_t)first + 1U, page_rows);
        const uint32_t to = page_start(projection, last, page_rows);
        page.skipped.start = most(least(from, selection.end), selection.start);
        page.skipped.end = most(least(to, selection.end), page.skipped.start);
    }
    BK_ASSERT(page.rows_before < page_rows);
    BK_ASSERT(page.skipped.start <= page.skipped.end);
    return page;
}

bk_reader_page bk_reader_page_of(
    bk_projection *projection, bk_mark_range selection, uint32_t page_rows) {
    BK_ASSERT(projection->document != NULL);
    BK_ASSERT(selection.start <= selection.end);
    BK_ASSERT(page_rows > 0);
    bk_reader_page page = {.rows_before = 0};
    // Each turn but the last one measures some line, and then the rows of the page are other ones.
    bool is_settled = false;
    for (uint32_t turn = 0; turn < TURNS_MAX && !is_settled; turn += 1) {
        const uint64_t version = bk_projection_seen_version(projection);
        page = page_try(projection, selection, page_rows);
        is_settled = bk_projection_seen_version(projection) == version;
    }
    const bk_reader reader = bk_document_reader(projection->document);
    const uint32_t end = bk_reader_end(&reader).of[BK_SUM_BYTES];
    const bk_line line = {bk_line_count(&reader) - 1U};
    page.is_last_line_empty = selection.end == end &&
                              bk_line_start(&reader, line).of[BK_SUM_BYTES] == end;
    BK_ASSERT(page.text.start <= selection.start);
    BK_ASSERT(page.text.end >= selection.end);
    BK_ASSERT(page.skipped.start >= selection.start);
    BK_ASSERT(page.skipped.end <= selection.end);
    return page;
}
