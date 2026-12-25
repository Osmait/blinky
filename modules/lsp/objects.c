#define BLK_UNSTABLE
#include "lsp/objects.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/utf8.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/client.h"
#include "lsp/method.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TEXT_BYTES_MAX (1U << 30U)

blk_result bk_lsp_result(bk_result result) {
    BK_ASSERT(result <= BK_OK);
    if (result == BK_OK) return BLK_OK;
    if (result == BK_LIMIT_REACHED) return BLK_LIMIT_REACHED;
    if (result == BK_NOTHING_TO_DO) return BLK_NOTHING_TO_DO;
    if (result == BK_UNSUPPORTED) return BLK_UNSUPPORTED;
    BK_ASSERT(result == BK_INVALID);
    return BLK_INVALID;
}

bool bk_lsp_is_text(blk_piece piece) {
    if (piece.text_bytes == 0) return true;
    if (piece.text == NULL || piece.text_bytes > TEXT_BYTES_MAX) return false;
    BK_ASSERT(piece.text_bytes > 0);
    BK_ASSERT(piece.text != NULL);
    return bk_utf8_is_valid(piece.text, piece.text_bytes);
}

// The app does not send these by hand: other functions do.
static bool method_is_own(uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    BK_ASSERT(bk_lsp_method_get(method)->from != BK_LSP_FROM_SERVER);
    switch (method) {
    case BLK_LSP_CANCEL_REQUEST:
    case BLK_LSP_EXIT:
    case BLK_LSP_INITIALIZE:
    case BLK_LSP_INITIALIZED:
    case BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE:
    case BLK_LSP_NOTEBOOK_DOCUMENT_DID_CLOSE:
    case BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN:
    case BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE:
    case BLK_LSP_SHUTDOWN:
    case BLK_LSP_TEXT_DOCUMENT_DID_CHANGE:
    case BLK_LSP_TEXT_DOCUMENT_DID_CLOSE:
    case BLK_LSP_TEXT_DOCUMENT_DID_OPEN:
    case BLK_LSP_TEXT_DOCUMENT_DID_SAVE:
        return true;
    default:
        return false;
    }
}

blk_result bk_lsp_may_send(const blk_lsp *lsp, uint32_t method) {
    BK_ASSERT(lsp != NULL);
    BK_ASSERT(lsp->client.life <= BK_LSP_LOST);
    if (method >= BK_LSP_METHODS_COUNT) return BLK_INVALID;
    if (bk_lsp_method_get(method)->from == BK_LSP_FROM_SERVER) return BLK_INVALID;
    if (method_is_own(method)) return BLK_INVALID;
    if (lsp->client.life != BK_LSP_READY) return BLK_BUSY;
    return blk_lsp_has(lsp, method) != 0 ? BLK_OK : BLK_UNSUPPORTED;
}

blk_result bk_lsp_may_send_named(const blk_lsp *lsp, blk_piece name) {
    BK_ASSERT(lsp != NULL);
    BK_ASSERT(lsp->client.life <= BK_LSP_LOST);
    if (name.text_bytes == 0 || !bk_lsp_is_text(name)) return BLK_INVALID;
    const uint32_t method = bk_lsp_method_find(name.text, (uint32_t)name.text_bytes);
    if (method != BK_LSP_METHODS_COUNT) return BLK_INVALID;
    return lsp->client.life == BK_LSP_READY ? BLK_OK : BLK_BUSY;
}
