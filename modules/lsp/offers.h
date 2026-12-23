// What a server can do: what it says when it starts, and what it adds and takes out later.
#pragma once

#include "base/arena.h"
#include "lsp/json.h"
#include "lsp/method.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_LSP_REGISTRATION_BYTES_MAX 120U // Of its id. Servers write a name or a UUID.

typedef enum bk_lsp_sync_kind {
    BK_LSP_SYNC_NONE,
    BK_LSP_SYNC_FULL,
    BK_LSP_SYNC_CHANGES,
} bk_lsp_sync_kind;

typedef struct bk_lsp_registration {
    uint32_t method;
    uint32_t id_bytes;
    uint8_t id[BK_LSP_REGISTRATION_BYTES_MAX];
} bk_lsp_registration;

typedef struct bk_lsp_offers {
    bk_lsp_registration *registrations; // In the order in which they came.
    uint32_t registrations_max;
    uint32_t registrations_count;
    uint32_t encoding;              // BLK_ENCODING_...
    bk_lsp_sync_kind sync;          // How it wants the changes of a document.
    bool has[BK_LSP_METHODS_COUNT]; // Since it started. The registrations are apart.
    bool wants_text_saved;          // With `didSave`.
} bk_lsp_offers;

bk_lsp_offers bk_lsp_offers_create(bk_arena *arena, uint32_t registrations_max);

/// Reads `capabilities` of the answer to `initialize`, and forgets what there was. False if the
/// server counts in something that nobody offered.
bool bk_lsp_offers_start(bk_lsp_offers *self, const bk_json *json, uint32_t capabilities);

/// `client/registerCapability`. False if one of them does not fit or makes no sense, and then none
/// is there. A method that the protocol does not have is no mistake, and is left out.
bool bk_lsp_offers_add(bk_lsp_offers *self, const bk_json *json, uint32_t params);

/// `client/unregisterCapability`. False if one of them is not there. The others go.
bool bk_lsp_offers_remove(bk_lsp_offers *self, const bk_json *json, uint32_t params);

/// Whether the server has a method that the client may send. The ones of the protocol itself, as
/// `shutdown`, are always there.
bool bk_lsp_offers_has(const bk_lsp_offers *self, uint32_t method);
