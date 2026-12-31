#define BLK_UNSTABLE
#include "lsp/notebooks.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/client.h"
#include "lsp/filter.h"
#include "lsp/offers.h"
#include "lsp/sync.h"
#include "lsp/write.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Some cells that follow each other in their list.
typedef struct cells_run {
    uint32_t first; // BK_LSP_CELL_NONE if there are none.
    uint32_t count;
} cells_run;

// The next cell of a run, or NULL. It may be taken out of the list once it is given.
static bk_lsp_document *run_next(const bk_lsp_sync *self, cells_run *run) {
    if (run->count == 0) return NULL;
    BK_ASSERT(run->first < self->documents_max);
    bk_lsp_document *one = &self->documents[run->first];
    BK_ASSERT(one->number > 0);
    run->first = one->next;
    run->count -= 1;
    return one;
}

static cells_run notebook_run(const bk_lsp_notebook *notebook) {
    BK_ASSERT(notebook->number > 0);
    BK_ASSERT((notebook->cells_count == 0) == (notebook->first == BK_LSP_CELL_NONE));
    return (cells_run){.first = notebook->first, .count = notebook->cells_count};
}

static bool notebooks_has(const bk_lsp_client *client, uint32_t method) {
    BK_ASSERT(client->life <= BK_LSP_LOST);
    BK_ASSERT(!client->write.is_open);
    return client->life == BK_LSP_READY && bk_lsp_offers_has(&client->offers, method);
}

// Whether the server has a cell as a part of this notebook. It may be closed here already.
static bool notebook_has_told(const bk_lsp_notebook *notebook, const bk_lsp_document *one) {
    BK_ASSERT(notebook->number > 0);
    BK_ASSERT(!one->is_alone || one->notebook > 0);
    return one->number > 0 && one->notebook == notebook->number && one->is_told && !one->is_alone;
}

// Which cells the server wants. Without a server that says it, none.
static void notebook_choose(
    const bk_lsp_sync *self, const bk_lsp_client *client, bk_lsp_notebook *notebook) {
    const blk_piece text = {.text = notebook->address, .text_bytes = notebook->address_bytes};
    const blk_piece type = {.text = notebook->type, .text_bytes = notebook->type_bytes};
    bk_lsp_address address;
    const bool is_read = bk_lsp_address_read(&address, text);
    const bk_lsp_offers *offers = &client->offers;
    const blk_piece none = {.text = NULL};
    BK_ASSERT(notebook->number > 0);
    notebook->is_long = false; // Its cells are others, or the ones that go.
    notebook->is_wanted = is_read &&
                          bk_lsp_offers_wants(offers, &address, type, none) == BK_LSP_WANTED_CELL;
    cells_run run = notebook_run(notebook);
    for (bk_lsp_document *one = run_next(self, &run); one != NULL; one = run_next(self, &run)) {
        BK_ASSERT(one->notebook == notebook->number);
        const blk_piece language = {.text = one->language, .text_bytes = one->language_bytes};
        one->is_wanted = is_read && language.text_bytes > 0 &&
                         bk_lsp_offers_wants(offers, &address, type, language) ==
                             BK_LSP_WANTED_CELL;
        if (one->is_wanted) notebook->is_wanted = true;
        // The server learns of it when the notebook is opened again, with it or without it.
        const bool is_other = one->is_wanted != notebook_has_told(notebook, one);
        if (is_other && notebook->is_told) notebook->is_late = true;
    }
    if (notebook->is_told && !notebook->is_wanted) notebook->is_late = true;
}

// Writing ----------------------------------------------------------------------------------------

// The object is still open.
static void write_notebook(bk_lsp_write *write, const bk_lsp_notebook *notebook, bool has_version) {
    BK_ASSERT(write->is_open);
    BK_ASSERT(notebook->number > 0);
    bk_lsp_write_key(write, "notebookDocument");
    bk_lsp_write_mark(write, '{');
    bk_lsp_write_key(write, "uri");
    bk_lsp_write_text(write, notebook->address, notebook->address_bytes);
    if (has_version) {
        bk_lsp_write_key(write, "version");
        bk_lsp_write_integer(write, notebook->version);
    }
}

static void write_cells(const bk_lsp_sync *self, bk_lsp_write *write, cells_run run) {
    BK_ASSERT(write->is_open);
    bk_lsp_write_key(write, "cells");
    bk_lsp_write_mark(write, '[');
    for (bk_lsp_document *one = run_next(self, &run); one != NULL; one = run_next(self, &run)) {
        if (!one->is_wanted) continue;
        BK_ASSERT(one->kind == BLK_LSP_CELL_TEXT || one->kind == BLK_LSP_CELL_CODE);
        bk_lsp_write_mark(write, '{');
        bk_lsp_write_key(write, "kind");
        bk_lsp_write_integer(write, one->kind);
        bk_lsp_write_key(write, "document");
        bk_lsp_write_text(write, one->address, one->address_bytes);
        bk_lsp_write_mark(write, '}');
    }
    bk_lsp_write_mark(write, ']');
}

// The texts of the new ones.
static void write_texts(
    const bk_lsp_sync *self, bk_lsp_write *write, const char *key, cells_run run) {
    BK_ASSERT(write->is_open);
    BK_ASSERT(key != NULL);
    bk_lsp_write_key(write, key);
    bk_lsp_write_mark(write, '[');
    for (bk_lsp_document *one = run_next(self, &run); one != NULL; one = run_next(self, &run)) {
        if (!one->is_wanted) continue;
        bk_lsp_write_mark(write, '{');
        bk_lsp_sync_item(write, one);
        bk_lsp_write_mark(write, '}');
    }
    bk_lsp_write_mark(write, ']');
}

static void write_cell_name(bk_lsp_write *write, const bk_lsp_document *one) {
    BK_ASSERT(write->is_open);
    BK_ASSERT(one->is_told);
    bk_lsp_write_mark(write, '{');
    bk_lsp_write_key(write, "uri");
    bk_lsp_write_text(write, one->address, one->address_bytes);
    bk_lsp_write_mark(write, '}');
}

static bool notebook_open_say(
    const bk_lsp_sync *self, bk_lsp_client *client, const bk_lsp_notebook *notebook) {
    bk_lsp_write *write = &client->write;
    BK_ASSERT(!notebook->is_told);
    const bk_result opened = bk_lsp_client_tell(client, BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN);
    BK_ASSERT(opened == BK_OK);
    bk_lsp_write_mark(write, '{');
    write_notebook(write, notebook, true);
    bk_lsp_write_key(write, "notebookType");
    bk_lsp_write_text(write, notebook->type, notebook->type_bytes);
    write_cells(self, write, notebook_run(notebook));
    bk_lsp_write_mark(write, '}');
    write_texts(self, write, "cellTextDocuments", notebook_run(notebook));
    bk_lsp_write_mark(write, '}');
    return bk_lsp_client_told(client) == BK_OK;
}

static bool notebook_close_say(
    const bk_lsp_sync *self, bk_lsp_client *client, const bk_lsp_notebook *notebook) {
    bk_lsp_write *write = &client->write;
    BK_ASSERT(notebook->is_told);
    const bk_result opened = bk_lsp_client_tell(client, BLK_LSP_NOTEBOOK_DOCUMENT_DID_CLOSE);
    BK_ASSERT(opened == BK_OK);
    bk_lsp_write_mark(write, '{');
    write_notebook(write, notebook, false);
    bk_lsp_write_mark(write, '}');
    bk_lsp_write_key(write, "cellTextDocuments");
    bk_lsp_write_mark(write, '[');
    for (uint32_t index = 0; index < self->documents_max; index += 1) {
        const bk_lsp_document *one = &self->documents[index];
        if (notebook_has_told(notebook, one)) write_cell_name(write, one);
    }
    bk_lsp_write_mark(write, ']');
    bk_lsp_write_mark(write, '}');
    return bk_lsp_client_told(client) == BK_OK;
}

// What a change of the cells is for the server, which knows only some of them.
typedef struct notebook_change {
    cells_run gone;
    cells_run fresh;
    uint32_t start;      // Counts the ones that the server has.
    uint32_t gone_count; // The same.
    uint32_t new_count;
    uint32_t reserved;
} notebook_change;

static bool notebook_change_say(const bk_lsp_sync *self, bk_lsp_client *client,
    const bk_lsp_notebook *notebook, const notebook_change *change) {
    bk_lsp_write *write = &client->write;
    BK_ASSERT(notebook->is_told);
    BK_ASSERT(change->gone_count + change->new_count > 0);
    const bk_result opened = bk_lsp_client_tell(client, BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE);
    BK_ASSERT(opened == BK_OK);
    bk_lsp_write_mark(write, '{');
    write_notebook(write, notebook, true);
    bk_lsp_write_mark(write, '}');
    bk_lsp_write_key(write, "change");
    bk_lsp_write_mark(write, '{');
    bk_lsp_write_key(write, "cells");
    bk_lsp_write_mark(write, '{');
    bk_lsp_write_key(write, "structure");
    bk_lsp_write_mark(write, '{');
    bk_lsp_write_key(write, "array");
    bk_lsp_write_mark(write, '{');
    bk_lsp_write_key(write, "start");
    bk_lsp_write_integer(write, change->start);
    bk_lsp_write_key(write, "deleteCount");
    bk_lsp_write_integer(write, change->gone_count);
    write_cells(self, write, change->fresh);
    bk_lsp_write_mark(write, '}');
    write_texts(self, write, "didOpen", change->fresh);
    bk_lsp_write_key(write, "didClose");
    bk_lsp_write_mark(write, '[');
    cells_run run = change->gone;
    for (bk_lsp_document *one = run_next(self, &run); one != NULL; one = run_next(self, &run)) {
        if (notebook_has_told(notebook, one)) write_cell_name(write, one);
    }
    bk_lsp_write_mark(write, ']');
    for (uint32_t depth = 0; depth < 4; depth += 1) bk_lsp_write_mark(write, '}');
    return bk_lsp_client_told(client) == BK_OK;
}

// Keeping them up to date ------------------------------------------------------------------------

// The server has the texts of the ones that it wants.
static void cells_told(const bk_lsp_sync *self, const bk_lsp_client *client, cells_run run) {
    BK_ASSERT(self->documents_max > 0);
    BK_ASSERT(run.count <= self->documents_max);
    for (bk_lsp_document *one = run_next(self, &run); one != NULL; one = run_next(self, &run)) {
        if (!one->is_wanted) continue;
        BK_ASSERT(!one->is_told);
        one->is_told = true;
        bk_lsp_sync_done(client, one);
    }
}

// The server does not have the notebook any more, or it is told so now. False without room.
static bool notebook_close_tell(
    bk_lsp_sync *self, bk_lsp_client *client, bk_lsp_notebook *notebook) {
    BK_ASSERT(notebook->is_told);
    if (notebooks_has(client, BLK_LSP_NOTEBOOK_DOCUMENT_DID_CLOSE) &&
        !notebook_close_say(self, client, notebook)) {
        return false;
    }
    for (uint32_t index = 0; index < self->documents_max; index += 1) {
        bk_lsp_document *one = &self->documents[index];
        if (!notebook_has_told(notebook, one)) continue;
        one->is_told = false;
        if (one->document == NULL) one->number = 0;
    }
    notebook->is_told = false;
    BK_ASSERT(!notebook->is_told);
    return true;
}

// What the texts of a run take at least.
static uint64_t cells_room(const bk_lsp_sync *self, cells_run run) {
    uint64_t bytes = 0;
    BK_ASSERT(run.count <= self->documents_max);
    for (bk_lsp_document *one = run_next(self, &run); one != NULL; one = run_next(self, &run)) {
        BK_ASSERT(one->document != NULL);
        if (one->is_wanted) bytes += bk_lsp_sync_room(one);
    }
    return bytes;
}

// Whether there may be room for the texts of a run, so that nobody writes some MB for nothing.
static bool cells_have_room(const bk_lsp_sync *self, const bk_lsp_client *client, cells_run run) {
    uint32_t pending = 0;
    (void)bk_lsp_write_pending(&client->write, &pending);
    BK_ASSERT(pending <= client->write.bytes_max);
    return cells_room(self, run) < client->write.bytes_max - pending;
}

// Opens it with all its cells. False if there is no room.
static bool notebook_open_tell(
    bk_lsp_sync *self, bk_lsp_client *client, bk_lsp_notebook *notebook) {
    cells_run run = notebook_run(notebook);
    BK_ASSERT(!notebook->is_told);
    if (notebook->is_long) return false;
    if (cells_have_room(self, client, run)) {
        if (notebook_open_say(self, client, notebook)) {
            notebook->is_told = true;
            cells_told(self, client, run);
            return true;
        }
        for (bk_lsp_document *one = run_next(self, &run); one != NULL; one = run_next(self, &run)) {
            if (one->is_wanted) bk_lsp_sync_measure(one);
        }
        // With all of the room it never will, whatever else the message has.
        notebook->is_long = bk_lsp_write_is_quiet(&client->write);
    }
    if (cells_room(self, notebook_run(notebook)) >= client->write.bytes_max) {
        notebook->is_long = true;
    }
    BK_ASSERT(!notebook->is_told);
    return false;
}

// Says all that the server does not know of one notebook. False if there is no room.
static bool notebook_tell(bk_lsp_sync *self, bk_lsp_client *client, bk_lsp_notebook *notebook) {
    BK_ASSERT(notebook->number > 0);
    if (notebook->is_closed) {
        BK_ASSERT(notebook->cells_count == 0);
        if (notebook->is_told && !notebook_close_tell(self, client, notebook)) return false;
        notebook->number = 0;
        return true;
    }
    if (!notebooks_has(client, BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN)) return true;
    if (notebook->is_told && !notebook->is_late) return true;
    if (notebook->is_told && !notebook_close_tell(self, client, notebook)) return false;
    // The ones that the server got before it said that it knows of notebooks.
    cells_run run = notebook_run(notebook);
    for (bk_lsp_document *one = run_next(self, &run); one != NULL; one = run_next(self, &run)) {
        if (one->is_alone && !bk_lsp_sync_close_alone(client, one)) return false;
    }
    if (notebook->is_wanted && !notebook_open_tell(self, client, notebook)) return false;
    notebook->is_late = false;
    return true;
}

void bk_lsp_notebooks_flush(bk_lsp_sync *self, bk_lsp_client *client) {
    BK_ASSERT(self->notebooks != NULL);
    BK_ASSERT(!client->write.is_open);
    // What is closed goes first, so that its addresses may be opened again after it.
    for (uint32_t index = 0; index < self->notebooks_max; index += 1) {
        bk_lsp_notebook *one = &self->notebooks[index];
        if (one->number > 0 && one->is_closed) (void)notebook_tell(self, client, one);
    }
    bk_lsp_sync_flush(self, client, true);
    for (uint32_t index = 0; index < self->notebooks_max; index += 1) {
        bk_lsp_notebook *one = &self->notebooks[index];
        if (one->number > 0) (void)notebook_tell(self, client, one);
    }
    bk_lsp_sync_flush(self, client, false);
}

void bk_lsp_notebooks_offered(bk_lsp_sync *self, const bk_lsp_client *client) {
    BK_ASSERT(self->notebooks != NULL);
    BK_ASSERT(self->notebooks_max > 0);
    for (uint32_t index = 0; index < self->notebooks_max; index += 1) {
        bk_lsp_notebook *one = &self->notebooks[index];
        if (one->number > 0 && !one->is_closed) notebook_choose(self, client, one);
    }
}

// What the app does ------------------------------------------------------------------------------

// The document of a cell goes. The server may have it still, and one that ended has nothing.
static void cell_drop(bk_lsp_sync *self, bk_lsp_client *client, bk_lsp_document *one) {
    BK_ASSERT(one->notebook > 0);
    bk_lsp_sync_drop(one);
    self->request_closed = client->number_last;
    one->next = BK_LSP_CELL_NONE;
    if (!one->is_told || client->life > BK_LSP_READY) {
        one->number = 0;
    } else if (one->is_alone) {
        (void)bk_lsp_sync_tell(self, client, one);
    }
    BK_ASSERT(one->document == NULL);
}

// Joins the documents of some cells in a list. If one of them does not fit, none is there.
static bk_result cells_add(
    bk_lsp_sync *self, uint32_t notebook, blk_lsp_cell *cells, uint32_t count, uint32_t *first) {
    uint32_t *link = first;
    BK_ASSERT(notebook > 0);
    BK_ASSERT(cells != NULL || count == 0);
    *first = BK_LSP_CELL_NONE;
    if (count > (uint32_t)INT32_MAX - self->number_last) return BK_LIMIT_REACHED;
    for (uint32_t index = 0; index < count; index += 1) {
        blk_lsp_cell *cell = &cells[index];
        bk_lsp_document *one = NULL;
        const bk_result added = bk_lsp_sync_add(
            self, cell->document, cell->address, cell->language, notebook, &one);
        if (added != BK_OK) {
            cells_run run = {.first = *first, .count = index};
            for (one = run_next(self, &run); one != NULL; one = run_next(self, &run)) {
                bk_lsp_sync_drop(one);
                one->next = BK_LSP_CELL_NONE;
                // One that came back waits again until the server knows that it went.
                if (!one->is_told) one->number = 0;
            }
            return added;
        }
        *link = (uint32_t)(one - self->documents);
        link = &one->next;
    }
    // All of them are there, so now the ones that come back may change.
    cells_run run = {.first = *first, .count = count};
    for (uint32_t index = 0; index < count; index += 1) {
        bk_lsp_document *one = run_next(self, &run);
        if (one->is_told) bk_lsp_sync_return(self, one, cells[index].language);
        one->kind = cells[index].kind;
        cells[index].number = one->number;
    }
    return BK_OK;
}

bk_result bk_lsp_notebooks_open(
    bk_lsp_sync *self, bk_lsp_client *client, const blk_lsp_notebook *notebook, uint32_t *number) {
    const blk_piece address = notebook->address;
    const blk_piece type = notebook->type;
    BK_ASSERT(number != NULL);
    if (address.text_bytes == 0 || type.text_bytes == 0) return BK_INVALID;
    if (address.text_bytes > BK_LSP_ADDRESS_BYTES_MAX) return BK_LIMIT_REACHED;
    if (type.text_bytes > BK_LSP_LANGUAGE_BYTES_MAX) return BK_LIMIT_REACHED;
    bk_lsp_notebook *one = NULL;
    for (uint32_t index = 0; index < self->notebooks_max; index += 1) {
        bk_lsp_notebook *other = &self->notebooks[index];
        const blk_piece its = {.text = other->address, .text_bytes = other->address_bytes};
        if (other->number == 0) {
            if (one == NULL) one = other;
        } else if (bk_lsp_sync_is_same(its, address)) {
            return other->is_closed ? BK_LIMIT_REACHED : BK_INVALID;
        }
    }
    if (one == NULL || self->number_last == INT32_MAX) return BK_LIMIT_REACHED;
    self->number_last += 1;
    const uint32_t own = self->number_last;
    uint32_t first = BK_LSP_CELL_NONE;
    const bk_result added = cells_add(self, own, notebook->cells, notebook->cells_count, &first);
    if (added != BK_OK) return added;
    *one = (bk_lsp_notebook){.number = own,
        .version = 1,
        .first = first,
        .cells_count = notebook->cells_count,
        .address_bytes = (uint32_t)address.text_bytes,
        .type_bytes = (uint32_t)type.text_bytes};
    bk_memory_copy(one->address, address.text, address.text_bytes);
    bk_memory_copy(one->type, type.text, type.text_bytes);
    *number = own;
    notebook_choose(self, client, one);
    // Without room now, it goes later.
    bk_lsp_notebooks_flush(self, client);
    return BK_OK;
}

// Takes the ones that go out of the list, puts the new ones there, and says what it is for the
// server. `new` is a list already.
static notebook_change notebook_join(bk_lsp_sync *self, bk_lsp_notebook *notebook,
    const blk_lsp_cells_change *what, uint32_t fresh) {
    notebook_change change = {.fresh = {.first = fresh, .count = what->cells_count}};
    uint32_t *link = &notebook->first;
    BK_ASSERT(what->first + what->removed <= notebook->cells_count);
    for (uint32_t index = 0; index < what->first; index += 1) {
        bk_lsp_document *one = &self->documents[*link];
        if (notebook_has_told(notebook, one)) change.start += 1;
        link = &one->next;
    }
    change.gone = (cells_run){.first = *link, .count = what->removed};
    uint32_t after = *link;
    for (uint32_t index = 0; index < what->removed; index += 1) {
        const bk_lsp_document *one = &self->documents[after];
        if (notebook_has_told(notebook, one)) change.gone_count += 1;
        after = one->next;
    }
    if (what->cells_count > 0) *link = fresh;
    for (uint32_t index = 0; index < what->cells_count; index += 1) {
        link = &self->documents[*link].next;
    }
    *link = after;
    notebook->cells_count += what->cells_count - what->removed;
    return change;
}

bk_result bk_lsp_notebooks_changed(
    bk_lsp_sync *self, bk_lsp_client *client, const blk_lsp_cells_change *change) {
    bk_lsp_notebook *notebook = bk_lsp_sync_notebook(self, change->notebook);
    if (notebook == NULL || change->first > notebook->cells_count) return BK_INVALID;
    if (change->removed > notebook->cells_count - change->first) return BK_INVALID;
    if (notebook->version == INT32_MAX) return BK_LIMIT_REACHED;
    uint32_t fresh = BK_LSP_CELL_NONE;
    const bk_result added = cells_add(
        self, notebook->number, change->cells, change->cells_count, &fresh);
    if (added != BK_OK) return added;
    notebook->version += 1;
    bool was_late = notebook->is_late;
    notebook_change what = notebook_join(self, notebook, change, fresh);
    notebook_choose(self, client, notebook);
    cells_run run = what.fresh;
    for (bk_lsp_document *one = run_next(self, &run); one != NULL; one = run_next(self, &run)) {
        if (one->is_wanted) what.new_count += 1;
        // The server has it as a document, which is closed before its notebook is opened again.
        if (one->is_alone) was_late = true;
    }
    notebook->is_late = notebook->is_told;
    if (notebook->is_told && !was_late &&
        notebooks_has(client, BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE) &&
        (what.gone_count + what.new_count == 0 ||
            (cells_have_room(self, client, what.fresh) &&
                notebook_change_say(self, client, notebook, &what)))) {
        run = what.gone;
        for (bk_lsp_document *one = run_next(self, &run); one != NULL; one = run_next(self, &run)) {
            // One that is alone is closed below.
            if (!one->is_alone) one->is_told = false;
        }
        cells_told(self, client, what.fresh);
        notebook->is_late = false;
    }
    run = what.gone;
    for (bk_lsp_document *one = run_next(self, &run); one != NULL; one = run_next(self, &run)) {
        cell_drop(self, client, one);
    }
    bk_lsp_notebooks_flush(self, client);
    return BK_OK;
}

bk_result bk_lsp_notebooks_saved(bk_lsp_sync *self, bk_lsp_client *client, uint32_t number) {
    const bk_lsp_notebook *notebook = bk_lsp_sync_notebook(self, number);
    if (notebook == NULL) return BK_INVALID;
    if (notebook->is_long) return BK_UNSUPPORTED;
    if (!notebook->is_told) return BK_OK;
    if (!notebooks_has(client, BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE)) return BK_OK;
    const blk_piece text = {.text = notebook->address, .text_bytes = notebook->address_bytes};
    const blk_piece type = {.text = notebook->type, .text_bytes = notebook->type_bytes};
    bk_lsp_address address;
    if (!bk_lsp_address_read(&address, text)) return BK_OK;
    if (!bk_lsp_offers_wants_saved(&client->offers, &address, type)) return BK_OK;
    cells_run run = notebook_run(notebook);
    for (bk_lsp_document *one = run_next(self, &run); one != NULL; one = run_next(self, &run)) {
        if (one->request_held > 0) bk_lsp_sync_let_go(self, client, one->request_held);
        // One that the server does not want has nothing that waits.
        const bk_result may = bk_lsp_sync_may_ask(self, client, one);
        if (may != BK_OK && one->is_wanted) return may;
    }
    if (notebook->is_late) return BK_LIMIT_REACHED;
    const bk_result opened = bk_lsp_client_tell(client, BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE);
    BK_ASSERT(opened == BK_OK);
    bk_lsp_write_mark(&client->write, '{');
    write_notebook(&client->write, notebook, false);
    bk_lsp_write_mark(&client->write, '}');
    bk_lsp_write_mark(&client->write, '}');
    return bk_lsp_client_told(client);
}

void bk_lsp_notebooks_close(bk_lsp_sync *self, bk_lsp_client *client, uint32_t number) {
    bk_lsp_notebook *notebook = bk_lsp_sync_notebook(self, number);
    BK_ASSERT(!client->write.is_open);
    if (notebook == NULL) return;
    cells_run run = notebook_run(notebook);
    for (bk_lsp_document *one = run_next(self, &run); one != NULL; one = run_next(self, &run)) {
        cell_drop(self, client, one);
    }
    notebook->first = BK_LSP_CELL_NONE;
    notebook->cells_count = 0;
    notebook->is_closed = true;
    BK_ASSERT(notebook->number == number);
    (void)notebook_tell(self, client, notebook);
}

bk_result bk_lsp_notebooks_cell(
    bk_lsp_sync *self, bk_lsp_client *client, const bk_lsp_document *cell) {
    bk_lsp_notebook *notebook = bk_lsp_sync_notebook(self, cell->notebook);
    BK_ASSERT(notebook != NULL);
    BK_ASSERT(cell->document != NULL);
    // Nearly always the server has the notebook, or does not want it.
    if (!(notebook->is_told ? notebook->is_late : notebook->is_wanted)) return BK_OK;
    notebook->is_long = false; // One of its cells is another one.
    if (notebook_tell(self, client, notebook)) return BK_OK;
    if (notebook->is_long) return BK_UNSUPPORTED;
    // The change itself was said if the server has the cell, whatever else waits.
    return cell->is_told || !cell->is_wanted ? BK_OK : BK_LIMIT_REACHED;
}

void bk_lsp_notebooks_forget(
    bk_lsp_sync *self, bk_lsp_client *client, const bk_lsp_document *cell) {
    const bk_lsp_notebook *notebook = bk_lsp_sync_notebook(self, cell->notebook);
    BK_ASSERT(cell->document != NULL);
    BK_ASSERT(notebook != NULL);
    blk_lsp_cells_change change = {
        .size = sizeof(change), .notebook = cell->notebook, .removed = 1};
    cells_run run = notebook_run(notebook);
    while (run_next(self, &run) != cell) change.first += 1;
    const bk_result changed = bk_lsp_notebooks_changed(self, client, &change);
    BK_ASSERT(changed == BK_OK);
}
