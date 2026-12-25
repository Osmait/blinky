// The part of `blinky.h` about the hints of a language server. The numbers of the app are checked
// here.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "api/view.h"
#include "base/app_structs.h"
#include "base/assert.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/hint_place.h"
#include "edit/spots.h"
#include "features/hint_labels.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"
#include "view/near.h"
#include "view/projection.h"
#include "view/scroll.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

blk_result blk_view_near(
    blk_view *view, uint32_t lines_more, blk_range *ranges, uint32_t ranges_max, uint32_t *count) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(count != NULL);
    if (ranges == NULL && ranges_max > 0) return BLK_INVALID;
    if (!bk_api_view_settle(self)) return BLK_NEEDS_WIDTHS;
    const bk_scroll_state before = bk_scroll_state_get(&self->scroll);
    const uint32_t found = bk_near_ranges(
        &self->scroll, &self->projection, lines_more, ranges, ranges_max);
    if (bk_projection_is_rough(&self->projection)) {
        bk_scroll_state_set(&self->scroll, &before);
        return BLK_NEEDS_WIDTHS;
    }
    BK_ASSERT(found > 0);
    BK_ASSERT(ranges_max == 0 || ranges[0].start <= ranges[0].end);
    *count = found;
    return BLK_OK;
}

blk_result blk_editor_hint_place(blk_editor *editor, uint64_t place, blk_hint_place *found) {
    bk_editor *inside = bk_api_editor(editor);
    BK_ASSERT(found != NULL);
    const blk_result known = bk_app_hint_place_fits(found);
    if (known != BLK_OK) return known;
    if (inside->is_in_sequence) return BLK_BUSY;
    const bk_reader reader = bk_document_reader(inside->document);
    if (place > bk_reader_end(&reader).of[BK_SUM_BYTES]) return BLK_INVALID;
    if (!bk_reader_is_place(&reader, place)) return BLK_INVALID;
    const bk_spot spot = bk_spot_at(&reader, place);
    const uint64_t start = place - spot.column;
    const bk_hint_home answer = bk_hint_home_at(inside, spot);
    const blk_hint_place own = {.is_after = answer.is_after ? 1U : 0U,
        .start = start + answer.start,
        .end = start + answer.end};
    bk_app_hint_place_write(found, &own);
    return BLK_OK;
}

static blk_result labels_check(const blk_hint_label *labels, uint32_t count) {
    if (labels == NULL && count > 0) return BLK_INVALID;
    if (!bk_hint_labels_are_good(labels, count)) return BLK_INVALID;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_piece text = labels[index].text;
        BK_ASSERT(text.text_bytes <= UINT16_MAX);
        if (!bk_api_text_is_good(text.text, text.text_bytes)) return BLK_INVALID;
        if (labels[index].reserved != 0) return BLK_UNSUPPORTED;
    }
    BK_ASSERT(labels != NULL || count == 0);
    return BLK_OK;
}

blk_result blk_hint_labels_fit(blk_hint_label *labels, uint32_t count, uint32_t units_max) {
    const blk_result known = labels_check(labels, count);
    if (known != BLK_OK) return known;
    bk_hint_labels_fit(labels, count, units_max);
    BK_ASSERT(count == 0 || labels[0].shown <= BLK_HINT_LABEL_CUT);
    BK_ASSERT(count == 0 || labels[0].shown_bytes <= labels[0].text.text_bytes);
    return BLK_OK;
}

blk_result blk_hint_labels_keep(
    blk_hint_label *now, uint32_t now_count, const uint32_t *had, uint32_t had_count) {
    const blk_result known = labels_check(now, now_count);
    if (known != BLK_OK) return known;
    if (had == NULL && had_count > 0) return BLK_INVALID;
    BK_ASSERT(now != NULL || now_count == 0);
    bk_hint_labels_keep(now, now_count, had, had_count);
    BK_ASSERT(now_count == 0 || now[0].room != BLK_HINT_ROOM_ANY);
    return BLK_OK;
}
