#include "view/ruler.h"

#include "base/assert.h"
#include "base/divide.h"
#include "base/sort.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/decorations.h"
#include "view/heights.h"
#include "view/layers.h"
#include "view/projection.h"
#include "view/scroll.h"
#include "view/vertical.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The looks whose last mark is remembered.
#define LOOKS_MAX 16U

// Heights ----------------------------------------------------------------------------------------

// Past the end it goes on for as much as the ruler.
static uint32_t pixel_at(const bk_ruler_options *options, uint64_t total, uint64_t height) {
    BK_ASSERT(total > 0);
    BK_ASSERT(total <= UINT64_MAX / (UINT64_C(2) * BK_HEIGHT_MAX));
    const uint64_t inside = height < 2U * total ? height : 2U * total;
    return (uint32_t)bk_divide(inside * options->height, total).whole;
}

bk_ruler_part bk_ruler_part_of(
    const bk_ruler_options *options, uint64_t total, uint64_t top, uint64_t bottom) {
    BK_ASSERT(options->height <= BK_HEIGHT_MAX);
    BK_ASSERT(options->height_min > 0);
    BK_ASSERT(options->height_min <= options->height);
    BK_ASSERT(top <= bottom);
    bk_ruler_part part = {
        .from = pixel_at(options, total, top), .to = pixel_at(options, total, bottom)};
    const uint32_t past = part.to > options->height ? part.to - options->height : 0;
    part.to -= past;
    part.from = part.from > past ? part.from - past : 0;
    if (part.to - part.from >= options->height_min) return part;
    // It is made higher around its center, and stays inside.
    const uint32_t above = options->height_min / 2U;
    const uint32_t center = (part.from + part.to) / 2U;
    const uint32_t from = center < above ? 0 : center - above;
    const uint32_t last = options->height - options->height_min;
    part.from = from < last ? from : last;
    part.to = part.from + options->height_min;
    return part;
}

// The row of a place of the text, from the first one. Nothing is measured: a line that nobody
// measured is where it would be if it was as the ones around it, as the scroll bar has it.
// `*is_of_line` if it is the one of all its line.
static bk_box box_at(
    bk_projection *projection, uint32_t place, const bk_tree_sums *before, bool *is_of_line) {
    const uint32_t line = before->of[BK_SUM_BREAKS];
    uint32_t seen = bk_projection_line_seen(projection, line, true);
    if (seen == UINT32_MAX) seen = bk_projection_line_seen(projection, line, false);
    BK_ASSERT(seen != UINT32_MAX);
    bk_box box;
    *is_of_line = bk_vertical_line_box(projection, (bk_line){seen}, &box);
    if (!*is_of_line) {
        const bk_vertical_asked asked = {.place = {place}};
        const bk_view_place found = bk_vertical_place(projection, &asked, &box);
        BK_ASSERT(found.row < bk_projection_rows(projection));
    }
    return box;
}

bk_ruler_part bk_ruler_range(
    const bk_scroll *scroll, const bk_ruler_options *options, bk_mark_range range) {
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(scroll->projection != NULL);
    const bk_reader reader = bk_document_reader(scroll->projection->document);
    const bk_tree_sums start = bk_reader_place(&reader, (bk_byte){range.start});
    const bk_tree_sums end = bk_reader_place_from(&reader, (bk_byte){range.end}, &start);
    // Most of them are inside of a line.
    const bool is_one_line = start.of[BK_SUM_BREAKS] == end.of[BK_SUM_BREAKS];
    bk_box first = {.top = 0};
    bk_box last = {.top = 0};
    bk_settling settling = {.turns = 0};
    while (bk_projection_is_moving(scroll->projection, &settling)) {
        bool is_of_line = false;
        first = box_at(scroll->projection, range.start, &start, &is_of_line);
        last = first;
        if (range.end == range.start || (is_one_line && is_of_line)) continue;
        last = box_at(scroll->projection, range.end, &end, &is_of_line);
    }
    // Only if the turns were not enough.
    if (last.top < first.top) last = first;
    const uint64_t space = scroll->options.space_top;
    return bk_ruler_part_of(
        options, bk_scroll_height(scroll), space + first.top, space + last.top + last.height);
}

// Marks ------------------------------------------------------------------------------------------

// The last mark of a look in a lane. With another order it is another mark: something may be
// painted between them.
typedef struct ruler_look {
    uint32_t look;
    int32_t order;
    uint32_t lane;
    uint32_t mark;    // Of the list, or after its end if there was no room.
    uint32_t to;      // Where it ends.
    uint32_t covered; // What ends before this place of the text is painted already.
} ruler_look;

typedef struct ruler_looks {
    ruler_look last[LOOKS_MAX];
    uint32_t count;
    uint32_t oldest; // The one whose place is taken when there is no room.
} ruler_looks;

static ruler_look *look_find(ruler_looks *looks, const bk_decoration *decoration) {
    BK_ASSERT(looks->count <= LOOKS_MAX);
    BK_ASSERT(looks->oldest < LOOKS_MAX);
    for (uint32_t index = 0; index < looks->count; index += 1) {
        ruler_look *each = &looks->last[index];
        const bool is_same = each->look == decoration->look && each->lane == decoration->lane &&
                             each->order == decoration->order;
        if (is_same) return each;
    }
    return NULL;
}

static ruler_look *look_add(ruler_looks *looks, const bk_decoration *decoration) {
    uint32_t index = looks->count;
    if (index < LOOKS_MAX) {
        looks->count += 1;
    } else {
        index = looks->oldest;
        looks->oldest = (looks->oldest + 1U) % LOOKS_MAX;
    }
    BK_ASSERT(index < LOOKS_MAX);
    looks->last[index] = (ruler_look){
        .look = decoration->look, .order = decoration->order, .lane = decoration->lane};
    BK_ASSERT(looks->last[index].covered == 0);
    return &looks->last[index];
}

// The place of the text where the rows that end in the pixels of a mark are over. Something short
// is made higher, so the pixels that it may take under its center do not count.
static uint32_t covered_find(
    const bk_scroll *scroll, const bk_ruler_options *options, uint32_t to) {
    const uint32_t below = options->height_min - (options->height_min / 2U);
    BK_ASSERT(to >= below);
    BK_ASSERT(to <= options->height);
    const uint64_t total = bk_scroll_height(scroll);
    // Where the pixel of the center ends. What ends there started before.
    const uint64_t height = bk_divide((to - below + 1U) * total, options->height).whole;
    const uint32_t space = scroll->options.space_top;
    if (height < space) return 0; // Still over the space above the text.
    bk_projection *projection = scroll->projection;
    const bk_line line = bk_vertical_line_at(projection, height - space);
    bk_box box;
    if (bk_vertical_line_box(projection, line, &box)) {
        const bk_reader reader = bk_document_reader(projection->document);
        return bk_line_start(&reader, line).of[BK_SUM_BYTES];
    }
    const uint32_t row = bk_vertical_at(projection, height - space).row;
    return bk_projection_text_at(projection, (bk_view_place){.row = row}).at;
}

typedef struct ruler_list {
    bk_ruler_mark *marks;
} ruler_list;

static bool ruler_is_after(const void *context, uint32_t a, uint32_t b) {
    const ruler_list *list = context;
    const bk_ruler_mark *one = &list->marks[a];
    const bk_ruler_mark *other = &list->marks[b];
    if (one->order != other->order) return one->order > other->order;
    if (one->look != other->look) return one->look > other->look;
    if (one->lane != other->lane) return one->lane > other->lane;
    BK_ASSERT(one->part.from < one->part.to);
    BK_ASSERT(other->part.from < other->part.to);
    if (one->part.from != other->part.from) return one->part.from > other->part.from;
    return one->part.to > other->part.to;
}

static void ruler_swap(void *context, uint32_t a, uint32_t b) {
    const ruler_list *list = context;
    BK_ASSERT(list->marks != NULL);
    const bk_ruler_mark kept = list->marks[a];
    list->marks[a] = list->marks[b];
    list->marks[b] = kept;
}

uint32_t bk_ruler_marks(const bk_scroll *scroll, const bk_ruler_options *options,
    const bk_layers *layers, bk_ruler_mark *found, uint32_t found_max) {
    BK_ASSERT(scroll->projection != NULL);
    BK_ASSERT(found_max == 0 || found != NULL);
    const bk_mark_range all = {.start = 0, .end = UINT32_MAX};
    bk_layers_walk walk = bk_layers_search(all, all, BK_PAINT_RULER);
    ruler_looks looks = {.count = 0};
    uint32_t layer = 0;
    uint32_t count = 0;
    bk_layers_found each;
    while (bk_layers_next(layers, &walk, &each)) {
        // Each layer starts again at the top, so its marks are not after the ones of the last one.
        if (each.layer != layer) looks = (ruler_looks){.count = 0};
        layer = each.layer;
        const bk_decoration *decoration = &each.decoration;
        ruler_look *last = look_find(&looks, decoration);
        if (last != NULL && each.range.end < last->covered) continue;
        const bk_ruler_part part = bk_ruler_range(scroll, options, each.range);
        // What is joined does not depend on the room, so the count is the same with any.
        if (last != NULL && part.from <= last->to + 1U) {
            if (part.to <= last->to) continue;
            if (last->mark < found_max) found[last->mark].part.to = part.to;
        } else {
            if (last == NULL) last = look_add(&looks, decoration);
            last->mark = count;
            count += 1;
            if (last->mark < found_max) {
                found[last->mark] = (bk_ruler_mark){.part = part,
                    .look = decoration->look,
                    .order = decoration->order,
                    .lane = decoration->lane};
            }
        }
        last->to = part.to;
        last->covered = covered_find(scroll, options, part.to);
    }
    ruler_list list = {.marks = found};
    const bk_sort_by by = {.is_after = ruler_is_after, .swap = ruler_swap, .context = &list};
    bk_sort(&by, count < found_max ? count : found_max);
    return count;
}
