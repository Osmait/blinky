// The pieces of text that an app gives in the part of the API that is not stable yet.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "rules/names.h"

#include <stdbool.h>

/// Whole letters, of 2 GiB at most.
bool bk_api_piece_is_good(const blk_piece *piece);

/// A good one, as the core calls it.
bk_name bk_api_piece_name(const blk_piece *piece);
