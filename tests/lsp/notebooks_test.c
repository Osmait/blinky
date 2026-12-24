// What a server knows of a notebook is always what the app has, without the cells that the server
// did not ask for.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/notebook_model.h"
#include "lsp/server.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static void always_the_same(void) {
    static const struct {
        const char *capabilities;
        const char *language; // The only one that it wants.
        bool is_alone;
    } servers[] = {
        {"{'notebookDocumentSync':{'notebookSelector':[{'notebook':'jupyter'}],'save':true}}", NULL,
            false},
        {"{'positionEncoding':'utf-8','textDocumentSync':1,'notebookDocumentSync':{"
         "'notebookSelector':[{'notebook':{'notebookType':'other'}},"
         "{'notebook':{'scheme':'file','pattern':'**/*.nb'},'cells':[{'language':'python'}]}]}}",
            "python", false},
        {"{'textDocumentSync':2}", NULL, true},
        {"{'textDocumentSync':2,'notebookDocumentSync':{'notebookSelector':[{'cells':["
         "{'language':'*'}]}]}}",
            NULL, false},
    };
    notebook_source source = {.state = 17};
    for (uint32_t round = 0; round < 24; round += 1) {
        const uint32_t kind = round % 4U;
        begin(servers[kind].capabilities);
        for (uint32_t at = 0; at < round % 5U; at += 1) {
            ours[at] = cell_new(at % 2U == 0 ? "python" : "markdown", "one\ntwo");
            ours_count += 1;
        }
        const uint32_t book = book_open();
        for (uint32_t turn = 0; turn < 300; turn += 1) {
            any_step(book, &source);
            // Several messages may wait.
            if (notebook_below(&source, 3) == 0) continue;
            (void)their_read();
            if (servers[kind].is_alone) {
                check_alone();
            } else {
                check_same(servers[kind].language);
            }
        }
        TEST_CHECK(theirs.small > 50 && late_count == 0);
        TEST_CHECK((theirs.alone > 0) == servers[kind].is_alone);
        end(book);
    }
}

#define ANY "{'notebookDocumentSync':{'notebookSelector':[{'notebook':'*'}]},'hoverProvider':true}"

static blk_result hover(uint32_t document) {
    const blk_lsp_question question = {
        .size = sizeof(question), .method = BLK_LSP_TEXT_DOCUMENT_HOVER, .document = document};
    uint32_t request = 0;
    const blk_result result = blk_lsp_question_ask(world.lsp, &question, &request);
    if (result == BLK_OK) TEST_CHECK(blk_lsp_cancel(world.lsp, request) == BLK_OK);
    return result;
}

// Without room for the cells, nobody asks about any, and once there is, all of it is opened again.
static void without_room(void) {
    begin(ANY);
    ours[0] = cell_new("python", "a");
    ours_count = 1;
    const uint32_t book = book_open();
    TEST_CHECK(strcmp(their_read(), "didOpen") == 0);
    static char big[3000];
    (void)memset(big, 'b', sizeof(big) - 1U);
    notebook_source source = {.state = 18};
    for (uint32_t round = 0; round < 12; round += 1) {
        uint32_t late = 0;
        while (late < 3) {
            our_cell fresh = cell_new("python", big);
            const uint32_t removed = ours_count > 6 ? 2 : notebook_below(&source, 2);
            book_change(
                book, notebook_below(&source, ours_count - removed + 1U), removed, &fresh, 1);
            // The number is good, whether the server has it or not.
            if (hover(fresh.number) == BLK_LIMIT_REACHED) late += 1;
        }
        for (uint32_t at = 0; at < ours_count; at += 1) {
            TEST_CHECK(hover(ours[at].number) == BLK_LIMIT_REACHED);
        }
        edit(ours[0].document, 0, 0, "z");
        (void)blk_lsp_document_changed(world.lsp, ours[0].number);
        TEST_CHECK(blk_lsp_notebook_saved(world.lsp, book) == BLK_OK);
        (void)their_read();
        check_same(NULL);
        TEST_CHECK(hover(ours[0].number) == BLK_OK);
        (void)their_read();
    }
    // Closed while the server knows less.
    while (hover(ours[0].number) == BLK_OK) {
        our_cell fresh = cell_new("python", big);
        book_change(book, 0, ours_count > 6 ? 2 : 0, &fresh, 1);
    }
    end(book);
}

// A server says that it knows of notebooks once it has their cells as documents.
static void registered_later(void) {
    begin("{'textDocumentSync':2}");
    ours[0] = cell_new("python", "a");
    ours[1] = cell_new("markdown", "b");
    ours_count = 2;
    const uint32_t book = book_open();
    (void)their_read();
    check_alone();
    server_say(&world, "{'id':1,'method':'client/registerCapability','params':{'registrations':["
                       "{'id':'n','method':'notebookDocument/sync','registerOptions':"
                       "{'notebookSelector':[{'notebook':'jupyter','cells':["
                       "{'language':'python'}]}]}}]}}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
    TEST_CHECK(strcmp(their_read(), "didOpen") == 0);
    check_same("python");
    // And then of more cells.
    server_say(&world, "{'id':2,'method':'client/registerCapability','params':{'registrations':["
                       "{'id':'m','method':'notebookDocument/sync','registerOptions':"
                       "{'notebookSelector':[{'cells':[{'language':'markdown'}]}]}}]}}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
    (void)their_read();
    check_same(NULL);
    // Nothing of them is left: it gets nothing more, and all of it if it asks again.
    server_say(&world, "{'id':3,'method':'client/unregisterCapability','params':{"
                       "'unregisterations':[{'id':'n','method':'notebookDocument/sync'},"
                       "{'id':'m','method':'notebookDocument/sync'}]}}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
    TEST_CHECK(blk_lsp_has(world.lsp, BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE) == 0);
    (void)their_read();
    edit(ours[0].document, 0, 0, "z");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, ours[0].number) == BLK_OK);
    our_cell fresh = cell_new("python", "c");
    book_change(book, 1, 1, &fresh, 1);
    server_say(&world, "{'id':4,'method':'client/registerCapability','params':{'registrations':["
                       "{'id':'n','method':'notebookDocument/sync','registerOptions':"
                       "{'notebookSelector':[{'notebook':'jupyter'}]}}]}}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
    (void)their_read();
    check_same(NULL);
    end(book);
}

static void what_is_refused(void) {
    begin(NULL);
    ours[0] = cell_new("python", "a");
    ours_count = 1;
    // Before the server is ready.
    const uint32_t book = book_open();
    blk_document *other = document_new("x");
    blk_lsp_cell cells[2] = {
        {.document = other, .address = piece("cell:x"), .language = piece("python"), .kind = 2},
        {.document = other, .address = piece("cell:x"), .language = piece("python"), .kind = 2}};
    blk_lsp_cells_change change = {
        .size = sizeof(change), .notebook = book, .cells = cells, .cells_count = 2};
    // Twice the same address, one that is there, and one of no kind.
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &change) == BLK_INVALID);
    cells[1].address = piece(ours[0].name);
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &change) == BLK_INVALID);
    TEST_CHECK(blk_lsp_document_find(world.lsp, piece("cell:x")) == 0);
    cells[1].address = piece("cell:y");
    cells[1].kind = 3;
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &change) == BLK_INVALID);
    change.cells_count = 0;
    change.first = 2;
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &change) == BLK_INVALID);
    change.first = 0;
    change.removed = 2;
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &change) == BLK_INVALID);
    change.removed = 0;
    change.reserved = 1;
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &change) == BLK_INVALID);
    change.reserved = 0;
    change.notebook = book + 100U;
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &change) == BLK_INVALID);
    TEST_CHECK(blk_lsp_notebook_saved(world.lsp, book + 100U) == BLK_INVALID);
    const blk_lsp_notebook same = {
        .size = sizeof(same), .address = piece("file:///a/b%2Enb"), .type = piece("jupyter")};
    uint32_t number = 0;
    TEST_CHECK(blk_lsp_notebook_open(world.lsp, &same, &number) == BLK_INVALID);
    TEST_CHECK(blk_document_destroy(other) == BLK_OK);
    server_start(&world, ANY);
    (void)their_read();
    check_same(NULL);
    // Closed and open again before the server reads anything.
    blk_lsp_notebook_close(world.lsp, book);
    const uint32_t again = book_open();
    TEST_CHECK(again != book);
    TEST_CHECK(strcmp(their_read(), "didOpen") == 0);
    check_same(NULL);
    end(again);
}

static void only_what_it_wants(void) {
    begin("{'notebookDocumentSync':{'notebookSelector':[{'notebook':'jupyter'}],'save':true}}");
    uint32_t book = book_open();
    TEST_CHECK(blk_lsp_notebook_saved(world.lsp, book) == BLK_OK);
    TEST_CHECK(strcmp(their_read(), "didSave") == 0);
    end(book);
    // A cell that it does not want is nothing for it.
    begin("{'hoverProvider':true,"
          "'notebookDocumentSync':{'notebookSelector':[{'cells':[{'language':'python'}]}]}}");
    ours[0] = cell_new("python", "a");
    ours_count = 1;
    book = book_open();
    (void)their_read();
    our_cell fresh = cell_new("sql", "a");
    book_change(book, 0, 0, &fresh, 1);
    // It is not late: it never goes.
    TEST_CHECK(hover(fresh.number) == BLK_UNSUPPORTED && hover(ours[1].number) == BLK_OK);
    (void)server_next(&world);
    (void)server_next(&world);
    book_change(book, 0, 1, NULL, 0);
    TEST_CHECK(theirs.messages == 1 && *their_read() == '\0');
    end(book);
    // Nobody asked for it.
    begin(ANY);
    book = book_open();
    TEST_CHECK(blk_lsp_notebook_saved(world.lsp, book) == BLK_OK);
    TEST_CHECK(strcmp(their_read(), "didOpen") == 0);
    end(book);
    // A notebook of another type is for nobody.
    begin("{'hoverProvider':true,'textDocumentSync':2,"
          "'notebookDocumentSync':{'notebookSelector':[{'notebook':'x'}]}}");
    ours[0] = cell_new("python", "a");
    ours_count = 1;
    book = book_open();
    TEST_CHECK(blk_lsp_document_changed(world.lsp, ours[0].number) == BLK_OK);
    (void)their_read();
    TEST_CHECK(theirs.messages == 0 && hover(ours[0].number) == BLK_UNSUPPORTED);
    end(book);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(always_the_same),
        TEST_CASE(without_room),
        TEST_CASE(registered_later),
        TEST_CASE(what_is_refused),
        TEST_CASE(only_what_it_wants),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
