#include "text/line_edits.h"

#include "base/units.h"
#include "blinky.h"
#include "test.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// One edit of a line. Most commands do the same to all of them.
static blk_edit line_edit(
    const bk_reader *reader, uint32_t start, uint32_t end, uint32_t kind, uint32_t byte) {
    static const char *const texts[] = {
        "\t", "// ", "    ", "x", "\n", "a\n\tb", "", "", "\xC3\xB1"};
    TEST_CHECK(kind < sizeof(texts) / sizeof(texts[0]));
    const uint32_t text_end = bk_reader_end(reader).of[BK_SUM_BYTES];
    blk_edit edit = {.start = start,
        .end = start,
        .text = (const uint8_t *)texts[kind],
        .text_bytes = strlen(texts[kind])};
    // Somewhere in the line, or at its start, as most of them.
    const uint32_t at = start + (byte % (end - start + 1U));
    if (byte % 4U == 0 && bk_reader_is_place(reader, at)) {
        edit.start = at;
        edit.end = at;
    }
    if (kind == 6 && edit.start < end) {
        // The letter that is there, whole.
        edit.end = edit.start + 1U;
        while (!bk_reader_is_place(reader, edit.end)) edit.end += 1;
    }
    // The line and its break.
    if (kind == 7) edit.end = end < text_end ? end + 1U : end;
    return edit;
}

uint32_t line_edits(
    const bk_document *document, test_random *random, blk_edit *edits, uint32_t edits_max) {
    const bk_reader reader = bk_document_reader(document);
    const uint32_t lines = bk_line_count(&reader);
    const uint32_t wanted = 1U + (test_random_next(random) % edits_max);
    const uint32_t kind = test_random_next(random) % 9U;
    const uint32_t others = test_random_next(random) % 4U; // How often one is of another kind.
    const uint32_t skips = 1U + (test_random_next(random) % 8U);
    uint32_t line = test_random_next(random) % lines;
    uint32_t count = 0;
    uint64_t end_before = 0;
    while (count < wanted && line < lines) {
        const uint32_t start = bk_line_start(&reader, (bk_line){line}).of[BK_SUM_BYTES];
        const uint32_t end = bk_line_end(&reader, (bk_line){line}).of[BK_SUM_BYTES];
        const bool is_other = others > 0 && test_random_next(random) % (8U * others) == 0;
        const uint32_t own = is_other ? test_random_next(random) % 9U : kind;
        const blk_edit edit = line_edit(&reader, start, end, own, test_random_next(random) >> 8U);
        if (edit.start >= end_before) {
            edits[count] = edit;
            count += 1;
            end_before = edit.end;
        }
        // Now and then two edits in one line, or lines that nobody touches.
        const uint32_t step = test_random_next(random) % 16U;
        if (step == 0) line += test_random_next(random) % skips;
        if (step != 1) line += 1;
    }
    TEST_CHECK(count > 0);
    return count;
}
