// The functions of `blinky_lsp.h`. What an app says is checked here.
#define BLK_UNSTABLE
#include "blinky_lsp.h"

#include "base/app_memory.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"

#include "blinky.h"
#include "lsp/client.h"
#include "lsp/json.h"
#include "lsp/method.h"
#include "lsp/notebooks.h"
#include "lsp/objects.h"
#include "lsp/offers.h"
#include "lsp/structs.h"
#include "lsp/sync.h"
#include "lsp/write.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MESSAGE_BYTES_MAX (1U << 30U)
#define VALUES_MAX (1U << 26U)
#define OUT_BYTES_MIN (1U << 14U) // `initialize` takes some 6 KB.
#define OUT_BYTES_MAX (1U << 30U)
#define REQUESTS_MAX (1U << 16U)

_Static_assert((uint32_t)BLK_LSP_KIND_OBJECT == (uint32_t)BK_JSON_OBJECT, "the same numbers");
_Static_assert((uint32_t)BLK_LSP_KIND_NUMBER == (uint32_t)BK_JSON_NUMBER, "the same numbers");
_Static_assert((uint32_t)BLK_LSP_KIND_NULL == (uint32_t)BK_JSON_NULL, "the same numbers");
_Static_assert(BLK_LSP_NONE == BK_JSON_NONE, "the same number");

static uint32_t lsp_or(uint32_t value, uint32_t instead) {
    BK_ASSERT(instead > 0);
    const uint32_t chosen = value == 0 ? instead : value;
    BK_ASSERT(chosen > 0);
    return chosen;
}

static blk_lsp *lsp_layout(
    bk_arena *arena, const bk_lsp_limits *limits, uint32_t documents_max, uint32_t notebooks_max) {
    BK_ASSERT(limits->message_bytes >= sizeof(bk_json_node));
    blk_lsp *self = bk_arena_take(arena, sizeof(blk_lsp), alignof(blk_lsp));
    const bk_lsp_client client = bk_lsp_client_create(arena, limits);
    const bk_lsp_sync sync = bk_lsp_sync_create(arena, documents_max, notebooks_max);
    if (bk_arena_is_measuring(arena)) return NULL;
    BK_ASSERT(self != NULL);
    self->client = client;
    self->sync = sync;
    return self;
}

blk_result blk_lsp_create(const blk_lsp_options *options, blk_lsp **lsp) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(lsp != NULL);
    blk_lsp_options own;
    const blk_result known = bk_app_lsp_options_read(&own, options);
    if (known != BLK_OK) return known;
    if (own.flags > BLK_LSP_GIVES_NAMED || own.reserved != 0) return BLK_UNSUPPORTED;
    const bk_lsp_limits limits = {.message_bytes = lsp_or(own.message_bytes_max, 1U << 24U),
        .values = lsp_or(own.values_max, 1U << 20U),
        .out_bytes = lsp_or(own.out_bytes_max, 1U << 22U),
        .requests = lsp_or(own.requests_max, 256),
        .registrations = lsp_or(own.registrations_max, 256),
        .gives_named = own.flags == BLK_LSP_GIVES_NAMED};
    if (limits.message_bytes > MESSAGE_BYTES_MAX || limits.message_bytes < 1024) return BLK_INVALID;
    if (limits.out_bytes < OUT_BYTES_MIN || limits.out_bytes > OUT_BYTES_MAX) return BLK_INVALID;
    if (limits.values > VALUES_MAX || limits.requests > REQUESTS_MAX) return BLK_INVALID;
    if (limits.registrations > REQUESTS_MAX) return BLK_INVALID;
    bk_arena arena = bk_arena_measure();
    const uint32_t documents_max = lsp_or(own.documents_max, 256);
    const uint32_t notebooks_max = lsp_or(own.notebooks_max, 16);
    if (documents_max > REQUESTS_MAX || notebooks_max > REQUESTS_MAX) return BLK_INVALID;
    (void)lsp_layout(&arena, &limits, documents_max, notebooks_max);
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return taken == BK_INVALID ? BLK_INVALID : BLK_OUT_OF_MEMORY;
    blk_lsp *self = lsp_layout(&arena, &limits, documents_max, notebooks_max);
    bk_arena_seal(&arena);
    self->allocator = own.allocator;
    self->size_bytes = arena.size_bytes;
    *lsp = self;
    return BLK_OK;
}

void blk_lsp_destroy(blk_lsp *lsp) {
    if (lsp == NULL) return;
    BK_ASSERT(lsp->size_bytes >= sizeof(*lsp));
    bk_lsp_sync_close(&lsp->sync);
    bk_app_memory_release(&lsp->allocator, lsp, lsp->size_bytes);
}

const uint8_t *blk_lsp_pending(const blk_lsp *lsp, uint32_t *bytes) {
    BK_ASSERT(lsp != NULL);
    BK_ASSERT(bytes != NULL);
    return bk_lsp_write_pending(&lsp->client.write, bytes);
}

blk_result blk_lsp_sent(blk_lsp *lsp, uint32_t bytes) {
    uint32_t pending = 0;
    BK_ASSERT(lsp != NULL);
    (void)bk_lsp_write_pending(&lsp->client.write, &pending);
    if (bytes > pending) return BLK_INVALID;
    bk_lsp_write_sent(&lsp->client.write, bytes);
    // There is more room for what did not fit.
    bk_lsp_notebooks_flush(&lsp->sync, &lsp->client);
    return BLK_OK;
}

// Which document an event is about, and whether its text is another one since then.
static void lsp_event_document(const blk_lsp *lsp, blk_lsp_event *event) {
    const bk_json *json = &lsp->client.json;
    BK_ASSERT(event->kind <= BLK_LSP_LOST);
    if (event->method == BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS) {
        const uint32_t uri = bk_json_member(json, event->value, "uri");
        if (!bk_json_is(json, uri, BK_JSON_STRING)) return;
        const bk_json_node *node = &json->nodes[uri];
        const blk_piece address = {.text = &json->text[node->start], .text_bytes = node->count};
        const bk_lsp_document *one = bk_lsp_sync_find(&lsp->sync, address);
        if (one == NULL) return;
        int64_t version = 0;
        const uint32_t said = bk_json_member(json, event->value, "version");
        const bool is_said = bk_json_integer(json, said, &version);
        event->document = one->number;
        event->version = one->version;
        // The server does not have a text that waits for room, whatever it says.
        const bool is_other = is_said && version != bk_lsp_sync_version(one);
        event->is_old = is_other || bk_lsp_sync_is_old(&lsp->client, one, 0) ? 1 : 0;
        return;
    }
    if (event->document == 0) return;
    const bk_lsp_document *one = bk_lsp_sync_get(&lsp->sync, event->document);
    const bool is_same = one != NULL && one->version == event->version;
    event->is_old = !is_same || bk_lsp_sync_is_old(&lsp->client, one, event->request) ? 1 : 0;
    BK_ASSERT(event->is_old <= 1);
}

blk_result blk_lsp_read(blk_lsp *lsp, const uint8_t *bytes, uint64_t bytes_count, uint64_t *taken,
    blk_lsp_event *event) {
    BK_ASSERT(lsp != NULL);
    BK_ASSERT(taken != NULL);
    if (bytes == NULL && bytes_count > 0) return BLK_INVALID;
    if (event == NULL) return BLK_INVALID;
    const blk_result known = bk_app_lsp_event_fits(event);
    if (known != BLK_OK) return known;
    const uint32_t count = bytes_count < UINT32_MAX ? (uint32_t)bytes_count : UINT32_MAX;
    uint32_t part = 0;
    blk_lsp_event own = {.kind = BLK_LSP_MORE};
    bk_lsp_client_read(&lsp->client, bytes, count, &part, &own);
    *taken = part;
    lsp_event_document(lsp, &own);
    bk_app_lsp_event_write(event, &own);
    // What the server can do is something else now, so it may want to know the documents.
    const bool is_other = own.method == BLK_LSP_INITIALIZE ||
                          own.method == BLK_LSP_CLIENT_REGISTER_CAPABILITY ||
                          own.method == BLK_LSP_CLIENT_UNREGISTER_CAPABILITY;
    if (is_other) {
        bk_lsp_notebooks_offered(&lsp->sync, &lsp->client);
        bk_lsp_notebooks_flush(&lsp->sync, &lsp->client);
    }
    const bool is_end = own.kind == BLK_LSP_ANSWERED || own.kind == BLK_LSP_FAILED;
    if (is_end && own.request > 0) bk_lsp_sync_let_go(&lsp->sync, &lsp->client, own.request);
    return BLK_OK;
}

void blk_lsp_lose(blk_lsp *lsp) {
    BK_ASSERT(lsp != NULL);
    bk_lsp_client_lose(&lsp->client);
}

blk_result blk_lsp_start_server(blk_lsp *lsp, const blk_lsp_start *start) {
    BK_ASSERT(lsp != NULL);
    BK_ASSERT(start != NULL);
    blk_lsp_start own;
    const blk_result known = bk_app_lsp_start_read(&own, start);
    if (known != BLK_OK) return known;
    if (own.flags > BLK_LSP_ASKS_PROBLEMS) return BLK_UNSUPPORTED;
    if (!bk_lsp_is_text(own.name) || !bk_lsp_is_text(own.version)) return BLK_INVALID;
    if (!bk_lsp_is_text(own.folder) || !bk_lsp_is_text(own.folder_name)) return BLK_INVALID;
    if (!bk_lsp_is_text(own.options_json) || !bk_lsp_is_text(own.locale)) return BLK_INVALID;
    if (!bk_lsp_is_text(own.experimental_json)) return BLK_INVALID;
    return bk_lsp_result(bk_lsp_client_start(&lsp->client, &own));
}

blk_result blk_lsp_stop_server(blk_lsp *lsp) {
    BK_ASSERT(lsp != NULL);
    return bk_lsp_result(bk_lsp_client_stop(&lsp->client));
}

uint32_t blk_lsp_has(const blk_lsp *lsp, uint32_t method) {
    BK_ASSERT(lsp != NULL);
    if (method >= BK_LSP_METHODS_COUNT || lsp->client.life != BK_LSP_READY) return 0;
    if (bk_lsp_method_get(method)->from == BK_LSP_FROM_SERVER) return 0;
    return bk_lsp_offers_has(&lsp->client.offers, method) ? 1 : 0;
}

uint32_t blk_lsp_encoding(const blk_lsp *lsp) {
    BK_ASSERT(lsp != NULL);
    BK_ASSERT(lsp->client.offers.encoding <= BLK_ENCODING_UTF32);
    return lsp->client.offers.encoding;
}

static void lsp_params(blk_lsp *lsp, blk_piece params) {
    static const uint8_t nothing[] = {'{', '}'};
    const bool is_empty = params.text_bytes == 0;
    BK_ASSERT(is_empty || params.text != NULL);
    bk_lsp_write_raw(&lsp->client.write, is_empty ? nothing : params.text,
        is_empty ? sizeof(nothing) : params.text_bytes);
    BK_ASSERT(lsp->client.write.is_open);
}

blk_result blk_lsp_ask(
    blk_lsp *lsp, uint32_t method, blk_piece params, uint64_t tag, uint32_t *request) {
    BK_ASSERT(request != NULL);
    if (!bk_lsp_is_text(params)) return BLK_INVALID;
    const blk_result may = bk_lsp_may_send(lsp, method);
    if (may != BLK_OK) return may;
    const bk_result opened = bk_lsp_client_ask(&lsp->client, method);
    if (opened != BK_OK) return bk_lsp_result(opened);
    lsp_params(lsp, params);
    const bk_lsp_request what = {.tag = tag, .method = method};
    return bk_lsp_result(bk_lsp_client_asked(&lsp->client, &what, request));
}

blk_result blk_lsp_tell(blk_lsp *lsp, uint32_t method, blk_piece params) {
    if (!bk_lsp_is_text(params)) return BLK_INVALID;
    const blk_result may = bk_lsp_may_send(lsp, method);
    if (may != BLK_OK) return may;
    const bk_result opened = bk_lsp_client_tell(&lsp->client, method);
    if (opened != BK_OK) return bk_lsp_result(opened);
    lsp_params(lsp, params);
    return bk_lsp_result(bk_lsp_client_told(&lsp->client));
}

blk_result blk_lsp_ask_named(
    blk_lsp *lsp, blk_piece name, blk_piece params, uint64_t tag, uint32_t *request) {
    BK_ASSERT(request != NULL);
    if (!bk_lsp_is_text(params)) return BLK_INVALID;
    const blk_result may = bk_lsp_may_send_named(lsp, name);
    if (may != BLK_OK) return may;
    const bk_result opened = bk_lsp_client_ask_named(&lsp->client, name);
    if (opened != BK_OK) return bk_lsp_result(opened);
    lsp_params(lsp, params);
    const bk_lsp_request what = {.tag = tag, .method = BLK_LSP_NONE};
    return bk_lsp_result(bk_lsp_client_asked(&lsp->client, &what, request));
}

blk_result blk_lsp_tell_named(blk_lsp *lsp, blk_piece name, blk_piece params) {
    if (!bk_lsp_is_text(params)) return BLK_INVALID;
    const blk_result may = bk_lsp_may_send_named(lsp, name);
    if (may != BLK_OK) return may;
    bk_lsp_client_tell_named(&lsp->client, name);
    lsp_params(lsp, params);
    return bk_lsp_result(bk_lsp_client_told(&lsp->client));
}

blk_result blk_lsp_cancel(blk_lsp *lsp, uint32_t request) {
    BK_ASSERT(lsp != NULL);
    const bk_result cancelled = bk_lsp_client_cancel(&lsp->client, request);
    if (cancelled == BK_OK) bk_lsp_sync_let_go(&lsp->sync, &lsp->client, request);
    return bk_lsp_result(cancelled);
}

blk_result blk_lsp_reply(blk_lsp *lsp, uint32_t request, int32_t code, blk_piece result) {
    BK_ASSERT(lsp != NULL);
    if (!bk_lsp_is_text(result)) return BLK_INVALID;
    return bk_lsp_result(bk_lsp_client_reply(&lsp->client, request, code, result));
}

blk_result blk_lsp_value_get(const blk_lsp *lsp, uint32_t value, blk_lsp_value *what) {
    BK_ASSERT(lsp != NULL);
    BK_ASSERT(what != NULL);
    const bk_json *json = &lsp->client.json;
    const blk_result known = bk_app_lsp_value_fits(what);
    if (known != BLK_OK) return known;
    if (value >= json->nodes_count) return BLK_INVALID;
    const bk_json_node *node = &json->nodes[value];
    const bool is_group = node->kind == BK_JSON_ARRAY || node->kind == BK_JSON_OBJECT;
    blk_lsp_value own = {.kind = (uint32_t)node->kind, .first = BLK_LSP_NONE, .next = node->next};
    if (is_group) {
        own.count = node->count;
        if (node->count > 0) own.first = value + 1U;
    } else {
        own.text = (blk_piece){.text = &json->text[node->start], .text_bytes = node->count};
    }
    bk_app_lsp_value_write(what, &own);
    return BLK_OK;
}

blk_result blk_lsp_value_json(
    const blk_lsp *lsp, uint32_t value, uint8_t *json, uint32_t json_max, uint32_t *json_bytes) {
    BK_ASSERT(lsp != NULL);
    BK_ASSERT(json_bytes != NULL);
    if (value >= lsp->client.json.nodes_count) return BLK_INVALID;
    if (json == NULL && json_max > 0) return BLK_INVALID;
    bk_lsp_write write = bk_lsp_write_plain(json, json_max);
    bk_lsp_write_value(&write, &lsp->client.json, value);
    // No value takes more than when it came.
    BK_ASSERT(write.wanted <= UINT32_MAX);
    *json_bytes = (uint32_t)write.wanted;
    return write.is_full ? BLK_LIMIT_REACHED : BLK_OK;
}

uint32_t blk_lsp_value_of(const blk_lsp *lsp, uint32_t value, const char *key) {
    BK_ASSERT(lsp != NULL);
    BK_ASSERT(key != NULL);
    const bk_json *json = &lsp->client.json;
    return value < json->nodes_count ? bk_json_member(json, value, key) : BLK_LSP_NONE;
}

blk_result blk_lsp_value_integer(const blk_lsp *lsp, uint32_t value, int64_t *number) {
    BK_ASSERT(lsp != NULL);
    BK_ASSERT(number != NULL);
    const bk_json *json = &lsp->client.json;
    if (value >= json->nodes_count || !bk_json_integer(json, value, number)) return BLK_INVALID;
    return BLK_OK;
}
