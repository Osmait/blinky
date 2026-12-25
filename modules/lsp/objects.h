// What `blk_lsp` is, for the files that have its functions.
#pragma once

#include "base/result.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/client.h"
#include "lsp/sync.h"

#include <stdbool.h>
#include <stdint.h>

struct blk_lsp {
    bk_lsp_client client;
    bk_lsp_sync sync;
    blk_allocator allocator;
    uint64_t size_bytes;
};

blk_result bk_lsp_result(bk_result result);

/// Valid UTF-8, or empty.
bool bk_lsp_is_text(blk_piece piece);

/// Whether the app may send a method now. The life of the server has functions of its own, and so
/// do the documents.
blk_result bk_lsp_may_send(const blk_lsp *lsp, uint32_t method);

/// The same with a name that is not of the protocol.
blk_result bk_lsp_may_send_named(const blk_lsp *lsp, blk_piece name);
