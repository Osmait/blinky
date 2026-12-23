#define BLK_UNSTABLE
#include "lsp/offers.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/json.h"
#include "lsp/method.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_lsp_offers bk_lsp_offers_create(bk_arena *arena, uint32_t registrations_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(registrations_max > 0);
    const uint64_t bytes = registrations_max * (uint64_t)sizeof(bk_lsp_registration);
    return (bk_lsp_offers){
        .registrations = bk_arena_take(arena, bytes, alignof(bk_lsp_registration)),
        .registrations_max = registrations_max,
        .encoding = BLK_ENCODING_UTF16};
}

// The value of a path with points, or BK_JSON_NONE.
static uint32_t offers_follow(const bk_json *json, uint32_t node, const char *path) {
    char key[sizeof(((bk_lsp_method *)NULL)->capability)];
    uint32_t bytes = 0;
    for (uint32_t at = 0;; at += 1) {
        const char letter = path[at];
        BK_ASSERT(bytes < sizeof(key));
        if (letter != '.' && letter != '\0') {
            key[bytes] = letter;
            bytes += 1;
            continue;
        }
        BK_ASSERT(bytes > 0);
        key[bytes] = '\0';
        bytes = 0;
        node = bk_json_member(json, node, key);
        if (letter == '\0') return node;
    }
}

// A server says that it has something with `true` or with its options, which may be empty.
static bool offers_is_there(const bk_json *json, uint32_t node) {
    BK_ASSERT(node == BK_JSON_NONE || node < json->nodes_count);
    if (node == BK_JSON_NONE) return false;
    const bk_json_kind kind = json->nodes[node].kind;
    BK_ASSERT(kind <= BK_JSON_OBJECT);
    return kind != BK_JSON_NULL && kind != BK_JSON_FALSE;
}

// Where the list of the protocol does not say it, or says less than what the server does.
static const char *offers_path(uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    switch (method) {
    case BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL:
        return "semanticTokensProvider.full";
    case BLK_LSP_TYPE_HIERARCHY_SUBTYPES:
    case BLK_LSP_TYPE_HIERARCHY_SUPERTYPES:
        return "typeHierarchyProvider";
    case BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE:
    case BLK_LSP_NOTEBOOK_DOCUMENT_DID_CLOSE:
    case BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN:
    case BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE:
        return "notebookDocumentSync";
    // No server has it when it starts: it registers what it wants to watch.
    case BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES:
        return "workspace.didChangeWatchedFiles";
    default:
        return bk_lsp_method_get(method)->capability;
    }
}

static bk_lsp_sync_kind offers_sync(const bk_json *json, uint32_t node) {
    int64_t kind = 0;
    BK_ASSERT(json != NULL);
    if (!bk_json_integer(json, node, &kind)) return BK_LSP_SYNC_NONE;
    BK_ASSERT(node != BK_JSON_NONE);
    if (kind == 1) return BK_LSP_SYNC_FULL;
    return kind == 2 ? BK_LSP_SYNC_CHANGES : BK_LSP_SYNC_NONE;
}

// `textDocumentSync` is a number, as in the first versions of the protocol, or an object.
static void offers_read_sync(bk_lsp_offers *self, const bk_json *json, uint32_t capabilities) {
    const uint32_t node = bk_json_member(json, capabilities, "textDocumentSync");
    bool *has = self->has;
    BK_ASSERT(self->registrations_count == 0);
    if (bk_json_is(json, node, BK_JSON_NUMBER)) {
        self->sync = offers_sync(json, node);
        const bool is_there = self->sync != BK_LSP_SYNC_NONE;
        has[BLK_LSP_TEXT_DOCUMENT_DID_OPEN] = is_there;
        has[BLK_LSP_TEXT_DOCUMENT_DID_CLOSE] = is_there;
        has[BLK_LSP_TEXT_DOCUMENT_DID_SAVE] = is_there;
    } else {
        self->sync = offers_sync(json, bk_json_member(json, node, "change"));
        const uint32_t save = bk_json_member(json, node, "save");
        self->wants_text_saved = bk_json_is(
            json, bk_json_member(json, save, "includeText"), BK_JSON_TRUE);
    }
    has[BLK_LSP_TEXT_DOCUMENT_DID_CHANGE] = self->sync != BK_LSP_SYNC_NONE;
    BK_ASSERT(!self->wants_text_saved || has[BLK_LSP_TEXT_DOCUMENT_DID_SAVE]);
}

bool bk_lsp_offers_start(bk_lsp_offers *self, const bk_json *json, uint32_t capabilities) {
    BK_ASSERT(self->registrations != NULL);
    BK_ASSERT(json != NULL);
    self->registrations_count = 0;
    self->wants_text_saved = false;
    for (uint32_t method = 0; method < BK_LSP_METHODS_COUNT; method += 1) {
        const char *path = offers_path(method);
        self->has[method] = path[0] != '\0' &&
                            offers_is_there(json, offers_follow(json, capabilities, path));
    }
    offers_read_sync(self, json, capabilities);
    const uint32_t encoding = bk_json_member(json, capabilities, "positionEncoding");
    self->encoding = BLK_ENCODING_UTF16;
    if (!offers_is_there(json, encoding)) return true;
    if (bk_json_is_text(json, encoding, "utf-8")) self->encoding = BLK_ENCODING_UTF8;
    if (bk_json_is_text(json, encoding, "utf-32")) self->encoding = BLK_ENCODING_UTF32;
    return self->encoding != BLK_ENCODING_UTF16 || bk_json_is_text(json, encoding, "utf-16");
}

static uint32_t offers_find(const bk_lsp_offers *self, const bk_json *json, uint32_t id) {
    BK_ASSERT(self->registrations_count <= self->registrations_max);
    if (!bk_json_is(json, id, BK_JSON_STRING)) return BK_JSON_NONE;
    const bk_json_node *text = &json->nodes[id];
    for (uint32_t index = 0; index < self->registrations_count; index += 1) {
        const bk_lsp_registration *one = &self->registrations[index];
        if (one->id_bytes != text->count) continue;
        if (text->count == 0) return index;
        if (bk_memory_is_equal(one->id, &json->text[text->start], text->count)) return index;
    }
    BK_ASSERT(id != BK_JSON_NONE);
    return BK_JSON_NONE;
}

static bool offers_add_one(bk_lsp_offers *self, const bk_json *json, uint32_t node) {
    const uint32_t id = bk_json_member(json, node, "id");
    const uint32_t name = bk_json_member(json, node, "method");
    if (!bk_json_is(json, id, BK_JSON_STRING)) return false;
    if (!bk_json_is(json, name, BK_JSON_STRING)) return false;
    const bk_json_node *text = &json->nodes[name];
    uint32_t method = bk_lsp_method_find(&json->text[text->start], text->count);
    // Two names that are no methods: they stand for all of theirs.
    if (bk_json_is_text(json, name, "textDocument/semanticTokens")) {
        method = BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL;
    } else if (bk_json_is_text(json, name, "notebookDocument/sync")) {
        method = BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN;
    }
    if (method == BK_LSP_METHODS_COUNT) return true;
    const bk_json_node *from = &json->nodes[id];
    if (from->count > BK_LSP_REGISTRATION_BYTES_MAX) return false;
    if (self->registrations_count == self->registrations_max) return false;
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    bk_lsp_registration *one = &self->registrations[self->registrations_count];
    *one = (bk_lsp_registration){.method = method, .id_bytes = from->count};
    bk_memory_copy(one->id, &json->text[from->start], from->count);
    self->registrations_count += 1;
    if (method == BLK_LSP_TEXT_DOCUMENT_DID_CHANGE) {
        const uint32_t options = bk_json_member(json, node, "registerOptions");
        self->sync = offers_sync(json, bk_json_member(json, options, "syncKind"));
    }
    return true;
}

bool bk_lsp_offers_add(bk_lsp_offers *self, const bk_json *json, uint32_t params) {
    const uint32_t list = bk_json_member(json, params, "registrations");
    const uint32_t before = self->registrations_count;
    BK_ASSERT(before <= self->registrations_max);
    if (!bk_json_is(json, list, BK_JSON_ARRAY)) return false;
    uint32_t node = bk_json_first(json, list);
    for (uint32_t index = 0; index < json->nodes[list].count; index += 1) {
        if (!offers_add_one(self, json, node)) {
            self->registrations_count = before;
            return false;
        }
        node = json->nodes[node].next;
    }
    BK_ASSERT(self->registrations_count <= self->registrations_max);
    return true;
}

bool bk_lsp_offers_remove(bk_lsp_offers *self, const bk_json *json, uint32_t params) {
    // The protocol spells it so, and says that it will be right in its next version.
    uint32_t list = bk_json_member(json, params, "unregisterations");
    if (list == BK_JSON_NONE) list = bk_json_member(json, params, "unregistrations");
    if (!bk_json_is(json, list, BK_JSON_ARRAY)) return false;
    bool are_all = true;
    uint32_t node = bk_json_first(json, list);
    for (uint32_t index = 0; index < json->nodes[list].count; index += 1) {
        const uint32_t at = offers_find(self, json, bk_json_member(json, node, "id"));
        node = json->nodes[node].next;
        if (at == BK_JSON_NONE) {
            are_all = false;
            continue;
        }
        BK_ASSERT(at < self->registrations_count);
        self->registrations_count -= 1;
        const uint64_t after = self->registrations_count - at;
        bk_memory_move(&self->registrations[at], &self->registrations[at + 1U],
            after * sizeof(self->registrations[0]));
    }
    BK_ASSERT(self->registrations_count <= self->registrations_max);
    return are_all;
}

bool bk_lsp_offers_has(const bk_lsp_offers *self, uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    BK_ASSERT(self->registrations_count <= self->registrations_max);
    if (self->has[method] || offers_path(method)[0] == '\0') return true;
    for (uint32_t index = 0; index < self->registrations_count; index += 1) {
        if (self->registrations[index].method == method) return true;
    }
    return false;
}
