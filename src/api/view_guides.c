// The part of `blinky.h` about the guides of a view, over `src/view/row_guides.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/objects.h"
#include "api/view.h"
#include "base/app_structs.h"
#include "base/assert.h"
#include "base/units.h"
#include "edit/editor.h"
#include "edit/rows.h"
#include "edit/spots.h"
#include "language/bracket_guides.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"
#include "view/projection.h"
#include "view/row_guides.h"
#include "view/scroll.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GUIDES_FLAGS_ALL 511U

_Static_assert(GUIDES_FLAGS_ALL == (2U * BLK_GUIDES_BY_KIND) - 1U, "all of them");

static blk_result guides_check(const api_view *self, const blk_guides *guides) {
    BK_ASSERT(guides != NULL);
    if ((guides->flags & ~GUIDES_FLAGS_ALL) != 0) return BLK_UNSUPPORTED;
    if (guides->guides == NULL && guides->guides_max > 0) return BLK_INVALID;
    BK_ASSERT(self->guides_room.levels_max > 0);
    return (guides->rows_count > 0 && guides->rows_count <= self->guides_room.levels_max)
               ? BLK_OK
               : BLK_INVALID;
}

// Where the view stops: what is scrolled, or the column where the lines wrap.
static uint64_t guides_width_max(const api_view *self) {
    const uint64_t scrolled = (uint64_t)bk_scroll_width(&self->scroll) * self->settings.units;
    const uint64_t wrap = (uint64_t)self->wrap.column * self->settings.narrow;
    BK_ASSERT(self->settings.units > 0);
    BK_ASSERT(self->settings.narrow > 0);
    return wrap > 0 && wrap < scrolled ? wrap : scrolled;
}

static uint32_t guides_cursor(const api_view *self) {
    const bk_reader reader = bk_document_reader(self->editor->document);
    BK_ASSERT(self->editor->cursors.count > 0);
    const uint64_t place = bk_spot_byte(&reader, self->editor->cursors.cursors[0].place);
    BK_ASSERT(place <= UINT32_MAX);
    return (uint32_t)place;
}

static bk_row_guides_source guides_source(const api_view *self, const blk_guides *guides) {
    const uint32_t flags = guides->flags;
    const bool has_all = (flags & BLK_GUIDES_PAIRS) != 0;
    const bool has_pairs = has_all || (flags & BLK_GUIDES_PAIR_ACTIVE) != 0;
    BK_ASSERT((flags & ~GUIDES_FLAGS_ALL) == 0);
    BK_ASSERT(self->editor->settings.indent_size > 0);
    bk_bracket_across across = BK_BRACKET_ACROSS_NONE;
    if ((flags & BLK_GUIDES_ACROSS_ACTIVE) != 0) across = BK_BRACKET_ACROSS_ACTIVE;
    if ((flags & BLK_GUIDES_ACROSS) != 0) across = BK_BRACKET_ACROSS_ALL;
    return (bk_row_guides_source){
        .indents = (flags & BLK_GUIDES_INDENTS) != 0 ? bk_api_editor_indents(self->owner) : NULL,
        .pairs = has_pairs ? bk_api_editor_brackets(self->owner) : NULL,
        .indent_size = self->editor->settings.indent_size,
        .row_first = guides->row_first,
        .cursor = guides_cursor(self),
        .units_narrow = self->settings.narrow,
        .width_max = guides_width_max(self),
        .across = across,
        .has_inactive = has_all,
        .highlights_pair = (flags & BLK_GUIDES_LIGHT_PAIR) != 0,
        .highlights_indent = (flags & (BLK_GUIDES_LIGHT_INDENT | BLK_GUIDES_LIGHT_BOTH)) != 0,
        .highlights_both = (flags & BLK_GUIDES_LIGHT_BOTH) != 0,
        .by_kind = (flags & BLK_GUIDES_BY_KIND) != 0};
}

blk_result blk_view_guides(blk_view *view, blk_guides *guides) {
    api_view *self = bk_api_view(view);
    BK_ASSERT(guides != NULL);
    blk_guides own;
    blk_result known = bk_app_guides_read(&own, guides);
    if (known == BLK_OK) known = guides_check(self, &own);
    if (known != BLK_OK) return known;
    if (!bk_api_view_settle(self)) return BLK_NEEDS_WIDTHS;
    bk_projection *projection = &self->projection;
    bk_row_guides_source source = guides_source(self, &own);
    source.projection = projection;
    // A cursor in a line that is hidden counts where it is seen.
    const bk_view_place cursor = bk_projection_place_of(
        projection, (bk_byte){source.cursor}, BK_AFFINITY_NONE);
    source.cursor = bk_projection_text_at(projection, cursor).at;
    const bk_reader reader = bk_document_reader(projection->document);
    source.cursor_line = bk_reader_place(&reader, (bk_byte){source.cursor}).of[BK_SUM_BREAKS];
    source.rows_count = own.rows_count;
    source.order = bk_api_view_order(self);
    bk_row_guides found = {.guides = own.guides, .max = own.guides_max};
    uint32_t lines = 0; // The frame of the view goes on with the colours.
    const bool is_waiting = bk_api_view_pairs_show(self, &lines);
    bk_row_guides_find(&source, &self->guides_room, &found);
    bk_api_view_pairs_shown(self);
    if (found.is_rough) return BLK_NEEDS_WIDTHS;
    own.guides_count = found.count;
    own.has_more = found.has_more ? 1U : 0U;
    own.is_guess = found.is_guess || is_waiting ? 1U : 0U;
    BK_ASSERT(own.guides_count <= own.guides_max);
    bk_app_guides_write(guides, &own);
    return BLK_OK;
}
