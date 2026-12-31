#include "lsp/notebook_model.h"

#include "base/result.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/json.h"
#include "lsp/objects.h" // NOLINT(misc-include-cleaner): what is inside of a `blk_lsp`.
#include "lsp/server.h"
#include "lsp/sync.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

server world;
their_book theirs;
our_cell ours[CELLS_MAX];
uint32_t ours_count;
uint32_t late_count;
static uint32_t names_count;
static uint32_t held;        // What the changes of a cell wait for, or zero,
static uint32_t held_number; // and the number of that cell. Zero once it does not wait any more.

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static their_cell *their_find(uint32_t node) {
    for (uint32_t at = 0; at < CELLS_MAX * 2U; at += 1) {
        their_cell *one = &theirs.texts[at];
        if (one->is_open && bk_json_is_text(&world.json, node, one->name)) return one;
    }
    return NULL;
}

static void their_open(uint32_t item) {
    const bk_json *json = &world.json;
    const uint32_t name = bk_json_member(json, item, "uri");
    TEST_CHECK(their_find(name) == NULL);
    uint32_t at = 0;
    while (theirs.texts[at].is_open) at += 1;
    TEST_CHECK(at < CELLS_MAX * 2U);
    their_cell *one = &theirs.texts[at];
    (void)memset(one, 0, sizeof(*one));
    TEST_CHECK(json->nodes[name].count < NAME_MAX);
    (void)memcpy(one->name, &json->text[json->nodes[name].start], json->nodes[name].count);
    one->is_open = true;
    TEST_CHECK(bk_json_integer(json, bk_json_member(json, item, "version"), &one->version));
    server_edit(&world, item, blk_lsp_encoding(world.lsp), one->text, &one->bytes, TEXT_MAX);
}

static void their_close(uint32_t item) {
    their_cell *one = their_find(bk_json_member(&world.json, item, "uri"));
    TEST_CHECK(one != NULL);
    one->is_open = false;
}

// Calls it for each item of a list.
static void each(uint32_t list, void (*what)(uint32_t item)) {
    uint32_t node = bk_json_first(&world.json, list);
    const uint32_t count = list == BK_JSON_NONE ? 0 : world.json.nodes[list].count;
    for (uint32_t index = 0; index < count; index += 1) {
        what(node);
        node = world.json.nodes[node].next;
    }
}

static void their_changes(uint32_t document, uint32_t changes) {
    const bk_json *json = &world.json;
    their_cell *one = their_find(bk_json_member(json, document, "uri"));
    TEST_CHECK(one != NULL);
    int64_t version = 0;
    TEST_CHECK(bk_json_integer(json, bk_json_member(json, document, "version"), &version));
    TEST_CHECK(version > one->version);
    one->version = version;
    for (uint32_t at = 0; at < ours_count && held_number > 0; at += 1) {
        TEST_CHECK(ours[at].number != held_number || strcmp(ours[at].name, one->name) != 0);
    }
    uint32_t node = bk_json_first(json, changes);
    for (uint32_t index = 0; index < json->nodes[changes].count; index += 1) {
        if (bk_json_member(json, node, "range") != BK_JSON_NONE) theirs.small += 1;
        server_edit(&world, node, blk_lsp_encoding(world.lsp), one->text, &one->bytes, TEXT_MAX);
        node = json->nodes[node].next;
    }
}

static void their_change(uint32_t item) {
    their_changes(bk_json_member(&world.json, item, "document"),
        bk_json_member(&world.json, item, "changes"));
}

// Puts the cells of a list from a place, once their texts are open.
static void their_cells(uint32_t start, uint32_t gone, uint32_t list) {
    const bk_json *json = &world.json;
    const uint32_t count = list == BK_JSON_NONE ? 0 : json->nodes[list].count;
    TEST_CHECK(start + gone <= theirs.count);
    TEST_CHECK(theirs.count - gone + count <= CELLS_MAX);
    (void)memmove(&theirs.places[start + count], &theirs.places[start + gone],
        (theirs.count - start - gone) * sizeof(theirs.places[0]));
    theirs.count = theirs.count - gone + count;
    uint32_t node = bk_json_first(json, list);
    for (uint32_t index = 0; index < count; index += 1) {
        their_cell *one = their_find(bk_json_member(json, node, "document"));
        TEST_CHECK(one != NULL);
        int64_t kind = 0;
        TEST_CHECK(bk_json_integer(json, bk_json_member(json, node, "kind"), &kind));
        one->kind = (uint32_t)kind;
        theirs.places[start + index] = (uint32_t)(one - theirs.texts);
        node = json->nodes[node].next;
    }
}

static void their_structure(uint32_t structure) {
    const bk_json *json = &world.json;
    const uint32_t array = bk_json_member(json, structure, "array");
    int64_t start = 0;
    int64_t gone = 0;
    TEST_CHECK(bk_json_integer(json, bk_json_member(json, array, "start"), &start));
    TEST_CHECK(bk_json_integer(json, bk_json_member(json, array, "deleteCount"), &gone));
    // As `vscode-languageserver` does it: the new ones open before the others close.
    each(bk_json_member(json, structure, "didOpen"), their_open);
    their_cells((uint32_t)start, (uint32_t)gone, bk_json_member(json, array, "cells"));
    each(bk_json_member(json, structure, "didClose"), their_close);
}

static void their_notebook(const char *what) {
    const bk_json *json = &world.json;
    const uint32_t notebook = server_at(&world, "params.notebookDocument");
    TEST_CHECK(bk_json_is_text(json, bk_json_member(json, notebook, "uri"), "file:///a/b.nb"));
    if (strcmp(what, "didOpen") == 0) {
        TEST_CHECK(!theirs.is_open);
        theirs.is_open = true;
        theirs.count = 0;
        theirs.version = server_number(&world, "params.notebookDocument.version");
        const uint32_t type = bk_json_member(json, notebook, "notebookType");
        TEST_CHECK(bk_json_is_text(json, type, "jupyter"));
        each(server_at(&world, "params.cellTextDocuments"), their_open);
        their_cells(0, 0, bk_json_member(json, notebook, "cells"));
    } else if (strcmp(what, "didClose") == 0) {
        TEST_CHECK(theirs.is_open);
        theirs.is_open = false;
        theirs.count = 0;
        each(server_at(&world, "params.cellTextDocuments"), their_close);
    } else if (strcmp(what, "didChange") == 0) {
        TEST_CHECK(theirs.is_open);
        const int64_t version = server_number(&world, "params.notebookDocument.version");
        TEST_CHECK(version > theirs.version);
        theirs.version = version;
        const uint32_t structure = server_at(&world, "params.change.cells.structure");
        if (structure != BK_JSON_NONE) their_structure(structure);
        each(server_at(&world, "params.change.cells.textContent"), their_change);
    } else {
        TEST_CHECK(strcmp(what, "didSave") == 0 && theirs.is_open);
    }
}

static const char *their_messages(void) {
    static const char *const of_notebook[] = {"didOpen", "didChange", "didSave", "didClose"};
    const char *last = "";
    while (server_next(&world)) {
        const bk_json *json = &world.json;
        const uint32_t method = server_at(&world, "method");
        theirs.messages += 1;
        for (uint32_t at = 0; at < 4; at += 1) {
            char name[64];
            (void)snprintf(name, sizeof(name), "notebookDocument/%s", of_notebook[at]);
            if (!bk_json_is_text(json, method, name)) continue;
            last = of_notebook[at];
            their_notebook(last);
        }
        const uint32_t document = server_at(&world, "params.textDocument");
        if (document != BK_JSON_NONE) theirs.alone += 1;
        if (bk_json_is_text(json, method, "textDocument/didOpen")) their_open(document);
        if (bk_json_is_text(json, method, "textDocument/didClose")) their_close(document);
        if (bk_json_is_text(json, method, "textDocument/didChange")) {
            their_changes(document, server_at(&world, "params.contentChanges"));
        }
    }
    return last;
}

// What a cell waits for ends, half of the times with an answer.
static void held_end(void) {
    const uint32_t request = held;
    held = 0;
    held_number = 0;
    if (request % 2U == 0) {
        TEST_CHECK(blk_lsp_cancel(world.lsp, request) == BLK_OK);
        return;
    }
    char body[64];
    (void)snprintf(body, sizeof(body), "{'id':%u,'result':null}", request);
    server_say(&world, body);
    const blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_ANSWERED && event.request == request);
}

const char *their_read(void) {
    const char *last = their_messages();
    if (held == 0) return last;
    held_end();
    const char *more = their_messages();
    return more[0] == '\0' ? last : more;
}

static bool text_is_same(const our_cell *cell, const their_cell *their) {
    static uint8_t text[TEXT_MAX];
    uint64_t copied = 0;
    const blk_text *own = blk_document_text(cell->document);
    TEST_CHECK(blk_text_read(own, 0, text, sizeof(text), &copied) == BLK_OK);
    return copied == their->bytes && memcmp(text, their->text, their->bytes) == 0;
}

// The list of the server has the cells of ours with a language, or all of them, in their order.
void check_same(const char *language) {
    uint32_t place = 0;
    for (uint32_t at = 0; at < ours_count; at += 1) {
        const our_cell *cell = &ours[at];
        if (language != NULL && strcmp(cell->language, language) != 0) continue;
        TEST_CHECK(place < theirs.count);
        const their_cell *their = &theirs.texts[theirs.places[place]];
        TEST_CHECK(their->is_open && strcmp(their->name, cell->name) == 0);
        TEST_CHECK(their->kind == cell->kind && text_is_same(cell, their));
        place += 1;
    }
    TEST_CHECK(place == theirs.count);
    uint32_t open = 0;
    for (uint32_t at = 0; at < CELLS_MAX * 2U; at += 1) open += theirs.texts[at].is_open ? 1U : 0U;
    TEST_CHECK(open == theirs.count);
}

// With no notebooks, each cell is a document.
void check_alone(void) {
    uint32_t open = 0;
    for (uint32_t at = 0; at < CELLS_MAX * 2U; at += 1) {
        const their_cell *their = &theirs.texts[at];
        if (!their->is_open) continue;
        open += 1;
        uint32_t own = 0;
        while (own < ours_count && strcmp(ours[own].name, their->name) != 0) own += 1;
        TEST_CHECK(own < ours_count && text_is_same(&ours[own], their));
    }
    TEST_CHECK(open == ours_count && !theirs.is_open);
}

// What the app does ------------------------------------------------------------------------------

blk_document *document_new(const char *text) {
    const blk_allocator allocator = app_allocator(&world.memory);
    const blk_document_options options = {.size = sizeof(options),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = 1U << 20U};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    return document;
}

our_cell cell_new(const char *language, const char *text) {
    our_cell cell = {.document = document_new(text),
        .language = language,
        .kind = strcmp(language, "markdown") == 0 ? BLK_LSP_CELL_TEXT : BLK_LSP_CELL_CODE};
    names_count += 1;
    (void)snprintf(cell.name, sizeof(cell.name), "cell:/a/b.nb#%u", names_count);
    return cell;
}

static void cells_of(const our_cell *from, uint32_t count, blk_lsp_cell *cells) {
    for (uint32_t at = 0; at < count; at += 1) {
        cells[at] = (blk_lsp_cell){.document = from[at].document,
            .address = piece(from[at].name),
            .language = piece(from[at].language),
            .kind = from[at].kind};
    }
}

uint32_t book_open(void) {
    blk_lsp_cell cells[CELLS_MAX];
    cells_of(ours, ours_count, cells);
    const blk_lsp_notebook notebook = {.size = sizeof(notebook),
        .cells_count = ours_count,
        .cells = cells,
        .address = piece("file:///a/b.nb"),
        .type = piece("jupyter")};
    uint32_t number = 0;
    TEST_CHECK(blk_lsp_notebook_open(world.lsp, &notebook, &number) == BLK_OK);
    for (uint32_t at = 0; at < ours_count; at += 1) ours[at].number = cells[at].number;
    return number;
}

void book_change(uint32_t book, uint32_t first, uint32_t removed, our_cell *fresh, uint32_t count) {
    blk_lsp_cell cells[CELLS_MAX];
    cells_of(fresh, count, cells);
    const blk_lsp_cells_change change = {.size = sizeof(change),
        .notebook = book,
        .first = first,
        .removed = removed,
        .cells = cells,
        .cells_count = count};
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &change) == BLK_OK);
    for (uint32_t at = 0; at < count; at += 1) fresh[at].number = cells[at].number;
    for (uint32_t at = first; at < first + removed; at += 1) {
        // Nobody needs it any more, even if the server does not know it yet.
        TEST_CHECK(blk_document_destroy(ours[at].document) == BLK_OK);
    }
    (void)memmove(&ours[first + count], &ours[first + removed],
        (ours_count - first - removed) * sizeof(ours[0]));
    if (count > 0) (void)memcpy(&ours[first], fresh, count * sizeof(ours[0]));
    ours_count = ours_count - removed + count;
}

void book_move(uint32_t book, uint32_t from, uint32_t to) {
    our_cell cell = ours[from];
    blk_lsp_cell cells[1];
    cells_of(&cell, 1, cells);
    const blk_lsp_cells_change out = {
        .size = sizeof(out), .notebook = book, .first = from, .removed = 1};
    const blk_lsp_cells_change in = {
        .size = sizeof(in), .notebook = book, .first = to, .cells = cells, .cells_count = 1};
    TEST_CHECK(to < ours_count);
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &out) == BLK_OK);
    TEST_CHECK(blk_lsp_document_changed(world.lsp, cell.number) == BLK_INVALID);
    TEST_CHECK(blk_lsp_notebook_changed(world.lsp, &in) == BLK_OK);
    TEST_CHECK(cells[0].number > cell.number);
    cell.number = cells[0].number;
    (void)memmove(&ours[from], &ours[from + 1U], (ours_count - from - 1U) * sizeof(ours[0]));
    (void)memmove(&ours[to + 1U], &ours[to], (ours_count - to - 1U) * sizeof(ours[0]));
    ours[to] = cell;
}

void edit(blk_document *document, uint64_t start, uint64_t end, const char *text) {
    const blk_edit one = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &one, .count = 1};
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
}

void begin(const char *capabilities) {
    server_open(&world, SERVER_BYTES_MAX, 0);
    (void)memset(&theirs, 0, sizeof(theirs));
    ours_count = 0;
    late_count = 0;
    names_count = 0;
    held = 0;
    held_number = 0;
    if (capabilities != NULL) server_start(&world, capabilities);
}

void end(uint32_t book) {
    blk_lsp_notebook_close(world.lsp, book);
    for (uint32_t at = 0; at < ours_count; at += 1) {
        TEST_CHECK(blk_document_destroy(ours[at].document) == BLK_OK);
    }
    (void)their_read();
    ours_count = 0;
    TEST_CHECK(!theirs.is_open);
    check_same(NULL);
    TEST_CHECK(world.memory.alive == 1);
    blk_lsp_destroy(world.lsp);
}

uint32_t notebook_below(notebook_source *self, uint32_t limit) {
    TEST_CHECK(limit > 0);
    if (self->left > 0) {
        self->left -= 1;
        self->data += 1;
        return self->data[-1] % limit;
    }
    if (self->state == 0) return 0;
    test_random random = {.state = self->state};
    const uint32_t number = test_random_next(&random);
    self->state = random.state;
    return number % limit;
}

static void step_said(blk_result result) {
    TEST_CHECK(result == BLK_OK || result == BLK_LIMIT_REACHED);
    late_count += result == BLK_OK ? 0U : 1U;
}

// The app is told that a change waits if the server is to get the cell and does not have it.
static void check_said(uint32_t number, blk_result result) {
    const bk_lsp_document *cell = bk_lsp_sync_get(&world.lsp->sync, number);
    TEST_CHECK(cell != NULL);
    if (cell->is_told || !cell->is_wanted) return;
    const bk_result may = bk_lsp_sync_may_ask(&world.lsp->sync, &world.lsp->client, cell);
    TEST_CHECK(result == (may == BK_LIMIT_REACHED ? BLK_LIMIT_REACHED : BLK_OK));
}

// The changes of a cell wait for something that the server is asked. It has all of the ones before.
static void hold(const our_cell *cell) {
    (void)their_read();
    uint32_t request = 0;
    const blk_piece nothing = {.text = NULL};
    const blk_result asked = blk_lsp_ask_named(world.lsp, piece("x/any"), nothing, 0, &request);
    TEST_CHECK(asked == BLK_OK);
    TEST_CHECK(blk_lsp_document_hold(world.lsp, cell->number, request) == BLK_OK);
    held = request;
    held_number = cell->number;
}

void any_step(uint32_t book, notebook_source *source) {
    static const char *const languages[] = {"python", "markdown", "python", "sql"};
    static const char *const words[] = {"a", "\n", "\xF0\x9F\x98\x80", "x = 1\ny", "\"", ""};
    static char big[3000];
    if (big[0] == '\0') (void)memset(big, 'b', sizeof(big) - 1U);
    const uint32_t pick = notebook_below(source, 12);
    if ((pick < 6 || pick == 11) && ours_count > 0) {
        our_cell *cell = &ours[notebook_below(source, ours_count)];
        if (pick == 11) hold(cell);
        const uint64_t bytes = blk_text_end(blk_document_text(cell->document)).byte;
        // Only at both ends, where no letter is cut.
        const uint64_t start = notebook_below(source, 2) == 0 ? 0 : bytes;
        edit(cell->document, bytes > 200 ? 0 : start, bytes > 200 ? bytes : start,
            words[notebook_below(source, 6)]);
        const blk_result said = blk_lsp_document_changed(world.lsp, cell->number);
        check_said(cell->number, said);
        step_said(said);
    } else if (pick == 6 && ours_count > 0) {
        const uint32_t at = notebook_below(source, ours_count);
        blk_lsp_document_close(world.lsp, ours[at].number);
        TEST_CHECK(blk_lsp_document_changed(world.lsp, ours[at].number) == BLK_INVALID);
        TEST_CHECK(blk_document_destroy(ours[at].document) == BLK_OK);
        ours_count -= 1;
        (void)memmove(&ours[at], &ours[at + 1U], (ours_count - at) * sizeof(ours[0]));
    } else if (pick == 7) {
        held_number = 0; // It goes before the file is said to be saved.
        step_said(blk_lsp_notebook_saved(world.lsp, book));
    } else if (pick == 10 && ours_count > 0) {
        const uint32_t from = notebook_below(source, ours_count);
        book_move(book, from, notebook_below(source, ours_count));
    } else {
        our_cell fresh[4];
        const uint32_t first = notebook_below(source, ours_count + 1U);
        const uint32_t left = ours_count - first;
        const uint32_t removed = notebook_below(source, (left > 3 ? 3 : left) + 1U);
        uint32_t count = notebook_below(source, 4);
        if (ours_count - removed + count > 12) count = 0;
        for (uint32_t at = 0; at < count; at += 1) {
            const bool is_big = notebook_below(source, 8) == 0;
            const char *text = is_big ? big : words[notebook_below(source, 6)];
            fresh[at] = cell_new(languages[notebook_below(source, 4)], text);
        }
        book_change(book, first, removed, fresh, count);
    }
}
