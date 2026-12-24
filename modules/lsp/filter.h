// Whether a document or a notebook is one of those that a server names, with its filters.
#pragma once

#include "blinky.h"
#include "lsp/json.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_LSP_PATH_BYTES_MAX 2048U

/// An address in its parts: `scheme:path`. The path has its letters, and not `%20`.
typedef struct bk_lsp_address {
    blk_piece scheme;
    uint32_t path_bytes;
    uint32_t reserved;
    uint8_t path[BK_LSP_PATH_BYTES_MAX];
} bk_lsp_address;

/// The next letter of an address, which may be written as `%3A`. `*at` goes after it.
uint8_t bk_lsp_address_letter(blk_piece address, uint64_t *at);

/// As `URI.fsPath`: `//host/path` if there is a host, and `c:/path` for a disk of Windows. False if
/// it is no address, or if it is too long.
bool bk_lsp_address_read(bk_lsp_address *self, blk_piece text);

/// A document, and the notebook that it is a cell of.
typedef struct bk_lsp_candidate {
    const bk_lsp_address *address;
    const bk_lsp_address *notebook; // NULL if it is in none.
    blk_piece language;
    blk_piece type; // Of the notebook.
} bk_lsp_candidate;

/// Whether a pattern, which is a text or a `RelativePattern`, has a path.
bool bk_lsp_filter_has_path(const bk_json *json, uint32_t pattern, const bk_lsp_address *address);

/// As `score` of Monaco: 10 if the filter names it, 5 if it is for any, and 0 if it is for others.
uint32_t bk_lsp_filter_score(const bk_json *json, uint32_t filter, const bk_lsp_candidate *one);

typedef enum bk_lsp_wanted {
    BK_LSP_WANTED_NOT,      // The notebook is not for this server.
    BK_LSP_WANTED_NOTEBOOK, // It is, but not a cell with this language.
    BK_LSP_WANTED_CELL,
} bk_lsp_wanted;

/// What `NotebookDocumentSyncOptions` say of a cell with a language. Without a language, whether
/// the notebook goes even with no cells.
bk_lsp_wanted bk_lsp_filter_notebook(const bk_json *json, uint32_t options,
    const bk_lsp_address *notebook, blk_piece type, blk_piece language);
