// An app that does anything with a notebook, a server that reads late, and one that changes its
// mind about which notebooks it wants. Once everything was read, both have the same.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/notebook_model.h"
#include "lsp/server.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

// The server reads if there is little room left for what cannot wait, which is refused then.
static void read_for_room(void) {
    uint32_t pending = 0;
    (void)blk_lsp_pending(world.lsp, &pending);
    if (pending > SERVER_BYTES_MAX / 2U) (void)their_read();
}

// Something else that the server has not read leaves so many KiB for the notebook, or less.
static void crowd(uint32_t left) {
    static uint8_t params[SERVER_BYTES_MAX];
    uint32_t pending = 0;
    (void)blk_lsp_pending(world.lsp, &pending);
    if (pending + ((left + 1U) * 1024U) >= SERVER_BYTES_MAX) return;
    (void)memset(params, '1', sizeof(params));
    const blk_piece piece = {
        .text = params, .text_bytes = SERVER_BYTES_MAX - pending - ((left + 1U) * 1024U)};
    TEST_CHECK(blk_lsp_tell(world.lsp, BLK_LSP_SET_TRACE, piece) == BLK_OK);
}

// What the server asks for once it started: the notebooks with all of their cells, the ones with
// a language, or others. Each one comes and goes by itself.
#define WISHES_COUNT 3U

// The server starts to want something, or ends. Whether it does now.
static bool change_mind(uint32_t wish, bool wants) {
    static const char *const selectors[WISHES_COUNT] = {
        "{'notebook':'jupyter'}", "{'cells':[{'language':'python'}]}", "{'notebook':'another'}"};
    char body[400];
    TEST_CHECK(wish < WISHES_COUNT);
    // One that asks without reading is given up once its answer has no room.
    read_for_room();
    if (wants) {
        (void)snprintf(body, sizeof(body),
            "{'id':7,'method':'client/unregisterCapability','params':{'unregisterations':["
            "{'id':'n%u','method':'notebookDocument/sync'}]}}",
            wish);
    } else {
        (void)snprintf(body, sizeof(body),
            "{'id':7,'method':'client/registerCapability','params':{'registrations':["
            "{'id':'n%u','method':'notebookDocument/sync','registerOptions':"
            "{'notebookSelector':[%s],'save':true}}]}}",
            wish, selectors[wish]);
    }
    server_say(&world, body);
    TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
    return !wants;
}

// Everything was read, and there is a server of `kind` that wants these.
static void check_wanted(uint32_t kind, const bool wants[WISHES_COUNT], bool has_wanted) {
    if (kind == 2 || wants[0]) {
        check_same(NULL);
    } else if (kind == 1 || wants[1]) {
        // Without any of them the notebook may be open or not.
        check_same("python");
    } else if (wants[2]) {
        // It has the notebook no more, and its cells are of no use as documents.
        TEST_CHECK(!theirs.is_open && theirs.count == 0);
    } else if (!has_wanted) {
        check_alone();
    }
    // What it does not want any more stays as it was if it ends to want all of them.
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static const char *const servers[] = {"{'textDocumentSync':2}",
        "{'notebookDocumentSync':{'notebookSelector':[{'notebook':'*','cells':["
        "{'language':'python'}]}]}}",
        "{'textDocumentSync':1,'notebookDocumentSync':{'notebookSelector':["
        "{'notebook':{'scheme':'file'}}]}}"};
    notebook_source source = {.data = data, .left = size};
    const uint32_t kind = notebook_below(&source, 3);
    bool wants[WISHES_COUNT] = {false};
    bool has_wanted = false;
    begin(servers[kind]);
    uint32_t book = book_open();
    while (source.left > 0) {
        const uint32_t pick = notebook_below(&source, 16);
        if (pick > 3) {
            any_step(book, &source);
            continue;
        }
        if (pick == 2) {
            crowd(notebook_below(&source, 8));
            continue;
        }
        if (pick == 0) {
            const uint32_t wish = notebook_below(&source, WISHES_COUNT);
            wants[wish] = change_mind(wish, wants[wish]);
            has_wanted = true;
        }
        const bool wants_any = wants[0] || wants[1] || wants[2];
        if (pick == 1 && (wants_any || !has_wanted)) {
            // Its address may be opened again only once the server knows that it was closed.
            read_for_room();
            blk_lsp_notebook_close(world.lsp, book);
            book = book_open();
        }
        (void)their_read();
        check_wanted(kind, wants, has_wanted);
    }
    // One that wants nothing is not told that it closes.
    if (!wants[0]) (void)change_mind(0, false);
    end(book);
    return 0;
}
