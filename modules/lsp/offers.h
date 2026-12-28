// What a server can do: what it says when it starts, and what it adds and takes out later.
#pragma once

#include "base/arena.h"
#include "blinky.h"
#include "lsp/filter.h"
#include "lsp/json.h"
#include "lsp/method.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_LSP_REGISTRATION_BYTES_MAX 120U // Of its id. Servers write a name or a UUID.
#define BK_LSP_CHOICES_MAX 4U
#define BK_LSP_CHOICE_BYTES_MAX 4096U
#define BK_LSP_CHOICE_NODES_MAX 256U

typedef enum bk_lsp_sync_kind {
    BK_LSP_SYNC_NONE,
    BK_LSP_SYNC_FULL,
    BK_LSP_SYNC_CHANGES,
} bk_lsp_sync_kind;

/// Which notebooks a server wants, as it wrote it.
typedef struct bk_lsp_choice {
    bk_json json;
    bk_json_node nodes[BK_LSP_CHOICE_NODES_MAX];
    uint8_t text[BK_LSP_CHOICE_BYTES_MAX];
    bool is_used;
    bool wants_saved;
    uint8_t reserved[6];
} bk_lsp_choice;

typedef struct bk_lsp_registration {
    uint32_t choice; // From 1, for the notebooks.
    uint32_t method; // The one that it was registered with, or one of the two names of `offers.c`.
    uint32_t next;   // With the same bucket, or BK_JSON_NONE.
    uint32_t id_bytes;
    uint8_t id[BK_LSP_REGISTRATION_BYTES_MAX];
    bk_lsp_sync_kind sync;          // Of `didChange`.
    bool has[BK_LSP_METHODS_COUNT]; // Its method, and what its options say that is there too.
    bool wants_text_saved;          // Of `didSave`.
    bool is_gone;                   // Only while a message takes some of them out.
} bk_lsp_registration;

typedef struct bk_lsp_offers {
    bk_lsp_registration *registrations; // In the order in which they came.
    uint32_t *buckets; // Of their ids, as many as registrations. Each message makes them again.
    bk_lsp_choice *choices;
    uint32_t registrations_max;
    uint32_t registrations_count;
    uint32_t encoding;              // BLK_ENCODING_...
    bk_lsp_sync_kind sync;          // Since it started, as the next two.
    bool has[BK_LSP_METHODS_COUNT]; // The registrations are apart.
    bool wants_text_saved;
} bk_lsp_offers;

bk_lsp_offers bk_lsp_offers_create(bk_arena *arena, uint32_t registrations_max);

/// Reads `capabilities` of the answer to `initialize`, and forgets what there was. False if the
/// server counts in something that nobody offered.
bool bk_lsp_offers_start(bk_lsp_offers *self, const bk_json *json, uint32_t capabilities);

/// `client/registerCapability`. False if one of them does not fit or makes no sense, and then none
/// is there. A method that the protocol does not have is no mistake, and is left out. One with the
/// id and the method of another takes its place, and there has to be room for both until then.
bool bk_lsp_offers_add(bk_lsp_offers *self, const bk_json *json, uint32_t params);

/// `client/unregisterCapability`. False if one of them is not there, and was not left out when it
/// was registered. The others go. An id may be of several methods, and only the one that is said
/// goes.
bool bk_lsp_offers_remove(bk_lsp_offers *self, const bk_json *json, uint32_t params);

/// Whether the server has a method that the client may send. The ones of the protocol itself, as
/// `shutdown`, are always there.
bool bk_lsp_offers_has(const bk_lsp_offers *self, uint32_t method);

/// How it wants the changes of a document: as the last registration that is there says, or as when
/// it started.
bk_lsp_sync_kind bk_lsp_offers_sync(const bk_lsp_offers *self);

/// The same for the text with `didSave`.
bool bk_lsp_offers_wants_text_saved(const bk_lsp_offers *self);

/// Whether it wants a cell with a language, or without one the notebook itself.
bk_lsp_wanted bk_lsp_offers_wants(
    const bk_lsp_offers *self, const bk_lsp_address *notebook, blk_piece type, blk_piece language);

/// Whether it wants to know that a notebook was saved.
bool bk_lsp_offers_wants_saved(
    const bk_lsp_offers *self, const bk_lsp_address *notebook, blk_piece type);
