// The symbols of a text as a tree: which one has a place inside, and which problems each one has.
// As `OutlineModel` of Monaco, without its names and its groups, which are of the app.
//
// The tree is a list, each symbol before the ones inside of it, with how deep it is. There is no
// object: the app keeps the list that its server gave.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include <stdbool.h>
#include <stdint.h>

/// Whether each symbol is at most one deeper than the one before, and ends after it starts.
bool bk_outline_is_good(const blk_symbol *symbols, uint32_t count);

/// Whether they are in order, by where they start and then by where they end.
bool bk_outline_marks_are_good(const blk_outline_mark *marks, uint32_t count);

/// `getItemEnclosingPosition`: the first symbol that has a place inside, or at an end, and then the
/// first one inside of that one, until none has it. It never goes back to look in another one, even
/// if that one has a deeper symbol. `BK_INDEX_NONE` if there is none.
uint32_t bk_outline_at(const blk_symbol *symbols, uint32_t count, uint64_t place);

/// `updateMarker`: each problem goes to the first symbol that it is over, and then to the first one
/// inside of that one. Each symbol says how many stay in it, and the worst that it had. Answers how
/// many problems it looked at. The tests hold it.
uint64_t bk_outline_mark(
    blk_symbol *symbols, uint32_t count, blk_outline_mark *marks, uint32_t marks_count);
