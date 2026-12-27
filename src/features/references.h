// The places that a language server gives for a definition or for the references of a symbol, in
// the order of `ReferencesModel` of Monaco: by file, and then by place.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include <stdbool.h>
#include <stdint.h>

/// Puts them in order and takes out the ones that are there twice. Answers how many are left.
uint32_t bk_references_sort(blk_reference *references, uint32_t count);

/// The one that is nearest to a place: in the file with the address that starts most like the one
/// of the place, and then by lines. An address that goes on after the one of the place starts as
/// much like it as itself: `nearestReference` of Monaco. `BK_INDEX_NONE` if there are none.
uint32_t bk_references_nearest(
    const blk_reference *references, uint32_t count, const blk_reference *place);

/// The one after or before another one, going around.
uint32_t bk_references_next(
    const blk_reference *references, uint32_t count, uint32_t current, bool is_next);
