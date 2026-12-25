// Deleting from a byte of the file to another one, as far as they are. It goes from the end to the
// start, and each part is done whole or not at all.
#pragma once

#include "large/structs.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_large_erased {
    uint64_t start;
    uint64_t end;     // What is still to be deleted ends here.
    bool has_changed; // There is a step of undo, and the next part is of it too.
} bk_large_erased;

/// **Reads.** Does one part. BLK_NOTHING_TO_DO if there are no more.
blk_result bk_large_erase(blk_large *large, bk_large_erased *erased);
