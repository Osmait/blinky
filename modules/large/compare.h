// What is different between two texts, when nobody says it: all that is between their equal start
// and their equal end.
#pragma once

#include "base/pieces.h"
#include "blinky.h"

/// Both ends are the start of a letter in both texts. Empty if they are the same.
bk_piece bk_large_compare(const blk_text *old_text, const blk_text *new_text);
