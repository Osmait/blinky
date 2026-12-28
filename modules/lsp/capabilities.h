// What this client says that it can do, in `initialize`.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"
#include "lsp/write.h"

/// One value: the `capabilities` of the client.
void bk_lsp_capabilities_write(bk_lsp_write *write, blk_piece experimental, bool asks_problems);
