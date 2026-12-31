// The functions of `blinky_lsp.h` that know about documents.
#define BLK_UNSTABLE
#include "base/assert.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/client.h"
#include "lsp/method.h"
#include "lsp/notebooks.h"
#include "lsp/objects.h"
#include "lsp/question.h"
#include "lsp/structs.h"
#include "lsp/sync.h"
#include "lsp/write.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

blk_result blk_lsp_document_open(
    blk_lsp *lsp, blk_document *document, blk_piece address, blk_piece language, uint32_t *number) {
    BK_ASSERT(lsp != NULL);
    BK_ASSERT(document != NULL);
    BK_ASSERT(number != NULL);
    if (!bk_lsp_is_text(address) || !bk_lsp_is_text(language)) return BLK_INVALID;
    return bk_lsp_result(
        bk_lsp_sync_open(&lsp->sync, &lsp->client, document, address, language, number));
}

blk_result blk_lsp_document_changed(blk_lsp *lsp, uint32_t document) {
    BK_ASSERT(lsp != NULL);
    const bk_result changed = bk_lsp_sync_changed(&lsp->sync, &lsp->client, document);
    const bk_lsp_document *one = bk_lsp_sync_get(&lsp->sync, document);
    if (changed != BK_OK || one->notebook == 0) return bk_lsp_result(changed);
    return bk_lsp_result(bk_lsp_notebooks_cell(&lsp->sync, &lsp->client, one));
}

blk_result blk_lsp_document_saved(blk_lsp *lsp, uint32_t document) {
    BK_ASSERT(lsp != NULL);
    return bk_lsp_result(bk_lsp_sync_saved(&lsp->sync, &lsp->client, document));
}

blk_result blk_lsp_document_hold(blk_lsp *lsp, uint32_t document, uint32_t request) {
    BK_ASSERT(lsp != NULL);
    return bk_lsp_result(bk_lsp_sync_hold(&lsp->sync, &lsp->client, document, request));
}

void blk_lsp_document_close(blk_lsp *lsp, uint32_t document) {
    BK_ASSERT(lsp != NULL);
    const bk_lsp_document *one = bk_lsp_sync_get(&lsp->sync, document);
    if (one != NULL && one->notebook > 0) {
        bk_lsp_notebooks_forget(&lsp->sync, &lsp->client, one);
    } else {
        bk_lsp_sync_forget(&lsp->sync, &lsp->client, document);
    }
}

static bool cells_are_good(const blk_lsp_cell *cells, uint32_t count) {
    BK_ASSERT(count <= UINT32_MAX);
    if (cells == NULL) return count == 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_lsp_cell *one = &cells[index];
        if (one->document == NULL) return false;
        if (one->kind != BLK_LSP_CELL_TEXT && one->kind != BLK_LSP_CELL_CODE) return false;
        if (!bk_lsp_is_text(one->address) || !bk_lsp_is_text(one->language)) return false;
    }
    BK_ASSERT(cells != NULL);
    return true;
}

blk_result blk_lsp_notebook_open(
    blk_lsp *lsp, const blk_lsp_notebook *notebook, uint32_t *notebook_number) {
    BK_ASSERT(lsp != NULL);
    BK_ASSERT(notebook_number != NULL);
    if (notebook == NULL) return BLK_INVALID;
    blk_lsp_notebook own;
    const blk_result known = bk_app_lsp_notebook_read(&own, notebook);
    if (known != BLK_OK) return known;
    if (!bk_lsp_is_text(own.address) || !bk_lsp_is_text(own.type)) return BLK_INVALID;
    if (!cells_are_good(own.cells, own.cells_count)) return BLK_INVALID;
    return bk_lsp_result(bk_lsp_notebooks_open(&lsp->sync, &lsp->client, &own, notebook_number));
}

blk_result blk_lsp_notebook_changed(blk_lsp *lsp, const blk_lsp_cells_change *change) {
    BK_ASSERT(lsp != NULL);
    BK_ASSERT(lsp->sync.notebooks_max > 0);
    if (change == NULL) return BLK_INVALID;
    blk_lsp_cells_change own;
    const blk_result known = bk_app_lsp_cells_change_read(&own, change);
    if (known != BLK_OK) return known;
    if (own.reserved != 0) return BLK_UNSUPPORTED;
    if (!cells_are_good(own.cells, own.cells_count)) return BLK_INVALID;
    return bk_lsp_result(bk_lsp_notebooks_changed(&lsp->sync, &lsp->client, &own));
}

blk_result blk_lsp_notebook_saved(blk_lsp *lsp, uint32_t notebook) {
    BK_ASSERT(lsp != NULL);
    return bk_lsp_result(bk_lsp_notebooks_saved(&lsp->sync, &lsp->client, notebook));
}

void blk_lsp_notebook_close(blk_lsp *lsp, uint32_t notebook) {
    BK_ASSERT(lsp != NULL);
    bk_lsp_notebooks_close(&lsp->sync, &lsp->client, notebook);
}

uint32_t blk_lsp_document_find(const blk_lsp *lsp, blk_piece address) {
    BK_ASSERT(lsp != NULL);
    if (!bk_lsp_is_text(address)) return 0;
    const bk_lsp_document *one = bk_lsp_sync_find(&lsp->sync, address);
    return one == NULL ? 0 : one->number;
}

blk_result blk_lsp_question_ask(blk_lsp *lsp, const blk_lsp_question *question, uint32_t *request) {
    BK_ASSERT(lsp != NULL);
    BK_ASSERT(question != NULL);
    blk_lsp_question own;
    const blk_result known = bk_app_lsp_question_read(&own, question);
    if (known != BLK_OK) return known;
    if (!bk_lsp_is_text(own.text) || !bk_lsp_is_text(own.json)) return BLK_INVALID;
    const uint32_t method = own.method;
    const blk_result may = bk_lsp_may_send(lsp, method);
    if (may != BLK_OK) return may;
    const bool has_document = bk_lsp_question_shape(method) != BK_LSP_SHAPE_FREE;
    const bk_lsp_document *document = bk_lsp_sync_get(&lsp->sync, own.document);
    if (has_document != (document != NULL)) return BLK_INVALID;
    // With another text that waits to be told, what it answers would be of the one of before.
    if (has_document) {
        const bk_result may_ask = bk_lsp_sync_may_ask(&lsp->sync, &lsp->client, document);
        if (may_ask != BK_OK) return bk_lsp_result(may_ask);
    }
    const bool is_request = bk_lsp_method_get(method)->is_request;
    if (is_request != (request != NULL)) return BLK_INVALID;
    bk_lsp_client *client = &lsp->client;
    const bk_result opened = is_request ? bk_lsp_client_ask(client, method)
                                        : bk_lsp_client_tell(client, method);
    if (opened != BK_OK) return bk_lsp_result(opened);
    const bk_result written = bk_lsp_question_write(
        &client->write, &own, document, client->offers.encoding);
    if (written != BK_OK) {
        bk_lsp_write_cancel(&client->write);
        return bk_lsp_result(written);
    }
    if (!is_request) return bk_lsp_result(bk_lsp_client_told(client));
    const bk_lsp_request what = {.tag = own.tag,
        .method = method,
        .document = document == NULL ? 0 : document->number,
        .version = document == NULL ? 0 : document->version};
    return bk_lsp_result(bk_lsp_client_asked(client, &what, request));
}
