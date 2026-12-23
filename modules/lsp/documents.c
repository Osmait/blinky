// The functions of `blinky_lsp.h` that know about documents.
#define BLK_UNSTABLE
#include "base/assert.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/client.h"
#include "lsp/method.h"
#include "lsp/objects.h"
#include "lsp/question.h"
#include "lsp/sync.h"
#include "lsp/write.h"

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
    return bk_lsp_result(bk_lsp_sync_changed(&lsp->sync, &lsp->client, document));
}

blk_result blk_lsp_document_saved(blk_lsp *lsp, uint32_t document) {
    BK_ASSERT(lsp != NULL);
    return bk_lsp_result(bk_lsp_sync_saved(&lsp->sync, &lsp->client, document));
}

void blk_lsp_document_close(blk_lsp *lsp, uint32_t document) {
    BK_ASSERT(lsp != NULL);
    bk_lsp_sync_forget(&lsp->sync, &lsp->client, document);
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
    if (question->size != sizeof(*question)) return BLK_INVALID;
    if (!bk_lsp_is_text(question->text) || !bk_lsp_is_text(question->json)) return BLK_INVALID;
    const uint32_t method = question->method;
    const blk_result may = bk_lsp_may_send(lsp, method);
    if (may != BLK_OK) return may;
    const bool has_document = bk_lsp_question_shape(method) != BK_LSP_SHAPE_FREE;
    const bk_lsp_document *document = bk_lsp_sync_get(&lsp->sync, question->document);
    if (has_document != (document != NULL)) return BLK_INVALID;
    // The server has another text, and what it answers would be of that one.
    if (has_document && (document->is_late || !document->is_told)) return BLK_LIMIT_REACHED;
    const bool is_request = bk_lsp_method_get(method)->is_request;
    if (is_request != (request != NULL)) return BLK_INVALID;
    bk_lsp_client *client = &lsp->client;
    const bk_result opened = is_request ? bk_lsp_client_ask(client, method)
                                        : bk_lsp_client_tell(client, method);
    if (opened != BK_OK) return bk_lsp_result(opened);
    const bk_result written = bk_lsp_question_write(
        &client->write, question, document, client->offers.encoding);
    if (written != BK_OK) {
        bk_lsp_write_cancel(&client->write);
        return bk_lsp_result(written);
    }
    if (!is_request) return bk_lsp_result(bk_lsp_client_told(client));
    const bk_lsp_request what = {.tag = question->tag,
        .method = method,
        .document = document == NULL ? 0 : document->number,
        .version = document == NULL ? 0 : document->version};
    return bk_lsp_result(bk_lsp_client_asked(client, &what, request));
}
