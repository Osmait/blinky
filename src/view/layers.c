#include "view/layers.h"

#include "base/assert.h"
#include "text/marks.h"
#include "view/decorations.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_layers_walk bk_layers_search(bk_mark_range range, uint32_t paint) {
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT((paint & ~BK_PAINT_ALL) == 0);
    return (bk_layers_walk){.range = range, .paint = paint};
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
    if (layer->marks == NULL && layer->ranges != NULL) {
        if (is_first) walk->next = 0;
        while (walk->next < layer->ranges_count) {
            *range = layer->ranges[walk->next];
            BK_ASSERT(range->start <= range->end);
            walk->next += 1;
            if (range->start <= walk->range.end && range->end >= walk->range.start) return true;
        }
        return false;
    }
    if (layer->marks == NULL) {
        BK_ASSERT(layer->range.start <= layer->range.end);
        *range = layer->range;
        return is_first && range->start <= walk->range.end && range->end >= walk->range.start;
    }
    if (is_first) walk->marks = bk_marks_search(layer->marks, walk->range);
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

static bool decoration_next(const bk_layers *layers, bk_layers_walk *walk, bk_layers_found *found) {
    BK_ASSERT(walk->layer == 0);
    if (layers->decorations == NULL) return false;
    if (!walk->is_open) {
        bk_decorations_filter filter = layers->filter;
        filter.paint = walk->paint;
        walk->decorations = bk_decorations_search(layers->decorations, walk->range, &filter);
        walk->is_open = true;
    }
    bk_decoration_found each;
    if (!bk_decorations_next(layers->decorations, &walk->decorations, &each)) return false;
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

bool bk_layers_have_lines(const bk_layers *layers) {
    BK_ASSERT(layers->count <= BK_LAYERS_MAX);
    if (layers->decorations != NULL && layers->decorations->whole_count > 0) return true;
    for (uint32_t index = 0; index < layers->count; index += 1) {
        const bk_decoration *look = &layers->layers[index].look;
        BK_ASSERT((look->flags & ~BK_DECORATION_FLAGS) == 0);
        if ((look->flags & BK_DECORATION_WHOLE_LINE) != 0) return true;
    }
    return false;
}
