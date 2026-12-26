// The part of `blinky.h` about pairs, for an app that writes the letters by itself. The numbers of
// the app are checked here.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/pair_at.h"
#include "edit/spots.h"
#include "rules/names.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool pairs_spot(const bk_reader *reader, uint64_t place, bk_spot *spot) {
    BK_ASSERT(reader != NULL);
    BK_ASSERT(spot != NULL);
    if (!bk_reader_is_place(reader, place)) return false;
    *spot = bk_spot_at(reader, place);
    return true;
}

blk_result blk_editor_pair_typed(blk_editor *editor, uint64_t place, blk_piece letter,
    uint32_t flags, uint32_t *does, blk_piece *close) {
    bk_editor *inside = bk_api_editor(editor);
    BK_ASSERT(does != NULL);
    BK_ASSERT(close != NULL);
    if ((flags & ~BLK_HOW_WITHOUT_TOKENS) != 0) return BLK_UNSUPPORTED;
    if (letter.text == NULL || letter.text_bytes == 0 || letter.text_bytes > 4U) return BLK_INVALID;
    const bk_name text = {.text = letter.text, .size = (uint32_t)letter.text_bytes};
    if (bk_utf8_letter_bytes(text.text, text.size) != text.size) return BLK_INVALID;
    const bk_reader reader = bk_document_reader(inside->document);
    bk_spot spot = {.line = {0}, .column = 0};
    if (!pairs_spot(&reader, place, &spot)) return BLK_INVALID;
    bk_pair_typed typed;
    const bk_result result = bk_pair_typed_at(
        inside, spot, text, (flags & BLK_HOW_WITHOUT_TOKENS) != 0, &typed);
    if (result != BK_OK) return bk_api_result(result);
    _Static_assert(BLK_PAIR_DOES_NOTHING == (uint32_t)BK_PAIR_DOES_NOTHING, "as inside");
    _Static_assert(BLK_PAIR_CLOSES == (uint32_t)BK_PAIR_CLOSES, "as inside");
    _Static_assert(BLK_PAIR_GOES_OVER == (uint32_t)BK_PAIR_GOES_OVER, "as inside");
    *does = (uint32_t)typed.does;
    *close = (blk_piece){.text = typed.close.text, .text_bytes = typed.close.size};
    return BLK_OK;
}

blk_result blk_editor_pair_deleted(blk_editor *editor, uint64_t place, blk_range *pair) {
    bk_editor *inside = bk_api_editor(editor);
    BK_ASSERT(pair != NULL);
    const bk_reader reader = bk_document_reader(inside->document);
    bk_spot spot = {.line = {0}, .column = 0};
    if (!pairs_spot(&reader, place, &spot)) return BLK_INVALID;
    bk_selection range;
    if (!bk_pair_deleted_at(inside, spot, &range)) return BLK_NOTHING_TO_DO;
    *pair = (blk_range){.start = bk_spot_byte(&reader, bk_selection_first(&range)),
        .end = bk_spot_byte(&reader, bk_selection_last(&range))};
    BK_ASSERT(pair->start < place);
    BK_ASSERT(pair->end > place);
    return BLK_OK;
}

blk_result blk_editor_pair_closed(blk_editor *editor, uint64_t place, blk_range pair) {
    bk_editor *inside = bk_api_editor(editor);
    BK_ASSERT(inside->document != NULL);
    if (pair.start >= place || place >= pair.end) return BLK_INVALID;
    if (inside->is_in_sequence) return BLK_BUSY;
    const bk_reader reader = bk_document_reader(inside->document);
    bk_spot start = {.line = {0}, .column = 0};
    bk_spot end = {.line = {0}, .column = 0};
    bk_spot between = {.line = {0}, .column = 0};
    if (!pairs_spot(&reader, pair.start, &start) || !pairs_spot(&reader, pair.end, &end) ||
        !pairs_spot(&reader, place, &between))
        return BLK_INVALID;
    if (start.line.at != end.line.at) return BLK_INVALID;
    BK_ASSERT(start.column < end.column);
    // The cursors go first with what the app wrote, and this pair is of where they are then.
    bk_editor_follow(inside);
    bk_pair_closed_at(inside, end, (uint32_t)(place - pair.start), (uint32_t)(pair.end - place));
    return BLK_OK;
}
