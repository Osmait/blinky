// What somebody did to the document, written down in the pages. Any command of an editor may change
// it, so nothing here says no before: it looks at the text after the command, and if that cannot
// be, it puts the document back as it was.
#pragma once

#include "base/pieces.h"
#include "large/structs.h"

#include <stdint.h>

/// It is undone with the one before it.
#define BK_LARGE_FOLLOW_CONTINUES 1U
/// It says no when its step of undo does not fit, and does not forget it.
#define BK_LARGE_FOLLOW_KEEPS_UNDO 2U
/// It is undo or redo, so it is not written down for them.
#define BK_LARGE_FOLLOW_IS_UNDO 4U
/// With the one before: the lines of the page ended with `\r\n`, if it has none now.
#define BK_LARGE_FOLLOW_HAD_PAIRS 8U

/// Looks at what changed since the last time. BLK_NOTHING_TO_DO if nothing did. If it answers any
/// other thing than BLK_OK, the document is as it was. If it could not be put back, the answer is
/// why, and the next time does only that: once it is, the answer is the first refusal.
blk_result bk_large_follow(blk_large *large, uint32_t flags);

/// The same for one change that is known, whose new text is of the page in `slot`.
blk_result bk_large_follow_piece(
    blk_large *large, uint32_t slot, const bk_piece *piece, uint32_t flags);

/// The same before anything else is done: BLK_OK too if nobody changed the document. If it cannot
/// be, the document is another one now, and the places of the app are of no use.
blk_result bk_large_follow_ready(blk_large *large);
