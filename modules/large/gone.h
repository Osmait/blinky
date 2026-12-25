// Pages that are deleted whole. Nobody reads them, and they stay in the table until the file is
// saved, so undo only has to say that they are there again.
#pragma once

#include "large/structs.h"

#include <stdint.h>

/// **Reads**, if the window has to go away from them. The pages from one to another are not of the
/// file any more, and the window has the ones just before or after them. The first one was read
/// already, or it is an edited one. If it is not BLK_OK, nothing changed.
blk_result bk_large_gone_set(blk_large *large, uint32_t first, uint32_t last);

/// **Reads.** They are of the file again, and the window goes to the first one that has something.
blk_result bk_large_gone_unset(blk_large *large, uint32_t first, uint32_t last);
