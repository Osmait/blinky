#include "api/convert.h"

#include "blinky.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/utf8.h"
#include "rules/grammar.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(BLK_OK == (blk_result)BK_OK, "the same number");
_Static_assert(BLK_LIMIT_REACHED == (blk_result)BK_LIMIT_REACHED, "the same number");
_Static_assert(BLK_INVALID == (blk_result)BK_INVALID, "the same number");
_Static_assert(
    BLK_SNAPSHOT_HOLDS_MEMORY == (blk_result)BK_SNAPSHOT_HOLDS_MEMORY, "the same number");
_Static_assert(BLK_NOTHING_TO_DO == (blk_result)BK_NOTHING_TO_DO, "the same number");
_Static_assert(BLK_OUT_OF_MEMORY == (blk_result)BK_OUT_OF_MEMORY, "the same number");
_Static_assert(BLK_BUSY == (blk_result)BK_BUSY, "the same number");
_Static_assert(BLK_NEEDS_TOKENS == (blk_result)BK_NEEDS_TOKENS, "the same number");
_Static_assert(BLK_UNSUPPORTED == (blk_result)BK_UNSUPPORTED, "the same number");
_Static_assert(BLK_NEEDS_WIDTHS == (blk_result)BK_NEEDS_WIDTHS, "the same number");

blk_result bk_api_result(bk_result result) {
    BK_ASSERT(result <= BK_OK);
    BK_ASSERT(result >= BK_NEEDS_WIDTHS);
    return (blk_result)result;
}

bk_document *bk_api_document(blk_document *document) {
    BK_ASSERT(document != NULL);
    bk_document *same = (bk_document *)document;
    BK_ASSERT(same->regions_count > 0); // It was not destroyed.
    return same;
}

const bk_document *bk_api_document_const(const blk_document *document) {
    BK_ASSERT(document != NULL);
    const bk_document *same = (const bk_document *)document;
    BK_ASSERT(same->regions_count > 0);
    return same;
}

const bk_reader *bk_api_reader(const blk_text *text) {
    BK_ASSERT(text != NULL);
    const bk_reader *reader = (const bk_reader *)text;
    BK_ASSERT(reader->nodes != NULL);
    return reader;
}

const bk_languages *bk_api_languages(const blk_languages *languages) {
    if (languages == NULL) return bk_languages_none();
    const bk_languages *same = (const bk_languages *)languages;
    BK_ASSERT((same->count == 0) == (same->languages == NULL));
    BK_ASSERT(same->count > 0 || same == bk_languages_none());
    return same;
}

bool bk_api_language(const blk_languages *languages, uint32_t language, uint32_t *inside) {
    BK_ASSERT(inside != NULL);
    BK_ASSERT(BLK_LANGUAGE_UNKNOWN != BK_INDEX_NONE);
    *inside = BK_INDEX_NONE;
    if (languages == NULL || language == BLK_LANGUAGE_UNKNOWN) return true;
    if (language >= bk_api_languages(languages)->count) return false;
    *inside = language;
    return true;
}

blk_place bk_api_place(const bk_tree_sums *sums) {
    BK_ASSERT(sums->of[BK_SUM_BREAKS] <= sums->of[BK_SUM_BYTES]);
    BK_ASSERT(sums->of[BK_SUM_POINTS] <= sums->of[BK_SUM_UNITS]);
    return (blk_place){
        .byte = sums->of[BK_SUM_BYTES],
        .line = sums->of[BK_SUM_BREAKS],
        .point = sums->of[BK_SUM_POINTS],
        .unit = sums->of[BK_SUM_UNITS],
    };
}

bool bk_api_text_is_good(const uint8_t *text, uint64_t text_bytes) {
    if (text == NULL) return text_bytes == 0;
    if (text_bytes > UINT32_MAX) return false;
    BK_ASSERT(text != NULL);
    return bk_utf8_is_valid(text, text_bytes);
}

bool bk_api_text_is_inside(const uint8_t *text, uint64_t text_bytes) {
    if (!bk_api_text_is_good(text, text_bytes)) return false;
    if (text_bytes == 0) return true;
    BK_ASSERT(text != NULL);
    BK_ASSERT(text_bytes <= UINT32_MAX);
    return bk_utf8_find_byte(text, text_bytes, '\r') == text_bytes;
}

bool bk_api_range_is_good(const bk_document *document, uint64_t start, uint64_t end) {
    BK_ASSERT(document != NULL);
    const bk_reader reader = bk_document_reader(document);
    const uint64_t bytes = bk_reader_end(&reader).of[BK_SUM_BYTES];
    if (start > end || end > bytes) return false;
    BK_ASSERT(start <= UINT32_MAX);
    BK_ASSERT(end <= UINT32_MAX);
    return bk_reader_is_place(&reader, start) && bk_reader_is_place(&reader, end);
}

blk_result bk_api_edits_check(
    const bk_document *document, const blk_edit *edits, uint32_t count, uint32_t flags) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(edits != NULL || count == 0);
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_edit *one = &edits[index];
        if ((one->flags & ~flags) != 0 || one->reserved != 0) return BLK_UNSUPPORTED;
        if (!bk_api_range_is_good(document, one->start, one->end)) return BLK_INVALID;
        if (!bk_api_text_is_good(one->text, one->text_bytes)) return BLK_INVALID;
    }
    return BLK_OK;
}
