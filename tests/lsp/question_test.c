// What the server gets when an app asks with places of its text.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/json.h"
#include "lsp/method.h"

#include "lsp/server.h"
#include "lsp/write.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static server world;
static blk_document *document;
static uint32_t number;

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static void begin(const char *capabilities, const char *text) {
    server_open(&world, 0, 0);
    server_start(&world, capabilities);
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&world.memory),
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = 1U << 20U};
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    TEST_CHECK(blk_lsp_document_open(
                   world.lsp, document, piece("file:///a"), piece("c"), &number) == BLK_OK);
    server_expect(&world, "textDocument/didOpen");
}

static void end(void) {
    blk_lsp_document_close(world.lsp, number);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    TEST_CHECK(world.memory.alive == 1);
    blk_lsp_destroy(world.lsp);
}

// The parameters of the last message are these, written as the client writes them.
static void params_are(const char *expected) {
    static uint8_t text[4096];
    static uint8_t wanted[4096];
    const size_t bytes = strlen(expected);
    TEST_CHECK(bytes < sizeof(wanted));
    for (size_t at = 0; at < bytes; at += 1) {
        wanted[at] = expected[at] == '\'' ? (uint8_t)'"' : (uint8_t)expected[at];
    }
    bk_lsp_write write = bk_lsp_write_plain(text, sizeof(text));
    bk_lsp_write_value(&write, &world.json, server_at(&world, "params"));
    TEST_CHECK(!write.is_full);
    if (write.at == bytes && memcmp(text, wanted, bytes) == 0) return;
    (void)fprintf(stderr, "%.*s\n", (int)write.at, (const char *)text);
    TEST_CHECK(false);
}

static uint32_t ask(blk_lsp_question question) {
    uint32_t request = 0;
    question.size = sizeof(question);
    question.document = number;
    TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &request) == BLK_OK);
    server_expect(&world, bk_lsp_method_get(question.method)->name);
    return request;
}

#define SERVER                                                                                     \
    "{'textDocumentSync':{'openClose':true,'change':2,'willSave':true},'hoverProvider':true,"      \
    "'referencesProvider':true,'renameProvider':{},'codeActionProvider':true,"                     \
    "'documentFormattingProvider':true,'documentRangeFormattingProvider':{'rangesSupport':true},"  \
    "'documentOnTypeFormattingProvider':{},'selectionRangeProvider':true,"                         \
    "'semanticTokensProvider':{'full':{'delta':true}},'diagnosticProvider':{},"                    \
    "'workspaceSymbolProvider':true,'completionProvider':{}}"

static void with_places(void) {
    begin(SERVER, "ab\n\xF0\x9F\x98\x80 \xC3\xB1x\n");
    (void)ask((blk_lsp_question){.method = BLK_LSP_TEXT_DOCUMENT_HOVER, .start = 10});
    params_are("{'textDocument':{'uri':'file:///a'},'position':{'line':1,'character':4}}");
    (void)ask((blk_lsp_question){.method = BLK_LSP_TEXT_DOCUMENT_REFERENCES, .start = 1});
    params_are("{'textDocument':{'uri':'file:///a'},'position':{'line':0,'character':1},"
               "'context':{'includeDeclaration':true}}");
    (void)ask((blk_lsp_question){.method = BLK_LSP_TEXT_DOCUMENT_COMPLETION,
        .start = 1,
        .json = piece("\"context\":{\"triggerKind\":1}")});
    params_are("{'textDocument':{'uri':'file:///a'},'position':{'line':0,'character':1},"
               "'context':{'triggerKind':1}}");
    (void)ask((blk_lsp_question){
        .method = BLK_LSP_TEXT_DOCUMENT_RENAME, .start = 0, .text = piece("a\"b")});
    params_are("{'textDocument':{'uri':'file:///a'},'position':{'line':0,'character':0},"
               "'newName':'a\\\"b'}");
    (void)ask(
        (blk_lsp_question){.method = BLK_LSP_TEXT_DOCUMENT_CODE_ACTION, .start = 1, .end = 7});
    params_are("{'textDocument':{'uri':'file:///a'},'range':{'start':{'line':0,'character':1},"
               "'end':{'line':1,'character':2}},'context':{'diagnostics':[]}}");
    (void)ask((blk_lsp_question){.method = BLK_LSP_TEXT_DOCUMENT_FORMATTING, .uses_tabs = 1});
    params_are("{'textDocument':{'uri':'file:///a'},"
               "'options':{'tabSize':4,'insertSpaces':false}}");
    (void)ask((blk_lsp_question){.method = BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING,
        .start = 3,
        .tab_size = 2,
        .text = piece("\n")});
    params_are("{'textDocument':{'uri':'file:///a'},'position':{'line':1,'character':0},"
               "'ch':'\\n','options':{'tabSize':2,'insertSpaces':true}}");
    end();
}

static void with_several(void) {
    begin(SERVER, "ab\ncd\n");
    static const blk_range ranges[] = {{.start = 0, .end = 1}, {.start = 3, .end = 5}};
    (void)ask((blk_lsp_question){
        .method = BLK_LSP_TEXT_DOCUMENT_SELECTION_RANGE, .ranges = ranges, .ranges_count = 2});
    params_are("{'textDocument':{'uri':'file:///a'},"
               "'positions':[{'line':0,'character':0},{'line':1,'character':0}]}");
    (void)ask((blk_lsp_question){
        .method = BLK_LSP_TEXT_DOCUMENT_RANGES_FORMATTING, .ranges = ranges, .ranges_count = 2});
    params_are("{'textDocument':{'uri':'file:///a'},"
               "'ranges':[{'start':{'line':0,'character':0},'end':{'line':0,'character':1}},"
               "{'start':{'line':1,'character':0},'end':{'line':1,'character':2}}],"
               "'options':{'tabSize':4,'insertSpaces':true}}");
    end();
}

static void with_other_things(void) {
    begin(SERVER, "ab\n");
    (void)ask((blk_lsp_question){
        .method = BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL_DELTA, .text = piece("7")});
    params_are("{'textDocument':{'uri':'file:///a'},'previousResultId':'7'}");
    (void)ask((blk_lsp_question){.method = BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC});
    params_are("{'textDocument':{'uri':'file:///a'}}");
    // One without a document, and one without an answer.
    blk_lsp_question question = {
        .size = sizeof(question), .method = BLK_LSP_WORKSPACE_SYMBOL, .text = piece("main")};
    uint32_t request = 0;
    TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &request) == BLK_OK);
    server_expect(&world, "workspace/symbol");
    params_are("{'query':'main'}");
    question = (blk_lsp_question){
        .size = sizeof(question), .method = BLK_LSP_TEXT_DOCUMENT_WILL_SAVE, .document = number};
    TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &request) == BLK_INVALID);
    TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, NULL) == BLK_OK);
    server_expect(&world, "textDocument/willSave");
    params_are("{'textDocument':{'uri':'file:///a'},'reason':1}");
    TEST_CHECK(server_at(&world, "id") == BK_JSON_NONE);
    end();
}

static void what_is_wrong(void) {
    begin(SERVER, "a\xC3\xB1\n");
    uint32_t request = 0;
    uint32_t bytes = 0;
    blk_lsp_question question = {
        .size = sizeof(question), .method = BLK_LSP_TEXT_DOCUMENT_HOVER, .document = number};
    question.start = 2; // Inside of a letter.
    TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &request) == BLK_INVALID);
    question.start = 5;
    TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &request) == BLK_INVALID);
    question.start = 0;
    question.document = number + 1U;
    TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &request) == BLK_INVALID);
    question.document = number;
    question.method = BLK_LSP_TEXT_DOCUMENT_DEFINITION;
    TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &request) == BLK_UNSUPPORTED);
    question.method = BLK_LSP_TEXT_DOCUMENT_DID_CHANGE;
    TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, NULL) == BLK_INVALID);
    question.method = BLK_LSP_TEXT_DOCUMENT_CODE_ACTION;
    question.start = 1;
    TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &request) == BLK_INVALID);
    question.method = BLK_LSP_TEXT_DOCUMENT_SELECTION_RANGE;
    TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &request) == BLK_INVALID);
    // Nothing of them was written.
    (void)blk_lsp_pending(world.lsp, &bytes);
    TEST_CHECK(bytes == 0);
    end();
}

// The answer says that the text is another one.
static void answers_that_are_old(void) {
    begin(SERVER, "ab\n");
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        const uint32_t request = ask(
            (blk_lsp_question){.method = BLK_LSP_TEXT_DOCUMENT_HOVER, .tag = 9});
        if (turn == 1) {
            const blk_edit edit = {.start = 0, .end = 1};
            const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
            TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
            TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
            server_expect(&world, "textDocument/didChange");
        }
        char body[100];
        TEST_CHECK(snprintf(body, sizeof(body), "{'id':%u,'result':null}", request) > 0);
        server_say(&world, body);
        const blk_lsp_event event = server_event(&world);
        TEST_CHECK(event.kind == BLK_LSP_ANSWERED && event.document == number);
        TEST_CHECK(event.is_old == turn && event.tag == 9);
    }
    server_say(&world, "{'method':'textDocument/publishDiagnostics','params':"
                       "{'uri':'file:///%61','version':1,'diagnostics':[]}}");
    blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.document == number && event.is_old == 1);
    server_say(&world, "{'method':'textDocument/publishDiagnostics','params':"
                       "{'uri':'file:///a','diagnostics':[{'code':1.5e3,'x':[[],{'y':null}]}]}}");
    event = server_event(&world);
    TEST_CHECK(event.document == number && event.is_old == 0);
    // An item goes back as it came.
    uint8_t json[64];
    uint32_t bytes = 0;
    const uint32_t list = blk_lsp_value_of(world.lsp, event.value, "diagnostics");
    static const char expected[] = "[{\"code\":1.5e3,\"x\":[[],{\"y\":null}]}]";
    TEST_CHECK(blk_lsp_value_json(world.lsp, list, json, sizeof(json), &bytes) == BLK_OK);
    TEST_CHECK(bytes == sizeof(expected) - 1U && memcmp(json, expected, bytes) == 0);
    // Whatever room there is, it says how much it needs.
    for (uint32_t room = 0; room < sizeof(expected) - 1U; room += 1) {
        bytes = 0;
        TEST_CHECK(blk_lsp_value_json(world.lsp, list, room == 0 ? NULL : json, room, &bytes) ==
                   BLK_LIMIT_REACHED);
        TEST_CHECK(bytes == sizeof(expected) - 1U);
    }
    end();
}

static uint32_t ask_colours(void) {
    return ask((blk_lsp_question){.method = BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL});
}

static blk_lsp_event answer_with(uint32_t request, const char *what) {
    char body[128];
    TEST_CHECK(snprintf(body, sizeof(body), "{'id':%u,%s}", request, what) > 0);
    server_say(&world, body);
    return server_event(&world);
}

// The app decides when to ask for the colours again, and this is what it needs to know. What
// `documentSemanticTokens.test.ts` and `getSemanticTokens.test.ts` of Monaco ask.
static void when_to_ask_for_colours_again(void) {
    begin("{'textDocumentSync':2,'semanticTokensProvider':{'full':true,'legend':{}}}", "ab\n");
    // Nothing, but of a text that is another one now: they are asked for again.
    uint32_t request = ask_colours();
    const blk_edit edit = {.start = 0, .end = 1};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
    server_expect(&world, "textDocument/didChange");
    blk_lsp_event event = answer_with(request, "'result':null");
    TEST_CHECK(event.kind == BLK_LSP_ANSWERED && event.is_old == 1);
    // The server has others while it answers: the app hears it, and the answer comes all the same.
    request = ask_colours();
    server_say(&world, "{'id':'r','method':'workspace/semanticTokens/refresh'}");
    event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_TOLD);
    TEST_CHECK(event.method == BLK_LSP_WORKSPACE_SEMANTIC_TOKENS_REFRESH);
    server_expect(&world, NULL); // The client says that it knows.
    event = answer_with(request, "'result':{'data':[]}");
    TEST_CHECK(event.kind == BLK_LSP_ANSWERED && event.request == request && event.is_old == 0);
    // A server that cannot now is not one without colours, so the ones that there are stay.
    request = ask_colours();
    event = answer_with(request, "'error':{'code':-32800,'message':'busy'}");
    TEST_CHECK(event.kind == BLK_LSP_FAILED && event.request == request && event.code == -32800);
    end();
}

#define LONG_BYTES 40000U // Two of them do not fit in what goes out.

static void write_over(blk_document *one, uint32_t one_number, const char *text, blk_result said) {
    const blk_edit edit = {.start = 0,
        .end = blk_text_end(blk_document_text(one)).byte,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(one, &command, NULL) == BLK_OK);
    TEST_CHECK(blk_lsp_document_changed(world.lsp, one_number) == said);
}

// What the client says of `b`, which the answer changes without a version.
static uint32_t other_is_old(uint32_t request, uint32_t form, uint32_t other) {
    static const char *const forms[] = {"'result':{'changes':{'file:///b':[]}}",
        "'result':{'documentChanges':[{'textDocument':{'uri':'file:///b','version':null},"
        "'edits':[]}]}",
        "'result':{'documentChanges':[{'textDocument':{'uri':'file:///b','version':1},"
        "'edits':[]}]}"};
    const blk_lsp_event event = answer_with(request, forms[form]);
    TEST_CHECK(event.kind == BLK_LSP_ANSWERED && event.request == request && event.is_old == 0);
    const blk_lsp_answer answer = {.lsp = world.lsp, .value = event.value};
    blk_lsp_file_edit file = {.is_old = 9};
    uint32_t count = 0;
    TEST_CHECK(blk_lsp_files_get(&answer, &file, 1, &count) == BLK_OK && count == 1);
    TEST_CHECK(file.document == other);
    return file.is_old;
}

// It was closed while the answer was on its way, and opened again with another text. Its versions
// start again, so a version does not say it either.
static void a_file_that_was_closed_and_opened(void) {
    const blk_lsp_question rename = {.method = BLK_LSP_TEXT_DOCUMENT_RENAME, .text = piece("c")};
    for (uint32_t form = 0; form < 3; form += 1) {
        begin(SERVER, "ab\n");
        const blk_document_options options = {.size = sizeof(options),
            .allocator = app_allocator(&world.memory),
            .text_bytes_max = 1U << 10U};
        blk_document *other = NULL;
        uint32_t other_number = 0;
        TEST_CHECK(blk_document_create(&options, &other) == BLK_OK);
        TEST_CHECK(blk_lsp_document_open(
                       world.lsp, other, piece("file:///b"), piece("c"), &other_number) == BLK_OK);
        server_expect(&world, "textDocument/didOpen");
        uint32_t request = ask(rename);
        blk_lsp_document_close(world.lsp, other_number);
        server_expect(&world, "textDocument/didClose");
        TEST_CHECK(blk_lsp_document_open(
                       world.lsp, other, piece("file:///b"), piece("c"), &other_number) == BLK_OK);
        server_expect(&world, "textDocument/didOpen");
        TEST_CHECK(other_is_old(request, form, other_number) == 1);
        request = ask(rename);
        TEST_CHECK(other_is_old(request, form, other_number) == 0);
        blk_lsp_document_close(world.lsp, other_number);
        TEST_CHECK(blk_document_destroy(other) == BLK_OK);
        end();
    }
}

// The same for the problems of `b`, which come without being asked.
static bool problems_are_old(uint32_t other) {
    server_say(&world, "{'method':'textDocument/publishDiagnostics','params':"
                       "{'uri':'file:///b','diagnostics':[]}}");
    const blk_lsp_event event = server_event(&world);
    TEST_CHECK(event.kind == BLK_LSP_TOLD && event.document == other);
    return event.is_old == 1;
}

// A rename changes other open files too, and a server may not say of which text its edits are.
static void other_files_that_are_old(void) {
    static char filler[LONG_BYTES + 16U];
    static char text[LONG_BYTES + 1U];
    const blk_lsp_question rename = {.method = BLK_LSP_TEXT_DOCUMENT_RENAME, .text = piece("c")};
    for (uint32_t form = 0; form < 2; form += 1) {
        begin(SERVER, "ab\n");
        const blk_document_options options = {.size = sizeof(options),
            .allocator = app_allocator(&world.memory),
            .text_bytes_max = 1U << 20U};
        blk_document *other = NULL;
        uint32_t other_number = 0;
        TEST_CHECK(blk_document_create(&options, &other) == BLK_OK);
        // It was asked before the file was open, and nobody wrote in it.
        uint32_t request = ask(rename);
        TEST_CHECK(blk_lsp_document_open(
                       world.lsp, other, piece("file:///b"), piece("c"), &other_number) == BLK_OK);
        server_expect(&world, "textDocument/didOpen");
        TEST_CHECK(other_is_old(request, form, other_number) == 0);
        request = ask(rename);
        write_over(other, other_number, "x", BLK_OK);
        server_expect(&world, "textDocument/didChange");
        TEST_CHECK(other_is_old(request, form, other_number) == 1);
        request = ask(rename);
        TEST_CHECK(other_is_old(request, form, other_number) == 0);
        // Here the server is asked after the change, but it has the text of before.
        for (uint32_t is_sent = 0; is_sent < 2; is_sent += 1) {
            (void)snprintf(filler, sizeof(filler), "{\"value\":\"%0*u\"}", (int32_t)LONG_BYTES, 0U);
            TEST_CHECK(blk_lsp_tell(world.lsp, BLK_LSP_SET_TRACE, piece(filler)) == BLK_OK);
            (void)memset(text, is_sent == 0 ? 'y' : 'z', LONG_BYTES);
            write_over(other, other_number, text, BLK_LIMIT_REACHED);
            blk_lsp_question question = rename;
            question.size = sizeof(question);
            question.document = number;
            TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &request) == BLK_OK);
            if (is_sent == 0) TEST_CHECK(other_is_old(request, form, other_number) == 1);
            TEST_CHECK(problems_are_old(other_number));
            server_expect(&world, "$/setTrace");
            server_expect(&world, "textDocument/rename");
            server_expect(&world, "textDocument/didChange");
            if (is_sent == 1) TEST_CHECK(other_is_old(request, form, other_number) == 1);
            TEST_CHECK(!problems_are_old(other_number));
        }
        request = ask(rename);
        TEST_CHECK(other_is_old(request, form, other_number) == 0);
        blk_lsp_document_close(world.lsp, other_number);
        TEST_CHECK(blk_document_destroy(other) == BLK_OK);
        end();
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(with_places),
        TEST_CASE(with_several),
        TEST_CASE(with_other_things),
        TEST_CASE(what_is_wrong),
        TEST_CASE(answers_that_are_old),
        TEST_CASE(when_to_ask_for_colours_again),
        TEST_CASE(other_files_that_are_old),
        TEST_CASE(a_file_that_was_closed_and_opened),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
