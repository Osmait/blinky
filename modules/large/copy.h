// The file as it would be saved now, from any byte on.
#pragma once

#include "large/structs.h"

#include <stdint.h>

/// **Reads.** Copies up to `bytes`, and says how many. Zero of them is the end of the file. With
/// some bytes copied it answers BLK_OK, also if the next page is not there yet.
blk_result bk_large_copy(
    blk_large *large, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *copied);
