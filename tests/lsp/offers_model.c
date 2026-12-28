#define BLK_UNSTABLE
#include "lsp/offers_model.h"

#include "base/arena.h"
#include "blinky_lsp.h"
#include "lsp/json.h"
#include "lsp/offers.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define REGISTRATIONS_MAX 7U
#define ENTRIES_MAX 3U // Of one message.
#define IDS_COUNT 3U
#define NODES_MAX 128U

// The method that the client asks about, for what a server says. Two of the names are no methods.
typedef struct model_kind {
    const char *name;
    const char *options;
    const char *others; // Another time it says this.
    uint32_t method;
} model_kind;

static const model_kind kinds[] = {
    {"textDocument/hover", "{}", "{'workDoneProgress':true}", BLK_LSP_TEXT_DOCUMENT_HOVER},
    {"textDocument/formatting", "{}", "null", BLK_LSP_TEXT_DOCUMENT_FORMATTING},
    {"textDocument/didOpen", "{}", "null", BLK_LSP_TEXT_DOCUMENT_DID_OPEN},
    {"textDocument/didSave", "{'includeText':false}", "{'includeText':true}",
        BLK_LSP_TEXT_DOCUMENT_DID_SAVE},
    {"textDocument/semanticTokens", "{'full':true}", "{'full':{'delta':true}}",
        BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL},
    {"notebookDocument/sync", "{'notebookSelector':[{'notebook':'a'}]}",
        "{'notebookSelector':[{'notebook':'b'}]}", BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN},
};
#define KINDS_COUNT (sizeof(kinds) / sizeof(kinds[0]))
#define KIND_SAVE 3U
#define KIND_NOTEBOOKS 5U

typedef struct model_one {
    uint32_t id;
    uint32_t kind;
    bool is_other; // With its other options.
} model_one;

typedef struct model_list {
    model_one all[REGISTRATIONS_MAX];
    uint32_t count;
} model_list;

typedef struct model {
    const uint8_t *data;
    size_t left;
    bk_lsp_offers offers;
    model_list list;
    _Alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[65536];
    uint8_t text[2048];
    bk_json_node nodes[NODES_MAX];
} model;

static uint32_t below(model *self, uint32_t limit) {
    if (self->left == 0) return 0;
    const uint32_t byte = self->data[0];
    self->data += 1;
    self->left -= 1;
    return byte % limit;
}

static bk_json read_json(model *self, const char *body) {
    const size_t bytes = strlen(body);
    TEST_CHECK(bytes < sizeof(self->text));
    for (size_t at = 0; at < bytes; at += 1) {
        self->text[at] = body[at] == '\'' ? (uint8_t)'"' : (uint8_t)body[at];
    }
    bk_json json = {.text = self->text,
        .nodes = self->nodes,
        .text_bytes = (uint32_t)bytes,
        .nodes_max = NODES_MAX};
    TEST_CHECK(bk_json_read(&json) == BK_JSON_OK);
    return json;
}

// Any of the ids if `kind` is KINDS_COUNT.
static uint32_t list_find(const model_list *list, uint32_t id, uint32_t kind) {
    uint32_t at = 0;
    while (at < list->count) {
        const model_one *one = &list->all[at];
        if (one->id == id && (kind == KINDS_COUNT || one->kind == kind)) break;
        at += 1;
    }
    return at;
}

static void list_remove(model_list *list, uint32_t at) {
    TEST_CHECK(at < list->count);
    list->count -= 1;
    for (; at < list->count; at += 1) list->all[at] = list->all[at + 1U];
}

static uint32_t list_count(const model_list *list, uint32_t kind) {
    uint32_t count = 0;
    for (uint32_t at = 0; at < list->count; at += 1) count += list->all[at].kind == kind ? 1U : 0U;
    return count;
}

// All of a message or nothing of it. What takes the place of another one needs room for both.
static void add_some(model *self) {
    char body[1024] = "{'registrations':[";
    size_t bytes = strlen(body);
    model_list after = self->list;
    uint32_t room = REGISTRATIONS_MAX - self->list.count;
    uint32_t choices = BK_LSP_CHOICES_MAX - list_count(&self->list, KIND_NOTEBOOKS);
    bool fits = true;
    const uint32_t count = 1U + below(self, ENTRIES_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        const model_one one = {.id = below(self, IDS_COUNT),
            .kind = below(self, KINDS_COUNT),
            .is_other = below(self, 2) == 1};
        const model_kind *kind = &kinds[one.kind];
        bytes += (size_t)snprintf(&body[bytes], sizeof(body) - bytes,
            "%s{'id':'%c','method':'%s','registerOptions':%s}", index == 0 ? "" : ",",
            (int)('a' + one.id), kind->name, one.is_other ? kind->others : kind->options);
        if (one.kind == KIND_NOTEBOOKS) {
            fits = fits && choices > 0;
            if (choices > 0) choices -= 1;
        }
        fits = fits && room > 0;
        if (!fits) continue;
        room -= 1;
        const uint32_t old = list_find(&after, one.id, one.kind);
        if (old < after.count) list_remove(&after, old);
        after.all[after.count] = one;
        after.count += 1;
    }
    (void)snprintf(&body[bytes], sizeof(body) - bytes, "]}");
    const bk_json json = read_json(self, body);
    TEST_CHECK(bk_lsp_offers_add(&self->offers, &json, 0) == fits);
    if (fits) self->list = after;
}

// The ones that are there go, also if another one of the message is not. One without its method is
// not of the protocol, and takes the first one with its id.
static void take_some(model *self) {
    char body[1024] = "{'unregisterations':[";
    size_t bytes = strlen(body);
    bool are_all = true;
    const uint32_t count = 1U + below(self, ENTRIES_MAX);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t id = below(self, IDS_COUNT);
        const uint32_t kind = below(self, KINDS_COUNT + 1U);
        bytes += (size_t)snprintf(&body[bytes], sizeof(body) - bytes, "%s{'id':'%c'%s%s%s}",
            index == 0 ? "" : ",", (int)('a' + id), kind < KINDS_COUNT ? ",'method':'" : "",
            kind < KINDS_COUNT ? kinds[kind].name : "", kind < KINDS_COUNT ? "'" : "");
        const uint32_t at = list_find(&self->list, id, kind);
        are_all = are_all && at < self->list.count;
        if (at < self->list.count) list_remove(&self->list, at);
    }
    (void)snprintf(&body[bytes], sizeof(body) - bytes, "]}");
    const bk_json json = read_json(self, body);
    TEST_CHECK(bk_lsp_offers_remove(&self->offers, &json, 0) == are_all);
}

static void check_same(const model *self) {
    const model_list *list = &self->list;
    bool wants_text = false;
    TEST_CHECK(self->offers.registrations_count == list->count);
    for (uint32_t at = 0; at < list->count; at += 1) {
        const bk_lsp_registration *one = &self->offers.registrations[at];
        TEST_CHECK(one->id_bytes == 1 && one->id[0] == 'a' + list->all[at].id);
        if (list->all[at].kind == KIND_SAVE) wants_text = list->all[at].is_other; // The last one.
    }
    for (uint32_t kind = 0; kind < KINDS_COUNT; kind += 1) {
        const bool is_there = bk_lsp_offers_has(&self->offers, kinds[kind].method);
        TEST_CHECK(is_there == (list_count(list, kind) > 0));
    }
    TEST_CHECK(bk_lsp_offers_wants_text_saved(&self->offers) == wants_text);
}

void offers_model_run(const uint8_t *data, size_t size) {
    static model self;
    self.data = data;
    self.left = size;
    self.list.count = 0;
    bk_arena arena = bk_arena_open(self.memory, sizeof(self.memory));
    self.offers = bk_lsp_offers_create(&arena, REGISTRATIONS_MAX);
    const bk_json json = read_json(&self, "{}");
    TEST_CHECK(bk_lsp_offers_start(&self.offers, &json, 0));
    while (self.left > 0) {
        if (below(&self, 2) == 0) {
            add_some(&self);
        } else {
            take_some(&self);
        }
        check_same(&self);
    }
}
