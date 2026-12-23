#include "data.h"

#include "base/tree_nodes.h"
#include "base/units.h"
#include "corpus.h"
#include "session.h"
#include "test.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdint.h>

#define MARK_UNITS_MAX 20U

void data_lines_cut(corpus *text, uint32_t lines) {
    if (lines == 0) return;
    uint32_t found = 1;
    for (uint32_t at = 0; at < text->size_bytes; at += 1) {
        if (text->text[at] != '\n') continue;
        if (found == lines) {
            text->size_bytes = at > 0 && text->text[at - 1U] == '\r' ? at - 1U : at;
            return;
        }
        found += 1;
    }
    TEST_CHECK(found == lines);
}

void data_places(const bk_document *document, data_place *places) {
    test_random random = {.state = 11};
    for (uint32_t index = 0; index < DATA_PLACES; index += 1) {
        const uint32_t byte = session_place_before(
            document, session_below(&random, session_text_bytes(document)));
        places[index] = (data_place){.byte = byte, .share = session_below(&random, DATA_SHARE)};
    }
}

// A line without letters has no piece to decorate, so another place is taken.
void data_marks(const bk_document *document, data_mark *marks) {
    test_random random = {.state = 13};
    const bk_reader reader = bk_document_reader(document);
    uint32_t count = 0;
    for (uint32_t turn = 0; count < DATA_MARKS * 2U; turn += 1) {
        TEST_CHECK(turn < DATA_MARKS * 200U);
        const uint32_t byte = session_place_before(
            document, session_below(&random, session_text_bytes(document)));
        const uint32_t units = 1U + session_below(&random, MARK_UNITS_MAX);
        const bk_tree_sums place = bk_reader_place(&reader, (bk_byte){byte});
        const bk_position start = bk_position_of(&reader, &place, BK_ENCODING_UTF16);
        const bk_position goal = {.line = start.line, .column = start.column + units};
        const bk_tree_sums end = bk_position_find(&reader, goal, BK_ENCODING_UTF16);
        if (end.of[BK_SUM_BYTES] <= byte) continue;
        marks[count] = (data_mark){.start = byte, .end = end.of[BK_SUM_BYTES]};
        count += 1;
    }
}
