#define BLK_UNSTABLE
#include "lsp/offers.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/filter.h"
#include "lsp/json.h"
#include "lsp/method.h"
#include "lsp/write.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Two names that a server registers are no methods: each one stands for all of its own.
#define OFFERS_TOKENS BK_LSP_METHODS_COUNT
#define OFFERS_NOTEBOOKS (BK_LSP_METHODS_COUNT + 1U)
#define OFFERS_UNKNOWN (BK_LSP_METHODS_COUNT + 2U) // The protocol does not have it.
#define OFFERS_UNSAID (BK_LSP_METHODS_COUNT + 3U)

bk_lsp_offers bk_lsp_offers_create(bk_arena *arena, uint32_t registrations_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(registrations_max > 0);
    const uint64_t bytes = registrations_max * (uint64_t)sizeof(bk_lsp_registration);
    const uint64_t choices_bytes = BK_LSP_CHOICES_MAX * sizeof(bk_lsp_choice);
    const uint64_t buckets_bytes = registrations_max * (uint64_t)sizeof(uint32_t);
    bk_lsp_choice *choices = bk_arena_take(arena, choices_bytes, alignof(bk_lsp_choice));
    if (!bk_arena_is_measuring(arena)) bk_memory_zero(choices, choices_bytes);
    return (bk_lsp_offers){
        .registrations = bk_arena_take(arena, bytes, alignof(bk_lsp_registration)),
        .buckets = bk_arena_take(arena, buckets_bytes, alignof(uint32_t)),
        .choices = choices,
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

    // No server has it when it starts: it registers what it wants to watch.
    case BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES:
        return "workspace.didChangeWatchedFiles";
    default:
        return bk_lsp_method_get(method)->capability;
    }
}

// Nobody registers these: they are there with another one that has the same path.
static bool offers_is_brought(uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    return method == BLK_LSP_CALL_HIERARCHY_INCOMING_CALLS ||
           method == BLK_LSP_CALL_HIERARCHY_OUTGOING_CALLS ||
           method == BLK_LSP_TEXT_DOCUMENT_COLOR_PRESENTATION ||
           method == BLK_LSP_TYPE_HIERARCHY_SUBTYPES || method == BLK_LSP_TYPE_HIERARCHY_SUPERTYPES;
}

// What is there with a provider that is registered: the rest of each path is looked for in its
// options, so that they say the same as in the answer to `initialize`.
static void offers_bring(
    bk_lsp_registration *one, const char *provider, const bk_json *json, uint32_t options) {
    BK_ASSERT(provider != NULL);
    BK_ASSERT(json != NULL);
    if (provider[0] == '\0') return;
    for (uint32_t method = 0; method < BK_LSP_METHODS_COUNT; method += 1) {
        const char *path = offers_path(method);
        uint32_t at = 0;
        while (provider[at] != '\0' && path[at] == provider[at]) at += 1;
        if (provider[at] != '\0') continue;
        if (path[at] == '\0' && offers_is_brought(method)) one->has[method] = true;
        if (path[at] != '.') continue;
        if (offers_is_there(json, offers_follow(json, options, &path[at + 1U]))) {
            one->has[method] = true;
        }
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

static bool offers_is_notebook(uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    return method == BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN ||
           method == BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE ||
           method == BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE ||
           method == BLK_LSP_NOTEBOOK_DOCUMENT_DID_CLOSE;
}

// Keeps `NotebookDocumentSyncOptions`, as the message where they are goes away. Its number from 1,
// or 0 if they do not fit or make no sense.
static uint32_t offers_choose(bk_lsp_offers *self, const bk_json *json, uint32_t options) {
    const uint32_t list = bk_json_member(json, options, "notebookSelector");
    uint32_t index = 0;
    BK_ASSERT(self->choices != NULL);
    if (!bk_json_is(json, list, BK_JSON_ARRAY)) return 0;
    while (index < BK_LSP_CHOICES_MAX && self->choices[index].is_used) index += 1;
    if (index == BK_LSP_CHOICES_MAX) return 0;
    bk_lsp_choice *one = &self->choices[index];
    bk_lsp_write write = bk_lsp_write_plain(one->text, BK_LSP_CHOICE_BYTES_MAX);
    bk_lsp_write_value(&write, json, options);
    if (write.is_full) return 0;
    one->json = (bk_json){.text = one->text,
        .nodes = one->nodes,
        .text_bytes = write.at,
        .nodes_max = BK_LSP_CHOICE_NODES_MAX};
    if (bk_json_read(&one->json) != BK_JSON_OK) return 0;
    one->is_used = true;
    one->wants_saved = bk_json_is(&one->json, bk_json_member(&one->json, 0, "save"), BK_JSON_TRUE);
    BK_ASSERT(index < BK_LSP_CHOICES_MAX);
    return index + 1U;
}

static void offers_unchoose(bk_lsp_offers *self, uint32_t choice) {
    BK_ASSERT(choice <= BK_LSP_CHOICES_MAX);
    if (choice == 0) return;
    BK_ASSERT(self->choices[choice - 1U].is_used);
    self->choices[choice - 1U].is_used = false;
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
    for (uint32_t index = 0; index < BK_LSP_CHOICES_MAX; index += 1) {
        self->choices[index].is_used = false;
    }
    (void)offers_choose(self, json, bk_json_member(json, capabilities, "notebookDocumentSync"));
    const uint32_t encoding = bk_json_member(json, capabilities, "positionEncoding");
    self->encoding = BLK_ENCODING_UTF16;
    if (!offers_is_there(json, encoding)) return true;
    if (bk_json_is_text(json, encoding, "utf-8")) self->encoding = BLK_ENCODING_UTF8;
    if (bk_json_is_text(json, encoding, "utf-32")) self->encoding = BLK_ENCODING_UTF32;
    return self->encoding != BLK_ENCODING_UTF16 || bk_json_is_text(json, encoding, "utf-16");
}

// The method of what a server registers or takes back.
static uint32_t offers_method(const bk_json *json, uint32_t node) {
    const uint32_t name = bk_json_member(json, node, "method");
    if (!bk_json_is(json, name, BK_JSON_STRING)) return OFFERS_UNSAID;
    if (bk_json_is_text(json, name, "textDocument/semanticTokens")) return OFFERS_TOKENS;
    if (bk_json_is_text(json, name, "notebookDocument/sync")) return OFFERS_NOTEBOOKS;
    const bk_json_node *text = &json->nodes[name];
    const uint32_t method = bk_lsp_method_find(&json->text[text->start], text->count);
    BK_ASSERT(method <= BK_LSP_METHODS_COUNT);
    return method < BK_LSP_METHODS_COUNT ? method : OFFERS_UNKNOWN;
}

static uint32_t *offers_bucket(const bk_lsp_offers *self, const uint8_t *id, uint32_t bytes) {
    uint32_t hash = 2166136261U; // FNV-1a.
    BK_ASSERT(bytes <= BK_LSP_REGISTRATION_BYTES_MAX);
    for (uint32_t at = 0; at < bytes; at += 1) hash = (hash ^ id[at]) * 16777619U;
    BK_ASSERT(self->registrations_max > 0);
    return &self->buckets[hash % self->registrations_max];
}

// The last one that came is the first one of its bucket.
static void offers_link(bk_lsp_offers *self, uint32_t index) {
    BK_ASSERT(index < self->registrations_max);
    bk_lsp_registration *one = &self->registrations[index];
    uint32_t *bucket = offers_bucket(self, one->id, one->id_bytes);
    one->next = *bucket;
    *bucket = index;
    BK_ASSERT(one->next == BK_JSON_NONE || one->next < index);
}

// Before a message is read. So nothing has to be moved here when some of them go.
static void offers_link_all(bk_lsp_offers *self) {
    BK_ASSERT(self->registrations_count <= self->registrations_max);
    for (uint32_t at = 0; at < self->registrations_max; at += 1) self->buckets[at] = BK_JSON_NONE;
    for (uint32_t at = 0; at < self->registrations_count; at += 1) {
        BK_ASSERT(!self->registrations[at].is_gone);
        offers_link(self, at);
    }
}

// The registration with its id and its method. The protocol says both. With an id alone, it is the
// first one that has it.
static uint32_t offers_find(const bk_lsp_offers *self, const bk_json *json, uint32_t node) {
    const uint32_t id = bk_json_member(json, node, "id");
    const uint32_t method = offers_method(json, node);
    uint32_t found = BK_JSON_NONE;
    BK_ASSERT(self->registrations_count <= self->registrations_max);
    if (!bk_json_is(json, id, BK_JSON_STRING)) return found;
    const uint8_t *text = &json->text[json->nodes[id].start];
    const uint32_t bytes = json->nodes[id].count;
    if (bytes > BK_LSP_REGISTRATION_BYTES_MAX) return found;
    uint32_t at = *offers_bucket(self, text, bytes);
    for (; at != BK_JSON_NONE; at = self->registrations[at].next) {
        const bk_lsp_registration *one = &self->registrations[at];
        if (one->is_gone || one->id_bytes != bytes) continue;
        if (method != OFFERS_UNSAID && one->method != method) continue;
        if (bytes > 0 && !bk_memory_is_equal(one->id, text, bytes)) continue;
        found = at;
        if (method != OFFERS_UNSAID) break;
    }
    BK_ASSERT(found == BK_JSON_NONE || found < self->registrations_max);
    return found;
}

// Whether what a server registers, or takes back, is of a method that says nothing here: one that
// the protocol does not have, or one of the notebooks without the ones that it wants.
static bool offers_is_left_out(const bk_json *json, uint32_t node) {
    const uint32_t method = offers_method(json, node);
    BK_ASSERT(method <= OFFERS_UNSAID);
    if (!bk_json_is(json, bk_json_member(json, node, "id"), BK_JSON_STRING)) return false;
    if (method < BK_LSP_METHODS_COUNT) return offers_is_notebook(method);
    return method == OFFERS_UNKNOWN;
}

// `gone` is the first one whose place was taken, which goes once all of the message fits.
static bool offers_add_one(
    bk_lsp_offers *self, const bk_json *json, uint32_t node, uint32_t *gone) {
    const uint32_t id = bk_json_member(json, node, "id");
    const uint32_t registered = offers_method(json, node);
    if (!bk_json_is(json, id, BK_JSON_STRING)) return false;
    if (registered == OFFERS_UNSAID) return false;
    if (offers_is_left_out(json, node)) return true;
    const bool is_tokens = registered == OFFERS_TOKENS;
    uint32_t method = registered;
    if (registered == OFFERS_NOTEBOOKS) method = BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN;
    const bk_json_node *from = &json->nodes[id];
    if (from->count > BK_LSP_REGISTRATION_BYTES_MAX) return false;
    if (self->registrations_count == self->registrations_max) return false;
    BK_ASSERT(method < BK_LSP_METHODS_COUNT || is_tokens);
    uint32_t choice = 0;
    const uint32_t options = bk_json_member(json, node, "registerOptions");
    if (method == BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN) {
        choice = offers_choose(self, json, options);
        if (choice == 0) return false;
    }
    bk_lsp_registration *one = &self->registrations[self->registrations_count];
    *one = (bk_lsp_registration){.choice = choice, .method = registered, .id_bytes = from->count};
    bk_memory_copy(one->id, &json->text[from->start], from->count);
    if (!is_tokens) one->has[method] = true;
    // The tokens have a name for what each one is, and none of them is there without its option.
    offers_bring(one, is_tokens ? "semanticTokensProvider" : offers_path(method), json, options);
    if (method == BLK_LSP_TEXT_DOCUMENT_DID_CHANGE) {
        one->sync = offers_sync(json, bk_json_member(json, options, "syncKind"));
        one->has[method] = one->sync != BK_LSP_SYNC_NONE;
    }
    const uint32_t includes = bk_json_member(json, options, "includeText");
    one->wants_text_saved = bk_json_is(json, includes, BK_JSON_TRUE);
    const uint32_t old = offers_find(self, json, node);
    if (old != BK_JSON_NONE) {
        self->registrations[old].is_gone = true;
        if (old < *gone) *gone = old;
    }
    offers_link(self, self->registrations_count);
    self->registrations_count += 1;
    return true;
}

// Takes out from a place on the ones that are gone, all at once.
static void offers_compact(bk_lsp_offers *self, uint32_t from) {
    BK_ASSERT(from <= self->registrations_count);
    uint32_t kept = from;
    for (uint32_t index = from; index < self->registrations_count; index += 1) {
        if (self->registrations[index].is_gone) {
            offers_unchoose(self, self->registrations[index].choice);
            continue;
        }
        if (kept < index) self->registrations[kept] = self->registrations[index];
        kept += 1;
    }
    self->registrations_count = kept;
    BK_ASSERT(kept <= self->registrations_max);
}

bool bk_lsp_offers_add(bk_lsp_offers *self, const bk_json *json, uint32_t params) {
    const uint32_t list = bk_json_member(json, params, "registrations");
    const uint32_t before = self->registrations_count;
    BK_ASSERT(before <= self->registrations_max);
    if (!bk_json_is(json, list, BK_JSON_ARRAY)) return false;
    offers_link_all(self);
    uint32_t node = bk_json_first(json, list);
    uint32_t gone = self->registrations_max;
    for (uint32_t index = 0; index < json->nodes[list].count; index += 1) {
        if (!offers_add_one(self, json, node, &gone)) {
            for (uint32_t at = gone; at < before; at += 1) self->registrations[at].is_gone = false;
            for (uint32_t at = before; at < self->registrations_count; at += 1) {
                offers_unchoose(self, self->registrations[at].choice);
            }
            self->registrations_count = before;
            return false;
        }
        node = json->nodes[node].next;
    }
    if (gone < self->registrations_count) offers_compact(self, gone);
    BK_ASSERT(self->registrations_count <= self->registrations_max);
    return true;
}

bool bk_lsp_offers_remove(bk_lsp_offers *self, const bk_json *json, uint32_t params) {
    // The protocol spells it so, and says that it will be right in its next version.
    uint32_t list = bk_json_member(json, params, "unregisterations");
    if (list == BK_JSON_NONE) list = bk_json_member(json, params, "unregistrations");
    if (!bk_json_is(json, list, BK_JSON_ARRAY)) return false;
    bool are_all = true;
    offers_link_all(self);
    uint32_t node = bk_json_first(json, list);
    uint32_t gone = self->registrations_count;
    for (uint32_t index = 0; index < json->nodes[list].count; index += 1) {
        const uint32_t at = offers_find(self, json, node);
        // It was told that it is there, though nothing was written down.
        if (at == BK_JSON_NONE && !offers_is_left_out(json, node)) are_all = false;
        node = json->nodes[node].next;
        if (at == BK_JSON_NONE) continue;
        BK_ASSERT(at < self->registrations_count);
        self->registrations[at].is_gone = true;
        if (at < gone) gone = at;
    }
    offers_compact(self, gone);
    return are_all;
}

bool bk_lsp_offers_has(const bk_lsp_offers *self, uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    BK_ASSERT(self->registrations_count <= self->registrations_max);
    if (offers_is_notebook(method)) {
        for (uint32_t index = 0; index < BK_LSP_CHOICES_MAX; index += 1) {
            const bk_lsp_choice *one = &self->choices[index];
            if (!one->is_used) continue;
            if (method != BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE || one->wants_saved) return true;
        }
        return false;
    }
    if (self->has[method] || offers_path(method)[0] == '\0') return true;
    for (uint32_t index = 0; index < self->registrations_count; index += 1) {
        if (self->registrations[index].has[method]) return true;
    }
    return false;
}

// The last registration that has a method, or NULL.
static const bk_lsp_registration *offers_last(const bk_lsp_offers *self, uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    BK_ASSERT(self->registrations_count <= self->registrations_max);
    for (uint32_t index = self->registrations_count; index > 0; index -= 1) {
        const bk_lsp_registration *one = &self->registrations[index - 1U];
        if (one->has[method]) return one;
    }
    return NULL;
}

bk_lsp_sync_kind bk_lsp_offers_sync(const bk_lsp_offers *self) {
    const bk_lsp_registration *last = offers_last(self, BLK_LSP_TEXT_DOCUMENT_DID_CHANGE);
    BK_ASSERT(last == NULL || last->sync != BK_LSP_SYNC_NONE);
    return last == NULL ? self->sync : last->sync;
}

bool bk_lsp_offers_wants_text_saved(const bk_lsp_offers *self) {
    const bk_lsp_registration *last = offers_last(self, BLK_LSP_TEXT_DOCUMENT_DID_SAVE);
    BK_ASSERT(last == NULL || last->id_bytes <= BK_LSP_REGISTRATION_BYTES_MAX);
    return last == NULL ? self->wants_text_saved : last->wants_text_saved;
}

bk_lsp_wanted bk_lsp_offers_wants(
    const bk_lsp_offers *self, const bk_lsp_address *notebook, blk_piece type, blk_piece language) {
    bk_lsp_wanted best = BK_LSP_WANTED_NOT;
    BK_ASSERT(self->choices != NULL);
    BK_ASSERT(notebook != NULL);
    for (uint32_t index = 0; index < BK_LSP_CHOICES_MAX; index += 1) {
        const bk_lsp_choice *one = &self->choices[index];
        if (!one->is_used) continue;
        const bk_lsp_wanted wanted = bk_lsp_filter_notebook(
            &one->json, 0, notebook, type, language);
        if (wanted > best) best = wanted;
    }
    return best;
}

bool bk_lsp_offers_wants_saved(
    const bk_lsp_offers *self, const bk_lsp_address *notebook, blk_piece type) {
    const blk_piece none = {.text = NULL};
    BK_ASSERT(self->choices != NULL);
    BK_ASSERT(notebook != NULL);
    for (uint32_t index = 0; index < BK_LSP_CHOICES_MAX; index += 1) {
        const bk_lsp_choice *one = &self->choices[index];
        if (!one->is_used || !one->wants_saved) continue;
        if (bk_lsp_filter_notebook(&one->json, 0, notebook, type, none) != BK_LSP_WANTED_NOT) {
            return true;
        }
    }
    return false;
}
