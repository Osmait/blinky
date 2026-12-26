// The module as an app uses it, against a server that says what each test wants.
#define BLK_UNSTABLE
#include "blinky_lsp.h"

#include "blinky.h"
#include "lsp/json.h"
#include "lsp/server.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static server world;

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static bool piece_is(blk_piece one, const char *text) {
    return one.text_bytes == strlen(text) && memcmp(one.text, text, strlen(text)) == 0;
}

static void say_answer(uint32_t request, const char *rest) {
    char body[1024];
    const int32_t bytes = snprintf(
        body, sizeof(body), "{'jsonrpc':'2.0','id':%u,%s}", request, rest);
    TEST_CHECK(bytes > 0 && (size_t)bytes < sizeof(body));
    server_say(&world, body);
}

static uint32_t ask(uint32_t method, uint64_t tag) {
    uint32_t request = 0;
    TEST_CHECK(blk_lsp_ask(world.lsp, method, piece("{\"a\":1}"), tag, &request) == BLK_OK);
    TEST_CHECK(request > 0);
    return request;
}

static void a_whole_life(void) {
    server_open(&world, 0, 0);
    blk_lsp *lsp = world.lsp;
    uint32_t request = 0;
    const blk_piece none = {.text = NULL};
    TEST_CHECK(blk_lsp_ask(lsp, BLK_LSP_TEXT_DOCUMENT_HOVER, none, 0, &request) == BLK_BUSY);
    TEST_CHECK(blk_lsp_stop_server(lsp) == BLK_NOTHING_TO_DO);
    const blk_lsp_start start = {.size = sizeof(start),
        .process = 4321,
        .name = piece("an \"app\""),
        .version = piece("1.2"),
        .folder = piece("file:///home/a/b"),
        .folder_name = piece("b"),
        .options_json = piece("{\"x\":[1,2]}"),
        .locale = piece("es"),
        .experimental_json = piece("{\"serverStatusNotification\":true}")};
    TEST_CHECK(blk_lsp_start_server(lsp, &start) == BLK_OK);
    TEST_CHECK(blk_lsp_start_server(lsp, &start) == BLK_INVALID);
    server_expect(&world, "initialize");
    TEST_CHECK(server_number(&world, "params.processId") == 4321);
    TEST_CHECK(
        bk_json_is_text(&world.json, server_at(&world, "params.clientInfo.name"), "an \"app\""));
    TEST_CHECK(
        bk_json_is_text(&world.json, server_at(&world, "params.rootUri"), "file:///home/a/b"));
    TEST_CHECK(server_at(&world, "params.initializationOptions.x") != BK_JSON_NONE);
    TEST_CHECK(server_at(&world, "params.capabilities.textDocument.hover") != BK_JSON_NONE);
    TEST_CHECK(server_at(&world, "params.capabilities.experimental.serverStatusNotification") !=
               BK_JSON_NONE);

    say_answer((uint32_t)server_number(&world, "id"),
        "'result':{'capabilities':{'hoverProvider':true,'positionEncoding':'utf-8'},"
        "'serverInfo':{'name':'sim'}}");
    blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_READY && event.method == BLK_LSP_INITIALIZE);
    const uint32_t info = blk_lsp_value_of(lsp, event.value, "serverInfo");
    blk_lsp_value name = {.size = sizeof(name)};
    TEST_CHECK(blk_lsp_value_get(lsp, blk_lsp_value_of(lsp, info, "name"), &name) == BLK_OK);
    TEST_CHECK(name.kind == BLK_LSP_KIND_TEXT && piece_is(name.text, "sim"));
    server_expect(&world, "initialized");
    TEST_CHECK(blk_lsp_encoding(lsp) == BLK_ENCODING_UTF8);
    TEST_CHECK(blk_lsp_has(lsp, BLK_LSP_TEXT_DOCUMENT_HOVER) == 1);
    TEST_CHECK(blk_lsp_has(lsp, BLK_LSP_TEXT_DOCUMENT_RENAME) == 0);

    TEST_CHECK(blk_lsp_stop_server(lsp) == BLK_OK);
    server_expect(&world, "shutdown");
    TEST_CHECK(server_at(&world, "params") == BK_JSON_NONE);
    TEST_CHECK(blk_lsp_ask(lsp, BLK_LSP_TEXT_DOCUMENT_HOVER, none, 0, &request) == BLK_BUSY);
    say_answer((uint32_t)server_number(&world, "id"), "'result':null");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_STOPPED);
    server_expect(&world, "exit");
    TEST_CHECK(!server_next(&world));
    server_close(&world);
}

static void answers(void) {
    server_open(&world, 0, 3);
    server_start(&world, "{'hoverProvider':{},'renameProvider':false}");
    blk_lsp *lsp = world.lsp;
    const blk_piece none = {.text = NULL};
    uint32_t request = 0;
    TEST_CHECK(
        blk_lsp_ask(lsp, BLK_LSP_TEXT_DOCUMENT_RENAME, none, 0, &request) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_lsp_ask(lsp, BLK_LSP_SHUTDOWN, none, 0, &request) == BLK_INVALID);
    TEST_CHECK(blk_lsp_ask(lsp, BLK_LSP_SET_TRACE, none, 0, &request) == BLK_INVALID);
    TEST_CHECK(blk_lsp_tell(lsp, BLK_LSP_TEXT_DOCUMENT_HOVER, none) == BLK_INVALID);
    TEST_CHECK(blk_lsp_ask(lsp, 95, none, 0, &request) == BLK_INVALID);
    TEST_CHECK(
        blk_lsp_ask(lsp, BLK_LSP_TEXT_DOCUMENT_HOVER, piece("\xFF"), 0, &request) == BLK_INVALID);

    const uint32_t one = ask(BLK_LSP_TEXT_DOCUMENT_HOVER, 11);
    const uint32_t two = ask(BLK_LSP_TEXT_DOCUMENT_HOVER, 12);
    const uint32_t three = ask(BLK_LSP_TEXT_DOCUMENT_HOVER, 13);
    TEST_CHECK(
        blk_lsp_ask(lsp, BLK_LSP_TEXT_DOCUMENT_HOVER, none, 0, &request) == BLK_LIMIT_REACHED);
    server_expect(&world, "textDocument/hover");
    TEST_CHECK(server_number(&world, "id") == one);
    TEST_CHECK(server_number(&world, "params.a") == 1);
    // In any order.
    say_answer(two, "'result':{'contents':'text \\u00f1'}");
    say_answer(one, "'error':{'code':-32801,'message':'it changed'}");
    blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_ANSWERED && event.request == two && event.tag == 12);
    TEST_CHECK(event.method == BLK_LSP_TEXT_DOCUMENT_HOVER);
    blk_lsp_value text = {.size = sizeof(text)};
    const uint32_t contents = blk_lsp_value_of(lsp, event.value, "contents");
    TEST_CHECK(blk_lsp_value_get(lsp, contents, &text) == BLK_OK);
    TEST_CHECK(piece_is(text.text, "text \xC3\xB1"));
    event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_FAILED && event.tag == 11);
    TEST_CHECK(event.code == BLK_LSP_CODE_CONTENT_CHANGED && piece_is(event.message, "it changed"));

    // One that is cancelled says nothing more, and the next message comes instead.
    TEST_CHECK(blk_lsp_cancel(lsp, three) == BLK_OK);
    TEST_CHECK(blk_lsp_cancel(lsp, three) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_lsp_cancel(lsp, 0) == BLK_NOTHING_TO_DO);
    const uint32_t four = ask(BLK_LSP_TEXT_DOCUMENT_HOVER, 14);
    say_answer(three, "'result':null");
    say_answer(four, "'result':null");
    event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_ANSWERED && event.tag == 14);
    server_expect(&world, "textDocument/hover");
    server_expect(&world, "textDocument/hover");
    server_expect(&world, "$/cancelRequest");
    TEST_CHECK(server_number(&world, "params.id") == three);
    server_close(&world);
}

static void the_server_asks(void) {
    server_open(&world, 0, 2);
    server_start(&world, "{}");
    blk_lsp *lsp = world.lsp;
    server_say(&world, "{'id':'a\\nb','method':'workspace/configuration','params':{'items':[]}}");
    blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_ASKED && event.method == BLK_LSP_WORKSPACE_CONFIGURATION);
    TEST_CHECK(blk_lsp_value_of(lsp, event.value, "items") != BLK_LSP_NONE);
    const uint32_t asked = event.request;
    TEST_CHECK(blk_lsp_reply(lsp, asked, 0, piece("[1]")) == BLK_OK);
    TEST_CHECK(blk_lsp_reply(lsp, asked, 0, piece("[1]")) == BLK_NOTHING_TO_DO);
    server_expect(&world, NULL);
    TEST_CHECK(bk_json_is_text(&world.json, server_at(&world, "id"), "a\nb"));
    TEST_CHECK(bk_json_is(&world.json, server_at(&world, "result"), BK_JSON_ARRAY));

    // One that nobody knows, and one that needs nobody.
    server_say(&world, "{'id':5,'method':'a/b'}");
    server_say(&world, "{'id':6,'method':'workspace/codeLens/refresh'}");
    event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_TOLD);
    TEST_CHECK(event.method == BLK_LSP_WORKSPACE_CODE_LENS_REFRESH);
    server_expect(&world, NULL);
    TEST_CHECK(server_number(&world, "id") == 5);
    TEST_CHECK(server_number(&world, "error.code") == BLK_LSP_CODE_NO_METHOD);
    server_expect(&world, NULL);
    TEST_CHECK(server_number(&world, "id") == 6);
    TEST_CHECK(bk_json_is(&world.json, server_at(&world, "result"), BK_JSON_NULL));

    // More than what waits at once, and one that the server does not want any more.
    server_say(&world, "{'id':7,'method':'workspace/workspaceFolders'}");
    server_say(&world, "{'id':8,'method':'window/showMessageRequest'}");
    server_say(&world, "{'id':9,'method':'workspace/applyEdit'}");
    server_say(&world, "{'method':'$/cancelRequest','params':{'id':7}}");
    const uint32_t seven = server_event(&world).request;
    const uint32_t eight = server_event(&world).request;
    event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_TOLD && event.method == BLK_LSP_CANCEL_REQUEST);
    TEST_CHECK(event.request == seven && seven != eight);
    TEST_CHECK(blk_lsp_reply(lsp, seven, 0, piece("[]")) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_lsp_reply(lsp, eight, -32803, piece("no \"way\"")) == BLK_OK);
    server_expect(&world, NULL);
    TEST_CHECK(server_number(&world, "id") == 9);
    TEST_CHECK(server_number(&world, "error.code") == BLK_LSP_CODE_FAILED);
    server_expect(&world, NULL);
    TEST_CHECK(server_number(&world, "id") == 7);
    TEST_CHECK(server_number(&world, "error.code") == BLK_LSP_CODE_CANCELLED);
    server_expect(&world, NULL);
    TEST_CHECK(server_number(&world, "id") == 8);
    TEST_CHECK(bk_json_is_text(&world.json, server_at(&world, "error.message"), "no \"way\""));
    server_close(&world);
}

// The server does not read, so its own answer has no room. It is not lost: once something was sent,
// the app gives it again (#302).
static void an_answer_without_room_waits(void) {
    server_open(&world, 0, 0);
    server_start(&world, "{}");
    blk_lsp *lsp = world.lsp;
    server_say(&world, "{'id':5,'method':'workspace/configuration','params':{'items':[]}}");
    const blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_ASKED);
    static char words[1001];
    (void)memset(words, 'a', sizeof(words) - 1U);
    words[0] = '"';
    words[sizeof(words) - 2U] = '"';
    const uint32_t method = BLK_LSP_WORKSPACE_DID_CHANGE_CONFIGURATION;
    uint32_t told = 0;
    while (blk_lsp_tell(lsp, method, piece("{}")) == BLK_OK) told += 1;
    TEST_CHECK(told > 100U);
    TEST_CHECK(blk_lsp_reply(lsp, event.request, 0, piece(words)) == BLK_LIMIT_REACHED);
    TEST_CHECK(blk_lsp_reply(lsp, event.request, 0, piece(words)) == BLK_LIMIT_REACHED);
    for (uint32_t index = 0; index < told; index += 1) {
        server_expect(&world, "workspace/didChangeConfiguration");
    }
    TEST_CHECK(blk_lsp_reply(lsp, event.request, 0, piece(words)) == BLK_OK);
    server_expect(&world, NULL);
    TEST_CHECK(server_number(&world, "id") == 5);
    TEST_CHECK(blk_lsp_reply(lsp, event.request, 0, piece(words)) == BLK_NOTHING_TO_DO);
    server_close(&world);
}

static void the_server_tells(void) {
    server_open(&world, 0, 0);
    server_start(&world, "{}");
    server_say(&world, "{'method':'$/something/else'}");
    server_say(&world, "{'method':'rust-analyzer/status','params':{'a':[]}}");
    server_say(&world, "{'method':'textDocument/publishDiagnostics','params':{'uri':'file:///a'}}");
    blk_lsp_event event = server_event(&world);
    // The first one is optional. The second one is of that server, and the app may know it.
    TEST_CHECK(event.kind == BLK_LSP_TOLD && event.method == BLK_LSP_NONE);
    TEST_CHECK(piece_is(event.message, "rust-analyzer/status") && event.value != BLK_LSP_NONE);
    event = server_event(&world);
    TEST_CHECK(event.method == BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS);
    TEST_CHECK(piece_is(event.message, "textDocument/publishDiagnostics"));
    // These say nothing.
    server_say(&world, "{'a':");
    server_say(&world, "[]");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_SKIPPED);
    TEST_CHECK(server_event(&world).kind == BLK_LSP_SKIPPED);
    TEST_CHECK(server_event(&world).kind == BLK_LSP_MORE);
    server_close(&world);
}

// What the protocol does not have goes and comes by its name.
static void methods_with_a_name(void) {
    const blk_piece name = piece("textDocument/switchSourceHeader");
    const blk_piece odd = piece("my\"server/\xC3\xB1");
    uint32_t request = 0;
    uint32_t other = 0;
    server_open(&world, 0, 2);
    blk_lsp *lsp = world.lsp;
    TEST_CHECK(blk_lsp_ask_named(lsp, name, piece(""), 1, &request) == BLK_BUSY);
    TEST_CHECK(blk_lsp_tell_named(lsp, name, piece("")) == BLK_BUSY);
    server_start(&world, "{}");
    TEST_CHECK(blk_lsp_ask_named(lsp, name, piece("{\"uri\":\"a\"}"), 7, &request) == BLK_OK);
    server_expect(&world, "textDocument/switchSourceHeader");
    TEST_CHECK(server_number(&world, "id") == 2);
    TEST_CHECK(bk_json_is_text(&world.json, server_at(&world, "params.uri"), "a"));
    TEST_CHECK(blk_lsp_ask_named(lsp, odd, piece(""), 8, &other) == BLK_OK);
    TEST_CHECK(blk_lsp_ask_named(lsp, odd, piece(""), 9, &other) == BLK_LIMIT_REACHED);
    server_expect(&world, "my\"server/\xC3\xB1");
    server_say(&world, "{'id':3,'error':{'code':-32601,'message':'no'}}");
    server_say(&world, "{'id':2,'result':'file:///a.h'}");
    blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_FAILED && event.tag == 8 && event.request == other);
    TEST_CHECK(event.code == BLK_LSP_CODE_NO_METHOD && event.method == BLK_LSP_NONE);
    event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_ANSWERED && event.tag == 7 && event.request == request);
    TEST_CHECK(event.method == BLK_LSP_NONE && event.value != BLK_LSP_NONE);
    TEST_CHECK(blk_lsp_tell_named(lsp, odd, piece("[1]")) == BLK_OK);
    server_expect(&world, "my\"server/\xC3\xB1");
    TEST_CHECK(server_at(&world, "id") == BK_JSON_NONE);
    // These have a number, and the client sends some of them by itself.
    static const char *const wrong[] = {
        "", "\xFF", "textDocument/hover", "textDocument/didOpen", "workspace/configuration"};
    for (uint32_t index = 0; index < sizeof(wrong) / sizeof(wrong[0]); index += 1) {
        const blk_piece one = piece(wrong[index]);
        TEST_CHECK(blk_lsp_ask_named(lsp, one, piece(""), 1, &request) == BLK_INVALID);
        TEST_CHECK(blk_lsp_tell_named(lsp, one, piece("")) == BLK_INVALID);
    }
    TEST_CHECK(blk_lsp_ask_named(lsp, name, piece("\xFF"), 1, &request) == BLK_INVALID);
    TEST_CHECK(blk_lsp_ask_named(lsp, name, piece(""), 1, &request) == BLK_OK);
    TEST_CHECK(blk_lsp_cancel(lsp, request) == BLK_OK);
    server_expect(&world, "textDocument/switchSourceHeader");
    server_expect(&world, "$/cancelRequest");
    server_close(&world);
}

static void the_server_asks_with_a_name(void) {
    static const char question[] = "{'id':'q','method':'workspace/executeClientCommand',"
                                   "'params':{'command':'java.ask'}}";
    // Without the flag the client answers, and the app gets nothing.
    server_open(&world, 0, 0);
    server_start(&world, "{}");
    server_say(&world, question);
    TEST_CHECK(server_event(&world).kind == BLK_LSP_MORE);
    server_expect(&world, NULL);
    TEST_CHECK(server_number(&world, "error.code") == BLK_LSP_CODE_NO_METHOD);
    server_close(&world);
    world.flags = BLK_LSP_GIVES_NAMED;
    server_open(&world, 0, 1);
    server_start(&world, "{}");
    server_say(&world, question);
    blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_ASKED && event.method == BLK_LSP_NONE);
    TEST_CHECK(piece_is(event.message, "workspace/executeClientCommand"));
    TEST_CHECK(blk_lsp_value_of(world.lsp, event.value, "command") != BLK_LSP_NONE);
    // The client still answers the ones that have no room, and the ones that nobody asks an app.
    server_say(&world, question);
    server_say(&world, "{'id':4,'method':'textDocument/hover'}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_MORE);
    server_expect(&world, NULL);
    TEST_CHECK(server_number(&world, "error.code") == BLK_LSP_CODE_FAILED);
    server_expect(&world, NULL);
    TEST_CHECK(server_number(&world, "error.code") == BLK_LSP_CODE_NO_METHOD);
    TEST_CHECK(blk_lsp_reply(world.lsp, event.request, 0, piece("[true]")) == BLK_OK);
    server_expect(&world, NULL);
    TEST_CHECK(bk_json_is_text(&world.json, server_at(&world, "id"), "q"));
    // It may stop waiting, as with any other.
    server_say(&world, question);
    event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_ASKED);
    server_say(&world, "{'method':'$/cancelRequest','params':{'id':'q'}}");
    TEST_CHECK(server_event(&world).request == event.request);
    TEST_CHECK(blk_lsp_reply(world.lsp, event.request, 0, piece("1")) == BLK_NOTHING_TO_DO);
    server_close(&world);
}

// What a server tells with a name of its own always comes, and one that anybody may ignore only
// comes to the app that asks for it.
static void the_server_tells_with_a_name(void) {
    static const struct {
        const char *name;
        bool is_optional;
    } rows[] = {{"experimental/serverStatus", false}, {"$", false}, {"$x/y", false},
        {"a$/b", false}, {"$/typescriptVersion", true}, {"$/", true}};
    for (uint32_t flags = 0; flags <= BLK_LSP_GIVES_NAMED; flags += 1) {
        world.flags = flags;
        server_open(&world, 0, 0);
        server_start(&world, "{}");
        for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
            char body[128];
            (void)snprintf(
                body, sizeof(body), "{'method':'%s','params':{'health':'ok'}}", rows[index].name);
            server_say(&world, body);
            const blk_lsp_event event = server_event(&world);
            if (rows[index].is_optional && flags == 0) {
                TEST_CHECK(event.kind == BLK_LSP_MORE);
                continue;
            }
            TEST_CHECK(event.kind == BLK_LSP_TOLD && event.method == BLK_LSP_NONE);
            TEST_CHECK(piece_is(event.message, rows[index].name));
            TEST_CHECK(blk_lsp_value_of(world.lsp, event.value, "health") != BLK_LSP_NONE);
            TEST_CHECK(event.request == 0);
        }
        server_close(&world);
    }
    world.flags = 0;
}

// Some servers write the number of a request as a text.
static void an_answer_may_have_its_number_as_a_text(void) {
    server_open(&world, 0, 0);
    server_start(&world, "{'hoverProvider':true}");
    uint32_t request = 0;
    const uint32_t method = BLK_LSP_TEXT_DOCUMENT_HOVER;
    TEST_CHECK(blk_lsp_ask(world.lsp, method, piece("{}"), 1, &request) == BLK_OK);
    server_say(&world, "{'id':'2','result':null}");
    const blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_ANSWERED && event.request == request);
    // Of one that is cancelled there is nothing to know, in any of the two ways.
    TEST_CHECK(blk_lsp_ask(world.lsp, method, piece("{}"), 1, &request) == BLK_OK);
    TEST_CHECK(blk_lsp_cancel(world.lsp, request) == BLK_OK);
    server_say(&world, "{'id':'3','result':null}");
    server_say(&world, "{'id':3,'result':null}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_MORE);
    // This one is of nobody.
    server_say(&world, "{'id':'x','result':null}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_SKIPPED);
    server_close(&world);
}

static void registrations(void) {
    server_open(&world, 0, 0);
    server_start(&world, "{}");
    blk_lsp *lsp = world.lsp;
    TEST_CHECK(blk_lsp_has(lsp, BLK_LSP_TEXT_DOCUMENT_FORMATTING) == 0);
    TEST_CHECK(blk_lsp_has(lsp, BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES) == 0);
    server_say(&world, "{'id':1,'method':'client/registerCapability','params':{'registrations':["
                       "{'id':'f','method':'textDocument/formatting'},{'id':'x','method':'x/y'},"
                       "{'id':'w','method':'workspace/didChangeWatchedFiles',"
                       "'registerOptions':{'watchers':[]}}]}}");
    const blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_TOLD && event.code == 0 && event.is_own_code == 0);
    TEST_CHECK(blk_lsp_value_of(lsp, event.value, "registrations") != BLK_LSP_NONE);
    TEST_CHECK(blk_lsp_has(lsp, BLK_LSP_TEXT_DOCUMENT_FORMATTING) == 1);
    TEST_CHECK(blk_lsp_has(lsp, BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES) == 1);
    server_expect(&world, NULL);
    TEST_CHECK(bk_json_is(&world.json, server_at(&world, "result"), BK_JSON_NULL));
    server_say(&world, "{'id':2,'method':'client/unregisterCapability','params':"
                       "{'unregisterations':[{'id':'f','method':'textDocument/formatting'},"
                       "{'id':'x','method':'x/y'}]}}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
    TEST_CHECK(blk_lsp_has(lsp, BLK_LSP_TEXT_DOCUMENT_FORMATTING) == 0);
    server_expect(&world, NULL);
    TEST_CHECK(bk_json_is(&world.json, server_at(&world, "result"), BK_JSON_NULL));
    // More than what fits, which is four: none of them is there, and the server knows it.
    server_say(&world, "{'id':3,'method':'client/registerCapability','params':{'registrations':["
                       "{'id':'1','method':'textDocument/hover'},"
                       "{'id':'2','method':'textDocument/hover'},"
                       "{'id':'3','method':'textDocument/hover'},"
                       "{'id':'4','method':'textDocument/hover'}]}}");
    blk_lsp_event refused = server_event(&world);
    TEST_CHECK(refused.kind == BLK_LSP_TOLD);
    // And so does the app, which would watch files for nobody.
    TEST_CHECK(refused.code == BLK_LSP_CODE_FAILED && refused.is_own_code == 1);
    TEST_CHECK(blk_lsp_has(lsp, BLK_LSP_TEXT_DOCUMENT_HOVER) == 0);
    server_expect(&world, NULL);
    TEST_CHECK(server_number(&world, "error.code") == BLK_LSP_CODE_FAILED);
    // One that is not there is an error, and the others go.
    server_say(&world, "{'id':4,'method':'client/unregisterCapability','params':"
                       "{'unregisterations':[{'id':'f','method':'textDocument/formatting'},"
                       "{'id':'w','method':'workspace/didChangeWatchedFiles'}]}}");
    refused = server_event(&world);
    TEST_CHECK(refused.kind == BLK_LSP_TOLD);
    TEST_CHECK(refused.code == BLK_LSP_CODE_FAILED && refused.is_own_code == 1);
    TEST_CHECK(blk_lsp_has(lsp, BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES) == 0);
    server_close(&world);
}

// `{"id":N,"result":"aaaa…"}` or the same with the number at the end.
static void say_long(uint32_t request, bool is_last, uint32_t letters) {
    static char body[8192];
    TEST_CHECK(letters + 100U < sizeof(body));
    int32_t bytes = 0;
    if (is_last) {
        bytes = snprintf(body, sizeof(body), "{'result':'%0*d','id':%u}", letters, 0, request);
    } else {
        bytes = snprintf(body, sizeof(body), "{'id':%u,'result':'%0*d'}", request, letters, 0);
    }
    TEST_CHECK(bytes > 0);
    server_say(&world, body);
}

static void too_long(void) {
    server_open(&world, 4096, 0);
    server_start(&world, "{'hoverProvider':true}");
    for (uint32_t turn = 0; turn < 4; turn += 1) {
        world.part_max = turn < 2 ? 0 : 7;
        const uint32_t request = ask(BLK_LSP_TEXT_DOCUMENT_HOVER, turn);
        server_expect(&world, "textDocument/hover");
        say_long(request, turn % 2U == 1, 5000);
        const blk_lsp_event event = server_event(&world);
        TEST_CHECK(event.kind == BLK_LSP_FAILED && event.request == request);
        TEST_CHECK(event.code == BLK_LSP_CODE_TOO_LONG && event.tag == turn);
        // The next one is understood.
        const uint32_t next = ask(BLK_LSP_TEXT_DOCUMENT_HOVER, 100);
        server_expect(&world, "textDocument/hover");
        say_long(next, turn % 2U == 1, 3000);
        TEST_CHECK(server_event(&world).kind == BLK_LSP_ANSWERED);
    }
    // It fits, but it has too many values.
    char body[4096] = "{'id':'q','method':'workspace/applyEdit','params':[";
    for (uint32_t value = 0; value < 1200; value += 1) test_text_add(body, sizeof(body), "1,");
    test_text_add(body, sizeof(body), "1]}");
    server_say(&world, body);
    TEST_CHECK(server_event(&world).kind == BLK_LSP_SKIPPED);
    server_expect(&world, NULL);
    TEST_CHECK(bk_json_is_text(&world.json, server_at(&world, "id"), "q"));
    TEST_CHECK(server_number(&world, "error.code") == BLK_LSP_CODE_FAILED);
    server_close(&world);
}

// One that nobody can read ends what waits for it too, on the side that it is.
static void broken(void) {
    static const char *const ends[] = {
        "'result':{'contents':'caf\xE9'}}",       // One byte of Latin-1.
        "'result':['a \\'b\\' \\u00f1','a\nb']}", // A line that ends inside of a text.
        "'result':['\\\\\\'','id':7]}",
        "'result':{'a':NaN}}",
        "'result':{'a':[1,2}",
    };
    server_open(&world, 0, 2);
    server_start(&world, "{'hoverProvider':true}");
    char body[256];
    for (uint32_t index = 0; index < sizeof(ends) / sizeof(ends[0]); index += 1) {
        const uint32_t request = ask(BLK_LSP_TEXT_DOCUMENT_HOVER, index);
        server_expect(&world, "textDocument/hover");
        (void)snprintf(body, sizeof(body), "{'id':%u,%s", request, ends[index]);
        server_say(&world, body);
        const blk_lsp_event event = server_event(&world);
        TEST_CHECK(event.kind == BLK_LSP_FAILED && event.request == request);
        TEST_CHECK(event.code == BLK_LSP_CODE_BROKEN && event.tag == index);
        TEST_CHECK(event.value == BLK_LSP_NONE);

        (void)snprintf(
            body, sizeof(body), "{'id':'q','method':'workspace/applyEdit',%s", ends[index]);
        server_say(&world, body);
        TEST_CHECK(server_event(&world).kind == BLK_LSP_SKIPPED);
        server_expect(&world, NULL);
        TEST_CHECK(bk_json_is_text(&world.json, server_at(&world, "id"), "q"));
        TEST_CHECK(server_number(&world, "error.code") == BLK_LSP_CODE_FAILED);
    }
    // With its number after what is wrong.
    const uint32_t request = ask(BLK_LSP_TEXT_DOCUMENT_HOVER, 9);
    server_expect(&world, "textDocument/hover");
    (void)snprintf(body, sizeof(body), "{'result':'\\'\xFF','id':%u}", request);
    server_say(&world, body);
    TEST_CHECK(server_event(&world).code == BLK_LSP_CODE_BROKEN);
    // Of nobody.
    server_say(&world, "{'method':'window/logMessage','params':'\xFF'}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_SKIPPED && !server_next(&world));
    server_close(&world);
}

// A server may have any number for its errors, also the ones of this client.
static void whose_code(void) {
    static const int32_t codes[] = {
        BLK_LSP_CODE_LOST, BLK_LSP_CODE_TOO_LONG, BLK_LSP_CODE_BROKEN, BLK_LSP_CODE_INTERNAL};
    server_open(&world, 1024, 0);
    server_start(&world, "{'hoverProvider':true}");
    char body[128];
    for (uint32_t index = 0; index < sizeof(codes) / sizeof(codes[0]); index += 1) {
        (void)snprintf(body, sizeof(body), "'error':{'code':%d,'message':'no'}", codes[index]);
        say_answer(ask(BLK_LSP_TEXT_DOCUMENT_HOVER, 1), body);
        const blk_lsp_event event = server_event(&world);
        TEST_CHECK(event.kind == BLK_LSP_FAILED && event.code == codes[index]);
        TEST_CHECK(event.is_own_code == 0 && piece_is(event.message, "no"));
    }
    // The same ones from the client. The last one is an error without a number.
    for (uint32_t index = 0; index < sizeof(codes) / sizeof(codes[0]); index += 1) {
        const uint32_t at = (index + 1U) % 4U;
        const uint32_t request = ask(BLK_LSP_TEXT_DOCUMENT_HOVER, 1);
        if (codes[at] == BLK_LSP_CODE_LOST) blk_lsp_lose(world.lsp);
        if (codes[at] == BLK_LSP_CODE_TOO_LONG) say_long(request, false, 2000);
        if (codes[at] == BLK_LSP_CODE_BROKEN) say_answer(request, "'result':'\xFF'");
        if (codes[at] == BLK_LSP_CODE_INTERNAL) say_answer(request, "'error':{'message':'no'}");
        const blk_lsp_event event = server_event(&world);
        TEST_CHECK(event.kind == BLK_LSP_FAILED && event.code == codes[at]);
        TEST_CHECK(event.is_own_code == 1);
    }
    TEST_CHECK(server_event(&world).is_own_code == 0);
    server_close(&world);
}

static void lost(void) {
    server_open(&world, 0, 0);
    server_start(&world, "{'hoverProvider':true}");
    (void)ask(BLK_LSP_TEXT_DOCUMENT_HOVER, 1);
    (void)ask(BLK_LSP_TEXT_DOCUMENT_HOVER, 2);
    static const char noise[] = "it is starting\nContent-Length: 2\r\n\r\n{}";
    (void)memcpy(world.stream, noise, sizeof(noise) - 1U);
    world.stream_bytes = sizeof(noise) - 1U;
    for (uint32_t tag = 1; tag <= 2; tag += 1) {
        const blk_lsp_event event = server_event(&world);
        TEST_CHECK(event.kind == BLK_LSP_FAILED && event.tag == tag);
        TEST_CHECK(event.code == BLK_LSP_CODE_LOST);
    }
    TEST_CHECK(server_event(&world).kind == BLK_LSP_LOST);
    TEST_CHECK(server_event(&world).kind == BLK_LSP_MORE);
    TEST_CHECK(world.stream_bytes == 0);
    uint32_t request = 0;
    const blk_piece none = {.text = NULL};
    TEST_CHECK(blk_lsp_ask(world.lsp, BLK_LSP_TEXT_DOCUMENT_HOVER, none, 0, &request) == BLK_BUSY);
    server_close(&world);

    // The process ends before it answers to the first message.
    server_open(&world, 0, 0);
    const blk_lsp_start start = {.size = sizeof(start)};
    TEST_CHECK(blk_lsp_start_server(world.lsp, &start) == BLK_OK);
    blk_lsp_lose(world.lsp);
    const blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_FAILED && event.method == BLK_LSP_INITIALIZE);
    TEST_CHECK(server_event(&world).kind == BLK_LSP_LOST);
    server_close(&world);

    // It does not want to start.
    server_open(&world, 0, 0);
    TEST_CHECK(blk_lsp_start_server(world.lsp, &start) == BLK_OK);
    server_expect(&world, "initialize");
    say_answer(1, "'error':{'code':-32602,'message':'no'}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_FAILED);
    TEST_CHECK(server_event(&world).kind == BLK_LSP_LOST);
    server_close(&world);
}

// An app that reads until there is nothing else, as the header says, always ends, and it is told
// once that its server ended.
static void lost_once(void) {
    static const char *const words[] = {"", "Starting the server\n",
        "Content-Length: 42\r\n\r\n{\"id\":1,\"error\":{\"code\":1,\"message\":\"no\"}}",
        "Content-Length: no\r\n\r\n"};
    for (uint32_t kind = 0; kind < 8; kind += 1) {
        server_open(&world, 0, 0);
        const blk_lsp_start start = {.size = sizeof(start)};
        TEST_CHECK(blk_lsp_start_server(world.lsp, &start) == BLK_OK);
        const char *said = words[kind % 4U];
        // The process ends before all that it said is read, or after it.
        if (kind == 0 || kind >= 4) blk_lsp_lose(world.lsp);
        uint32_t lost = 0;
        for (uint32_t time = 0; time < 3; time += 1) {
            uint64_t left = strlen(said);
            const uint8_t *bytes = (const uint8_t *)said;
            blk_lsp_event event = {.size = sizeof(event)};
            uint32_t turns = 0;
            do {
                uint64_t taken = 0;
                TEST_CHECK(blk_lsp_read(world.lsp, bytes, left, &taken, &event) == BLK_OK);
                bytes += taken;
                left -= taken;
                lost += event.kind == BLK_LSP_LOST ? 1U : 0U;
                turns += 1;
                TEST_CHECK(turns < 10);
            } while (event.kind != BLK_LSP_MORE);
            TEST_CHECK(left == 0 && lost == 1);
            blk_lsp_lose(world.lsp);
        }
        TEST_CHECK(blk_lsp_stop_server(world.lsp) == BLK_NOTHING_TO_DO);
        server_close(&world);
    }
}

// Some servers write the number of a request in another way. It has an answer all the same.
static void other_ways_to_write_a_number(void) {
    // What is before and after the number.
    static const char *const ids[][2] = {{"", ""}, {"", ".0"}, {"'", "'"}, {"'", ".0'"}};
    static const char *const nobody[][2] = {
        {"'x", "'"}, {"'", ".5'"}, {"[", "]"}, {"{'id':", "}"}, {"'{", "}'"}, {"'0", "'"}};
    server_open(&world, 4096, 0);
    server_start(&world, "{'hoverProvider':true}");
    static char body[5000];
    // One that comes whole, and one that is too long.
    for (uint32_t row = 0; row < 8; row += 1) {
        uint32_t request = 0;
        const blk_piece params = {.text = NULL};
        TEST_CHECK(
            blk_lsp_ask(world.lsp, BLK_LSP_TEXT_DOCUMENT_HOVER, params, 7, &request) == BLK_OK);
        server_expect(&world, "textDocument/hover");
        for (uint32_t index = 0; index < sizeof(nobody) / sizeof(nobody[0]); index += 1) {
            (void)snprintf(body, sizeof(body), "{'id':%s%u%s,'result':null}", nobody[index][0],
                request, nobody[index][1]);
            server_say(&world, body);
            TEST_CHECK(server_event(&world).kind == BLK_LSP_SKIPPED);
        }
        server_say(&world, "{'id':'','result':null}");
        TEST_CHECK(server_event(&world).kind == BLK_LSP_SKIPPED);
        (void)snprintf(body, sizeof(body), "{'id':%s%u%s,'result':'%0*u'}", ids[row % 4U][0],
            request, ids[row % 4U][1], row < 4U ? 1 : 4500, 0U);
        server_say(&world, body);
        const blk_lsp_event event = server_event(&world);
        TEST_CHECK(event.kind == (row < 4U ? BLK_LSP_ANSWERED : BLK_LSP_FAILED));
        TEST_CHECK(event.request == request && event.tag == 7);
    }
    server_close(&world);
}

// Each request has one event at the end, also when the server is stopped on purpose.
static void stopped(void) {
    for (uint32_t kind = 0; kind < 2; kind += 1) {
        server_open(&world, 0, 0);
        server_start(&world, "{'hoverProvider':true}");
        for (uint32_t tag = 1; tag <= 3; tag += 1) (void)ask(BLK_LSP_TEXT_DOCUMENT_HOVER, tag);
        const uint32_t cancelled = ask(BLK_LSP_TEXT_DOCUMENT_HOVER, 4);
        TEST_CHECK(blk_lsp_cancel(world.lsp, cancelled) == BLK_OK);
        TEST_CHECK(blk_lsp_stop_server(world.lsp) == BLK_OK);
        TEST_CHECK(server_event(&world).kind == BLK_LSP_MORE);
        // One that has its answer in time.
        say_answer(3, "'result':null");
        TEST_CHECK(server_event(&world).kind == BLK_LSP_ANSWERED);
        say_answer(6, "'result':null");
        say_answer(2, "'result':null"); // Too late.
        for (uint32_t tag = 1; tag <= 3; tag += 2) {
            const blk_lsp_event event = server_event(&world);
            TEST_CHECK(event.kind == BLK_LSP_FAILED && event.tag == tag);
            TEST_CHECK(event.code == BLK_LSP_CODE_LOST);
            uint32_t request = 0;
            TEST_CHECK(blk_lsp_ask(world.lsp, BLK_LSP_TEXT_DOCUMENT_HOVER, piece("{}"), 0,
                           &request) == BLK_BUSY);
            // The process may end before all of them were read.
            if (kind == 1) blk_lsp_lose(world.lsp);
        }
        TEST_CHECK(server_event(&world).kind == BLK_LSP_STOPPED);
        TEST_CHECK(server_event(&world).kind == BLK_LSP_MORE);
        bool is_ended = false;
        while (server_next(&world)) {
            is_ended = bk_json_is_text(&world.json, server_at(&world, "method"), "exit");
        }
        TEST_CHECK(is_ended);
        server_close(&world);
    }
}

// What comes once it stopped says nothing new: its process ends, and it may write its last words.
static void stopped_for_good(void) {
    for (uint32_t kind = 0; kind < 3; kind += 1) {
        server_open(&world, 0, 0);
        server_start(&world, "{}");
        TEST_CHECK(blk_lsp_stop_server(world.lsp) == BLK_OK);
        say_answer(2, "'result':null");
        TEST_CHECK(server_event(&world).kind == BLK_LSP_STOPPED);
        if (kind == 1) server_say(&world, "{'method':'window/logMessage','params':{}}");
        if (kind == 2) {
            static const char words[] = "Goodbye\r\n\r\n";
            (void)memcpy(world.stream, words, sizeof(words) - 1U);
            world.stream_bytes = sizeof(words) - 1U;
        }
        TEST_CHECK(server_event(&world).kind == BLK_LSP_MORE);
        TEST_CHECK(world.stream_bytes == 0);
        for (uint32_t turn = 0; turn < 3; turn += 1) {
            blk_lsp_lose(world.lsp);
            TEST_CHECK(server_event(&world).kind == BLK_LSP_MORE);
        }
        TEST_CHECK(blk_lsp_stop_server(world.lsp) == BLK_NOTHING_TO_DO);
        server_close(&world);
    }
}

// A server that answers nothing is the one that somebody wants to stop.
static void stopped_with_all_in_use(void) {
    server_open(&world, 0, 2);
    server_start(&world, "{'hoverProvider':true}");
    uint32_t request = 0;
    for (uint32_t tag = 1; tag <= 2; tag += 1) (void)ask(BLK_LSP_TEXT_DOCUMENT_HOVER, tag);
    TEST_CHECK(blk_lsp_ask(world.lsp, BLK_LSP_TEXT_DOCUMENT_HOVER, piece("{}"), 0, &request) ==
               BLK_LIMIT_REACHED);
    TEST_CHECK(blk_lsp_stop_server(world.lsp) == BLK_OK);
    TEST_CHECK(blk_lsp_stop_server(world.lsp) == BLK_NOTHING_TO_DO);
    server_expect(&world, "textDocument/hover");
    server_expect(&world, "textDocument/hover");
    server_expect(&world, "shutdown");
    say_answer((uint32_t)server_number(&world, "id"), "'result':null");
    for (uint32_t tag = 1; tag <= 2; tag += 1) {
        const blk_lsp_event event = server_event(&world);
        TEST_CHECK(event.kind == BLK_LSP_FAILED && event.tag == tag);
    }
    TEST_CHECK(server_event(&world).kind == BLK_LSP_STOPPED);
    server_close(&world);

    // If it ends before it answers, `shutdown` has its event too.
    server_open(&world, 0, 1);
    server_start(&world, "{'hoverProvider':true}");
    (void)ask(BLK_LSP_TEXT_DOCUMENT_HOVER, 1);
    TEST_CHECK(blk_lsp_stop_server(world.lsp) == BLK_OK);
    blk_lsp_lose(world.lsp);
    TEST_CHECK(server_event(&world).method == BLK_LSP_TEXT_DOCUMENT_HOVER);
    const blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_FAILED && event.method == BLK_LSP_SHUTDOWN);
    TEST_CHECK(server_event(&world).kind == BLK_LSP_LOST);
    server_close(&world);
}

// A server that answers to `shutdown` ends, whatever it says, also if nobody can read it.
static void stopped_with_a_broken_answer(void) {
    static char body[3000];
    for (uint32_t kind = 0; kind < 3; kind += 1) {
        server_open(&world, 2048, 2);
        server_start(&world, "{'hoverProvider':true}");
        (void)ask(BLK_LSP_TEXT_DOCUMENT_HOVER, 1);
        server_expect(&world, "textDocument/hover");
        TEST_CHECK(blk_lsp_stop_server(world.lsp) == BLK_OK);
        server_expect(&world, "shutdown");
        const uint32_t number = (uint32_t)server_number(&world, "id");
        const int32_t bytes = snprintf(body, sizeof(body), "{'id':%u,'result':%s", number,
            kind == 0 ? "nul}" : (kind == 1 ? "'\xFF'}" : "'"));
        TEST_CHECK(bytes > 0);
        if (kind == 2) {
            // Too long.
            (void)memset(&body[bytes], 'a', sizeof(body) - (size_t)bytes);
            (void)memcpy(&body[sizeof(body) - 3U], "'}", 3);
        }
        server_say(&world, body);
        const blk_lsp_event event = server_event(&world);
        TEST_CHECK(event.kind == BLK_LSP_FAILED && event.tag == 1);
        TEST_CHECK(event.code == BLK_LSP_CODE_LOST);
        TEST_CHECK(server_event(&world).kind == BLK_LSP_STOPPED);
        server_expect(&world, "exit");
        server_close(&world);
    }
}

static void what_is_wrong(void) {
    app_memory memory = {.allocations = 0};
    blk_lsp *lsp = NULL;
    blk_lsp_options options = {.size = sizeof(options), .allocator = app_allocator(&memory)};
    options.message_bytes_max = 10;
    TEST_CHECK(blk_lsp_create(&options, &lsp) == BLK_INVALID);
    options.message_bytes_max = 0;
    options.out_bytes_max = 100;
    TEST_CHECK(blk_lsp_create(&options, &lsp) == BLK_INVALID);
    options.out_bytes_max = 0;
    options.size = 4;
    TEST_CHECK(blk_lsp_create(&options, &lsp) == BLK_INVALID);
    TEST_CHECK(memory.allocations == 0);
    options.size = sizeof(options);
    TEST_CHECK(blk_lsp_create(&options, &lsp) == BLK_OK);
    // Without a message there are no values.
    blk_lsp_value value = {.size = sizeof(value)};
    int64_t number = 0;
    TEST_CHECK(blk_lsp_value_get(lsp, 0, &value) == BLK_INVALID);
    TEST_CHECK(blk_lsp_value_integer(lsp, 0, &number) == BLK_INVALID);
    TEST_CHECK(blk_lsp_value_of(lsp, BLK_LSP_NONE, "a") == BLK_LSP_NONE);
    TEST_CHECK(blk_lsp_sent(lsp, 1) == BLK_INVALID);
    uint64_t taken = 0;
    blk_lsp_event event = {.size = 0};
    TEST_CHECK(blk_lsp_read(lsp, NULL, 0, &taken, &event) == BLK_INVALID);
    blk_lsp_destroy(lsp);
    blk_lsp_destroy(NULL);
    TEST_CHECK(memory.alive == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_whole_life),
        TEST_CASE(answers),
        TEST_CASE(the_server_asks),
        TEST_CASE(an_answer_without_room_waits),
        TEST_CASE(the_server_tells),
        TEST_CASE(methods_with_a_name),
        TEST_CASE(the_server_asks_with_a_name),
        TEST_CASE(the_server_tells_with_a_name),
        TEST_CASE(an_answer_may_have_its_number_as_a_text),
        TEST_CASE(registrations),
        TEST_CASE(too_long),
        TEST_CASE(broken),
        TEST_CASE(whose_code),
        TEST_CASE(lost),
        TEST_CASE(lost_once),
        TEST_CASE(other_ways_to_write_a_number),
        TEST_CASE(stopped),
        TEST_CASE(stopped_for_good),
        TEST_CASE(stopped_with_all_in_use),
        TEST_CASE(stopped_with_a_broken_answer),
        TEST_CASE(what_is_wrong),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
