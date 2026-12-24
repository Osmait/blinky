// The part of `blinky.h` about what the app adds to a view: hidden lines, hints, zones and rows
// with their own height. The numbers of the app are checked here.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/view.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/rows.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/heights.h"
#include "view/hints.h"
#include "view/line_rows.h"
#include "view/projection.h"
#include "view/spans.h"
#include "view/vertical.h"
#include "view/wrapping.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ZONE_FLAGS_ALL 15U

_Static_assert(ZONE_FLAGS_ALL == 2U * BLK_ZONE_AT_LEFT - 1U, "every flag of a zone");
_Static_assert(BLK_STOPS_NONE == (uint32_t)BK_HINT_STOPS_NONE, "the same number");
_Static_assert(BLK_STOPS_RIGHT == (uint32_t)BK_HINT_STOPS_RIGHT, "the same number");
_Static_assert(BLK_ROW_PARTS == BK_ROW_PARTS, "the same number");

// Lines ------------------------------------------------------------------------------------------

static bool lines_are_good(const api_view *self, uint32_t line, uint32_t lines) {
    BK_ASSERT(self->projection.document != NULL);
    const bk_reader reader = bk_document_reader(self->projection.document);
    const uint32_t count = bk_line_count(&reader);
    BK_ASSERT(count > 0);
    return line < count && lines <= count - line;
}

blk_result blk_view_lines_hide(blk_view *view, uint32_t line, uint32_t lines) {
    api_view *self = bk_api_view(view);
    if (!lines_are_good(self, line, lines)) return BLK_INVALID;
    BK_ASSERT(lines <= UINT32_MAX - line);
    return bk_api_result(
        bk_projection_hide(&self->projection, (bk_line){line}, lines, BK_HIDDEN_BY_APP));
}

blk_result blk_view_lines_show(blk_view *view, uint32_t line, uint32_t lines) {
    api_view *self = bk_api_view(view);
    if (!lines_are_good(self, line, lines)) return BLK_INVALID;
    BK_ASSERT(lines <= UINT32_MAX - line);
    return bk_api_result(
        bk_projection_show(&self->projection, (bk_line){line}, lines, BK_HIDDEN_BY_APP));
}

// Hints ------------------------------------------------------------------------------------------

blk_result blk_view_hint_add(blk_view *view, const blk_hint *hint, blk_mark *added) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(hint != NULL);
    BK_ASSERT(added != NULL);
    if (hint->size != sizeof(*hint) || hint->marks > BK_MARK_FLAGS) return BLK_INVALID;
    if (hint->stops > BLK_STOPS_NONE) return BLK_INVALID;
    if (hint->width > BK_WRAPPING_WIDTH_MAX) return BLK_INVALID;
    if (!bk_api_text_is_good(hint->text.text, hint->text.text_bytes)) return BLK_INVALID;
    if (!bk_api_range_is_good(self->projection.document, hint->start, hint->end)) {
        return BLK_INVALID;
    }
    const bk_hint_options inside = {
        .mark = {.range = {.start = (uint32_t)hint->start, .end = (uint32_t)hint->end},
            .flags = hint->marks,
            .value = hint->look},
        .is_after = hint->is_after != 0,
        .stops = (bk_hint_stops)hint->stops,
        .text = hint->text.text,
        .text_bytes = (uint32_t)hint->text.text_bytes,
        .width = hint->width};
    return bk_api_result(bk_projection_hint_add(&self->projection, &inside, added));
}

blk_result blk_view_hint_remove(blk_view *view, blk_mark hint) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(self->editor->document == self->projection.document);
    if (!bk_marks_is_used(&self->projection.hints.marks, hint)) return BLK_NOTHING_TO_DO;
    bk_projection_hint_remove(&self->projection, hint);
    BK_ASSERT(!bk_marks_is_used(&self->projection.hints.marks, hint));
    return BLK_OK;
}

// Zones and heights ------------------------------------------------------------------------------

blk_result blk_view_zone_add(blk_view *view, const blk_zone *zone, blk_mark *added) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(zone != NULL);
    BK_ASSERT(added != NULL);
    if (zone->size != sizeof(*zone) || zone->flags > ZONE_FLAGS_ALL) return BLK_INVALID;
    BK_ASSERT(self->editor->document == self->projection.document);
    const bool is_first = (zone->flags & BLK_ZONE_IS_FIRST) != 0;
    const uint64_t place = is_first ? 0 : zone->place;
    if (!bk_api_range_is_good(self->projection.document, place, place)) return BLK_INVALID;
    const bool is_left = (zone->flags & BLK_ZONE_AT_LEFT) != 0;
    const bk_zone_options inside = {.place = (uint32_t)place,
        .value = zone->look,
        .height = zone->height,
        .min_width = zone->min_width,
        .ordinal = zone->ordinal,
        .affinity = is_left ? BK_AFFINITY_LEFT : BK_AFFINITY_NONE,
        .is_in_rows = (zone->flags & BLK_ZONE_IN_ROWS) != 0,
        .is_first = is_first,
        .is_in_hidden = (zone->flags & BLK_ZONE_IN_HIDDEN) != 0};
    return bk_api_result(bk_vertical_zone_add(&self->projection, &inside, added));
}

blk_result blk_view_zone_change(blk_view *view, blk_mark zone, uint32_t height) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(self->editor->document == self->projection.document);
    if (!bk_marks_is_used(&self->projection.heights.zones, zone)) return BLK_NOTHING_TO_DO;
    const bk_result result = bk_vertical_zone_change(&self->projection, zone, height);
    BK_ASSERT(result == BK_OK || result == BK_INVALID);
    return bk_api_result(result);
}

blk_result blk_view_zone_remove(blk_view *view, blk_mark zone) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(self->editor->document == self->projection.document);
    if (!bk_marks_is_used(&self->projection.heights.zones, zone)) return BLK_NOTHING_TO_DO;
    bk_vertical_zone_remove(&self->projection, zone);
    BK_ASSERT(!bk_marks_is_used(&self->projection.heights.zones, zone));
    return BLK_OK;
}

blk_result blk_view_tall_add(
    blk_view *view, uint64_t start, uint64_t end, uint32_t height, blk_mark *added) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(added != NULL);
    BK_ASSERT(self->editor->document == self->projection.document);
    if (!bk_api_range_is_good(self->projection.document, start, end)) return BLK_INVALID;
    if (height == 0 || height > BK_ROW_PARTS_MAX) return BLK_INVALID;
    BK_ASSERT(end <= UINT32_MAX);
    const bk_mark_range range = {.start = (uint32_t)start, .end = (uint32_t)end};
    return bk_api_result(bk_vertical_tall_add(&self->projection, range, height, added));
}

blk_result blk_view_tall_remove(blk_view *view, blk_mark tall) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(self->editor->document == self->projection.document);
    if (!bk_marks_is_used(&self->projection.heights.tall, tall)) return BLK_NOTHING_TO_DO;
    bk_vertical_tall_remove(&self->projection, tall);
    BK_ASSERT(!bk_marks_is_used(&self->projection.heights.tall, tall));
    return BLK_OK;
}
