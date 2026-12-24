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

// libFuzzer calls it from another file, so it cannot be static.
// NOLINTNEXTLINE(misc-use-internal-linkage)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

// The server reads if there is little room left for what cannot wait, which is refused then.
static void read_for_room(void) {
    uint32_t pending = 0;
    (void)blk_lsp_pending(world.lsp, &pending);
    if (pending > SERVER_BYTES_MAX / 2U) (void)their_read();
}

// The server starts to want notebooks, or ends. Whether it does now.
static bool change_mind(bool wants) {
    // One that asks without reading is given up once its answer has no room.
    read_for_room();
    server_say(&world,
        wants ? "{'id':7,'method':'client/unregisterCapability','params':{'unregisterations':["
                "{'id':'n','method':'notebookDocument/sync'}]}}"
              : "{'id':7,'method':'client/registerCapability','params':{'registrations':["
                "{'id':'n','method':'notebookDocument/sync','registerOptions':"
                "{'notebookSelector':[{'notebook':'jupyter'}],'save':true}}]}}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
    return !wants;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static const char *const servers[] = {"{'textDocumentSync':2}",
        "{'notebookDocumentSync':{'notebookSelector':[{'notebook':'*','cells':["
        "{'language':'python'}]}]}}",
        "{'textDocumentSync':1,'notebookDocumentSync':{'notebookSelector':["
        "{'notebook':{'scheme':'file'}}]}}"};
    notebook_source source = {.data = data, .left = size};
    const uint32_t kind = notebook_below(&source, 3);
    bool wants = false; // All of them, as it said later.
    bool has_wanted = false;
    begin(servers[kind]);
    uint32_t book = book_open();
    while (source.left > 0) {
        const uint32_t pick = notebook_below(&source, 16);
        if (pick > 3) {
            any_step(book, &source);
            continue;
        }
        if (pick == 0) {
            wants = change_mind(wants);
            has_wanted = true;
        }
        if (pick == 1 && (wants || !has_wanted)) {
            // Its address may be opened again only once the server knows that it was closed.
            read_for_room();
            blk_lsp_notebook_close(world.lsp, book);
            book = book_open();
        }
        (void)their_read();
        // What it does not want any more stays as it was, and it gets nothing else.
        if (kind == 2 || wants) {
            check_same(NULL);
        } else if (!has_wanted) {
            if (kind == 1) check_same("python");
            if (kind == 0) check_alone();
        }
    }
    // One that wants nothing is not told that it closes.
    if (!wants) (void)change_mind(false);
    end(book);
    return 0;
}
