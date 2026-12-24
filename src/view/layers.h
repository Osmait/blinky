// Everything that marks the text of a view: the decorations of the app, and the marks that other
// objects keep, such as the matches of find. Those are painted without a copy of each one: all the
// marks of a layer have the same look.
#pragma once

#include "text/marks.h"
#include "view/decorations.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_LAYERS_MAX 12U
#define BK_LAYERS_NO_MARK UINT32_MAX

/// Whether a layer has one of its marks now.
typedef bool (*bk_layer_shows)(
    const void *owner, uint32_t kind, uint32_t index, bk_mark_range range);

/// Marks with one look, or some ranges, or only one range if there are none of both.
typedef struct bk_layer {
    const bk_marks *marks;       // Or NULL.
    const bk_mark_range *ranges; // Without marks, by their start. All are looked at. Or NULL.
    uint32_t ranges_count;
    bk_mark_range range;  // Without them.
    uint32_t left_out;    // The index of a mark that another layer has, or `BK_LAYERS_NO_MARK`.
    bk_layer_shows shows; // Asked for each mark that is seen, with these two. Or NULL, for all.
    const void *owner;
    uint32_t kind;
    bk_decoration look; // It paints nothing if `paint` is zero.
} bk_layer;

typedef struct bk_layers {
    const bk_decorations *decorations; // Or NULL.
    bk_decorations_filter filter;      // Also of the layers.
    bk_layer layers[BK_LAYERS_MAX];
    uint32_t count;
} bk_layers;

typedef struct bk_layers_walk {
    bk_mark_range range;
    bk_mark_range lines; // Of the ones that take whole lines.
    uint32_t paint;
    // The decorations are zero, and the first layer is one. The ones of each go by where they
    // start.
    uint32_t layer;
    bool is_open;  // The search of `layer` has started.
    bool is_whole; // The decorations of `range` are done, and now come the ones of `lines`.
    uint32_t next; // Of the ranges of a layer.
    bk_decorations_walk decorations;
    bk_marks_walk marks;
} bk_layers_walk;

typedef struct bk_layers_found {
    bk_mark_range range;
    bk_decoration decoration;
    uint32_t layer; // As the one of the walk.
} bk_layers_found;

/// Goes over the ones that touch a range, also with an end, and that have some of `paint`. The ones
/// that take whole lines are looked for in `lines`, which has the range. Meanwhile, nothing may
/// change.
bk_layers_walk bk_layers_search(bk_mark_range range, bk_mark_range lines, uint32_t paint);
bool bk_layers_next(const bk_layers *layers, bk_layers_walk *walk, bk_layers_found *found);
