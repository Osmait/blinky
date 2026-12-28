// What a server knows of a notebook is always what the app has, without the cells that the server
// did not ask for.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/notebook_model.h"
#include "lsp/objects.h" // NOLINT(misc-include-cleaner): what is inside of a `blk_lsp`.
#include "lsp/server.h"
#include "lsp/sync.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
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

// The cells of a notebook go together. If they are longer than all of the room, nobody waits for
// it, and they go once some of them are out, or shorter.
static void longer_than_the_room(void) {
    static const struct {
        uint32_t count;
        uint32_t bytes;
        char letter;
    } books[] = {{24, 3900, 'b'}, {20, 2000, '"'}, {16, 3990, 'b'}};
    // The texts of the last one have 63,840 bytes, which fit in 65,536, but not with all the rest.
    static char text[4000];
    for (uint32_t kind = 0; kind < 6; kind += 1) {
        const uint32_t count = books[kind / 2U].count;
        begin(ANY);
        (void)memset(text, books[kind / 2U].letter, sizeof(text));
        text[books[kind / 2U].bytes] = '\0';
        for (uint32_t at = 0; at < count; at += 1) ours[at] = cell_new("python", text);
        ours_count = count;
        const uint32_t book = book_open();
        for (uint32_t at = 0; at < count; at += 1) {
            TEST_CHECK(hover(ours[at].number) == BLK_UNSUPPORTED);
        }
        edit(ours[3].document, 0, 0, "z");
        TEST_CHECK(blk_lsp_document_changed(world.lsp, ours[3].number) == BLK_UNSUPPORTED);
        TEST_CHECK(blk_lsp_notebook_saved(world.lsp, book) == BLK_UNSUPPORTED);
        TEST_CHECK(*their_read() == '\0' && !theirs.is_open);
        if (kind % 2U == 0) {
            book_change(book, 1, count - 10U, NULL, 0);
        } else {
            for (uint32_t at = 5; at < count; at += 1) {
                edit(ours[at].document, 0, books[kind / 2U].bytes, "");
                const blk_result said = blk_lsp_document_changed(world.lsp, ours[at].number);
                TEST_CHECK(said == (hover(ours[0].number) == BLK_OK ? BLK_OK : BLK_UNSUPPORTED));
                (void)their_read();
            }
        }
        TEST_CHECK(hover(ours[0].number) == BLK_OK);
        TEST_CHECK(blk_lsp_notebook_saved(world.lsp, book) == BLK_OK);
        (void)their_read();
        check_same(NULL);
        end(book);
    }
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

static void server_takes_back(const char *id) {
    char body[256];
    (void)snprintf(body, sizeof(body),
        "{'id':9,'method':'client/unregisterCapability','params':{'unregisterations':["
        "{'id':'%s','method':'notebookDocument/sync'}]}}",
        id);
    server_say(&world, body);
    TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
}

// It takes back one of the things that it asked for, and another one is still there.
static void unregistered_in_part(void) {
    begin("{'textDocumentSync':2,'hoverProvider':true}");
    ours[0] = cell_new("python", "a");
    ours[1] = cell_new("markdown", "b");
    ours_count = 2;
    server_say(&world, "{'id':1,'method':'client/registerCapability','params':{'registrations':["
                       "{'id':'n','method':'notebookDocument/sync','registerOptions':"
                       "{'notebookSelector':[{'cells':[{'language':'python'}]}]}},"
                       "{'id':'m','method':'notebookDocument/sync','registerOptions':"
                       "{'notebookSelector':[{'cells':[{'language':'markdown'}]}]}},"
                       "{'id':'o','method':'notebookDocument/sync','registerOptions':"
                       "{'notebookSelector':[{'notebook':'another'}]}}]}}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
    const uint32_t book = book_open();
    (void)their_read();
    check_same(NULL);
    server_takes_back("m");
    TEST_CHECK(strcmp(their_read(), "didOpen") == 0);
    check_same("python");
    TEST_CHECK(hover(ours[0].number) == BLK_OK && hover(ours[1].number) == BLK_UNSUPPORTED);
    (void)their_read();
    // What it still wants stays open, and nothing is said.
    const uint32_t messages = theirs.messages;
    server_takes_back("m2");
    (void)their_read();
    TEST_CHECK(theirs.messages == messages + 1U);
    // Only one for other notebooks is left.
    server_takes_back("n");
    TEST_CHECK(strcmp(their_read(), "didClose") == 0);
    TEST_CHECK(!theirs.is_open && hover(ours[0].number) == BLK_UNSUPPORTED);
    end(book);
}

// What a server does while its cells move.
typedef enum moving {
    WORKS,
    LOST,
    STOPPED,
    UNREGISTERED,
    READS_NOTHING,
    READS_NOTHING_ALONE, // And it knows of no notebooks.
    MOVINGS_COUNT,
} moving;

#define WANTS                                                                                      \
    "{'id':1,'method':'client/registerCapability','params':{'registrations':["                     \
    "{'id':'n','method':'notebookDocument/sync','registerOptions':"                                \
    "{'notebookSelector':[{'notebook':'jupyter'}]}}]}}"

static void server_does(moving what) {
    if (what == LOST) blk_lsp_lose(world.lsp);
    if (what == STOPPED) {
        TEST_CHECK(blk_lsp_stop_server(world.lsp) == BLK_OK);
        server_say(&world, "{'id':2,'result':null}");
        TEST_CHECK(server_event(&world).kind == BLK_LSP_STOPPED);
    }
    if (what == UNREGISTERED) {
        server_say(&world, "{'id':2,'method':'client/unregisterCapability','params':{"
                           "'unregisterations':[{'id':'n','method':'notebookDocument/sync'}]}}");
        TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
    }
}

// Each cell goes and others come, more times than places, so none of them is left behind.
static void ended_without_places(uint32_t book) {
    for (uint32_t turn = 0; turn < 300; turn += 1) {
        our_cell fresh = cell_new("python", "c");
        book_change(book, turn % 3U, 1, &fresh, 1);
    }
    blk_lsp_notebook_close(world.lsp, book);
    for (uint32_t at = 0; at < ours_count; at += 1) {
        TEST_CHECK(blk_document_destroy(ours[at].document) == BLK_OK);
    }
    blk_lsp_destroy(world.lsp);
    TEST_CHECK(world.memory.alive == 0);
}

// A cell that moves goes in one call and comes in another, whatever the server does meanwhile.
static void moved(void) {
    static char big[3000];
    (void)memset(big, 'b', sizeof(big) - 1U);
    for (moving what = WORKS; what < MOVINGS_COUNT; what += 1) {
        const bool is_alone = what == READS_NOTHING_ALONE;
        const bool is_quiet = what == READS_NOTHING || is_alone;
        begin("{'textDocumentSync':2}");
        if (!is_alone) {
            server_say(&world, WANTS);
            TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
        }
        for (uint32_t at = 0; at < 3; at += 1) ours[at] = cell_new("python", is_quiet ? big : "a");
        ours_count = 3;
        const uint32_t book = book_open();
        (void)their_read();
        server_does(what);
        for (uint32_t turn = 0; turn < 300; turn += 1) {
            book_move(book, turn % 3U, (turn + 1U + (turn % 2U)) % 3U);
            edit(ours[0].document, 0, 0, "z");
            const blk_result said = blk_lsp_document_changed(world.lsp, ours[0].number);
            TEST_CHECK(said == BLK_OK || (is_quiet && said == BLK_LIMIT_REACHED));
            if (what != WORKS) continue;
            (void)their_read();
            check_same(NULL);
        }
        if (what == LOST || what == STOPPED) {
            ended_without_places(book);
            continue;
        }
        if (what == UNREGISTERED) {
            server_say(&world, WANTS);
            TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
        }
        (void)their_read();
        if (is_alone) check_alone();
        if (!is_alone) check_same(NULL);
        end(book);
    }
}

// One that comes back with another that is refused waits as before, and may come alone.
// The cell that went, and that the server still has.
static const bk_lsp_document *closed_find(uint32_t book) {
    const bk_lsp_sync *sync = &world.lsp->sync;
    for (uint32_t index = 0; index < sync->documents_max; index += 1) {
        const bk_lsp_document *one = &sync->documents[index];
        if (one->number > 0 && one->notebook == book && one->document == NULL) return one;
    }
    TEST_CHECK(false);
    return NULL;
}

static void moved_and_refused(void) {
    begin(ANY);
    ours[0] = cell_new("python", "a");
    ours[1] = cell_new("python", "b");
    ours_count = 2;
    const uint32_t book = book_open();
    (void)their_read();
    // A message that leaves no room for the next one.
    static char params[SERVER_BYTES_MAX];
    (void)memset(params, '1', SERVER_BYTES_MAX - 200U);
    TEST_CHECK(blk_lsp_tell(world.lsp, BLK_LSP_SET_TRACE, piece(params)) == BLK_OK);
    const blk_lsp_cells_change out = {.size = sizeof(out), .notebook = book, .removed = 1};
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &out) == BLK_OK);
    blk_lsp_cell cells[2];
    for (uint32_t at = 0; at < 2; at += 1) {
        cells[at] = (blk_lsp_cell){.document = ours[at].document,
            .address = piece(ours[at].name),
            .language = piece("python"),
            .kind = BLK_LSP_CELL_CODE};
    }
    blk_lsp_cells_change in = {
        .size = sizeof(in), .notebook = book, .cells = cells, .cells_count = 2};
    const bk_lsp_document waits = *closed_find(book);
    cells[0].number = 77;
    cells[0].language = piece("another");
    cells[0].kind = BLK_LSP_CELL_TEXT;
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &in) == BLK_INVALID);
    TEST_CHECK(blk_lsp_document_find(world.lsp, cells[0].address) == 0);
    // The one that came back waits as it did, and nobody was told a number.
    const bk_lsp_document *after = closed_find(book);
    TEST_CHECK(after->number == waits.number && after->version == waits.version);
    TEST_CHECK(after->commands == waits.commands && after->is_late == waits.is_late);
    TEST_CHECK(after->kind == waits.kind && after->language_bytes == waits.language_bytes);
    TEST_CHECK(memcmp(after->language, waits.language, waits.language_bytes) == 0);
    TEST_CHECK(cells[0].number == 77);
    cells[0].language = piece("python");
    cells[0].kind = BLK_LSP_CELL_CODE;
    // Another notebook cannot have it yet.
    const blk_lsp_notebook other = {.size = sizeof(other),
        .cells_count = 1,
        .cells = cells,
        .address = piece("file:///a/c.nb"),
        .type = piece("jupyter")};
    uint32_t number = 0;
    TEST_CHECK(blk_lsp_notebook_open(world.lsp, &other, &number) == BLK_LIMIT_REACHED);
    in.cells_count = 1;
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &in) == BLK_OK);
    ours[0].number = cells[0].number;
    TEST_CHECK(hover(ours[0].number) == BLK_LIMIT_REACHED);
    (void)their_read();
    check_same(NULL);
    TEST_CHECK(hover(ours[0].number) == BLK_OK);
    end(book);
}

// Leaves room for so many bytes, or for one or two less.
static void fill(uint32_t left) {
    static char params[SERVER_BYTES_MAX];
    uint32_t bytes = 0;
    // The first one says how much all of them need.
    (void)snprintf(params, sizeof(params), "{\"value\":\"%05u\"}", 0U);
    TEST_CHECK(blk_lsp_tell(world.lsp, BLK_LSP_SET_TRACE, piece(params)) == BLK_OK);
    (void)blk_lsp_pending(world.lsp, &bytes);
    const uint32_t rest = SERVER_BYTES_MAX - (2U * bytes) - left + 2U;
    (void)snprintf(params, sizeof(params), "{\"value\":\"%0*u\"}", (int32_t)rest, 0U);
    TEST_CHECK(blk_lsp_tell(world.lsp, BLK_LSP_SET_TRACE, piece(params)) == BLK_OK);
    (void)blk_lsp_pending(world.lsp, &bytes);
    TEST_CHECK(bytes + left <= SERVER_BYTES_MAX && bytes + left + 3U > SERVER_BYTES_MAX);
}

// A cell that the server has as a document goes, without room to say it, and the server wants
// notebooks then. It comes back with a shorter address that is the same one, so that has room.
static void back_with_other_letters(void) {
    static char name[NAME_MAX];
    // To close the cell takes 2,166. The least is for the answer to the server.
    for (uint32_t left = 200; left < 2160; left += 20) {
        begin("{'textDocumentSync':2,'hoverProvider':true}");
        ours[0] = cell_new("python", "a");
        (void)memcpy(ours[0].name, "cell:", 6);
        (void)memcpy(name, "cell:", 6);
        for (uint32_t at = 0; at < 681; at += 1) {
            (void)memcpy(&ours[0].name[5U + (at * 3U)], "%61", 4);
            (void)memcpy(&name[5U + at], "a", 2);
        }
        ours_count = 1;
        edit(ours[0].document, 0, 0, "z");
        const uint32_t book = book_open();
        (void)their_read();
        fill(left);
        const blk_lsp_cells_change out = {.size = sizeof(out), .notebook = book, .removed = 1};
        TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &out) == BLK_OK);
        server_say(&world, WANTS);
        TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
        // Another document, that did less than the one of before.
        TEST_CHECK(blk_document_destroy(ours[0].document) == BLK_OK);
        ours[0].document = document_new("b");
        blk_lsp_cell cell = {.document = ours[0].document,
            .address = piece(name),
            .language = piece("python"),
            .kind = BLK_LSP_CELL_CODE};
        const blk_lsp_cells_change in = {
            .size = sizeof(in), .notebook = book, .cells = &cell, .cells_count = 1};
        TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &in) == BLK_OK);
        ours[0].number = cell.number;
        TEST_CHECK(blk_lsp_document_find(world.lsp, piece(name)) == cell.number);
        TEST_CHECK(hover(cell.number) == BLK_LIMIT_REACHED);
        // It has the name that the server knows since the start.
        (void)their_read();
        check_same(NULL);
        TEST_CHECK(hover(cell.number) == BLK_OK);
        end(book);
    }
}

// A cell of a notebook that waits to be opened answers as a document that waits: there is no room
// now, or there never will be.
static void changed_while_it_waits(void) {
    static char big[4000];
    (void)memset(big, 'b', sizeof(big) - 1U);
    begin(ANY);
    for (uint32_t at = 0; at < 16; at += 1) ours[at] = cell_new("python", at == 0 ? "a" : big);
    ours_count = 16;
    fill(200);
    const uint32_t book = book_open();
    blk_document *document = ours[0].document;
    TEST_CHECK(hover(ours[0].number) == BLK_LIMIT_REACHED);
    edit(document, 0, 0, "z");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, ours[0].number) == BLK_LIMIT_REACHED);
    // One more is too much for all of the room, and nobody waits for that.
    edit(document, 0, 0, big);
    TEST_CHECK(blk_lsp_document_changed(world.lsp, ours[0].number) == BLK_LIMIT_REACHED);
    edit(document, 0, 0, big);
    TEST_CHECK(blk_lsp_document_changed(world.lsp, ours[0].number) == BLK_UNSUPPORTED);
    TEST_CHECK(hover(ours[0].number) == BLK_UNSUPPORTED);
    // Shorter again, and what was there before still waits.
    edit(document, 0, 2U * (sizeof(big) - 1U), "");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, ours[0].number) == BLK_LIMIT_REACHED);
    TEST_CHECK(hover(ours[0].number) == BLK_LIMIT_REACHED);
    (void)their_read();
    check_same(NULL);
    edit(document, 0, 0, "y");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, ours[0].number) == BLK_OK);
    (void)their_read();
    check_same(NULL);
    end(book);
}

// A change that has no room is said later, once, however many times it was tried.
static void one_version_for_each_change(void) {
    begin(ANY);
    ours[0] = cell_new("python", "a");
    ours_count = 1;
    const uint32_t book = book_open();
    (void)their_read();
    const int64_t before = theirs.version;
    fill(20);
    for (uint32_t turn = 0; turn < 5; turn += 1) {
        edit(ours[0].document, 0, 0, "z");
        TEST_CHECK(blk_lsp_document_changed(world.lsp, ours[0].number) == BLK_LIMIT_REACHED);
    }
    (void)their_read();
    check_same(NULL);
    TEST_CHECK(theirs.version == before + 1);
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
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &change) == BLK_UNSUPPORTED);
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

// A server that knows no notebooks and reads the files. A cell comes back with another document,
// which gives its text the number of the one that the server has.
static void back_with_the_same_number(void) {
    begin("{'hoverProvider':true,'textDocumentSync':{'openClose':true,'save':true}}");
    ours[0] = cell_new("python", "one");
    ours_count = 1;
    const uint32_t book = book_open();
    (void)their_read();
    fill(20);
    const blk_lsp_cells_change out = {.size = sizeof(out), .notebook = book, .removed = 1};
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &out) == BLK_OK);
    TEST_CHECK(blk_document_destroy(ours[0].document) == BLK_OK);
    ours[0].document = document_new("other");
    blk_lsp_cell cell = {.document = ours[0].document,
        .address = piece(ours[0].name),
        .language = piece("python"),
        .kind = BLK_LSP_CELL_CODE};
    const blk_lsp_cells_change in = {
        .size = sizeof(in), .notebook = book, .cells = &cell, .cells_count = 1};
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &in) == BLK_OK);
    ours[0].number = cell.number;
    const bk_lsp_document *one = bk_lsp_sync_get(&world.lsp->sync, cell.number);
    TEST_CHECK(one->is_told && one->their_content == one->content);
    TEST_CHECK(bk_lsp_sync_is_behind(&world.lsp->client, one));
    (void)their_read();
    end(book);
}

// The version of the notebook goes up with each change of its cells, and with their texts.
static void no_more_versions(void) {
    begin(ANY);
    ours[0] = cell_new("python", "a");
    ours_count = 1;
    const uint32_t book = book_open();
    (void)their_read();
    bk_lsp_sync_notebook(&world.lsp->sync, book)->version = INT32_MAX - 1;
    edit(ours[0].document, 0, 0, "z");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, ours[0].number) == BLK_OK);
    (void)their_read();
    check_same(NULL);
    TEST_CHECK(theirs.version == INT32_MAX);
    const uint32_t messages = theirs.messages;
    edit(ours[0].document, 0, 0, "y");
    TEST_CHECK(blk_lsp_document_changed(world.lsp, ours[0].number) == BLK_LIMIT_REACHED);
    TEST_CHECK(hover(ours[0].number) == BLK_LIMIT_REACHED);
    our_cell more = cell_new("python", "more");
    blk_lsp_cell cell = {.document = more.document,
        .address = piece(more.name),
        .language = piece("python"),
        .kind = BLK_LSP_CELL_CODE};
    const blk_lsp_cells_change change = {
        .size = sizeof(change), .notebook = book, .cells = &cell, .cells_count = 1};
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &change) == BLK_LIMIT_REACHED);
    TEST_CHECK(blk_lsp_document_find(world.lsp, cell.address) == 0);
    (void)their_read();
    TEST_CHECK(theirs.messages == messages);
    // Closed and opened again, it starts with the first one.
    blk_lsp_notebook_close(world.lsp, book);
    const uint32_t again = book_open();
    (void)their_read();
    check_same(NULL);
    TEST_CHECK(hover(ours[0].number) == BLK_OK);
    (void)their_read();
    TEST_CHECK(blk_document_destroy(more.document) == BLK_OK);
    end(again);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(always_the_same),
        TEST_CASE(without_room),
        TEST_CASE(longer_than_the_room),
        TEST_CASE(registered_later),
        TEST_CASE(unregistered_in_part),
        TEST_CASE(moved),
        TEST_CASE(moved_and_refused),
        TEST_CASE(back_with_other_letters),
        TEST_CASE(changed_while_it_waits),
        TEST_CASE(one_version_for_each_change),
        TEST_CASE(what_is_refused),
        TEST_CASE(only_what_it_wants),
        TEST_CASE(back_with_the_same_number),
        TEST_CASE(no_more_versions),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
