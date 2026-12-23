// How much of the text of each hint is seen: `editor.inlayHints.maximumLength`, and the room that
// the hints before the cursor keep while a person writes, so the cursor does not jump. The app has
// the labels. `updateHintsDecorators` of Monaco.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include <stdbool.h>
#include <stdint.h>

/// Whether the parts of each hint are together and in order, with texts that are good for `fit`.
bool bk_hint_labels_are_good(const blk_hint_label *labels, uint32_t count);

/// Writes what is seen of each part. `units_max` is of UTF-16, for the hints of one line together,
/// or zero. After it, the hints of the line are left out.
void bk_hint_labels_fit(blk_hint_label *labels, uint32_t count, uint32_t units_max);

/// The hints of the line of the cursor and before it take the room that the ones before had, one by
/// one. What is left over goes to the last one. `now` has only the parts of those hints.
void bk_hint_labels_keep(
    blk_hint_label *now, uint32_t now_count, const uint32_t *had, uint32_t had_count);
