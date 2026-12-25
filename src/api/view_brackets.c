// How a view paints the brackets of its editor.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/objects.h"
#include "api/view.h"
#include "base/app_structs.h"
#include "base/assert.h"
#include "base/sort.h"
#include "edit/editor.h"
#include "language/bracket_match.h"
#include "language/bracket_pairs.h"
#include "text/marks.h"
#include "view/bracket_looks.h"
#include "view/decorations.h"
#include "view/frame.h"
#include "view/lanes.h"
#include "view/layers.h"
#include "view/row_order.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

_Static_assert(BLK_BRACKETS_SHOW_NEVER == (uint32_t)BK_BRACKET_SHOW_NEVER, "the same number");
_Static_assert(BLK_BRACKETS_SHOW_NEAR == (uint32_t)BK_BRACKET_SHOW_NEAR, "the same number");
_Static_assert(BLK_BRACKETS_SHOW_ALWAYS == (uint32_t)BK_BRACKET_SHOW_ALWAYS, "the same number");

static blk_result bracket_looks_check(const blk_bracket_looks *looks) {
    BK_ASSERT(looks != NULL);
    BK_ASSERT(BK_LANES_MAX > 0);
    if (looks->shows > BLK_BRACKETS_SHOW_ALWAYS) return BLK_UNSUPPORTED;
    if (looks->looks_count > UINT32_MAX - looks->look_first) return BLK_INVALID;
    const blk_decoration *match = &looks->match;
    if ((match->paint & ~BK_PAINT_ALL) != 0) return BLK_UNSUPPORTED;
    if ((match->paint & BK_PAINT_GLYPH) != 0) return BLK_INVALID;
    if ((match->flags & ~BK_DECORATION_FLAGS) != 0) return BLK_UNSUPPORTED;
    return match->lane < BK_LANES_MAX ? BLK_OK : BLK_INVALID;
}

blk_result blk_view_brackets_set(blk_view *view, const blk_bracket_looks *looks) {
    api_view *self = bk_api_view(view);
    blk_bracket_looks own = {.shows = BLK_BRACKETS_SHOW_NEVER};
    if (looks != NULL) {
        blk_result known = bk_app_bracket_looks_read(&own, looks);
        if (known != BLK_OK) return known;
        known = bracket_looks_check(&own);
        if (known != BLK_OK) return known;
    }
    self->bracket_looks = own;
    BK_ASSERT(self->bracket_looks.shows <= BLK_BRACKETS_SHOW_ALWAYS);
    BK_ASSERT(looks != NULL || self->bracket_looks.looks_count == 0);
    return BLK_OK;
}

blk_result blk_view_brackets_get(const blk_view *view, blk_bracket_looks *looks) {
    const api_view *self = bk_api_view_const(view);
    BK_ASSERT(looks != NULL);
    const blk_result known = bk_app_bracket_looks_fits(looks);
    if (known != BLK_OK) return known;
    BK_ASSERT(self->bracket_looks.shows <= BLK_BRACKETS_SHOW_ALWAYS);
    bk_app_bracket_looks_write(looks, &self->bracket_looks);
    return BLK_OK;
}

void bk_api_view_forget(blk_view *view) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(self->frames.document != NULL);
    // Other brackets at the same address may have the number of the last ones.
    self->frames.is_stale = true;
    bk_row_order_forget(&self->order);
    self->forgets += 1;
    BK_ASSERT(self->editor != NULL);
}

bool bk_api_view_bracket_looks(const api_view *self, bk_bracket_looks *looks) {
    const blk_bracket_looks *asked = &self->bracket_looks;
    BK_ASSERT(looks != NULL);
    BK_ASSERT(asked->looks_count <= UINT32_MAX - asked->look_first);
    bk_bracket_pairs *pairs = bk_api_editor_brackets(self->owner);
    if (pairs == NULL || asked->looks_count == 0) return false;
    *looks = (bk_bracket_looks){.pairs = pairs,
        .look_first = asked->look_first,
        .looks_count = asked->looks_count,
        .look_unexpected = asked->look_unexpected,
        .order = asked->order,
        .by_kind = asked->is_by_kind != 0};
    return true;
}

// The brackets of the pairs that are shown -------------------------------------------------------

static bool shown_is_after(const void *context, uint32_t a, uint32_t b) {
    const bk_mark_range *ranges = context;
    BK_ASSERT(ranges != NULL);
    BK_ASSERT(a != b);
    return ranges[a].start > ranges[b].start;
}

static void shown_swap(void *context, uint32_t a, uint32_t b) {
    bk_mark_range *ranges = context;
    BK_ASSERT(ranges != NULL);
    BK_ASSERT(a != b);
    const bk_mark_range kept = ranges[a];
    ranges[a] = ranges[b];
    ranges[b] = kept;
}

// In the order of the text, and each bracket once: two cursors may have the same pair.
static uint32_t shown_settle(bk_mark_range *ranges, uint32_t count) {
    BK_ASSERT(ranges != NULL);
    BK_ASSERT(count <= 2U * BK_BRACKET_SHOWN_MAX);
    const bk_sort_by by = {.is_after = shown_is_after, .swap = shown_swap, .context = ranges};
    bk_sort(&by, count);
    uint32_t kept = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        if (kept > 0 && ranges[kept - 1U].start == ranges[index].start) continue;
        ranges[kept] = ranges[index];
        kept += 1;
    }
    return kept;
}

// The ones beside a cursor, which also go in the ruler, or the others.
static uint32_t shown_fill(api_view *self, uint32_t count, bool is_beside, bk_mark_range *ranges) {
    BK_ASSERT(count <= BK_BRACKET_SHOWN_MAX);
    BK_ASSERT(ranges != NULL);
    uint32_t filled = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_bracket_shown *shown = &self->shows.shown[index];
        if (shown->has_ruler != is_beside) continue;
        ranges[filled] = (bk_mark_range){.start = shown->open.start, .end = shown->open.end};
        ranges[filled + 1U] = (bk_mark_range){.start = shown->close.start, .end = shown->close.end};
        filled += 2U;
    }
    return shown_settle(ranges, filled);
}

bool bk_api_view_pairs_are_old(const api_view *self) {
    bk_bracket_pairs *pairs = self->shows.pairs;
    if (pairs == NULL) return false;
    BK_ASSERT(pairs->document == self->projection.document);
    BK_ASSERT(pairs->version >= self->shows.version);
    bk_bracket_pairs_ready(pairs);
    return pairs->version != self->shows.version;
}

bool bk_api_view_pairs_show(const api_view *self, uint32_t *lines) {
    bk_bracket_pairs *pairs = bk_api_editor_brackets(self->owner);
    if (pairs == NULL) return false;
    BK_ASSERT(pairs->document == self->projection.document);
    const bool is_waiting = bk_bracket_pairs_show(pairs, lines);
    BK_ASSERT(is_waiting == pairs->is_showing);
    return is_waiting;
}

void bk_api_view_pairs_shown(const api_view *self) {
    bk_bracket_pairs *pairs = bk_api_editor_brackets(self->owner);
    if (pairs == NULL) return;
    BK_ASSERT(pairs->document == self->projection.document);
    bk_bracket_pairs_shown(pairs);
    BK_ASSERT(!pairs->is_showing);
}

uint32_t bk_api_view_bracket_layers(api_view *self, bk_layer *layers) {
    const blk_bracket_looks *asked = &self->bracket_looks;
    BK_ASSERT(layers != NULL);
    bk_bracket_pairs *pairs = bk_api_editor_brackets(self->owner);
    self->shows.pairs = NULL;
    if (pairs == NULL || asked->shows == BLK_BRACKETS_SHOW_NEVER) return 0;
    if (!self->editor->has_focus || asked->match.paint == 0) return 0;
    bk_bracket_pairs_ready(pairs);
    const uint32_t count = bk_bracket_match_show(
        pairs, self->editor, (bk_bracket_show)asked->shows, self->shows.shown);
    BK_ASSERT(count <= BK_BRACKET_SHOWN_MAX);
    self->shows.pairs = pairs;
    self->shows.version = pairs->version;
    uint32_t added = 0;
    for (uint32_t side = 0; side < API_BRACKET_LAYERS_MAX; side += 1) {
        bk_mark_range *ranges = self->shows.ranges[side];
        const bool is_beside = side == 1U;
        const uint32_t ranges_count = shown_fill(self, count, is_beside, ranges);
        if (ranges_count == 0) continue;
        layers[added] = (bk_layer){.ranges = ranges,
            .ranges_count = ranges_count,
            .left_out = BK_LAYERS_NO_MARK,
            .look = asked->match};
        if (!is_beside) layers[added].look.paint &= ~BK_PAINT_RULER;
        added += 1;
    }
    BK_ASSERT(added <= API_BRACKET_LAYERS_MAX);
    return added;
}
