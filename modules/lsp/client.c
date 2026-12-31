#define BLK_UNSTABLE
#include "lsp/client.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/answers.h"
#include "lsp/capabilities.h"
#include "lsp/frame.h"
#include "lsp/glance.h"
#include "lsp/json.h"
#include "lsp/method.h"
#include "lsp/offers.h"
#include "lsp/write.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NUMBER_MAX ((uint32_t)INT32_MAX) // What a server has to accept.

bk_lsp_client bk_lsp_client_create(bk_arena *arena, const bk_lsp_limits *limits) {
    BK_ASSERT(limits->requests > 0);
    BK_ASSERT(limits->values > 0);
    const uint64_t requests = limits->requests;
    bk_lsp_client self = {
        .requests_max = limits->requests, .gives_named = limits->gives_named, .life = BK_LSP_IDLE};
    self.requests = bk_arena_take(
        arena, (requests + 1U) * sizeof(bk_lsp_request), alignof(bk_lsp_request));
    self.asked = bk_arena_take(arena, requests * sizeof(bk_lsp_asked), alignof(bk_lsp_asked));
    self.offers = bk_lsp_offers_create(arena, limits->registrations);
    self.json.nodes = bk_arena_take(
        arena, limits->values * (uint64_t)sizeof(bk_json_node), alignof(bk_json_node));
    self.json.nodes_max = limits->values;
    uint8_t *body = bk_arena_take(arena, limits->message_bytes, 1);
    uint8_t *out = bk_arena_take(arena, limits->out_bytes, 1);
    if (bk_arena_is_measuring(arena)) return self;
    self.frame = bk_lsp_frame_create(body, limits->message_bytes);
    self.write = bk_lsp_write_create(out, limits->out_bytes);
    bk_memory_zero(self.requests, (requests + 1U) * sizeof(bk_lsp_request));
    bk_memory_zero(self.asked, requests * sizeof(bk_lsp_asked));
    return self;
}

// Writing ----------------------------------------------------------------------------------------

static void client_open(bk_lsp_client *self) {
    BK_ASSERT(!self->write.is_open);
    bk_lsp_write_begin(&self->write);
    bk_lsp_write_mark(&self->write, '{');
    bk_lsp_write_key(&self->write, "jsonrpc");
    bk_lsp_write_name(&self->write, "2.0");
    BK_ASSERT(self->write.is_open);
}

static bk_result client_close(bk_lsp_client *self) {
    BK_ASSERT(self->write.is_open);
    bk_lsp_write_mark(&self->write, '}');
    const bool fits = bk_lsp_write_end(&self->write);
    BK_ASSERT(!self->write.is_open);
    return fits ? BK_OK : BK_LIMIT_REACHED;
}

static uint32_t client_number(bk_lsp_client *self) {
    BK_ASSERT(self->number_last < NUMBER_MAX);
    self->number_last += 1;
    BK_ASSERT(self->number_last > 0);
    return self->number_last;
}

// The place of a request, or one after the last. With zero, the first place that is free.
static uint32_t client_find(const bk_lsp_client *self, uint32_t number) {
    BK_ASSERT(self->requests != NULL);
    BK_ASSERT(number <= NUMBER_MAX);
    uint32_t at = 0;
    while (at <= self->requests_max && self->requests[at].number != number) at += 1;
    return at;
}

static uint32_t client_find_asked(const bk_lsp_client *self, uint32_t number) {
    BK_ASSERT(self->asked != NULL);
    BK_ASSERT(number <= NUMBER_MAX);
    uint32_t at = 0;
    while (at < self->requests_max && self->asked[at].number != number) at += 1;
    return at;
}

// The last place is only for `shutdown`.
static bool client_has_room(const bk_lsp_client *self, uint32_t method) {
    const uint32_t places = method == BLK_LSP_SHUTDOWN ? self->requests_max + 1U
                                                       : self->requests_max;
    BK_ASSERT(self->number_last <= NUMBER_MAX);
    BK_ASSERT(places > 0);
    return client_find(self, 0) < places && self->number_last < NUMBER_MAX;
}

static void client_method(bk_lsp_client *self, uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    BK_ASSERT(self->write.is_open);
    bk_lsp_write_key(&self->write, "method");
    bk_lsp_write_name(&self->write, bk_lsp_method_get(method)->name);
}

static void client_named(bk_lsp_client *self, blk_piece name) {
    BK_ASSERT(name.text_bytes > 0);
    BK_ASSERT(self->write.is_open);
    bk_lsp_write_key(&self->write, "method");
    bk_lsp_write_text(&self->write, name.text, name.text_bytes);
}

// The number is taken only once the message fits, so this is the next one.
static void client_ask_params(bk_lsp_client *self) {
    BK_ASSERT(self->number_last < NUMBER_MAX);
    bk_lsp_write_key(&self->write, "id");
    bk_lsp_write_integer(&self->write, (int64_t)self->number_last + 1);
    bk_lsp_write_key(&self->write, "params");
    BK_ASSERT(self->write.is_open);
}

bk_result bk_lsp_client_ask_named(bk_lsp_client *self, blk_piece name) {
    BK_ASSERT(!self->write.is_open);
    if (!client_has_room(self, BLK_LSP_NONE)) return BK_LIMIT_REACHED;
    client_open(self);
    client_named(self, name);
    client_ask_params(self);
    BK_ASSERT(self->write.is_open);
    return BK_OK;
}

void bk_lsp_client_tell_named(bk_lsp_client *self, blk_piece name) {
    BK_ASSERT(!self->write.is_open);
    client_open(self);
    client_named(self, name);
    bk_lsp_write_key(&self->write, "params");
    BK_ASSERT(self->write.is_open);
}

bk_result bk_lsp_client_ask(bk_lsp_client *self, uint32_t method) {
    const bk_lsp_method *what = bk_lsp_method_get(method);
    BK_ASSERT(!self->write.is_open);
    if (!what->is_request || what->from == BK_LSP_FROM_SERVER) return BK_INVALID;
    if (!client_has_room(self, method)) return BK_LIMIT_REACHED;
    client_open(self);
    client_method(self, method);
    client_ask_params(self);
    BK_ASSERT(self->write.is_open);
    return BK_OK;
}

bk_result bk_lsp_client_asked(
    bk_lsp_client *self, const bk_lsp_request *request, uint32_t *number) {
    BK_ASSERT(number != NULL);
    const bk_result closed = client_close(self);
    if (closed != BK_OK) return closed;
    const uint32_t at = client_find(self, 0);
    BK_ASSERT(at < self->requests_max || request->method == BLK_LSP_SHUTDOWN);
    BK_ASSERT(at <= self->requests_max);
    *number = client_number(self);
    self->requests[at] = *request;
    self->requests[at].number = *number;
    return BK_OK;
}

bk_result bk_lsp_client_tell(bk_lsp_client *self, uint32_t method) {
    const bk_lsp_method *what = bk_lsp_method_get(method);
    BK_ASSERT(!self->write.is_open);
    if (what->is_request || what->from == BK_LSP_FROM_SERVER) return BK_INVALID;
    client_open(self);
    client_method(self, method);
    bk_lsp_write_key(&self->write, "params");
    BK_ASSERT(self->write.is_open);
    return BK_OK;
}

bk_result bk_lsp_client_told(bk_lsp_client *self) {
    BK_ASSERT(self->write.is_open);
    // Without room not even its head may be there.
    BK_ASSERT(self->write.is_full || self->write.at > self->write.head);
    return client_close(self);
}

// One without parameters.
static bk_result client_tell_alone(bk_lsp_client *self, uint32_t method) {
    BK_ASSERT(!bk_lsp_method_get(method)->is_request);
    client_open(self);
    client_method(self, method);
    BK_ASSERT(self->write.is_open);
    return client_close(self);
}

// The end of an answer to the server, after its `id`.
static bk_result client_reply_end(bk_lsp_client *self, int32_t error, blk_piece result) {
    static const uint8_t nothing[] = {'n', 'u', 'l', 'l'};
    bk_lsp_write *write = &self->write;
    BK_ASSERT(write->is_open);
    BK_ASSERT(result.text != NULL || result.text_bytes == 0);
    if (error == 0) {
        const bool is_empty = result.text_bytes == 0;
        bk_lsp_write_key(write, "result");
        bk_lsp_write_raw(write, is_empty ? nothing : result.text,
            is_empty ? sizeof(nothing) : result.text_bytes);
        return client_close(self);
    }
    bk_lsp_write_key(write, "error");
    bk_lsp_write_mark(write, '{');
    bk_lsp_write_key(write, "code");
    bk_lsp_write_integer(write, error);
    bk_lsp_write_key(write, "message");
    bk_lsp_write_text(write, result.text, result.text_bytes);
    bk_lsp_write_mark(write, '}');
    return client_close(self);
}

static bk_result client_answer(
    bk_lsp_client *self, const bk_lsp_asked *asked, int32_t error, blk_piece result) {
    BK_ASSERT(asked->id_bytes <= BK_LSP_ID_BYTES_MAX);
    BK_ASSERT(asked->is_text || asked->id_bytes > 0);
    client_open(self);
    bk_lsp_write_key(&self->write, "id");
    if (asked->is_text) {
        bk_lsp_write_text(&self->write, asked->id, asked->id_bytes);
    } else {
        bk_lsp_write_raw(&self->write, asked->id, asked->id_bytes);
    }
    return client_reply_end(self, error, result);
}

bk_result bk_lsp_client_reply(
    bk_lsp_client *self, uint32_t number, int32_t error, blk_piece result) {
    BK_ASSERT(!self->write.is_open);
    if (number == 0 || number > NUMBER_MAX) return BK_NOTHING_TO_DO;
    const uint32_t at = client_find_asked(self, number);
    if (at == self->requests_max) return BK_NOTHING_TO_DO;
    const bk_result done = client_answer(self, &self->asked[at], error, result);
    if (done == BK_OK) self->asked[at].number = 0;
    BK_ASSERT(done == BK_OK || done == BK_LIMIT_REACHED);
    return done;
}

bool bk_lsp_client_waits(const bk_lsp_client *self, uint32_t number) {
    if (number == 0 || number > NUMBER_MAX) return false;
    return client_find(self, number) <= self->requests_max;
}

bk_result bk_lsp_client_cancel(bk_lsp_client *self, uint32_t number) {
    if (number == 0 || number > NUMBER_MAX) return BK_NOTHING_TO_DO;
    const uint32_t at = client_find(self, number);
    if (at > self->requests_max) return BK_NOTHING_TO_DO;
    const uint32_t method = self->requests[at].method;
    // Without their answers the life of the server does not go on.
    if (method == BLK_LSP_INITIALIZE || method == BLK_LSP_SHUTDOWN) return BK_INVALID;
    self->requests[at].number = 0;
    if (self->life > BK_LSP_STOPPING) return BK_OK;
    // If it does not fit the server works for nothing, and its answer is not looked at.
    const bk_result opened = bk_lsp_client_tell(self, BLK_LSP_CANCEL_REQUEST);
    BK_ASSERT(opened == BK_OK);
    bk_lsp_write_mark(&self->write, '{');
    bk_lsp_write_key(&self->write, "id");
    bk_lsp_write_integer(&self->write, number);
    bk_lsp_write_mark(&self->write, '}');
    const bk_result told = bk_lsp_client_told(self);
    BK_ASSERT(told == BK_OK || told == BK_LIMIT_REACHED);
    BK_ASSERT(!self->write.is_open);
    return BK_OK;
}

// Life -------------------------------------------------------------------------------------------

static void start_text(bk_lsp_write *write, const char *key, blk_piece text) {
    BK_ASSERT(text.text != NULL || text.text_bytes == 0);
    BK_ASSERT(write->is_open);
    if (text.text_bytes == 0) return;
    bk_lsp_write_key(write, key);
    bk_lsp_write_text(write, text.text, text.text_bytes);
}

static void start_folder(bk_lsp_write *write, const blk_lsp_start *start) {
    static const uint8_t nothing[] = {'n', 'u', 'l', 'l'};
    BK_ASSERT(write->is_open);
    bk_lsp_write_key(write, "rootUri");
    if (start->folder.text_bytes == 0) {
        bk_lsp_write_raw(write, nothing, sizeof(nothing));
        bk_lsp_write_key(write, "workspaceFolders");
        bk_lsp_write_raw(write, nothing, sizeof(nothing));
        return;
    }
    BK_ASSERT(start->folder.text != NULL);
    bk_lsp_write_text(write, start->folder.text, start->folder.text_bytes);
    bk_lsp_write_key(write, "workspaceFolders");
    bk_lsp_write_mark(write, '[');
    bk_lsp_write_mark(write, '{');
    start_text(write, "uri", start->folder);
    bk_lsp_write_key(write, "name");
    bk_lsp_write_text(write, start->folder_name.text, start->folder_name.text_bytes);
    bk_lsp_write_mark(write, '}');
    bk_lsp_write_mark(write, ']');
}

bk_result bk_lsp_client_start(bk_lsp_client *self, const blk_lsp_start *start) {
    static const uint8_t nothing[] = {'n', 'u', 'l', 'l'};
    bk_lsp_write *write = &self->write;
    BK_ASSERT(start != NULL);
    if (self->life != BK_LSP_IDLE) return BK_INVALID;
    const bk_result opened = bk_lsp_client_ask(self, BLK_LSP_INITIALIZE);
    BK_ASSERT(opened == BK_OK);
    bk_lsp_write_mark(write, '{');
    bk_lsp_write_key(write, "processId");
    if (start->process == 0) {
        bk_lsp_write_raw(write, nothing, sizeof(nothing));
    } else {
        bk_lsp_write_integer(write, start->process);
    }
    if (start->name.text_bytes > 0) {
        bk_lsp_write_key(write, "clientInfo");
        bk_lsp_write_mark(write, '{');
        start_text(write, "name", start->name);
        start_text(write, "version", start->version);
        bk_lsp_write_mark(write, '}');
    }
    start_text(write, "locale", start->locale);
    start_folder(write, start);
    bk_lsp_write_key(write, "capabilities");
    bk_lsp_capabilities_write(
        write, start->experimental_json, start->flags == BLK_LSP_ASKS_PROBLEMS);
    if (start->options_json.text_bytes > 0) {
        bk_lsp_write_key(write, "initializationOptions");
        bk_lsp_write_raw(write, start->options_json.text, start->options_json.text_bytes);
    }
    bk_lsp_write_mark(write, '}');
    uint32_t number = 0;
    const bk_lsp_request request = {.method = BLK_LSP_INITIALIZE};
    const bk_result asked = bk_lsp_client_asked(self, &request, &number);
    if (asked == BK_OK) self->life = BK_LSP_STARTING;
    BK_ASSERT(asked == BK_OK || self->life == BK_LSP_IDLE);
    return asked;
}

bk_result bk_lsp_client_stop(bk_lsp_client *self) {
    BK_ASSERT(!self->write.is_open);
    if (self->life != BK_LSP_READY) return BK_NOTHING_TO_DO;
    if (!client_has_room(self, BLK_LSP_SHUTDOWN)) return BK_LIMIT_REACHED;
    client_open(self);
    client_method(self, BLK_LSP_SHUTDOWN);
    bk_lsp_write_key(&self->write, "id");
    bk_lsp_write_integer(&self->write, (int64_t)self->number_last + 1);
    uint32_t number = 0;
    const bk_lsp_request request = {.method = BLK_LSP_SHUTDOWN};
    const bk_result asked = bk_lsp_client_asked(self, &request, &number);
    if (asked == BK_OK) self->life = BK_LSP_STOPPING;
    BK_ASSERT(asked == BK_OK || self->life == BK_LSP_READY);
    return asked;
}

void bk_lsp_client_lose(bk_lsp_client *self) {
    BK_ASSERT(!self->write.is_open);
    BK_ASSERT(self->life <= BK_LSP_LOST);
    // It ends because it was asked to, and the next events say so, or the app knows it already.
    if (self->life == BK_LSP_ENDING || self->life == BK_LSP_STOPPED) return;
    self->life = BK_LSP_LOST;
}

// Reading ----------------------------------------------------------------------------------------

static void client_event_clear(blk_lsp_event *event, uint32_t kind) {
    BK_ASSERT(kind <= BLK_LSP_LOST);
    *event = (blk_lsp_event){.kind = kind, .method = BLK_LSP_NONE, .value = BLK_LSP_NONE};
    BK_ASSERT(event->request == 0);
}

// The number of an answer. Some servers write it as a text, though it was not one.
static bool client_id(const bk_json *json, uint32_t id, int64_t *number) {
    BK_ASSERT(json != NULL);
    BK_ASSERT(number != NULL);
    if (!bk_json_is(json, id, BK_JSON_STRING)) return bk_json_integer(json, id, number);
    const bk_json_node *text = &json->nodes[id];
    bk_json_node node = {.start = 0};
    bk_json inside = {.text = &json->text[text->start],
        .nodes = &node,
        .text_bytes = text->count,
        .nodes_max = 1};
    return bk_json_read(&inside) == BK_JSON_OK && bk_json_integer(&inside, 0, number);
}

// The request that waits for `number`, or false. It does not wait any more.
static bool client_take(bk_lsp_client *self, int64_t number, bk_lsp_request *request) {
    BK_ASSERT(request != NULL);
    if (number <= 0 || number > self->number_last) return false;
    const uint32_t at = client_find(self, (uint32_t)number);
    if (at > self->requests_max) return false;
    *request = self->requests[at];
    self->requests[at].number = 0;
    BK_ASSERT(request->number == number);
    return true;
}

static void client_event(blk_lsp_event *event, uint32_t kind, const bk_lsp_request *request) {
    BK_ASSERT(request->number > 0);
    BK_ASSERT(request->method < BK_LSP_METHODS_COUNT || request->method == BLK_LSP_NONE);
    client_event_clear(event, kind);
    event->method = request->method;
    event->request = request->number;
    event->tag = request->tag;
    event->document = request->document;
    event->version = request->version;
}

// The server is not there: each request that waits has failed, one in each call. The last event
// says how it ended.
static void client_ended(bk_lsp_client *self, blk_lsp_event *event) {
    BK_ASSERT(self->life == BK_LSP_LOST || self->life == BK_LSP_ENDING);
    // No request comes any more, so the places that were looked at stay empty.
    while (self->ended <= self->requests_max) {
        bk_lsp_request *request = &self->requests[self->ended];
        self->ended += 1;
        if (request->number == 0) continue;
        client_event(event, BLK_LSP_FAILED, request);
        event->code = BLK_LSP_CODE_LOST;
        event->is_own_code = 1;
        request->number = 0;
        return;
    }
    client_event_clear(event, self->life == BK_LSP_LOST ? BLK_LSP_LOST : BLK_LSP_STOPPED);
    // Once, so an app that reads until there is nothing else ends.
    self->life = BK_LSP_STOPPED;
    BK_ASSERT(event->request == 0);
}

static void client_failed(const bk_json *json, uint32_t error, blk_lsp_event *event) {
    int64_t code = 0;
    BK_ASSERT(error != BK_JSON_NONE);
    event->kind = BLK_LSP_FAILED;
    event->value = error;
    const bool is_code = bk_json_integer(json, bk_json_member(json, error, "code"), &code) &&
                         code >= INT32_MIN && code <= INT32_MAX && code != 0;
    event->code = is_code ? (int32_t)code : BLK_LSP_CODE_INTERNAL;
    event->is_own_code = is_code ? 0 : 1;
    event->message = bk_lsp_text_of(json, bk_json_member(json, error, "message"));
    BK_ASSERT(event->code != 0);
}

static void client_started(bk_lsp_client *self, blk_lsp_event *event) {
    BK_ASSERT(event->method == BLK_LSP_INITIALIZE);
    if (event->kind == BLK_LSP_FAILED) {
        self->life = BK_LSP_LOST;
        return;
    }
    const uint32_t capabilities = bk_json_member(&self->json, event->value, "capabilities");
    bool is_good = bk_json_is(&self->json, capabilities, BK_JSON_OBJECT) &&
                   bk_lsp_offers_start(&self->offers, &self->json, capabilities);
    if (is_good) {
        const bk_result opened = bk_lsp_client_tell(self, BLK_LSP_INITIALIZED);
        BK_ASSERT(opened == BK_OK);
        bk_lsp_write_mark(&self->write, '{');
        bk_lsp_write_mark(&self->write, '}');
        is_good = bk_lsp_client_told(self) == BK_OK;
    }
    self->life = is_good ? BK_LSP_READY : BK_LSP_LOST;
    event->kind = is_good ? BLK_LSP_READY : BLK_LSP_FAILED;
    event->code = is_good ? 0 : BLK_LSP_CODE_INTERNAL;
    event->is_own_code = is_good ? 0 : 1;
}

// `shutdown` has its answer. The server ends even if it says that something went wrong.
static void client_shut(bk_lsp_client *self, blk_lsp_event *event) {
    BK_ASSERT(self->life == BK_LSP_STOPPING);
    self->life = client_tell_alone(self, BLK_LSP_EXIT) == BK_OK ? BK_LSP_ENDING : BK_LSP_LOST;
    client_ended(self, event);
    BK_ASSERT(event->kind != BLK_LSP_MORE);
}

// An answer. False if nobody waits for it.
static bool client_answered(bk_lsp_client *self, uint32_t id, blk_lsp_event *event) {
    int64_t number = 0;
    bk_lsp_request request = {.number = 0};
    BK_ASSERT(event != NULL);
    if (!client_id(&self->json, id, &number)) return false;
    if (!client_take(self, number, &request)) return false;
    self->answered = request.number;
    client_event(event, BLK_LSP_ANSWERED, &request);
    event->value = bk_json_member(&self->json, 0, "result");
    const uint32_t error = bk_json_member(&self->json, 0, "error");
    const bool is_error = error != BK_JSON_NONE && !bk_json_is(&self->json, error, BK_JSON_NULL);
    if (is_error) client_failed(&self->json, error, event);
    if (request.method == BLK_LSP_INITIALIZE) client_started(self, event);
    if (request.method == BLK_LSP_SHUTDOWN) client_shut(self, event);
    BK_ASSERT(event->kind != BLK_LSP_MORE);
    return true;
}

// What the client answers by itself: the app only has to know that it happened.
static bool method_is_answered(uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    BK_ASSERT(bk_lsp_method_get(method)->is_request);
    switch (method) {
    case BLK_LSP_CLIENT_REGISTER_CAPABILITY:
    case BLK_LSP_CLIENT_UNREGISTER_CAPABILITY:
    case BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CREATE:
    case BLK_LSP_WORKSPACE_CODE_LENS_REFRESH:
    case BLK_LSP_WORKSPACE_DIAGNOSTIC_REFRESH:
    case BLK_LSP_WORKSPACE_FOLDING_RANGE_REFRESH:
    case BLK_LSP_WORKSPACE_INLAY_HINT_REFRESH:
    case BLK_LSP_WORKSPACE_INLINE_VALUE_REFRESH:
    case BLK_LSP_WORKSPACE_SEMANTIC_TOKENS_REFRESH:
    case BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT_REFRESH:
        return true;
    default:
        return false;
    }
}

static blk_piece client_words(const char *words) {
    uint64_t bytes = 0;
    BK_ASSERT(words != NULL);
    while (words[bytes] != '\0') bytes += 1;
    BK_ASSERT(bytes > 0);
    return (blk_piece){.text = (const uint8_t *)words, .text_bytes = bytes};
}

// The number of a request of the server. False if it cannot be kept.
static bool asked_read(const bk_json *json, uint32_t id, bk_lsp_asked *asked) {
    const bool is_text = bk_json_is(json, id, BK_JSON_STRING);
    BK_ASSERT(asked != NULL);
    if (!is_text && !bk_json_is(json, id, BK_JSON_NUMBER)) return false;
    const bk_json_node *node = &json->nodes[id];
    if (node->count > BK_LSP_ID_BYTES_MAX) return false;
    *asked = (bk_lsp_asked){.id_bytes = node->count, .is_text = is_text};
    bk_memory_copy(asked->id, &json->text[node->start], node->count);
    BK_ASSERT(asked->is_text || asked->id_bytes > 0);
    return true;
}

// A request of the server. False if the app has nothing to know.
static bool client_was_asked(
    bk_lsp_client *self, uint32_t id, uint32_t method, blk_lsp_event *event) {
    const uint32_t params = event->value;
    bk_lsp_asked asked = {.number = 0};
    if (!asked_read(&self->json, id, &asked)) return false;
    bk_result done = BK_OK;
    const bool is_known = method < BK_LSP_METHODS_COUNT && bk_lsp_method_get(method)->is_request &&
                          bk_lsp_method_get(method)->from != BK_LSP_FROM_CLIENT;
    const bool is_named = method == BK_LSP_METHODS_COUNT && self->gives_named;
    const uint32_t at = client_find_asked(self, 0);
    BK_ASSERT(at <= self->requests_max);
    if (!is_known && !is_named) {
        done = client_answer(
            self, &asked, BLK_LSP_CODE_NO_METHOD, client_words("this client does not have it"));
    } else if (is_known && method_is_answered(method)) {
        bool is_good = true;
        if (method == BLK_LSP_CLIENT_REGISTER_CAPABILITY) {
            is_good = bk_lsp_offers_add(&self->offers, &self->json, params);
        } else if (method == BLK_LSP_CLIENT_UNREGISTER_CAPABILITY) {
            is_good = bk_lsp_offers_remove(&self->offers, &self->json, params);
        }
        const blk_piece words = is_good ? (blk_piece){.text = NULL} : client_words("not possible");
        done = client_answer(self, &asked, is_good ? 0 : BLK_LSP_CODE_FAILED, words);
        event->kind = BLK_LSP_TOLD;
        event->code = is_good ? 0 : BLK_LSP_CODE_FAILED;
        event->is_own_code = is_good ? 0 : 1;
    } else if (at == self->requests_max || self->number_last == NUMBER_MAX) {
        done = client_answer(self, &asked, BLK_LSP_CODE_FAILED, client_words("too many requests"));
    } else {
        asked.number = client_number(self);
        self->asked[at] = asked;
        event->kind = BLK_LSP_ASKED;
        event->request = asked.number;
    }
    // A server that asks and does not read what it is told for that long is not working.
    if (done != BK_OK) self->life = BK_LSP_LOST;
    BK_ASSERT(event->kind != BLK_LSP_ASKED || event->request > 0);
    return event->kind != BLK_LSP_MORE;
}

// `$/cancelRequest` of the server. False if it does not wait.
static bool client_uncalled(bk_lsp_client *self, blk_lsp_event *event) {
    bk_lsp_asked asked = {.number = 0};
    const uint32_t id = bk_json_member(&self->json, event->value, "id");
    BK_ASSERT(event->method == BLK_LSP_CANCEL_REQUEST);
    if (!asked_read(&self->json, id, &asked)) return false;
    for (uint32_t at = 0; at < self->requests_max; at += 1) {
        bk_lsp_asked *one = &self->asked[at];
        if (one->number == 0 || one->is_text != asked.is_text) continue;
        if (one->id_bytes != asked.id_bytes) continue;
        if (asked.id_bytes > 0 && !bk_memory_is_equal(one->id, asked.id, asked.id_bytes)) continue;
        event->request = one->number;
        const bk_result done = bk_lsp_client_reply(
            self, one->number, BLK_LSP_CODE_CANCELLED, client_words("cancelled"));
        if (done != BK_OK) self->life = BK_LSP_LOST;
        BK_ASSERT(event->request > 0);
        return true;
    }
    return false;
}

// One message. False if the app has nothing to know.
static bool client_message(bk_lsp_client *self, blk_lsp_event *event) {
    const bk_json *json = &self->json;
    BK_ASSERT(json->nodes_count > 0);
    const uint32_t name = bk_json_member(json, 0, "method");
    const uint32_t id = bk_json_member(json, 0, "id");
    if (!bk_json_is(json, name, BK_JSON_STRING)) {
        client_event_clear(event, BLK_LSP_SKIPPED);
        // One that somebody cancelled is not for the app. What has no number is.
        int64_t number = 0;
        return client_answered(self, id, event) || !client_id(json, id, &number);
    }
    const blk_piece text = bk_lsp_text_of(json, name);
    const uint32_t method = bk_lsp_method_find(text.text, (uint32_t)text.text_bytes);
    client_event_clear(event, BLK_LSP_MORE);
    event->method = method == BK_LSP_METHODS_COUNT ? BLK_LSP_NONE : method;
    event->message = text;
    event->value = bk_json_member(json, 0, "params");
    if (id != BK_JSON_NONE) return client_was_asked(self, id, method, event);
    event->kind = BLK_LSP_TOLD;
    BK_ASSERT(event->request == 0);
    if (method == BLK_LSP_CANCEL_REQUEST) return client_uncalled(self, event);
    // Servers may send others that start so, and nobody has to understand them. The app that wants
    // what is not of the protocol does.
    const bool is_optional = text.text_bytes > 1 && text.text[0] == '$' && text.text[1] == '/';
    return method != BK_LSP_METHODS_COUNT || !is_optional || self->gives_named;
}

// One that does not fit, or that nobody can read. What waits for it fails, on the side that it is.
static void client_unread(
    bk_lsp_client *self, const bk_lsp_glance *glance, int32_t code, blk_lsp_event *event) {
    BK_ASSERT(code == BLK_LSP_CODE_TOO_LONG || code == BLK_LSP_CODE_BROKEN);
    client_event_clear(event, BLK_LSP_SKIPPED);
    if (glance->id_bytes == 0) return;
    BK_ASSERT(glance->id_bytes <= BK_LSP_ID_BYTES_MAX);
    // The number is JSON, or the message was not.
    bk_json_node node = {.start = 0};
    uint8_t id[BK_LSP_ID_BYTES_MAX];
    bk_memory_copy(id, glance->id, glance->id_bytes);
    bk_json json = {.text = id, .nodes = &node, .text_bytes = glance->id_bytes, .nodes_max = 1};
    if (bk_json_read(&json) != BK_JSON_OK) return;
    if (glance->has_method) {
        bk_lsp_asked asked = {.number = 0};
        if (!asked_read(&json, 0, &asked)) return;
        const blk_piece words = client_words(
            code == BLK_LSP_CODE_TOO_LONG ? "it is too long" : "it is not JSON in UTF-8");
        const bk_result done = client_answer(self, &asked, BLK_LSP_CODE_FAILED, words);
        if (done != BK_OK) self->life = BK_LSP_LOST;
        return;
    }
    int64_t number = 0;
    bk_lsp_request request = {.number = 0};
    if (!client_id(&json, 0, &number) || !client_take(self, number, &request)) return;
    client_event(event, BLK_LSP_FAILED, &request);
    event->code = code;
    event->is_own_code = 1;
    BK_ASSERT(event->request > 0);
    if (request.method == BLK_LSP_INITIALIZE) self->life = BK_LSP_LOST;
    if (request.method == BLK_LSP_SHUTDOWN) client_shut(self, event);
}

// The message that is in the frame. False if the app has nothing to know.
static bool client_whole(bk_lsp_client *self, blk_lsp_event *event) {
    bk_json *json = &self->json;
    BK_ASSERT(!self->write.is_open);
    json->text = self->frame.body;
    json->text_bytes = self->frame.body_bytes;
    const bk_json_result read = bk_json_read(json);
    if (read == BK_JSON_OK) return client_message(self, event);
    json->nodes_count = 0;
    // Its text is still as it came.
    bk_lsp_glance glance = {.depth = 0};
    bk_lsp_glance_read(&glance, json->text, json->text_bytes);
    // Each value takes a byte, so a short message never has too many.
    BK_ASSERT(read == BK_JSON_WRONG || json->text_bytes > json->nodes_max);
    client_unread(
        self, &glance, read == BK_JSON_LARGE ? BLK_LSP_CODE_TOO_LONG : BLK_LSP_CODE_BROKEN, event);
    return true;
}

void bk_lsp_client_read(bk_lsp_client *self, const uint8_t *bytes, uint32_t bytes_count,
    uint32_t *taken, blk_lsp_event *event) {
    BK_ASSERT(bytes != NULL || bytes_count == 0);
    *taken = 0;
    self->json.nodes_count = 0;
    self->answered = 0;
    if (self->life == BK_LSP_STOPPED) {
        // Its last words are for nobody, and they may not even be messages.
        *taken = bytes_count;
        client_event_clear(event, BLK_LSP_MORE);
        return;
    }
    // Each turn reads a message, or is the last one.
    while (self->life != BK_LSP_LOST && self->life != BK_LSP_ENDING) {
        uint32_t part = 0;
        const bk_lsp_framed framed = bk_lsp_frame_read(
            &self->frame, bytes_count == 0 ? NULL : &bytes[*taken], bytes_count - *taken, &part);
        *taken += part;
        BK_ASSERT(*taken <= bytes_count);
        if (framed == BK_LSP_FRAMED_MORE) {
            client_event_clear(event, BLK_LSP_MORE);
            return;
        }
        if (framed == BK_LSP_FRAMED_BROKEN) {
            self->life = BK_LSP_LOST;
            break;
        }
        if (framed == BK_LSP_FRAMED_SKIPPED) {
            client_unread(self, &self->frame.glance, BLK_LSP_CODE_TOO_LONG, event);
            return;
        }
        if (client_whole(self, event)) return;
        self->json.nodes_count = 0;
    }
    client_ended(self, event);
}
