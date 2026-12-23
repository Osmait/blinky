#include "rules/pieces.h"

#include "base/result.h"
#include "base/utf8.h"
#include "blinky.h"
#include "rules/pattern_match.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void pieces_replace(
    bk_document *document, uint32_t start, uint32_t end, const uint8_t *text, uint32_t size) {
    const blk_edit edit = {.start = start, .end = end, .text = text, .text_bytes = size};
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = true};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
}

bool pieces_put(const uint8_t *text, uint32_t size, uint32_t piece_letters, bk_pattern_text *put) {
    static app_memory memory;
    static bk_document *document;
    static bk_reader reader;
    static const char around[] = "a\n1b_\xC3\xB1";
    const uint32_t before = 4;
    TEST_CHECK(piece_letters > 0);
    TEST_CHECK(size <= PIECES_TEXT_BYTES_MAX);
    if (size > 0 && memchr(text, '\r', size) != NULL) return false;
    if (document == NULL) document = app_document(&memory, around, 1U << 20U);
    reader = bk_document_reader(document);
    const uint32_t end = bk_reader_end(&reader).of[BK_SUM_BYTES];
    const uint32_t after = (uint32_t)strlen(around) - before;
    if (end > before + after) pieces_replace(document, before, end - after, NULL, 0);
    // From the end to the start, because what is written after something joins its piece.
    uint32_t at = size;
    while (at > 0) {
        uint32_t start = at;
        for (uint32_t letters = 0; letters < piece_letters && start > 0; letters += 1) {
            start -= 1;
            while (bk_utf8_is_tail(text[start])) start -= 1;
        }
        pieces_replace(document, before, before, &text[start], at - start);
        at = start;
    }
    reader = bk_document_reader(document);
    *put = (bk_pattern_text){.pieces = &reader, .pieces_start = before, .size_bytes = size};
    return true;
}
