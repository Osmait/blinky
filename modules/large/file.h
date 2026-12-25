// The file is another one: it was saved, it is longer, or somebody else wrote it.
#pragma once

#include "large/structs.h"

#include <stdint.h>

/// What `bk_large_copy` gives is the file now. Every page is one of it, and nothing is edited. Undo
/// goes on, but for the pages that went away whole.
void bk_large_saved(blk_large *large);

/// **Reads**, if the end of the file is in the window. It has more bytes, and the ones of before
/// are the same. BLK_LIMIT_REACHED if there is no room for its pages. If it is not BLK_OK, nothing
/// changed.
blk_result bk_large_grow(blk_large *large, uint64_t file_bytes);

/// Nothing is known of its bytes any more. What was edited stays, the document is empty, and there
/// is no undo. The same answers.
blk_result bk_large_replace(blk_large *large, uint64_t file_bytes);
