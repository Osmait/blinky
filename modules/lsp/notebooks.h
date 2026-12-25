// The notebooks that a server knows. Their cells are documents as any other one, joined in a list
// in their order, so what changes in the text of one is in `sync.h`.
#pragma once

#include "base/result.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/client.h"
#include "lsp/sync.h"

#include <stdint.h>

/// BK_INVALID if some address is open, and BK_LIMIT_REACHED if there is no place for all of it.
/// Then nothing changed. The number of each cell is written in it.
bk_result bk_lsp_notebooks_open(
    bk_lsp_sync *self, bk_lsp_client *client, const blk_lsp_notebook *notebook, uint32_t *number);

/// Some cells go, and others come in their place. As above.
bk_result bk_lsp_notebooks_changed(
    bk_lsp_sync *self, bk_lsp_client *client, const blk_lsp_cells_change *change);

bk_result bk_lsp_notebooks_saved(bk_lsp_sync *self, bk_lsp_client *client, uint32_t number);

/// The documents of its cells may go away when this returns.
void bk_lsp_notebooks_close(bk_lsp_sync *self, bk_lsp_client *client, uint32_t number);

/// After the text of one of its cells changed. If all of them were too long to go, now they may
/// have room. BK_UNSUPPORTED if they do not.
bk_result bk_lsp_notebooks_cell(
    bk_lsp_sync *self, bk_lsp_client *client, const bk_lsp_document *cell);

/// Takes a cell out of its notebook.
void bk_lsp_notebooks_forget(bk_lsp_sync *self, bk_lsp_client *client, const bk_lsp_document *cell);

/// Says everything that waited for the server, or for room: notebooks and documents.
void bk_lsp_notebooks_flush(bk_lsp_sync *self, bk_lsp_client *client);

/// The server wants other things now. After this comes a flush.
void bk_lsp_notebooks_offered(bk_lsp_sync *self, const bk_lsp_client *client);
