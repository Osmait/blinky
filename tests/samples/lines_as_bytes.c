// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
#define BLK_UNSTABLE
#include "blinky.h"

blk_result sample_format(blk_formatting *formatting, const blk_diff_change *change);

// The lines of a change are not the bytes to format.
blk_result sample_format(blk_formatting *formatting, const blk_diff_change *change) {
    return blk_formatting_ask(formatting, &change->lines.modified);
}
