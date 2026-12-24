#include "view/layers.h"

#include "base/assert.h"
#include "text/marks.h"
#include "view/decorations.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_layers_walk bk_layers_search(bk_mark_range range, bk_mark_range lines, uint32_t paint) {
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(lines.start <= range.start);
    BK_ASSERT(lines.end >= range.end);
    BK_ASSERT((paint & ~BK_PAINT_ALL) == 0);
    return (bk_layers_walk){.range = range, .lines = lines, .paint = paint};
}

static bool walk_has_lines(const bk_layers_walk *walk) {
    BK_ASSERT(walk->lines.start <= walk->range.start);
    BK_ASSERT(walk->lines.end >= walk->range.end);
    return walk->lines.start < walk->range.start || walk->lines.end > walk->range.end;
}

static bool layer_is_seen(const bk_layers *layers, const bk_layer *layer, uint32_t paint) {
    const bk_decorations_filter *filter = &layers->filter;
    const bk_decoration *look = &layer->look;
    BK_ASSERT((look->paint & ~BK_PAINT_ALL) == 0);
    BK_ASSERT((look->flags & ~BK_DECORATION_FLAGS) == 0);
    if ((look->paint & paint) == 0) return false;
    if ((look->flags & filter->without) != 0) return false;
    return filter->owner == 0 || look->owner == 0 || look->owner == filter->owner;
}

// The next one of the layer where the walk is.
static bool layer_next(const bk_layer *layer, bk_layers_walk *walk, bk_mark_range *range) {
    const bool is_first = !walk->is_open;
    walk->is_open = true;
    const bool is_whole = (layer->look.flags & BK_DECORATION_WHOLE_LINE) != 0;
    const bk_mark_range asked = is_whole ? walk->lines : walk->range;
    if (layer->marks == NULL && layer->ranges != NULL) {
        if (is_first) walk->next = 0;
        while (walk->next < layer->ranges_count) {
            *range = layer->ranges[walk->next];
            BK_ASSERT(range->start <= range->end);
            walk->next += 1;
            if (range->start <= asked.end && range->end >= asked.start) return true;
        }
        return false;
    }
    if (layer->marks == NULL) {
        BK_ASSERT(layer->range.start <= layer->range.end);
        *range = layer->range;
        return is_first && range->start <= asked.end && range->end >= asked.start;
    }
    if (is_first) walk->marks = bk_marks_search(layer->marks, asked);
    bk_mark_found found;
    while (bk_marks_next(layer->marks, &walk->marks, &found)) {
        if (found.mark.index == layer->left_out) continue;
        if (layer->shows != NULL &&
            !layer->shows(layer->owner, layer->kind, found.mark.index, found.range)) {
            continue;
        }
        *range = found.range;
        BK_ASSERT(range->start <= range->end);
        return true;
    }
    return false;
}

// The decorations of the range, and then the ones that take whole lines and start in another part
// of these.
static bool decoration_next(const bk_layers *layers, bk_layers_walk *walk, bk_layers_found *found) {
    BK_ASSERT(walk->layer == 0);
    const bk_decorations *decorations = layers->decorations;
    if (decorations == NULL) return false;
    const bool has_lines = walk_has_lines(walk) &&
                           (layers->filter.without & BK_DECORATION_WHOLE_LINE) == 0;
    bk_decorations_filter filter = layers->filter;
    filter.paint = walk->paint;
    if (!walk->is_open) {
        bk_decorations_filter others = filter;
        if (has_lines) others.without |= BK_DECORATION_WHOLE_LINE;
        walk->decorations = bk_decorations_search(decorations, walk->range, &others);
        walk->is_open = true;
    }
    bk_decoration_found each;
    bool has = bk_decorations_next(decorations, &walk->decorations, &each);
    if (!has && has_lines && !walk->is_whole) {
        walk->is_whole = true;
        walk->decorations = bk_decorations_search_lines(decorations, walk->lines, &filter);
        has = bk_decorations_next(decorations, &walk->decorations, &each);
    }
    if (!has) return false;
    BK_ASSERT(each.range.start <= each.range.end);
    *found = (bk_layers_found){.range = each.range, .decoration = each.decoration};
    return true;
}

bool bk_layers_next(const bk_layers *layers, bk_layers_walk *walk, bk_layers_found *found) {
    BK_ASSERT(layers->count <= BK_LAYERS_MAX);
    BK_ASSERT(walk->range.start <= walk->range.end);
    if (walk->layer == 0) {
        if (decoration_next(layers, walk, found)) return true;
        walk->layer = 1;
        walk->is_open = false;
    }
    while (walk->layer <= layers->count) {
        const bk_layer *layer = &layers->layers[walk->layer - 1U];
        bk_mark_range range;
        if (layer_is_seen(layers, layer, walk->paint) && layer_next(layer, walk, &range)) {
            *found = (bk_layers_found){
                .range = range, .decoration = layer->look, .layer = walk->layer};
            return true;
        }
        walk->layer += 1;
        walk->is_open = false;
    }
    return false;
}
