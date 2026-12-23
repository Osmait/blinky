// The documents that a server knows, and how it learns what changes in each one.
//
// For each document there is a snapshot of the text that the server has. A command sends what is
// different: from the end of the text to its start, so that no change moves another one.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "blinky.h"
#include "lsp/client.h"
#include "lsp/pieces.h"
#include "lsp/write.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_LSP_ADDRESS_BYTES_MAX 2048U
#define BK_LSP_LANGUAGE_BYTES_MAX 64U
#define BK_LSP_CHANGES_MAX 1024U // Of one command. With more, all the text goes.

typedef struct bk_lsp_document {
    blk_document *document; // NULL if the app closed it. Then only the server has to know.
    blk_snapshot *before;   // What the server has, or NULL if nobody has to ask it.
    uint32_t number;        // Zero if the place is free. They are never used again.
    uint32_t version;       // It goes up with each command.
    uint32_t address_bytes;
    uint32_t language_bytes;
    bool is_told; // The server has it open.
    bool is_late; // It did not get the last changes, so all of the text goes when there is room.
    uint8_t language[BK_LSP_LANGUAGE_BYTES_MAX];
    uint8_t address[BK_LSP_ADDRESS_BYTES_MAX];
    uint8_t reserved[6];
} bk_lsp_document;

typedef struct bk_lsp_sync {
    bk_lsp_document *documents;
    blk_change *changes;
    bk_lsp_piece *pieces;
    uint32_t documents_max;
    uint32_t number_last;
} bk_lsp_sync;

bk_lsp_sync bk_lsp_sync_create(bk_arena *arena, uint32_t documents_max);

/// Releases every snapshot.
void bk_lsp_sync_close(bk_lsp_sync *self);

/// The document with a number, or NULL.
bk_lsp_document *bk_lsp_sync_get(const bk_lsp_sync *self, uint32_t number);

/// The one with an address, or NULL. Servers write some letters as `%3A` and others do not.
const bk_lsp_document *bk_lsp_sync_find(const bk_lsp_sync *self, blk_piece address);

/// BK_INVALID if there is one with that address, and BK_LIMIT_REACHED if there is no place or its
/// names are too long. The server knows it now, or when it is ready.
bk_result bk_lsp_sync_open(bk_lsp_sync *self, bk_lsp_client *client, blk_document *document,
    blk_piece address, blk_piece language, uint32_t *number);

/// After each command, undo or redo. BK_LIMIT_REACHED if the changes did not fit: the text goes
/// later.
bk_result bk_lsp_sync_changed(bk_lsp_sync *self, bk_lsp_client *client, uint32_t number);

bk_result bk_lsp_sync_saved(bk_lsp_sync *self, bk_lsp_client *client, uint32_t number);

/// The document may go away when this returns.
void bk_lsp_sync_forget(bk_lsp_sync *self, bk_lsp_client *client, uint32_t number);

/// Says everything that waited for the server, or for room.
void bk_lsp_sync_flush(bk_lsp_sync *self, bk_lsp_client *client);

/// Writes `textDocument` with its address, and with its version for what changes it. The object is
/// still open.
void bk_lsp_sync_address(bk_lsp_write *write, const bk_lsp_document *one, bool has_version);

/// Writes a position, with its key if it has one. `byte` is a place of the text.
void bk_lsp_sync_place(
    bk_lsp_write *write, const char *key, const blk_text *text, uint64_t byte, uint32_t encoding);
