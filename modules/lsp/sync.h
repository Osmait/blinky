// The documents that a server knows, and how it learns what changes in each one.
//
// For each document there is a snapshot of the text that the server has. A command sends what is
// different: from the end of the text to its start, so that no change moves another one.
#pragma once

#include "base/arena.h"
#include "base/pieces.h"
#include "base/result.h"
#include "blinky.h"
#include "lsp/client.h"
#include "lsp/write.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_LSP_ADDRESS_BYTES_MAX 2048U
#define BK_LSP_LANGUAGE_BYTES_MAX 64U
#define BK_LSP_CELL_NONE UINT32_MAX
#define BK_LSP_CHANGES_MAX 1024U // Of one command. With more, all the text goes.

typedef struct bk_lsp_document {
    blk_document *document;  // NULL if the app closed it. Then only the server has to know.
    blk_snapshot *before;    // What the server has, or NULL if nobody has to ask it.
    uint32_t number;         // Zero if the place is free. They are never used again.
    uint32_t version;        // Of the last text that was sent, or that waits to be sent.
    uint32_t content;        // The number that the document gives to that text.
    uint32_t their_version;  // Of the last text that went. The server says this one.
    uint32_t their_content;  // Of the text that the server has: the last one that went, or, if it
                             // does not want the changes, the last one that was saved.
    uint64_t commands;       // The version of the document then, which counts its commands.
    uint64_t their_commands; // The one of their text.
    uint32_t
        request_last; // Of the client when the text changed, or when it went if it had to wait.
    // Of the client when the last text was closed before this one was opened. What was asked up to
    // then may be about another text that had this address.
    uint32_t request_closed;
    uint64_t room;         // That all of its text takes at least, once it did not fit. Or zero.
    uint32_t address_mark; // `bk_lsp_sync_mark` of its address.
    uint32_t address_bytes;
    uint32_t language_bytes;
    uint32_t request_held; // Its changes wait for the answer to this one, or zero.
    uint32_t notebook;     // The one that it is a cell of, or zero.
    uint32_t next;         // The place of the next cell, or BK_LSP_CELL_NONE.
    uint32_t kind;         // BLK_LSP_CELL_...
    bool is_told;          // The server has it open.
    bool is_other;         // Their text is of another document, and its numbers say nothing here.
    bool is_late;   // It did not get the last changes, so all of the text goes when there is room.
    bool is_wanted; // The server asked for cells as this one.
    bool is_alone;  // A cell that the server has as a document, as it knows of no notebooks.
    uint8_t language[BK_LSP_LANGUAGE_BYTES_MAX];
    uint8_t address[BK_LSP_ADDRESS_BYTES_MAX];
} bk_lsp_document;

/// What happens to them is in `notebooks.h`.
typedef struct bk_lsp_notebook {
    uint32_t number;  // Zero if the place is free. No document has the same one.
    uint32_t version; // It goes up with each change, also of the text of a cell.
    uint32_t first;   // The place of its first cell, or BK_LSP_CELL_NONE.
    uint32_t cells_count;
    uint32_t address_bytes;
    uint32_t type_bytes;
    bool is_told;
    bool is_late;   // The server has other cells. It is closed and opened again when there is room.
    bool is_closed; // Here. Then only the server has to know.
    bool is_wanted;
    bool is_long; // With all of its cells it is longer than all of the room. Until one changes.
    uint8_t type[BK_LSP_LANGUAGE_BYTES_MAX];
    uint8_t address[BK_LSP_ADDRESS_BYTES_MAX];
} bk_lsp_notebook;

typedef struct bk_lsp_sync {
    bk_lsp_document *documents;
    bk_lsp_notebook *notebooks;
    blk_change *changes;
    bk_piece *pieces;
    uint32_t documents_max;
    uint32_t notebooks_max;
    uint32_t number_last;
    uint32_t request_closed; // Of the client when the app closed the last text.
} bk_lsp_sync;

bk_lsp_sync bk_lsp_sync_create(bk_arena *arena, uint32_t documents_max, uint32_t notebooks_max);

/// Whether the server has another text: a change waits for room, or the server does not want the
/// changes and nobody saved the file since. One that nobody changed since it was opened is the one
/// of its file.
bool bk_lsp_sync_is_behind(const bk_lsp_client *client, const bk_lsp_document *one);

/// Whether what the server says is about another text than the one of now. In the answer to a
/// request it is about the text that it had when it was asked. Zero for what comes without being
/// asked.
bool bk_lsp_sync_is_old(const bk_lsp_client *client, const bk_lsp_document *one, uint32_t request);

/// The version that the server says when it has the text of now.
uint32_t bk_lsp_sync_version(const bk_lsp_document *one);

/// Releases every snapshot.
void bk_lsp_sync_close(bk_lsp_sync *self);

/// The document with a number, or NULL.
bk_lsp_document *bk_lsp_sync_get(const bk_lsp_sync *self, uint32_t number);

/// The notebook with a number, or NULL.
bk_lsp_notebook *bk_lsp_sync_notebook(const bk_lsp_sync *self, uint32_t number);

/// Whether two addresses are the same one. The letter of a disk of Windows has no case.
bool bk_lsp_sync_is_same(blk_piece one, blk_piece other);

/// A number of an address. Two that are the same have the same one, so with another one they are
/// not compared. The files of a project start with the same letters, and that takes long.
uint32_t bk_lsp_sync_mark(blk_piece address);

/// The one with an address, or NULL. Servers write some letters as `%3A` and others do not.
const bk_lsp_document *bk_lsp_sync_find(const bk_lsp_sync *self, blk_piece address);

/// BK_INVALID if there is one with that address, and BK_LIMIT_REACHED if there is no place or its
/// names are too long. The server knows it now, or when it is ready.
bk_result bk_lsp_sync_open(bk_lsp_sync *self, bk_lsp_client *client, blk_document *document,
    blk_piece address, blk_piece language, uint32_t *number);

/// The same without telling anybody. `notebook` is the one that it is a cell of, or zero. One that
/// comes back to its notebook before the server knew that it went is told already. It only gets its
/// document here, so it may still be dropped as if nothing had happened, or go on with
/// `bk_lsp_sync_return`.
bk_result bk_lsp_sync_add(bk_lsp_sync *self, blk_document *document, blk_piece address,
    blk_piece language, uint32_t notebook, bk_lsp_document **added);

/// One that came back has a new number and another language, and all of its text waits to go.
void bk_lsp_sync_return(bk_lsp_sync *self, bk_lsp_document *one, blk_piece language);

/// Its document goes away. Its place is taken until the server knows it.
void bk_lsp_sync_drop(bk_lsp_document *one);

/// Says all that the server does not know of one document. False if there is no room.
bool bk_lsp_sync_tell(bk_lsp_sync *self, bk_lsp_client *client, bk_lsp_document *one);

/// How much room all of its text needs at least, so that nobody writes some MB for nothing.
uint64_t bk_lsp_sync_room(const bk_lsp_document *one);

/// It did not fit. Counts its escapes too, so that nobody tries again until there is room.
void bk_lsp_sync_measure(bk_lsp_document *one);

/// All of its text is longer than all of the room, so it never goes.
bool bk_lsp_sync_is_long(const bk_lsp_client *client, const bk_lsp_document *one);

/// The server has the text of now.
void bk_lsp_sync_done(const bk_lsp_client *client, bk_lsp_document *one);

/// A cell will go with its notebook, and not alone any more. False if there is no room.
bool bk_lsp_sync_close_alone(bk_lsp_client *client, bk_lsp_document *one);

/// Whether the server may be asked about it. BK_LIMIT_REACHED if something of it, or of the cells
/// around it, waits for room, and BK_UNSUPPORTED if it is too long for all of it, or for a cell
/// that the server does not want. One that does not want to be told of the texts has nothing that
/// waits.
bk_result bk_lsp_sync_may_ask(
    const bk_lsp_sync *self, const bk_lsp_client *client, const bk_lsp_document *one);

/// After each command, undo or redo. One that left the text as it was says nothing.
/// BK_LIMIT_REACHED if the changes did not fit: the text goes later. BK_UNSUPPORTED if it is too
/// long for that, until it is shorter.
bk_result bk_lsp_sync_changed(bk_lsp_sync *self, bk_lsp_client *client, uint32_t number);

bk_result bk_lsp_sync_saved(bk_lsp_sync *self, bk_lsp_client *client, uint32_t number);

/// Its changes wait until `request` ends, whatever the app says of them. BK_NOTHING_TO_DO if it
/// does not wait.
bk_result bk_lsp_sync_hold(
    const bk_lsp_sync *self, const bk_lsp_client *client, uint32_t number, uint32_t request);

/// A request ended, and says what waited for it.
void bk_lsp_sync_let_go(bk_lsp_sync *self, bk_lsp_client *client, uint32_t request);

/// The document may go away when this returns.
void bk_lsp_sync_forget(bk_lsp_sync *self, bk_lsp_client *client, uint32_t number);

/// Says what waited for the server, or for room, of the documents that are closed or of the others.
void bk_lsp_sync_flush(bk_lsp_sync *self, bk_lsp_client *client, bool are_closed);

/// Writes `textDocument` with its address, and with its version for what changes it. The object is
/// still open.
void bk_lsp_sync_address(bk_lsp_write *write, const bk_lsp_document *one, bool has_version);

/// Writes the keys of `TextDocumentItem`, with all of the text.
void bk_lsp_sync_item(bk_lsp_write *write, const bk_lsp_document *one);

/// Writes a position, with its key if it has one. `byte` is a place of the text.
void bk_lsp_sync_place(
    bk_lsp_write *write, const char *key, const blk_text *text, uint64_t byte, uint32_t encoding);
