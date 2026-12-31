// A language server that is made up: it keeps the text that it is told, and says late, out of order
// or never what it is asked. And the part of the app that speaks with it.
#include "simulator/server.h"

#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/json.h"
#include "lsp/server.h"
#include "simulator/simulator.h"
#include "test.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MESSAGES_MAX 1000U
#define BODY_BYTES 4096U
#define ADDRESS_BYTES 64U
#define REQUESTS_MAX SIM_SERVER_REQUESTS

// What the server knows ---------------------------------------------------------------------------

static sim_server_text *server_text_of(sim_server *self, uint32_t number) {
    for (uint32_t index = 0; index < SIM_SERVER_TEXTS; index += 1) {
        sim_server_text *text = &self->texts[index];
        if (text->is_open && text->number == number) return text;
    }
    return NULL;
}

/// The number at the end of the address of the last message.
static uint32_t server_address(const sim_server *self) {
    const uint32_t node = server_at(&self->wire, "params.textDocument.uri");
    if (node == BK_JSON_NONE) return 0;
    const bk_json_node *address = &self->wire.json.nodes[node];
    char copy[ADDRESS_BYTES] = {0};
    TEST_CHECK(address->count < sizeof(copy));
    (void)memcpy(copy, &self->wire.json.text[address->start], address->count);
    const char *mark = strrchr(copy, '-');
    TEST_CHECK(mark != NULL);
    return (uint32_t)strtoul(mark + 1, NULL, 10);
}

static void server_text_open(sim_server *self) {
    const uint32_t node = server_at(&self->wire, "params.textDocument.text");
    const bk_json_node *said = &self->wire.json.nodes[node];
    TEST_CHECK(server_text_of(self, server_address(self)) == NULL);
    for (uint32_t index = 0; index < SIM_SERVER_TEXTS; index += 1) {
        sim_server_text *text = &self->texts[index];
        if (text->is_open) continue;
        TEST_CHECK(said->count <= sizeof(text->text));
        (void)memcpy(text->text, &self->wire.json.text[said->start], said->count);
        text->text_bytes = said->count;
        text->number = server_address(self);
        text->is_open = true;
        return;
    }
    TEST_CHECK(false);
}

static bool server_is_asked(const sim_server *self, uint32_t request) {
    for (uint32_t index = 0; index < REQUESTS_MAX; index += 1) {
        if (request != 0 && self->asked[index].request == request) return true;
    }
    return false;
}

/// Nothing changes in a text while it waits for an answer.
static void server_held_check(const sim *self) {
    const uint32_t number = server_address(self->server);
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        const sim_document *of = &self->documents[index];
        if (of->document == NULL || of->number != number) continue;
        TEST_CHECK(!server_is_asked(self->server, of->server_held));
    }
}

static void server_text_change(sim_server *self, uint32_t encoding) {
    sim_server_text *text = server_text_of(self, server_address(self));
    TEST_CHECK(text != NULL);
    const uint32_t list = server_at(&self->wire, "params.contentChanges");
    const uint32_t count = self->wire.json.nodes[list].count;
    uint32_t change = bk_json_first(&self->wire.json, list);
    for (uint32_t index = 0; index < count; index += 1) {
        server_edit(
            &self->wire, change, encoding, text->text, &text->text_bytes, sizeof(text->text));
        change = self->wire.json.nodes[change].next;
    }
}

/// It was told that a file was saved, and reads it.
static void server_text_read(const sim *self, sim_server *own) {
    const uint32_t number = server_address(own);
    sim_server_text *text = server_text_of(own, number);
    TEST_CHECK(text != NULL && own->reads_file);
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        const sim_document *of = &self->documents[index];
        if (of->document == NULL || of->number != number) continue;
        TEST_CHECK(of->model.text_bytes <= sizeof(text->text));
        (void)memcpy(text->text, of->model.text, of->model.text_bytes);
        text->text_bytes = (uint32_t)of->model.text_bytes;
    }
}

// What the server says ----------------------------------------------------------------------------

static void server_read(sim *self);
static void server_start_again(sim *self);
static void server_let_go(sim *self);

/// A few edits in some lines, which may be out of the text. The last one may go up to the end as a
/// server in JavaScript says it, or be one that nobody can do (`isOdd`): then a client does none.
static void server_edits_write(sim *self, char *body, size_t body_max) {
    static const char *const odd[] = {
        "{'isOdd':1,'range':null,'newText':'x'}",
        "{'isOdd':1,'range':{'start':{'line':0,'character':0},'end':{'line':-1,'character':0}},"
        "'newText':'x'}",
        "{'isOdd':1,'range':{'start':{'line':0,'character':0},'end':{'line':0,'character':0}},"
        "'snippet':{'kind':'snippet','value':'$1'}}",
    };
    const uint32_t odd_count = sizeof(odd) / sizeof(odd[0]);
    static const char *const texts[] = {"", "x", "foo\\n", "  ", "a\\r\\nb"};
    const uint32_t count = sim_choose(self, 4);
    uint32_t line = 0;
    test_text_add(body, body_max, "[");
    for (uint32_t index = 0; index < count; index += 1) {
        char edit[256];
        line += sim_choose(self, 4) + (index > 0 ? 1U : 0U);
        const uint32_t start = sim_choose(self, 6);
        (void)snprintf(edit, sizeof(edit),
            "%s{'range':{'start':{'line':%u,'character':%u},'end':{'line':%u,'character':%u}},"
            "'newText':'%s'}",
            index > 0 ? "," : "", line, start, line, start + sim_choose(self, 5),
            texts[sim_choose(self, 5)]);
        test_text_add(body, body_max, edit);
    }
    const uint32_t kind = sim_choose(self, 24);
    if (kind <= odd_count && count > 0) test_text_add(body, body_max, ",");
    if (kind < odd_count) test_text_add(body, body_max, odd[kind]);
    if (kind == odd_count) {
        char edit[256];
        (void)snprintf(edit, sizeof(edit),
            "{'range':{'start':{'line':%u,'character':0},"
            "'end':{'line':9007199254740991,'character':0}},'newText':'x'}",
            line + 1U);
        test_text_add(body, body_max, edit);
    }
    test_text_add(body, body_max, "]");
}

/// The edits of a rename, without a version, of one of the texts that the server had: also of one
/// that is not where it was asked.
static void server_rename_write(
    sim *self, const sim_server_request *asked, char *body, size_t body_max) {
    char start[ADDRESS_BYTES];
    (void)snprintf(start, sizeof(start),
        "{'changes':{'file:///a/b-%u':", asked->numbers[sim_choose(self, SIM_SERVER_TEXTS)]);
    test_text_add(body, body_max, start);
    server_edits_write(self, body, body_max);
    test_text_add(body, body_max, "}}");
}

static void server_result_write(
    sim *self, const sim_server_request *asked, char *body, size_t body_max) {
    switch (asked->method) {
    case BLK_LSP_TEXT_DOCUMENT_RENAME:
        server_rename_write(self, asked, body, body_max);
        break;
    case BLK_LSP_TEXT_DOCUMENT_COMPLETION:
        test_text_add(body, body_max,
            sim_choose(self, 2) == 0
                ? "[{'label':'foo'},{'label':'one','insertText':'one($1)','insertTextFormat':2},"
                  "{'label':'x'},{'label':'forEach'}]"
                : "{'isIncomplete':true,'items':[{'label':'foobar'},{'label':'a'}]}");
        break;
    case BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP:
        test_text_add(body, body_max,
            "{'signatures':[{'label':'f(a, b)'},{'label':'f(a)'}],'activeSignature':1}");
        break;
    case BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE:
        test_text_add(
            body, body_max, "[{'startLine':0,'endLine':2},{'startLine':3,'endLine':9000}]");
        break;
    case BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT:
        test_text_add(body, body_max,
            "[{'range':{'start':{'line':0,'character':0},'end':{'line':0,'character':3}}}]");
        break;
    case BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL:
        test_text_add(body, body_max, "{'data':[0,0,3,1,0,1,2,2,0,0,0,3,1,2,0]}");
        break;
    case BLK_LSP_SHUTDOWN:
        test_text_add(body, body_max, "null");
        break;
    default:
        server_edits_write(self, body, body_max);
        break;
    }
}

/// An answer that nobody can read, but for its number.
static void server_broken_say(sim *self, uint32_t id) {
    static const char *const results[] = {"nul}", "'\xFF'}", "[1,2", "{'a':}}"};
    char body[ADDRESS_BYTES];
    const uint32_t kind = sim_choose(self, 4);
    (void)snprintf(body, sizeof(body), "{'jsonrpc':'2.0','id':%u,'result':%s", id, results[kind]);
    server_say(&self->server->wire, body);
    sim_say(self, "the server answers %u, broken %u", id, kind);
}

static void server_answer_event(sim *self, const sim_event *event) {
    if (event->who != self->server->age) return; // It was of a server that is gone.
    char body[BODY_BYTES];
    const sim_server_request *asked = &self->server->requests[event->request % REQUESTS_MAX];
    if (asked->id != event->request) return;
    if (asked->method != BLK_LSP_INITIALIZE && sim_choose(self, 8) == 6) {
        const bool is_last = asked->method == BLK_LSP_SHUTDOWN;
        server_broken_say(self, asked->id);
        server_read(self);
        // It asked to stop, and any answer ends that.
        TEST_CHECK(self->has_ended || !is_last || self->server->age != event->who);
        return;
    }
    (void)snprintf(body, sizeof(body), "{'jsonrpc':'2.0','id':%u,", asked->id);
    if (asked->method == BLK_LSP_INITIALIZE) {
        self->server->reads_file = sim_choose(self, 4) == 3;
        test_text_add(body, sizeof(body), "'result':{'capabilities':{'textDocumentSync':");
        test_text_add(body, sizeof(body),
            self->server->reads_file ? "{'openClose':true,'change':0,'save':true},"
                                     : "{'openClose':true,'change':2},");
        test_text_add(body, sizeof(body),
            "'completionProvider':{},'signatureHelpProvider':{},'foldingRangeProvider':true,"
            "'documentFormattingProvider':true,'documentRangeFormattingProvider':true,"
            "'documentOnTypeFormattingProvider':{'firstTriggerCharacter':';'},"
            "'renameProvider':true,'documentHighlightProvider':true,'semanticTokensProvider':{'"
            "full':true,'legend':{}}}"
            "}");
    } else if (sim_choose(self, 8) == 7) {
        test_text_add(body, sizeof(body), "'error':{'code':-32801,'message':'no'}");
    } else {
        test_text_add(body, sizeof(body), "'result':");
        server_result_write(self, asked, body, sizeof(body));
    }
    test_text_add(body, sizeof(body), "}");
    server_say(&self->server->wire, body);
    sim_say(self, "the server answers %u", asked->id);
    const bool is_last = asked->method == BLK_LSP_SHUTDOWN;
    server_read(self);
    TEST_CHECK(self->has_ended || !is_last || self->server->age != event->who);
}

static void server_request_keep(sim_server *own, uint32_t id, uint32_t method) {
    sim_server_request *request = &own->requests[id % REQUESTS_MAX];
    *request = (sim_server_request){.id = id, .method = method};
    for (uint32_t index = 0; index < SIM_SERVER_TEXTS; index += 1) {
        const sim_server_text *text = &own->texts[index];
        if (!text->is_open) continue;
        request->numbers[index] = text->number;
        request->hashes[index] = sim_hash(text->text, text->text_bytes);
    }
}

/// What the client sent, for the server.
static void server_message(sim *self) {
    static const struct {
        const char *name;
        uint32_t method;
    } methods[] = {{"initialize", BLK_LSP_INITIALIZE}, {"shutdown", BLK_LSP_SHUTDOWN},
        {"textDocument/completion", BLK_LSP_TEXT_DOCUMENT_COMPLETION},
        {"textDocument/signatureHelp", BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP},
        {"textDocument/foldingRange", BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE},
        {"textDocument/documentHighlight", BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT},
        {"textDocument/semanticTokens/full", BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL},
        {"textDocument/rename", BLK_LSP_TEXT_DOCUMENT_RENAME},
        {"textDocument/formatting", BLK_LSP_TEXT_DOCUMENT_FORMATTING},
        {"textDocument/rangeFormatting", BLK_LSP_TEXT_DOCUMENT_RANGE_FORMATTING},
        {"textDocument/onTypeFormatting", BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING}};
    sim_server *own = self->server;
    const bk_json *json = &own->wire.json;
    const uint32_t name = server_at(&own->wire, "method");
    if (name == BK_JSON_NONE) return; // An answer of the app.
    if (bk_json_is_text(json, name, "textDocument/didOpen")) server_text_open(own);
    if (bk_json_is_text(json, name, "textDocument/didChange")) {
        server_held_check(self);
        server_text_change(own, blk_lsp_encoding(own->wire.lsp));
    }
    if (bk_json_is_text(json, name, "textDocument/didSave")) server_text_read(self, own);
    if (bk_json_is_text(json, name, "textDocument/didClose")) {
        sim_server_text *text = server_text_of(own, server_address(own));
        TEST_CHECK(text != NULL);
        text->is_open = false;
    }
    if (server_at(&own->wire, "id") == BK_JSON_NONE) return;
    for (uint32_t index = 0; index < sizeof(methods) / sizeof(methods[0]); index += 1) {
        if (!bk_json_is_text(json, name, methods[index].name)) continue;
        const uint32_t id = (uint32_t)server_number(&own->wire, "id");
        server_request_keep(own, id, methods[index].method);
        sim_later(self, server_answer_event, own->age, id);
    }
}

/// All that waits to be sent gets there.
static void server_take(sim *self) {
    for (uint32_t turn = 0; turn < MESSAGES_MAX; turn += 1) {
        if (!server_next(&self->server->wire)) return;
        server_message(self);
    }
    TEST_CHECK(false);
}

// What the app does with it -----------------------------------------------------------------------

static void server_read(sim *self) {
    sim_server *own = self->server;
    for (uint32_t turn = 0; turn < MESSAGES_MAX; turn += 1) {
        const blk_lsp_event event = server_event(&own->wire);
        if (event.kind == BLK_LSP_MORE) break;
        sim_say(
            self, "  lsp event %u of request %u, old %u", event.kind, event.request, event.is_old);
        TEST_CHECK(event.kind != BLK_LSP_LOST);
        TEST_CHECK(event.kind != BLK_LSP_SKIPPED || own->has_cancelled);
        if (event.kind == BLK_LSP_STOPPED) {
            server_start_again(self);
            return;
        }
        sim_answer_take(self, &event);
        if (self->has_ended) return;
    }
    TEST_CHECK(own->wire.stream_bytes == 0);
    server_take(self);
    server_let_go(self);
}

static void server_start_it(sim *self) {
    sim_server *own = self->server;
    server_open(&own->wire, 1U << 16U, REQUESTS_MAX);
    own->wire.part_max = own->part_max;
    own->age = sim_number(self);
    own->is_stopping = false;
    own->reads_file = false;
    for (uint32_t index = 0; index < SIM_SERVER_TEXTS; index += 1) {
        own->texts[index].is_open = false;
    }
    for (uint32_t index = 0; index < REQUESTS_MAX; index += 1) {
        own->requests[index] = (sim_server_request){.id = 0};
        own->asked[index] = (sim_server_asked){.request = 0};
    }
    const blk_lsp_start start = {.size = sizeof(start)};
    TEST_CHECK(blk_lsp_start_server(own->wire.lsp, &start) == BLK_OK);
    server_take(self);
}

/// Its process ended, and the app makes another client.
static void server_start_again(sim *self) {
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        sim_document *each = &self->documents[index];
        if (each->document == NULL || each->server == 0) continue;
        blk_lsp_document_close(self->server->wire.lsp, each->server);
        each->server = 0;
        each->server_held = 0;
    }
    server_close(&self->server->wire);
    server_start_it(self);
}

struct sim_server *sim_server_open(sim *self) {
    static sim_server made;
    static const uint32_t parts[] = {0, 1, 7, 100};
    self->server = &made;
    made.part_max = parts[sim_choose(self, 4)];
    server_start_it(self);
    return &made;
}

void sim_server_close(sim *self) {
    server_close(&self->server->wire);
}

void sim_server_document_open(sim *self, sim_document *of) {
    char address[ADDRESS_BYTES];
    TEST_CHECK(of->server == 0);
    (void)snprintf(address, sizeof(address), "file:///a/b-%u", of->number);
    TEST_CHECK(blk_lsp_document_open(self->server->wire.lsp, of->document, sim_piece(address),
                   sim_piece("c"), &of->server) == BLK_OK);
    sim_say(self, "  document %u is open in the server", of->number);
    of->is_untold = false;
    server_take(self);
}

void sim_server_document_close(sim *self, sim_document *of) {
    if (of->server == 0) return;
    blk_lsp_document_close(self->server->wire.lsp, of->server);
    of->server = 0;
    of->server_held = 0;
    server_take(self);
}

/// The text that the server has is the one of the document, if it wants to know what changes.
static void server_told_check(sim *self, const sim_document *of) {
    const sim_server_text *text = server_text_of(self->server, of->number);
    // It is not ready yet, or nobody tells it anything more.
    if (text == NULL || self->server->is_stopping || self->server->reads_file) return;
    TEST_CHECK(text->text_bytes == of->model.text_bytes);
    TEST_CHECK(memcmp(text->text, of->model.text, text->text_bytes) == 0);
}

/// The texts that waited for an answer that came, or that nobody wants, are there.
static void server_let_go(sim *self) {
    for (uint32_t index = 0; index < SIM_DOCUMENTS_MAX; index += 1) {
        sim_document *of = &self->documents[index];
        if (of->document == NULL || of->server_held == 0) continue;
        if (server_is_asked(self->server, of->server_held)) continue;
        of->server_held = 0;
        if (!of->is_untold) server_told_check(self, of);
    }
}

/// What changes in a document waits for one of the answers, if any is still to come.
static void server_hold(sim *self, sim_document *of) {
    const uint32_t first = sim_choose(self, REQUESTS_MAX);
    uint32_t request = 0;
    for (uint32_t index = 0; index < REQUESTS_MAX && request == 0; index += 1) {
        request = self->server->asked[(first + index) % REQUESTS_MAX].request;
    }
    const blk_result done = blk_lsp_document_hold(self->server->wire.lsp, of->server, request);
    sim_say(self, "  blk_lsp_document_hold until %u -> %s", request, blk_result_name(done));
    TEST_CHECK(done == (request == 0 ? BLK_NOTHING_TO_DO : BLK_OK));
    if (done == BLK_OK) of->server_held = request;
}

void sim_server_tell(sim *self, sim_document *of) {
    if (of->server == 0 || !of->is_untold) return;
    const blk_result done = blk_lsp_document_changed(self->server->wire.lsp, of->server);
    sim_say(self, "  blk_lsp_document_changed -> %s", blk_result_name(done));
    TEST_CHECK(done == BLK_OK || done == BLK_LIMIT_REACHED || done == BLK_UNSUPPORTED);
    server_take(self);
    of->is_untold = done != BLK_OK;
    if (done == BLK_OK && of->server_held == 0) server_told_check(self, of);
}

/// It ends by itself, and what waits for it fails.
static void server_lose(sim *self) {
    blk_lsp_lose(self->server->wire.lsp);
    blk_lsp_event event = {.size = sizeof(event)};
    uint64_t taken = 0;
    for (uint32_t turn = 0; turn < MESSAGES_MAX && event.kind != BLK_LSP_LOST; turn += 1) {
        TEST_CHECK(blk_lsp_read(self->server->wire.lsp, NULL, 0, &taken, &event) == BLK_OK);
        TEST_CHECK(event.kind != BLK_LSP_MORE);
        sim_answer_take(self, &event);
        if (self->has_ended) return;
    }
    // It is said once, and what its process still writes is for nobody.
    TEST_CHECK(event.kind == BLK_LSP_LOST);
    for (uint32_t turn = 0; turn < 2U; turn += 1) {
        static const uint8_t late[] = "Content-Length: 2\r\n\r\n{}";
        TEST_CHECK(blk_lsp_read(self->server->wire.lsp, late, turn * (sizeof(late) - 1U), &taken,
                       &event) == BLK_OK);
        TEST_CHECK(event.kind == BLK_LSP_MORE && taken == turn * (sizeof(late) - 1U));
    }
    server_start_again(self);
}

/// It asks the app to change a file.
static void server_apply(sim *self, const sim_document *of) {
    char body[BODY_BYTES] = "";
    (void)snprintf(body, sizeof(body),
        "{'jsonrpc':'2.0','id':%u,'method':'workspace/applyEdit','params':{'edit':{'changes':{"
        "'file:///a/b-%u':",
        sim_number(self), of->number);
    server_edits_write(self, body, sizeof(body));
    test_text_add(body, sizeof(body), "}}}}");
    server_say(&self->server->wire, body);
    server_read(self);
}

/// The app wrote the file, and then it does not want an answer any more.
static void server_saved(sim *self, sim_document *of) {
    blk_lsp *lsp = self->server->wire.lsp;
    char address[ADDRESS_BYTES];
    (void)snprintf(address, sizeof(address), "file:///a/b-%u", of->number);
    TEST_CHECK(blk_lsp_document_find(lsp, sim_piece(address)) == of->server);
    if (of->server != 0) {
        of->server_held = 0; // The file does not wait.
        const blk_result done = blk_lsp_document_saved(lsp, of->server);
        sim_say(self, "  blk_lsp_document_saved -> %s", blk_result_name(done));
        TEST_CHECK(done == BLK_OK || done == BLK_LIMIT_REACHED || done == BLK_UNSUPPORTED);
        server_take(self);
        if (done == BLK_OK && !of->is_untold) server_told_check(self, of);
    }
    sim_server_asked *asked = &self->server->asked[sim_choose(self, SIM_SERVER_REQUESTS)];
    if (asked->request == 0) return;
    sim_say(self, "  request %u is not wanted", asked->request);
    TEST_CHECK(blk_lsp_cancel(lsp, asked->request) == BLK_OK);
    TEST_CHECK(blk_lsp_cancel(lsp, asked->request) == BLK_NOTHING_TO_DO);
    asked->request = 0;
    self->server->has_cancelled = true;
    server_take(self);
    server_let_go(self);
}

void sim_do_server(sim *self) {
    const uint32_t kind = sim_choose(self, 6);
    sim_document *of = sim_any_document(self);
    if (kind == 0) {
        if (of->server == 0) {
            sim_server_document_open(self, of);
        } else {
            server_hold(self, of);
        }
    } else if (kind == 1) {
        sim_server_document_close(self, of);
    } else if (kind == 2) {
        server_lose(self);
        if (self->has_ended) return;
        sim_server_document_open(self, of);
    } else if (kind == 3) {
        const blk_result done = blk_lsp_stop_server(self->server->wire.lsp);
        sim_say(self, "  blk_lsp_stop_server -> %s", blk_result_name(done));
        TEST_CHECK(done == BLK_OK || done == BLK_NOTHING_TO_DO || done == BLK_LIMIT_REACHED);
        if (done == BLK_OK) self->server->is_stopping = true;
        server_take(self);
    } else if (kind == 4) {
        server_apply(self, of);
    } else {
        server_saved(self, of);
    }
    sim_done(self, "the server");
}
