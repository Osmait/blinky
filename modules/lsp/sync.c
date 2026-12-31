#define BLK_UNSTABLE
#include "lsp/sync.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/pieces.h"
#include "base/result.h"
#include "base/seen.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/client.h"
#include "lsp/filter.h"
#include "lsp/offers.h"
#include "lsp/write.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ESCAPE_BYTES_MAX 6U // Of one letter, as `\u0007`.

bk_lsp_sync bk_lsp_sync_create(bk_arena *arena, uint32_t documents_max, uint32_t notebooks_max) {
    const uint64_t bytes = documents_max * (uint64_t)sizeof(bk_lsp_document);
    const uint64_t notebooks_bytes = notebooks_max * (uint64_t)sizeof(bk_lsp_notebook);
    BK_ASSERT(documents_max > 0);
    BK_ASSERT(notebooks_max > 0);
    const bk_lsp_sync self = {.documents = bk_arena_take(arena, bytes, alignof(bk_lsp_document)),
        .notebooks = bk_arena_take(arena, notebooks_bytes, alignof(bk_lsp_notebook)),
        .changes = bk_arena_take(
            arena, BK_LSP_CHANGES_MAX * sizeof(blk_change), alignof(blk_change)),
        .pieces = bk_arena_take(arena, BK_LSP_CHANGES_MAX * sizeof(bk_piece), alignof(bk_piece)),
        .documents_max = documents_max,
        .notebooks_max = notebooks_max};
    if (!bk_arena_is_measuring(arena)) {
        bk_memory_zero(self.documents, bytes);
        bk_memory_zero(self.notebooks, notebooks_bytes);
    }
    return self;
}

static void sync_release(bk_lsp_document *one) {
    BK_ASSERT(one->number > 0);
    if (one->before != NULL) blk_snapshot_release(one->before);
    one->before = NULL;
    BK_ASSERT(one->before == NULL);
}

void bk_lsp_sync_close(bk_lsp_sync *self) {
    BK_ASSERT(self->documents != NULL);
    BK_ASSERT(self->documents_max > 0);
    for (uint32_t index = 0; index < self->documents_max; index += 1) {
        bk_lsp_document *one = &self->documents[index];
        if (one->number > 0) sync_release(one);
        if (one->number > 0 && one->document != NULL) blk_document_use_end(one->document);
    }
}

bk_lsp_document *bk_lsp_sync_get(const bk_lsp_sync *self, uint32_t number) {
    BK_ASSERT(self->documents != NULL);
    BK_ASSERT(self->documents_max > 0);
    if (number == 0) return NULL;
    for (uint32_t index = 0; index < self->documents_max; index += 1) {
        bk_lsp_document *one = &self->documents[index];
        if (one->number == number && one->document != NULL) return one;
    }
    return NULL;
}

bk_lsp_notebook *bk_lsp_sync_notebook(const bk_lsp_sync *self, uint32_t number) {
    BK_ASSERT(self->notebooks != NULL);
    BK_ASSERT(self->notebooks_max > 0);
    if (number == 0) return NULL;
    for (uint32_t index = 0; index < self->notebooks_max; index += 1) {
        bk_lsp_notebook *one = &self->notebooks[index];
        if (one->number == number && !one->is_closed) return one;
    }
    return NULL;
}

// Whether a letter is the one of a disk of Windows: `at` is after it, and there is a `:`.
static bool address_is_disk(blk_piece address, uint8_t letter, uint64_t at) {
    const uint8_t small = letter | 0x20U;
    BK_ASSERT(at > 0);
    BK_ASSERT(at <= address.text_bytes);
    if (small < 'a' || small > 'z' || at == address.text_bytes) return false;
    return bk_lsp_address_letter(address, &at) == ':';
}

bool bk_lsp_sync_is_same(blk_piece one, blk_piece other) {
    uint64_t at = 0;
    uint64_t there = 0;
    bool has_scheme = false;
    bool is_start = false; // Of the path: only slashes came after the scheme.
    uint32_t slashes = 0;
    while (at < one.text_bytes && there < other.text_bytes) {
        const uint8_t letter = bk_lsp_address_letter(one, &at);
        const uint8_t theirs = bk_lsp_address_letter(other, &there);
        if (letter != theirs) {
            // `C:` and `c:` are the same disk, in `file:///C:/a` or `cell:/C:/a`.
            if (!is_start || (slashes != 1 && slashes != 3)) return false;
            if ((letter | 0x20U) != (theirs | 0x20U)) return false;
            if (!address_is_disk(one, letter, at)) return false;
            if (!address_is_disk(other, theirs, there)) return false;
        }
        is_start = has_scheme ? is_start && letter == '/' : letter == ':';
        slashes += is_start && letter == '/' ? 1U : 0U;
        has_scheme = has_scheme || letter == ':';
    }
    BK_ASSERT(at <= one.text_bytes);
    BK_ASSERT(there <= other.text_bytes);
    return at == one.text_bytes && there == other.text_bytes;
}

uint32_t bk_lsp_sync_mark(blk_piece address) {
    BK_ASSERT(address.text != NULL || address.text_bytes == 0);
    uint32_t mark = 2166136261U; // FNV-1a.
    uint64_t at = 0;
    while (at < address.text_bytes) {
        // The letter of a disk is the same one in both cases, so the case does not count.
        mark = (mark ^ (bk_lsp_address_letter(address, &at) | 0x20U)) * 16777619U;
    }
    BK_ASSERT(at == address.text_bytes);
    return mark;
}

static const bk_lsp_document *sync_find(
    const bk_lsp_sync *self, blk_piece address, bool and_closed) {
    BK_ASSERT(address.text != NULL || address.text_bytes == 0);
    BK_ASSERT(self->documents_max > 0);
    const uint32_t mark = bk_lsp_sync_mark(address);
    for (uint32_t index = 0; index < self->documents_max; index += 1) {
        const bk_lsp_document *one = &self->documents[index];
        if (one->number == 0 || one->address_mark != mark) continue;
        if (one->document == NULL && !and_closed) continue;
        const blk_piece own = {.text = one->address, .text_bytes = one->address_bytes};
        if (bk_lsp_sync_is_same(own, address)) return one;
    }
    return NULL;
}

const bk_lsp_document *bk_lsp_sync_find(const bk_lsp_sync *self, blk_piece address) {
    BK_ASSERT(self->documents != NULL);
    BK_ASSERT(address.text != NULL || address.text_bytes == 0);
    return sync_find(self, address, false);
}

static blk_document_info sync_info(const bk_lsp_document *one) {
    blk_document_info info = {.size = sizeof(info)};
    BK_ASSERT(one->document != NULL);
    const blk_result found = blk_document_info_get(one->document, &info);
    BK_ASSERT(found == BLK_OK);
    return info;
}

// The text of now is the one that was sent, or that waits.
static void sync_seen(bk_lsp_document *one) {
    const blk_document_info info = sync_info(one);
    BK_ASSERT(info.version >= one->commands);
    one->content = info.content;
    one->commands = info.version;
    one->room = 0;
}

// Two numbers of a content are of one text if they are the same and so near each other: after
// 4,294,967,296 edits they start again.
static bool sync_is_near(uint64_t version, uint64_t before) {
    BK_ASSERT(before <= version);
    return version - before <= UINT32_MAX;
}

// Whether the server has the text that was seen the last time.
static bool sync_they_have(const bk_lsp_document *one) {
    BK_ASSERT(one->is_other || one->their_commands <= one->commands);
    return !one->is_other && one->their_content == one->content &&
           sync_is_near(one->commands, one->their_commands);
}

static void sync_they_got(bk_lsp_document *one) {
    BK_ASSERT(one->number > 0);
    one->their_content = one->content;
    one->their_commands = one->commands;
    one->is_other = false;
    BK_ASSERT(sync_they_have(one));
}

// Whether the text is the one that was seen: the number of its content says so, or the only command
// since then has no changes. The changes that a document has are the ones of its last command,
// which may add several to the version.
static bool sync_is_seen(const bk_lsp_document *one) {
    const blk_document_info info = sync_info(one);
    BK_ASSERT(info.version >= one->commands);
    if (info.content == one->content && sync_is_near(info.version, one->commands)) return true;
    return blk_document_changes_since(one->document) == one->commands &&
           blk_document_changes(one->document, NULL, 0) == 0;
}

// Writing ----------------------------------------------------------------------------------------

static void write_letters(bk_lsp_write *write, const blk_text *text, uint64_t start, uint64_t end) {
    BK_ASSERT(start <= end);
    BK_ASSERT(write->is_open);
    bk_lsp_write_text_open(write);
    uint64_t at = start;
    while (at < end && !write->is_full) {
        const uint8_t *letters = NULL;
        uint64_t count = 0;
        const blk_result found = blk_text_chunk(text, at, &letters, &count);
        BK_ASSERT(found == BLK_OK);
        BK_ASSERT(count > 0);
        if (count > end - at) count = end - at;
        bk_lsp_write_text_part(write, letters, count);
        at += count;
    }
    bk_lsp_write_text_close(write);
}

static void write_whole(bk_lsp_write *write, blk_document *document) {
    const blk_text *text = blk_document_text(document);
    BK_ASSERT(text != NULL);
    BK_ASSERT(write->is_open);
    bk_lsp_write_key(write, "text");
    write_letters(write, text, 0, blk_text_end(text).byte);
}

static void write_name(bk_lsp_write *write, const bk_lsp_document *one, bool has_version) {
    BK_ASSERT(write->is_open);
    BK_ASSERT(one->address_bytes > 0);
    bk_lsp_write_key(write, "uri");
    bk_lsp_write_text(write, one->address, one->address_bytes);
    if (has_version) {
        bk_lsp_write_key(write, "version");
        bk_lsp_write_integer(write, one->version);
    }
}

void bk_lsp_sync_address(bk_lsp_write *write, const bk_lsp_document *one, bool has_version) {
    BK_ASSERT(write->is_open);
    BK_ASSERT(one->number > 0);
    bk_lsp_write_key(write, "textDocument");
    bk_lsp_write_mark(write, '{');
    write_name(write, one, has_version);
}

void bk_lsp_sync_item(bk_lsp_write *write, const bk_lsp_document *one) {
    BK_ASSERT(write->is_open);
    BK_ASSERT(one->document != NULL);
    write_name(write, one, true);
    bk_lsp_write_key(write, "languageId");
    bk_lsp_write_text(write, one->language, one->language_bytes);
    write_whole(write, one->document);
}

void bk_lsp_sync_place(
    bk_lsp_write *write, const char *key, const blk_text *text, uint64_t byte, uint32_t encoding) {
    blk_position position = {.line = 0};
    BK_ASSERT(write->is_open);
    const blk_result found = blk_text_position_of(text, byte, encoding, &position);
    BK_ASSERT(found == BLK_OK);
    if (key != NULL) bk_lsp_write_key(write, key);
    bk_lsp_write_mark(write, '{');
    bk_lsp_write_key(write, "line");
    bk_lsp_write_integer(write, (int64_t)position.line);
    bk_lsp_write_key(write, "character");
    bk_lsp_write_integer(write, (int64_t)position.column);
    bk_lsp_write_mark(write, '}');
}

static bool sync_open_say(bk_lsp_client *client, const bk_lsp_document *one) {
    bk_lsp_write *write = &client->write;
    BK_ASSERT(!one->is_told);
    BK_ASSERT(one->document != NULL);
    const bk_result opened = bk_lsp_client_tell(client, BLK_LSP_TEXT_DOCUMENT_DID_OPEN);
    BK_ASSERT(opened == BK_OK);
    bk_lsp_write_mark(write, '{');
    bk_lsp_write_key(write, "textDocument");
    bk_lsp_write_mark(write, '{');
    bk_lsp_sync_item(write, one);
    bk_lsp_write_mark(write, '}');
    bk_lsp_write_mark(write, '}');
    return bk_lsp_client_told(client) == BK_OK;
}

static bool sync_close_say(bk_lsp_client *client, const bk_lsp_document *one) {
    BK_ASSERT(one->is_told);
    const bk_result opened = bk_lsp_client_tell(client, BLK_LSP_TEXT_DOCUMENT_DID_CLOSE);
    BK_ASSERT(opened == BK_OK);
    bk_lsp_write_mark(&client->write, '{');
    bk_lsp_sync_address(&client->write, one, false);
    bk_lsp_write_mark(&client->write, '}');
    bk_lsp_write_mark(&client->write, '}');
    return bk_lsp_client_told(client) == BK_OK;
}

// Whether the server has a cell inside of its notebook, or will: then a change of its text is one
// of the notebook.
static bool sync_is_inside(const bk_lsp_client *client, const bk_lsp_document *one) {
    BK_ASSERT(one->number > 0);
    BK_ASSERT(!one->is_alone || one->notebook > 0);
    if (one->notebook == 0 || one->is_alone) return false;
    return one->is_told || bk_lsp_offers_has(&client->offers, BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN);
}

// Up to where a change has its list of changes, and its end.
static void change_open(
    const bk_lsp_sync *self, bk_lsp_client *client, const bk_lsp_document *one) {
    bk_lsp_write *write = &client->write;
    const bool is_inside = sync_is_inside(client, one);
    BK_ASSERT(one->is_told);
    const bk_result opened = bk_lsp_client_tell(client,
        is_inside ? BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE : BLK_LSP_TEXT_DOCUMENT_DID_CHANGE);
    BK_ASSERT(opened == BK_OK);
    bk_lsp_write_mark(write, '{');
    if (!is_inside) {
        bk_lsp_sync_address(write, one, true);
        bk_lsp_write_mark(write, '}');
        bk_lsp_write_key(write, "contentChanges");
        bk_lsp_write_mark(write, '[');
        return;
    }
    const bk_lsp_notebook *notebook = bk_lsp_sync_notebook(self, one->notebook);
    BK_ASSERT(notebook != NULL);
    BK_ASSERT(notebook->version < INT32_MAX);
    bk_lsp_write_key(write, "notebookDocument");
    bk_lsp_write_mark(write, '{');
    bk_lsp_write_key(write, "uri");
    bk_lsp_write_text(write, notebook->address, notebook->address_bytes);
    bk_lsp_write_key(write, "version");
    bk_lsp_write_integer(write, notebook->version + 1); // It is that one once it fits.
    bk_lsp_write_mark(write, '}');
    bk_lsp_write_key(write, "change");
    bk_lsp_write_mark(write, '{');
    bk_lsp_write_key(write, "cells");
    bk_lsp_write_mark(write, '{');
    bk_lsp_write_key(write, "textContent");
    bk_lsp_write_mark(write, '[');
    bk_lsp_write_mark(write, '{');
    bk_lsp_write_key(write, "document");
    bk_lsp_write_mark(write, '{');
    write_name(write, one, true);
    bk_lsp_write_mark(write, '}');
    bk_lsp_write_key(write, "changes");
    bk_lsp_write_mark(write, '[');
}

static bool change_close(
    const bk_lsp_sync *self, bk_lsp_client *client, const bk_lsp_document *one) {
    const bool is_inside = sync_is_inside(client, one);
    BK_ASSERT(client->write.is_open);
    bk_lsp_write_mark(&client->write, ']');
    if (is_inside) {
        bk_lsp_write_mark(&client->write, '}');
        bk_lsp_write_mark(&client->write, ']');
        bk_lsp_write_mark(&client->write, '}');
        bk_lsp_write_mark(&client->write, '}');
    }
    bk_lsp_write_mark(&client->write, '}');
    const bk_result told = bk_lsp_client_told(client);
    BK_ASSERT(told == BK_OK || told == BK_LIMIT_REACHED);
    if (told == BK_OK && is_inside) bk_lsp_sync_notebook(self, one->notebook)->version += 1;
    return told == BK_OK;
}

static bool sync_whole_say(
    const bk_lsp_sync *self, bk_lsp_client *client, const bk_lsp_document *one) {
    BK_ASSERT(one->is_told);
    BK_ASSERT(one->document != NULL);
    change_open(self, client, one);
    bk_lsp_write_mark(&client->write, '{');
    write_whole(&client->write, one->document);
    bk_lsp_write_mark(&client->write, '}');
    return change_close(self, client, one);
}

// What is different since the snapshot. False if nobody knows: there are too many changes, or the
// app did not say all of the commands.
static bool sync_pieces(const bk_lsp_sync *self, const bk_lsp_document *one, bk_pieces *pieces) {
    BK_ASSERT(one->before != NULL);
    BK_ASSERT(pieces->count == 0);
    if (blk_document_changes_since(one->document) != one->commands) return false;
    const uint32_t count = blk_document_changes(one->document, self->changes, BK_LSP_CHANGES_MAX);
    if (count > BK_LSP_CHANGES_MAX) return false;
    uint64_t bytes = blk_text_end(blk_snapshot_text(one->before)).byte;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_change *change = &self->changes[index];
        const uint64_t start = change->start.byte;
        const uint64_t end_old = change->end_old.byte;
        const uint64_t end_new = change->end_new.byte;
        if (end_old > bytes) return false;
        bytes = bytes - end_old + end_new;
        if (!bk_pieces_add(pieces, (uint32_t)start, (uint32_t)end_old, (uint32_t)end_new)) {
            return false;
        }
    }
    return bytes == blk_text_end(blk_document_text(one->document)).byte;
}

static bool sync_pieces_say(const bk_lsp_sync *self, bk_lsp_client *client,
    const bk_lsp_document *one, const bk_pieces *pieces) {
    const blk_text *before = blk_snapshot_text(one->before);
    const blk_text *text = blk_document_text(one->document);
    bk_lsp_write *write = &client->write;
    BK_ASSERT(pieces->count > 0);
    change_open(self, client, one);
    for (uint32_t index = pieces->count; index > 0; index -= 1) {
        const bk_piece *piece = &pieces->list[index - 1U];
        bk_lsp_write_mark(write, '{');
        bk_lsp_write_key(write, "range");
        bk_lsp_write_mark(write, '{');
        bk_lsp_sync_place(write, "start", before, piece->start_old, client->offers.encoding);
        bk_lsp_sync_place(write, "end", before, piece->end_old, client->offers.encoding);
        bk_lsp_write_mark(write, '}');
        bk_lsp_write_key(write, "text");
        write_letters(write, text, piece->start_new, piece->end_new);
        bk_lsp_write_mark(write, '}');
    }
    BK_ASSERT(write->is_open);
    return change_close(self, client, one);
}

// Keeping it up to date --------------------------------------------------------------------------

// Whether only the changes go. In a notebook they always do.
static bool sync_takes_pieces(const bk_lsp_client *client, const bk_lsp_document *one) {
    BK_ASSERT(one->number > 0);
    BK_ASSERT(client->life <= BK_LSP_LOST);
    return sync_is_inside(client, one) ||
           bk_lsp_offers_sync(&client->offers) == BK_LSP_SYNC_CHANGES;
}

// The next command needs the text of now if only its changes go.
void bk_lsp_sync_done(const bk_lsp_client *client, bk_lsp_document *one) {
    BK_ASSERT(one->document != NULL);
    sync_release(one);
    sync_seen(one);
    // What was asked while it waited is about the text of before.
    if (bk_lsp_sync_is_behind(client, one)) one->request_last = client->number_last;
    one->is_late = false;
    one->their_version = one->version;
    sync_they_got(one);
    if (!sync_takes_pieces(client, one)) return;
    // Without one, all of the text goes the next time.
    if (blk_snapshot_take(one->document, &one->before) != BLK_OK) one->before = NULL;
    BK_ASSERT(!one->is_late);
}

static bool sync_has(const bk_lsp_client *client, uint32_t method) {
    BK_ASSERT(client->life <= BK_LSP_LOST);
    BK_ASSERT(!client->write.is_open);
    return client->life == BK_LSP_READY && bk_lsp_offers_has(&client->offers, method);
}

static uint32_t sync_method(const bk_lsp_client *client, const bk_lsp_document *one) {
    BK_ASSERT(one->number > 0);
    BK_ASSERT(client->life <= BK_LSP_LOST);
    return sync_is_inside(client, one) ? BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE
                                       : BLK_LSP_TEXT_DOCUMENT_DID_CHANGE;
}

bool bk_lsp_sync_is_behind(const bk_lsp_client *client, const bk_lsp_document *one) {
    BK_ASSERT(one->number > 0);
    BK_ASSERT(one->version > 0);
    if (!one->is_late || one->version == 1U) return false;
    // One that does not want the changes reads the file, so it is behind until that is saved.
    const bool reads_file = one->is_told && !sync_has(client, sync_method(client, one));
    return !reads_file || !sync_they_have(one);
}

bool bk_lsp_sync_is_old(const bk_lsp_client *client, const bk_lsp_document *one, uint32_t request) {
    BK_ASSERT(request <= client->number_last);
    BK_ASSERT(one->request_last <= client->number_last);
    if (request > 0 && request <= one->request_last) return true;
    const bool is_behind = bk_lsp_sync_is_behind(client, one);
    if (is_behind && request > 0) BK_SEEN(LSP_SAVED_BEHIND);
    return is_behind;
}

uint32_t bk_lsp_sync_version(const bk_lsp_document *one) {
    BK_ASSERT(one->number > 0);
    BK_ASSERT(one->their_version <= one->version);
    return one->is_told ? one->their_version : one->version;
}

// The file has the text of now. What was asked before is about the one that it had.
static void sync_file_written(const bk_lsp_client *client, bk_lsp_document *one) {
    BK_ASSERT(one->document != NULL);
    if (bk_lsp_sync_is_behind(client, one)) one->request_last = client->number_last;
    sync_they_got(one);
    BK_ASSERT(!one->is_told || one->their_version > 0);
}

uint64_t bk_lsp_sync_room(const bk_lsp_document *one) {
    BK_ASSERT(one->number > 0);
    BK_ASSERT(one->document != NULL);
    const uint64_t bytes = blk_text_end(blk_document_text(one->document)).byte;
    return one->room > bytes ? one->room : bytes;
}

void bk_lsp_sync_measure(bk_lsp_document *one) {
    BK_ASSERT(one->number > 0);
    BK_ASSERT(one->document != NULL);
    const blk_text *text = blk_document_text(one->document);
    const uint64_t end = blk_text_end(text).byte;
    uint64_t at = 0;
    one->room = 0;
    while (at < end) {
        const uint8_t *letters = NULL;
        uint64_t count = 0;
        const blk_result found = blk_text_chunk(text, at, &letters, &count);
        BK_ASSERT(found == BLK_OK);
        BK_ASSERT(count > 0);
        one->room += bk_lsp_write_text_bytes(letters, count);
        at += count;
    }
}

// What its text takes at least, once it changed: an escape takes six letters at most, and whatever
// is written takes one or more. So a key in a text that does not fit counts nothing again.
static uint64_t sync_room_after(const bk_lsp_sync *self, const bk_lsp_document *one) {
    uint64_t room = one->room;
    BK_ASSERT(one->document != NULL);
    if (room == 0 || blk_document_changes_since(one->document) != one->commands) return 0;
    const uint32_t count = blk_document_changes(one->document, self->changes, BK_LSP_CHANGES_MAX);
    if (count > BK_LSP_CHANGES_MAX) return 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_change *change = &self->changes[index];
        const uint64_t gone = (change->end_old.byte - change->start.byte) * ESCAPE_BYTES_MAX;
        room = room > gone ? room - gone : 0;
        room += change->end_new.byte - change->start.byte;
    }
    BK_ASSERT(count <= BK_LSP_CHANGES_MAX);
    return room;
}

bool bk_lsp_sync_is_long(const bk_lsp_client *client, const bk_lsp_document *one) {
    BK_ASSERT(one->number > 0);
    BK_ASSERT(client->write.bytes_max > 0);
    return bk_lsp_sync_room(one) >= client->write.bytes_max;
}

// It did not fit. With all of the room for it, it never will, whatever else its message has.
static void sync_did_not_fit(const bk_lsp_client *client, bk_lsp_document *one) {
    BK_ASSERT(!client->write.is_open);
    BK_ASSERT(one->document != NULL);
    bk_lsp_sync_measure(one);
    if (bk_lsp_write_is_quiet(&client->write) && one->room < client->write.bytes_max) {
        one->room = client->write.bytes_max;
    }
}

static bool sync_has_room(const bk_lsp_client *client, const bk_lsp_document *one) {
    uint32_t pending = 0;
    BK_ASSERT(one->document != NULL);
    (void)bk_lsp_write_pending(&client->write, &pending);
    BK_ASSERT(pending <= client->write.bytes_max);
    return bk_lsp_sync_room(one) < client->write.bytes_max - pending;
}

// The versions of a text and of a notebook only go up, and a server takes up to INT32_MAX. After
// that the app closes it and opens it again, which starts with one.
static bool sync_is_full(
    bk_lsp_sync *self, const bk_lsp_client *client, const bk_lsp_document *one) {
    BK_ASSERT(one->version <= INT32_MAX);
    if (one->version == INT32_MAX) return true;
    if (!sync_is_inside(client, one)) return false;
    const bk_lsp_notebook *notebook = bk_lsp_sync_notebook(self, one->notebook);
    BK_ASSERT(notebook != NULL);
    return notebook->version == INT32_MAX;
}

// Says all of the text if the server did not get its last changes. False if there is no room.
static bool sync_late_tell(bk_lsp_sync *self, bk_lsp_client *client, bk_lsp_document *one) {
    BK_ASSERT(one->is_told);
    BK_ASSERT(one->document != NULL);
    if (!one->is_late) return true;
    if (!sync_has(client, sync_method(client, one))) return true;
    if (one->request_held > 0) return false;
    if (sync_is_full(self, client, one) || !sync_has_room(client, one)) return false;
    if (!sync_whole_say(self, client, one)) {
        sync_did_not_fit(client, one);
        return false;
    }
    bk_lsp_sync_done(client, one);
    return true;
}

bool bk_lsp_sync_tell(bk_lsp_sync *self, bk_lsp_client *client, bk_lsp_document *one) {
    BK_ASSERT(one->number > 0);
    if (sync_is_inside(client, one)) {
        // Its notebook opens and closes it.
        if (one->document == NULL || !one->is_told) return true;
        return sync_late_tell(self, client, one);
    }
    if (one->document == NULL) {
        BK_ASSERT(one->is_told);
        if (sync_has(client, BLK_LSP_TEXT_DOCUMENT_DID_CLOSE)) {
            if (!sync_close_say(client, one)) return false;
        } else if (client->life < BK_LSP_READY) {
            return false;
        }
        one->number = 0;
        return true;
    }
    if (!one->is_told) {
        if (!sync_has(client, BLK_LSP_TEXT_DOCUMENT_DID_OPEN)) return true;
        one->is_late = true;
        if (!sync_has_room(client, one)) return false;
        if (!sync_open_say(client, one)) {
            sync_did_not_fit(client, one);
            return false;
        }
        one->is_told = true;
        one->is_alone = one->notebook > 0;
        bk_lsp_sync_done(client, one);
        return true;
    }
    return sync_late_tell(self, client, one);
}

bool bk_lsp_sync_close_alone(bk_lsp_client *client, bk_lsp_document *one) {
    BK_ASSERT(one->is_alone);
    BK_ASSERT(one->is_told);
    if (sync_has(client, BLK_LSP_TEXT_DOCUMENT_DID_CLOSE) && !sync_close_say(client, one)) {
        return false;
    }
    sync_release(one);
    one->is_told = false;
    one->is_alone = false;
    one->is_late = false;
    return true;
}

void bk_lsp_sync_drop(bk_lsp_document *one) {
    BK_ASSERT(one->document != NULL);
    sync_release(one);
    blk_document_use_end(one->document);
    one->document = NULL;
    one->request_held = 0;
    BK_ASSERT(one->number > 0);
}

bk_result bk_lsp_sync_may_ask(
    const bk_lsp_sync *self, const bk_lsp_client *client, const bk_lsp_document *one) {
    BK_ASSERT(one->number > 0);
    if (sync_is_inside(client, one)) {
        const bk_lsp_notebook *notebook = bk_lsp_sync_notebook(self, one->notebook);
        BK_ASSERT(notebook != NULL);
        const bool waits = notebook->is_told ? notebook->is_late : notebook->is_wanted;
        if (waits && sync_has(client, BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN)) {
            return notebook->is_long ? BK_UNSUPPORTED : BK_LIMIT_REACHED;
        }
        if (!one->is_told) return BK_UNSUPPORTED;
    } else if (!one->is_told) {
        if (!sync_has(client, BLK_LSP_TEXT_DOCUMENT_DID_OPEN)) return BK_OK;
        return bk_lsp_sync_is_long(client, one) ? BK_UNSUPPORTED : BK_LIMIT_REACHED;
    }
    if (!one->is_late) return BK_OK;
    // One that does not want the changes will not get them, and nobody waits for that.
    if (!sync_has(client, sync_method(client, one))) return BK_OK;
    return bk_lsp_sync_is_long(client, one) ? BK_UNSUPPORTED : BK_LIMIT_REACHED;
}

void bk_lsp_sync_flush(bk_lsp_sync *self, bk_lsp_client *client, bool are_closed) {
    BK_ASSERT(self->documents != NULL);
    BK_ASSERT(!client->write.is_open);
    for (uint32_t index = 0; index < self->documents_max; index += 1) {
        bk_lsp_document *one = &self->documents[index];
        if (one->number == 0 || (one->document == NULL) != are_closed) continue;
        (void)bk_lsp_sync_tell(self, client, one);
    }
}

// Whether a cell that went is still open in the server, which waits to be told. Until then it may
// come back to its notebook, in its place. As a document alone it has the language that it had.
static bool sync_may_return(const bk_lsp_document *one, uint32_t notebook, blk_piece language) {
    BK_ASSERT(one->number > 0);
    BK_ASSERT(one->document != NULL || one->is_told);
    if (one->document != NULL || notebook == 0 || one->notebook != notebook) return false;
    if (one->version == INT32_MAX) return false; // It is closed first, and then starts again.
    if (!one->is_alone) return true;
    return one->language_bytes == language.text_bytes &&
           (language.text_bytes == 0 ||
               bk_memory_is_equal(one->language, language.text, language.text_bytes));
}

// It has a new number, and its text is the one of now.
static void sync_named(bk_lsp_sync *self, bk_lsp_document *one, blk_piece language) {
    BK_ASSERT(self->number_last < INT32_MAX);
    BK_ASSERT(language.text_bytes <= BK_LSP_LANGUAGE_BYTES_MAX);
    self->number_last += 1;
    one->request_closed = self->request_closed;
    one->number = self->number_last;
    one->language_bytes = (uint32_t)language.text_bytes;
    if (language.text_bytes > 0) {
        bk_memory_copy(one->language, language.text, language.text_bytes);
    }
    sync_seen(one);
}

bk_result bk_lsp_sync_add(bk_lsp_sync *self, blk_document *document, blk_piece address,
    blk_piece language, uint32_t notebook, bk_lsp_document **added) {
    BK_ASSERT(document != NULL);
    BK_ASSERT(added != NULL);
    if (address.text_bytes == 0) return BK_INVALID;
    if (address.text_bytes > BK_LSP_ADDRESS_BYTES_MAX) return BK_LIMIT_REACHED;
    if (language.text_bytes > BK_LSP_LANGUAGE_BYTES_MAX) return BK_LIMIT_REACHED;
    const bk_lsp_document *same = sync_find(self, address, true);
    const bool returns = same != NULL && sync_may_return(same, notebook, language);
    if (same != NULL && !returns) return same->document == NULL ? BK_LIMIT_REACHED : BK_INVALID;
    uint32_t index = returns ? (uint32_t)(same - self->documents) : 0;
    while (!returns && index < self->documents_max && self->documents[index].number > 0) index += 1;
    if (index == self->documents_max || self->number_last == INT32_MAX) return BK_LIMIT_REACHED;
    bk_lsp_document *one = &self->documents[index];
    *added = one;
    if (returns) {
        BK_ASSERT(one->is_told);
        BK_ASSERT(one->next == BK_LSP_CELL_NONE);
        blk_document_use_start(document);
        one->document = document;
        return BK_OK;
    }
    blk_document_use_start(document);
    *one = (bk_lsp_document){.document = document,
        .version = 1,
        .notebook = notebook,
        .next = BK_LSP_CELL_NONE,
        .address_mark = bk_lsp_sync_mark(address),
        .address_bytes = (uint32_t)address.text_bytes};
    bk_memory_copy(one->address, address.text, address.text_bytes);
    sync_named(self, one, language);
    return BK_OK;
}

void bk_lsp_sync_return(bk_lsp_sync *self, bk_lsp_document *one, blk_piece language) {
    BK_ASSERT(one->document != NULL);
    BK_ASSERT(one->is_told);
    BK_ASSERT(one->before == NULL);
    BK_ASSERT(one->version < INT32_MAX);
    // The server has it by its old name, which may have other letters.
    one->commands = 0; // It may be another document, that did less.
    one->version += 1;
    one->is_late = true;
    sync_named(self, one, language);
    one->is_other = true;
}

bk_result bk_lsp_sync_open(bk_lsp_sync *self, bk_lsp_client *client, blk_document *document,
    blk_piece address, blk_piece language, uint32_t *number) {
    bk_lsp_document *one = NULL;
    BK_ASSERT(document != NULL);
    BK_ASSERT(number != NULL);
    const bk_result added = bk_lsp_sync_add(self, document, address, language, 0, &one);
    if (added != BK_OK) return added;
    *number = one->number;
    // Without room now, it goes later.
    (void)bk_lsp_sync_tell(self, client, one);
    return BK_OK;
}

// All of the text goes, now, later or never.
static bk_result sync_late(bk_lsp_sync *self, bk_lsp_client *client, bk_lsp_document *one) {
    BK_ASSERT(one->document != NULL);
    if (bk_lsp_sync_tell(self, client, one)) return BK_OK;
    BK_ASSERT(one->is_late);
    if (one->is_told && one->request_held > 0) return BK_OK; // As the app wants.
    return bk_lsp_sync_is_long(client, one) ? BK_UNSUPPORTED : BK_LIMIT_REACHED;
}

bk_result bk_lsp_sync_changed(bk_lsp_sync *self, bk_lsp_client *client, uint32_t number) {
    bk_lsp_document *one = bk_lsp_sync_get(self, number);
    BK_ASSERT(!client->write.is_open);
    if (one == NULL) return BK_INVALID;
    const bool is_seen = sync_is_seen(one);
    const uint64_t room = is_seen ? one->room : sync_room_after(self, one);
    if (is_seen) {
        const bool have_it = sync_they_have(one);
        sync_seen(one);
        if (have_it) sync_they_got(one);
        one->room = room;
        return sync_late(self, client, one);
    }
    if (sync_is_full(self, client, one)) {
        one->is_late = true; // And it stays so: what is asked about it waits for a text that the
        return BK_LIMIT_REACHED; // app opens again.
    }
    one->version += 1;
    one->request_last = client->number_last;
    if (!one->is_told || !sync_has(client, sync_method(client, one))) {
        // The server may take changes later, so it gets all the text then.
        sync_seen(one);
        one->room = room;
        if (one->is_told) one->is_late = true;
        sync_release(one);
        return sync_late(self, client, one);
    }
    bk_pieces pieces = {.list = self->pieces, .list_max = BK_LSP_CHANGES_MAX};
    // It may take less than when the snapshot was made: it registers how it is told.
    const bool takes_pieces = !one->is_late && one->request_held == 0 &&
                              sync_takes_pieces(client, one);
    if (takes_pieces && one->before != NULL && sync_pieces(self, one, &pieces) &&
        sync_pieces_say(self, client, one, &pieces)) {
        bk_lsp_sync_done(client, one);
        return BK_OK;
    }
    sync_seen(one);
    one->room = room;
    one->is_late = true;
    sync_release(one);
    return sync_late(self, client, one);
}

bk_result bk_lsp_sync_hold(
    const bk_lsp_sync *self, const bk_lsp_client *client, uint32_t number, uint32_t request) {
    bk_lsp_document *one = bk_lsp_sync_get(self, number);
    if (one == NULL) return BK_INVALID;
    if (!bk_lsp_client_waits(client, request)) return BK_NOTHING_TO_DO;
    one->request_held = request;
    BK_ASSERT(one->request_held > 0);
    return BK_OK;
}

static void sync_let_go(bk_lsp_sync *self, bk_lsp_client *client, bk_lsp_document *one) {
    BK_ASSERT(one->document != NULL);
    BK_ASSERT(one->request_held > 0);
    one->request_held = 0;
    if (one->is_late) BK_SEEN(LSP_LET_GO);
    (void)bk_lsp_sync_tell(self, client, one); // Without room now, it goes later.
}

void bk_lsp_sync_let_go(bk_lsp_sync *self, bk_lsp_client *client, uint32_t request) {
    BK_ASSERT(request > 0);
    BK_ASSERT(!client->write.is_open);
    for (uint32_t index = 0; index < self->documents_max; index += 1) {
        bk_lsp_document *one = &self->documents[index];
        if (one->number > 0 && one->request_held == request) sync_let_go(self, client, one);
    }
}

static bk_result sync_saved_say(
    const bk_lsp_sync *self, bk_lsp_client *client, const bk_lsp_document *one) {
    BK_ASSERT(one->document != NULL);
    if (!sync_has(client, BLK_LSP_TEXT_DOCUMENT_DID_SAVE)) return BK_OK;
    // A notebook is saved whole.
    if (sync_is_inside(client, one)) return BK_OK;
    // One that waits to be opened goes with the text that was saved.
    const bool waits = !one->is_told && sync_has(client, BLK_LSP_TEXT_DOCUMENT_DID_OPEN);
    if (waits && !bk_lsp_sync_is_long(client, one)) return BK_OK;
    const bk_result may = bk_lsp_sync_may_ask(self, client, one);
    if (may != BK_OK) return may;
    const bk_result opened = bk_lsp_client_tell(client, BLK_LSP_TEXT_DOCUMENT_DID_SAVE);
    BK_ASSERT(opened == BK_OK);
    bk_lsp_write_mark(&client->write, '{');
    bk_lsp_sync_address(&client->write, one, false);
    bk_lsp_write_mark(&client->write, '}');
    if (bk_lsp_offers_wants_text_saved(&client->offers)) write_whole(&client->write, one->document);
    bk_lsp_write_mark(&client->write, '}');
    BK_ASSERT(client->write.is_open);
    if (bk_lsp_client_told(client) == BK_OK) return BK_OK;
    const bool never = bk_lsp_write_is_quiet(&client->write) || bk_lsp_sync_is_long(client, one);
    return never ? BK_UNSUPPORTED : BK_LIMIT_REACHED;
}

bk_result bk_lsp_sync_saved(bk_lsp_sync *self, bk_lsp_client *client, uint32_t number) {
    bk_lsp_document *one = bk_lsp_sync_get(self, number);
    BK_ASSERT(!client->write.is_open);
    if (one == NULL) return BK_INVALID;
    if (one->request_held > 0) sync_let_go(self, client, one);
    const bk_result said = sync_saved_say(self, client, one);
    if (said == BK_OK) sync_file_written(client, one);
    return said;
}

void bk_lsp_sync_forget(bk_lsp_sync *self, bk_lsp_client *client, uint32_t number) {
    bk_lsp_document *one = bk_lsp_sync_get(self, number);
    BK_ASSERT(!client->write.is_open);
    if (one == NULL) return;
    bk_lsp_sync_drop(one);
    self->request_closed = client->number_last;
    BK_ASSERT(one->notebook == 0);
    if (!one->is_told || client->life > BK_LSP_READY) {
        one->number = 0;
        return;
    }
    (void)bk_lsp_sync_tell(self, client, one);
}
