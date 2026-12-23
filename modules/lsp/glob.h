// The patterns of files of the protocol, as `**/*.{ts,js}`: `*` and `?` are letters of one folder,
// `**` is any folders, `{}` has several choices, and `[]` has the letters that may be there.
#pragma once

#include "blinky.h"

#include <stdbool.h>

/// The parts that a pattern may have: about one for each letter.
#define BK_LSP_GLOB_PARTS_MAX 1024U

/// Whether a path is what a pattern says, as Monaco decides it. It takes the length of one by the
/// length of the other, at most, and 12 KiB of the stack. False if the pattern makes no sense or
/// has too many parts. A letter out of the first 65,536 is one, and in Monaco it is two.
bool bk_lsp_glob_matches(blk_piece pattern, blk_piece path);
