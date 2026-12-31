// Hides in a view the lines that the folds of its editor hide: `HiddenRangeModel` of Monaco. The
// projection does not know why a line is hidden, so this remembers the ones that it hid, and
// changes only what is different. `docs/budgets/folds.md` says what it costs.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "language/folds.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_document bk_document;
typedef struct bk_projection bk_projection;

typedef struct bk_folding {
    bk_document *document; // NULL if it follows none.
    bk_projection *projection;
    const bk_folds *folds;
    bk_fold_hidden *hidden; // What it hid, or had no room for, in order. The edits move it.
    bk_fold_hidden *next;
    uint32_t count;
    uint32_t count_max;
    uint64_t version;   // The one of the folds that is in the view.
    uint64_t shows_all; // Of the projection. With another one, nothing is hidden any more.
    bool is_applied;    // Otherwise `version` says nothing.
    bool has_moved;     // An edit added or removed lines while some were hidden.
    uint32_t left_out;  // Ranges that the projection could not hide or show, the last time.
    uint32_t alone;     // `alone_count` of its spans after that, and `hides`: with fewer, or with
    uint64_t hides;     // others hidden, there may be room for the ones that were left out.
} bk_folding;

/// `ranges_max`: how many may be hidden, which is the sum of the limits of the folds.
bk_folding bk_folding_create(bk_arena *arena, uint32_t ranges_max);

/// All of them follow the same document, and live until `bk_folding_detach`. Its address cannot
/// change meanwhile. `BK_LIMIT_REACHED` if too many objects follow the document.
bk_result bk_folding_attach(bk_folding *folding, bk_projection *projection, const bk_folds *folds);

/// Shows what it hid.
void bk_folding_detach(bk_folding *folding);

/// After something folds or opens, or a step ends. True if the lines that are hidden are others,
/// and then the selections go through `bk_folding_place`.
bool bk_folding_apply(bk_folding *folding);

/// Where the start or the end of a selection goes: out of the lines that are hidden, to the end of
/// the one that is seen above them.
bk_byte bk_folding_place(const bk_folding *folding, bk_byte place);
