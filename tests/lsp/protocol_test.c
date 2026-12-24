// Every method of the protocol for version 1.0, one by one: G5.2 of PLAN.md. The server says that
// it has the method, the client asks, the server gives a usual answer, and the core reads it.
// `oracle/lsp.mjs` writes in `parity/lsp.json` the methods that are here.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/json.h"
#include "lsp/method.h"
#include "lsp/question.h"
#include "lsp/server.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static server world;
static blk_document *document;
static uint32_t number;
static bool is_seen[BK_LSP_METHODS_COUNT];

// How an answer becomes what the core takes.
typedef enum reader {
    READ_NOTHING, // The app reads it as a value.
    READ_AROUND,
    READ_ACTIONS,
    READ_EDITS,
    READ_FILES,
    READ_FOLDS,
    READ_ITEMS,
    READ_NUMBERS,
    READ_PROBLEMS,
    READ_PROPOSALS,
    READ_REFERENCES,
    READ_SIGNATURES,
    READ_SUGGESTIONS,
    READ_SYMBOLS,
    READ_TOKEN_EDITS,
    READ_WORDS,
} reader;

#define FIRST "{'start':{'line':0,'character':0},'end':{'line':0,'character':2}}"
#define ITEM "{'name':'a','kind':1,'uri':'file:///a','range':" FIRST ",'selectionRange':" FIRST "}"
#define EDIT "[{'range':" FIRST ",'newText':'b'}]"
#define FILES "{'changes':{'file:///a':" EDIT "}}"

typedef struct row {
    uint32_t method;
    reader read;
    const char *key;    // Of the answer, where what it reads is. NULL is all of it.
    const char *params; // NULL if the client writes them.
    const char *answer;
} row;

// What a client asks and waits for.
static const row asked[] = {
    {BLK_LSP_CALL_HIERARCHY_INCOMING_CALLS, READ_REFERENCES, NULL, "{'item':" ITEM "}",
        "[{'from':" ITEM ",'fromRanges':[]}]"},
    {BLK_LSP_CALL_HIERARCHY_OUTGOING_CALLS, READ_REFERENCES, NULL, "{'item':" ITEM "}",
        "[{'to':" ITEM ",'fromRanges':[]}]"},
    {BLK_LSP_CODE_ACTION_RESOLVE, READ_FILES, "edit", "{'title':'a'}",
        "{'title':'a','edit':" FILES "}"},
    {BLK_LSP_CODE_LENS_RESOLVE, READ_ITEMS, NULL, "{'range':" FIRST "}",
        "{'range':" FIRST ",'command':{'title':'a','command':'b'}}"},
    {BLK_LSP_COMPLETION_ITEM_RESOLVE, READ_WORDS, "documentation", "{'label':'a'}",
        "{'label':'a','documentation':'b'}"},
    {BLK_LSP_DOCUMENT_LINK_RESOLVE, READ_ITEMS, NULL, "{'range':" FIRST "}",
        "{'range':" FIRST ",'target':'file:///b'}"},
    {BLK_LSP_INLAY_HINT_RESOLVE, READ_ITEMS, NULL, "{'label':'a'}",
        "{'position':{'line':0,'character':1},'label':'a','tooltip':'b'}"},
    {BLK_LSP_TEXT_DOCUMENT_CODE_ACTION, READ_ACTIONS, NULL, NULL,
        "[{'title':'a','kind':'quickfix'}]"},
    {BLK_LSP_TEXT_DOCUMENT_CODE_LENS, READ_ITEMS, NULL, NULL, "[{'range':" FIRST "}]"},
    {BLK_LSP_TEXT_DOCUMENT_COLOR_PRESENTATION, READ_NOTHING, NULL,
        "{'textDocument':{'uri':'file:///a'},'range':" FIRST ","
        "'color':{'red':1,'green':1,'blue':1,'alpha':1}}",
        "[{'label':'#fff'}]"},
    {BLK_LSP_TEXT_DOCUMENT_COMPLETION, READ_PROPOSALS, NULL, NULL,
        "{'isIncomplete':false,'items':[{'label':'a'}]}"},
    {BLK_LSP_TEXT_DOCUMENT_DECLARATION, READ_REFERENCES, NULL, NULL,
        "{'uri':'file:///a','range':" FIRST "}"},
    {BLK_LSP_TEXT_DOCUMENT_DEFINITION, READ_REFERENCES, NULL, NULL,
        "[{'targetUri':'file:///a','targetRange':" FIRST ",'targetSelectionRange':" FIRST "}]"},
    {BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC, READ_PROBLEMS, "items", NULL,
        "{'kind':'full','items':[{'range':" FIRST ",'message':'a'}]}"},
    {BLK_LSP_TEXT_DOCUMENT_DOCUMENT_COLOR, READ_ITEMS, NULL, NULL,
        "[{'range':" FIRST ",'color':{'red':1,'green':0,'blue':0.5,'alpha':1}}]"},
    {BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT, READ_ITEMS, NULL, NULL,
        "[{'range':" FIRST ",'kind':2}]"},
    {BLK_LSP_TEXT_DOCUMENT_DOCUMENT_LINK, READ_ITEMS, NULL, NULL, "[{'range':" FIRST "}]"},
    {BLK_LSP_TEXT_DOCUMENT_DOCUMENT_SYMBOL, READ_SYMBOLS, NULL, NULL, "[" ITEM "]"},
    {BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE, READ_FOLDS, NULL, NULL, "[{'startLine':0,'endLine':1}]"},
    {BLK_LSP_TEXT_DOCUMENT_FORMATTING, READ_EDITS, NULL, NULL, EDIT},
    {BLK_LSP_TEXT_DOCUMENT_HOVER, READ_WORDS, "contents", NULL,
        "{'contents':{'kind':'markdown','value':'a'},'range':" FIRST "}"},
    {BLK_LSP_TEXT_DOCUMENT_IMPLEMENTATION, READ_REFERENCES, NULL, NULL,
        "[{'uri':'file:///a','range':" FIRST "}]"},
    {BLK_LSP_TEXT_DOCUMENT_INLAY_HINT, READ_ITEMS, NULL, NULL,
        "[{'position':{'line':0,'character':1},'label':'a'}]"},
    {BLK_LSP_TEXT_DOCUMENT_INLINE_COMPLETION, READ_SUGGESTIONS, NULL, NULL,
        "{'items':[{'insertText':'a'}]}"},
    {BLK_LSP_TEXT_DOCUMENT_INLINE_VALUE, READ_ITEMS, NULL,
        "{'textDocument':{'uri':'file:///a'},'range':" FIRST ","
        "'context':{'frameId':1,'stoppedLocation':" FIRST "}}",
        "[{'range':" FIRST ",'text':'a'}]"},
    {BLK_LSP_TEXT_DOCUMENT_LINKED_EDITING_RANGE, READ_ITEMS, "ranges", NULL,
        "{'ranges':[" FIRST "]}"},
    {BLK_LSP_TEXT_DOCUMENT_MONIKER, READ_NOTHING, NULL, NULL,
        "[{'scheme':'a','identifier':'b','unique':'global'}]"},
    {BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING, READ_EDITS, NULL, NULL, EDIT},
    {BLK_LSP_TEXT_DOCUMENT_PREPARE_CALL_HIERARCHY, READ_REFERENCES, NULL, NULL, "[" ITEM "]"},
    {BLK_LSP_TEXT_DOCUMENT_PREPARE_RENAME, READ_ITEMS, NULL, NULL,
        "{'range':" FIRST ",'placeholder':'ab'}"},
    {BLK_LSP_TEXT_DOCUMENT_PREPARE_TYPE_HIERARCHY, READ_REFERENCES, NULL, NULL, "[" ITEM "]"},
    {BLK_LSP_TEXT_DOCUMENT_RANGE_FORMATTING, READ_EDITS, NULL, NULL, EDIT},
    {BLK_LSP_TEXT_DOCUMENT_RANGES_FORMATTING, READ_EDITS, NULL, NULL, EDIT},
    {BLK_LSP_TEXT_DOCUMENT_REFERENCES, READ_REFERENCES, NULL, NULL,
        "[{'uri':'file:///a','range':" FIRST "}]"},
    {BLK_LSP_TEXT_DOCUMENT_RENAME, READ_FILES, NULL, NULL, FILES},
    {BLK_LSP_TEXT_DOCUMENT_SELECTION_RANGE, READ_AROUND, NULL, NULL, "[{'range':" FIRST "}]"},
    {BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL, READ_NUMBERS, "data", NULL, "{'data':[7]}"},
    {BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL_DELTA, READ_TOKEN_EDITS, "edits", NULL,
        "{'edits':[{'start':0,'deleteCount':5}]}"},
    {BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_RANGE, READ_NUMBERS, "data", NULL, "{'data':[7]}"},
    {BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP, READ_SIGNATURES, NULL, NULL,
        "{'signatures':[{'label':'a()'}]}"},
    {BLK_LSP_TEXT_DOCUMENT_TYPE_DEFINITION, READ_REFERENCES, NULL, NULL,
        "[{'uri':'file:///a','range':" FIRST "}]"},
    {BLK_LSP_TEXT_DOCUMENT_WILL_SAVE_WAIT_UNTIL, READ_EDITS, NULL, NULL, EDIT},
    {BLK_LSP_TYPE_HIERARCHY_SUBTYPES, READ_REFERENCES, NULL, "{'item':" ITEM "}", "[" ITEM "]"},
    {BLK_LSP_TYPE_HIERARCHY_SUPERTYPES, READ_REFERENCES, NULL, "{'item':" ITEM "}", "[" ITEM "]"},
    {BLK_LSP_WORKSPACE_DIAGNOSTIC, READ_NOTHING, NULL, "{'previousResultIds':[]}",
        "{'items':[{'uri':'file:///a','version':null,'kind':'full','items':[]}]}"},
    {BLK_LSP_WORKSPACE_EXECUTE_COMMAND, READ_NOTHING, NULL, "{'command':'a'}", "{}"},
    {BLK_LSP_WORKSPACE_SYMBOL, READ_REFERENCES, NULL, NULL,
        "[{'name':'a','kind':1,'location':{'uri':'file:///a'}}]"},
    {BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT, READ_NOTHING, NULL, "{'uri':'a:b'}", "{'text':'c'}"},
    {BLK_LSP_WORKSPACE_WILL_CREATE_FILES, READ_FILES, NULL, "{'files':[{'uri':'file:///b'}]}",
        FILES},
    {BLK_LSP_WORKSPACE_WILL_DELETE_FILES, READ_FILES, NULL, "{'files':[{'uri':'file:///b'}]}",
        FILES},
    {BLK_LSP_WORKSPACE_WILL_RENAME_FILES, READ_FILES, NULL,
        "{'files':[{'oldUri':'file:///b','newUri':'file:///c'}]}", FILES},
    {BLK_LSP_WORKSPACE_SYMBOL_RESOLVE, READ_REFERENCES, NULL,
        "{'name':'a','kind':1,'location':{'uri':'file:///a'}}",
        "{'name':'a','kind':1,'location':{'uri':'file:///a','range':" FIRST "}}"},
};

// What a client says, and waits for nothing.
static const row told[] = {
    {BLK_LSP_PROGRESS, READ_NOTHING, NULL, "{'token':'a','value':{}}", NULL},
    {BLK_LSP_SET_TRACE, READ_NOTHING, NULL, "{'value':'off'}", NULL},
    {BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CANCEL, READ_NOTHING, NULL, "{'token':'a'}", NULL},
    {BLK_LSP_WORKSPACE_DID_CHANGE_CONFIGURATION, READ_NOTHING, NULL, "{'settings':{}}", NULL},
    {BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES, READ_NOTHING, NULL,
        "{'changes':[{'uri':'file:///b','type':1}]}", NULL},
    {BLK_LSP_WORKSPACE_DID_CHANGE_WORKSPACE_FOLDERS, READ_NOTHING, NULL,
        "{'event':{'added':[],'removed':[]}}", NULL},
    {BLK_LSP_WORKSPACE_DID_CREATE_FILES, READ_NOTHING, NULL, "{'files':[]}", NULL},
    {BLK_LSP_WORKSPACE_DID_DELETE_FILES, READ_NOTHING, NULL, "{'files':[]}", NULL},
    {BLK_LSP_WORKSPACE_DID_RENAME_FILES, READ_NOTHING, NULL, "{'files':[]}", NULL},
};

// What a server says. `answer` is what the app replies, or NULL if the client does it alone.
static const row said[] = {
    {BLK_LSP_LOG_TRACE, READ_NOTHING, NULL, "{'message':'a'}", NULL},
    {BLK_LSP_PROGRESS, READ_NOTHING, NULL, "{'token':'a','value':{'kind':'begin','title':'b'}}",
        NULL},
    {BLK_LSP_CLIENT_REGISTER_CAPABILITY, READ_NOTHING, NULL,
        "{'registrations':[{'id':'a','method':'textDocument/hover'}]}", NULL},
    {BLK_LSP_CLIENT_UNREGISTER_CAPABILITY, READ_NOTHING, NULL, "{'unregisterations':[]}", NULL},
    {BLK_LSP_TELEMETRY_EVENT, READ_NOTHING, NULL, "{'a':1}", NULL},
    {BLK_LSP_TEXT_DOCUMENT_PUBLISH_DIAGNOSTICS, READ_PROBLEMS, "diagnostics",
        "{'uri':'file:///a','diagnostics':[{'range':" FIRST ",'message':'a'}]}", NULL},
    {BLK_LSP_WINDOW_LOG_MESSAGE, READ_NOTHING, NULL, "{'type':3,'message':'a'}", NULL},
    {BLK_LSP_WINDOW_SHOW_DOCUMENT, READ_NOTHING, NULL, "{'uri':'file:///b'}", "{'success':true}"},
    {BLK_LSP_WINDOW_SHOW_MESSAGE, READ_NOTHING, NULL, "{'type':1,'message':'a'}", NULL},
    {BLK_LSP_WINDOW_SHOW_MESSAGE_REQUEST, READ_NOTHING, NULL,
        "{'type':1,'message':'a','actions':[{'title':'b'}]}", "{'title':'b'}"},
    {BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CREATE, READ_NOTHING, NULL, "{'token':'a'}", NULL},
    {BLK_LSP_WORKSPACE_APPLY_EDIT, READ_FILES, "edit", "{'edit':" FILES "}", "{'applied':true}"},
    {BLK_LSP_WORKSPACE_CODE_LENS_REFRESH, READ_NOTHING, NULL, "{}", NULL},
    {BLK_LSP_WORKSPACE_CONFIGURATION, READ_NOTHING, NULL, "{'items':[{'section':'a'}]}", "[null]"},
    {BLK_LSP_WORKSPACE_DIAGNOSTIC_REFRESH, READ_NOTHING, NULL, "{}", NULL},
    {BLK_LSP_WORKSPACE_FOLDING_RANGE_REFRESH, READ_NOTHING, NULL, "{}", NULL},
    {BLK_LSP_WORKSPACE_INLAY_HINT_REFRESH, READ_NOTHING, NULL, "{}", NULL},
    {BLK_LSP_WORKSPACE_INLINE_VALUE_REFRESH, READ_NOTHING, NULL, "{}", NULL},
    {BLK_LSP_WORKSPACE_SEMANTIC_TOKENS_REFRESH, READ_NOTHING, NULL, "{}", NULL},
    {BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT_REFRESH, READ_NOTHING, NULL, "{'uri':'a:b'}", NULL},
    {BLK_LSP_WORKSPACE_WORKSPACE_FOLDERS, READ_NOTHING, NULL, "{}", "null"},
};

#define SYNC                                                                                       \
    "'textDocumentSync':{'openClose':true,'change':2,'save':true,'willSave':true,"                 \
    "'willSaveWaitUntil':true}"

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static void begin(const char *capabilities) {
    server_open(&world, 0, 0);
    server_start(&world, capabilities);
    const blk_document_options options = {.size = sizeof(options),
        .allocator = app_allocator(&world.memory),
        .text = (const uint8_t *)"ab\ncd\n",
        .text_bytes = 6,
        .text_bytes_max = 1U << 20U};
    TEST_CHECK(blk_document_create(&options, &document) == BLK_OK);
    const blk_piece address = {.text = (const uint8_t *)"file:///a", .text_bytes = 9};
    const blk_piece language = {.text = (const uint8_t *)"c", .text_bytes = 1};
    TEST_CHECK(blk_lsp_document_open(world.lsp, document, address, language, &number) == BLK_OK);
}

static void end(void) {
    blk_lsp_document_close(world.lsp, number);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    blk_lsp_destroy(world.lsp);
    TEST_CHECK(world.memory.alive == 0);
}

// What a server says when it has a method, and no more: `a.b` is `{'a':{'b':true}}`.
static void begin_with(uint32_t method) {
    char capabilities[512] = "{" SYNC;
    const char *path = bk_lsp_method_get(method)->capability;
    if (method == BLK_LSP_TYPE_HIERARCHY_SUBTYPES || method == BLK_LSP_TYPE_HIERARCHY_SUPERTYPES) {
        path = "typeHierarchyProvider"; // The official list says nothing of these two.
    }
    // The list has only the provider, but a server says apart which of the three it has.
    if (method == BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL) path = "semanticTokensProvider.full";
    uint32_t depth = 0;
    if (path[0] != '\0' && strncmp(path, "textDocumentSync", 16) != 0) {
        test_text_add(capabilities, sizeof(capabilities), ",'");
        for (; *path != '\0'; path += 1) {
            const char letter[2] = {*path, '\0'};
            test_text_add(capabilities, sizeof(capabilities), *path == '.' ? "':{'" : letter);
            depth += *path == '.' ? 1U : 0U;
        }
        test_text_add(capabilities, sizeof(capabilities), "':true");
    }
    for (; depth > 0; depth -= 1) test_text_add(capabilities, sizeof(capabilities), "}");
    test_text_add(capabilities, sizeof(capabilities), "}");
    begin(capabilities);
    server_expect(&world, "textDocument/didOpen");
    is_seen[BLK_LSP_TEXT_DOCUMENT_DID_OPEN] = true;
}

// JSON with `"` in the place of each `'`.
static blk_piece json_of(const char *text) {
    static char json[1024];
    const size_t bytes = strlen(text);
    TEST_CHECK(bytes < sizeof(json));
    for (size_t at = 0; at < bytes; at += 1) json[at] = text[at] == '\'' ? '"' : text[at];
    return (blk_piece){.text = (const uint8_t *)json, .text_bytes = bytes};
}

static void say(const char *method, int32_t id, const char *key, const char *value) {
    char body[2048];
    char about[128] = "";
    char asks[32] = "";
    if (method != NULL) (void)snprintf(about, sizeof(about), ",'method':'%s'", method);
    if (id > 0) (void)snprintf(asks, sizeof(asks), ",'id':%d", id);
    const int32_t bytes = snprintf(
        body, sizeof(body), "{'jsonrpc':'2.0'%s%s,'%s':%s}", asks, about, key, value);
    TEST_CHECK(bytes > 0 && (size_t)bytes < sizeof(body));
    server_say(&world, body);
}

// Every answer of the table has one thing.
static void read_one(const row *what, uint32_t value) {
    const blk_lsp_answer answer = {.lsp = world.lsp,
        .text = blk_document_text(document),
        .value = what->key == NULL ? value : blk_lsp_value_of(world.lsp, value, what->key)};
    TEST_CHECK(answer.value != BLK_LSP_NONE);
    uint32_t count = 1;
    uint32_t other = 0;
    blk_result read = BLK_OK;
    blk_range range = {.start = 0, .end = 2};
    if (what->read == READ_AROUND) {
        blk_lsp_value list = {.size = sizeof(list)};
        TEST_CHECK(blk_lsp_value_get(world.lsp, answer.value, &list) == BLK_OK);
        const blk_lsp_answer first = {.lsp = world.lsp, .text = answer.text, .value = list.first};
        read = blk_lsp_around_get(&first, &range, 1, &count);
    } else if (what->read == READ_ACTIONS) {
        read = blk_lsp_actions_get(&answer, &(blk_action){.id = 0}, 1, &count);
    } else if (what->read == READ_EDITS) {
        blk_edit edit = {.start = 9};
        read = blk_lsp_edits_get(&answer, &edit, 1, &count);
        range = (blk_range){.start = edit.start, .end = edit.end};
    } else if (what->read == READ_FILES) {
        blk_lsp_file_edit file = {.document = 0};
        read = blk_lsp_files_get(&answer, &file, 1, &count);
        TEST_CHECK(file.document == number);
    } else if (what->read == READ_FOLDS) {
        read = blk_lsp_folds_get(&answer, &(blk_fold_given){.kind = 0}, 1, &count);
    } else if (what->read == READ_ITEMS) {
        blk_lsp_item item = {.start = 9};
        read = blk_lsp_items_get(&answer, &item, 1, &count);
        TEST_CHECK(item.start <= 1 && item.end >= 1);
    } else if (what->read == READ_NUMBERS) {
        read = blk_lsp_numbers_get(&answer, &other, 1, &count);
        TEST_CHECK(other == 7);
    } else if (what->read == READ_PROBLEMS) {
        blk_problem problem = {.start = 9};
        read = blk_lsp_problems_get(&answer, 0, &problem, 1, &count);
        range = (blk_range){.start = problem.start, .end = problem.end};
    } else if (what->read == READ_PROPOSALS) {
        read = blk_lsp_proposals_get(&answer, &(blk_proposal){.id = 0}, 1, &count, &other);
    } else if (what->read == READ_REFERENCES) {
        blk_reference reference = {.id = 0};
        read = blk_lsp_references_get(&answer, &reference, 1, &count);
        TEST_CHECK(reference.file.text_bytes == 9);
    } else if (what->read == READ_SIGNATURES) {
        blk_lsp_signatures signatures = {.size = sizeof(signatures)};
        read = blk_lsp_signatures_get(&answer, &signatures);
        count = signatures.count;
    } else if (what->read == READ_SUGGESTIONS) {
        read = blk_lsp_suggestions_get(&answer, &(blk_suggestion){.id = 0}, 1, &count);
    } else if (what->read == READ_SYMBOLS) {
        read = blk_lsp_symbols_get(&answer, &(blk_symbol){.depth = 0}, &other, 1, &count);
    } else if (what->read == READ_TOKEN_EDITS) {
        blk_server_edit edit = {.removed = 0};
        read = blk_lsp_token_edits_get(&answer, &edit, 1, &count, NULL, 0);
        TEST_CHECK(edit.removed == 5);
    } else if (what->read == READ_WORDS) {
        uint8_t word = 0;
        read = blk_lsp_words_get(&answer, &word, 1, &count, &other);
    }
    TEST_CHECK(read == BLK_OK && count == 1);
    TEST_CHECK(range.start == 0 && range.end == 2);
}

static blk_result ask(const row *what, uint32_t *request) {
    if (what->params != NULL) {
        return blk_lsp_ask(world.lsp, what->method, json_of(what->params), 77, request);
    }
    const blk_range range = {.start = 0, .end = 2};
    const blk_lsp_question question = {.size = sizeof(question),
        .method = what->method,
        .document = bk_lsp_question_shape(what->method) == BK_LSP_SHAPE_FREE ? 0 : number,
        .end = 2,
        .ranges = &range,
        .ranges_count = 1,
        .text = {.text = (const uint8_t *)"z", .text_bytes = 1},
        .tag = 77};
    return blk_lsp_question_ask(world.lsp, &question, request);
}

static void what_is_asked(void) {
    for (uint32_t index = 0; index < sizeof(asked) / sizeof(asked[0]); index += 1) {
        const row *what = &asked[index];
        const bk_lsp_method *method = bk_lsp_method_get(what->method);
        (void)printf("  %s\n", method->name); // The last one is the one that failed.
        uint32_t request = 0;
        TEST_CHECK(method->is_request && method->from == BK_LSP_FROM_CLIENT);
        // A server without it is not asked.
        if (strncmp(method->capability, "textDocumentSync", 16) != 0) {
            begin("{" SYNC "}");
            TEST_CHECK(blk_lsp_has(world.lsp, what->method) == 0);
            TEST_CHECK(ask(what, &request) == BLK_UNSUPPORTED);
            end();
        }
        begin_with(what->method);
        TEST_CHECK(blk_lsp_has(world.lsp, what->method) == 1);
        TEST_CHECK(ask(what, &request) == BLK_OK);
        server_expect(&world, method->name);
        say(NULL, (int32_t)server_number(&world, "id"), "result", what->answer);
        const blk_lsp_event event = server_event(&world);
        TEST_CHECK(event.kind == BLK_LSP_ANSWERED && event.method == what->method);
        TEST_CHECK(event.request == request && event.tag == 77 && event.is_old == 0);
        read_one(what, event.value);
        is_seen[what->method] = true;
        end();
    }
}

static void what_is_told(void) {
    for (uint32_t index = 0; index < sizeof(told) / sizeof(told[0]); index += 1) {
        const row *what = &told[index];
        const bk_lsp_method *method = bk_lsp_method_get(what->method);
        (void)printf("  %s\n", method->name); // The last one is the one that failed.
        TEST_CHECK(!method->is_request && method->from != BK_LSP_FROM_SERVER);
        begin_with(what->method);
        // No server has this one from the start: it says later which files it wants.
        if (what->method == BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES) {
            TEST_CHECK(blk_lsp_tell(world.lsp, what->method, json_of("{}")) == BLK_UNSUPPORTED);
            say("client/registerCapability", 5, "params",
                "{'registrations':[{'id':'a','method':'workspace/didChangeWatchedFiles'}]}");
            TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
            server_expect(&world, NULL);
        }
        TEST_CHECK(blk_lsp_tell(world.lsp, what->method, json_of(what->params)) == BLK_OK);
        server_expect(&world, method->name);
        TEST_CHECK(bk_json_is(&world.json, server_at(&world, "params"), BK_JSON_OBJECT));
        TEST_CHECK(server_at(&world, "id") == BK_JSON_NONE);
        is_seen[what->method] = true;
        end();
    }
}

static void what_a_server_says(void) {
    for (uint32_t index = 0; index < sizeof(said) / sizeof(said[0]); index += 1) {
        const row *what = &said[index];
        const bk_lsp_method *method = bk_lsp_method_get(what->method);
        (void)printf("  %s\n", method->name); // The last one is the one that failed.
        TEST_CHECK(method->from != BK_LSP_FROM_CLIENT);
        begin_with(what->method);
        say(method->name, method->is_request ? 5 : 0, "params", what->params);
        const blk_lsp_event event = server_event(&world);
        TEST_CHECK(event.kind == (what->answer == NULL ? BLK_LSP_TOLD : BLK_LSP_ASKED));
        TEST_CHECK(event.method == what->method && event.value != BLK_LSP_NONE);
        read_one(what, event.value);
        if (what->answer != NULL) {
            const blk_piece answer = json_of(what->answer);
            TEST_CHECK(blk_lsp_reply(world.lsp, event.request, 0, answer) == BLK_OK);
        }
        if (method->is_request) {
            server_expect(&world, NULL);
            TEST_CHECK(server_number(&world, "id") == 5);
            TEST_CHECK(server_at(&world, "result") != BK_JSON_NONE);
        }
        is_seen[what->method] = true;
        end();
    }
}

// The keys that the parameters of each method always have, from the types of the official package
// `vscode-languageserver-protocol` 3.18.3. The last ones have no usual value: only the app knows
// it.
static const struct {
    uint32_t method;
    const char *keys;
    const char *of_app;
} needs[] = {
    {BLK_LSP_PROGRESS, "", "token value"},
    {BLK_LSP_SET_TRACE, "", "value"},
    {BLK_LSP_CALL_HIERARCHY_INCOMING_CALLS, "", "item"},
    {BLK_LSP_CALL_HIERARCHY_OUTGOING_CALLS, "", "item"},
    {BLK_LSP_CODE_ACTION_RESOLVE, "", "title"},
    {BLK_LSP_CODE_LENS_RESOLVE, "", "range"},
    {BLK_LSP_COMPLETION_ITEM_RESOLVE, "", "label"},
    {BLK_LSP_DOCUMENT_LINK_RESOLVE, "", "range"},
    {BLK_LSP_INLAY_HINT_RESOLVE, "", "position label"},
    {BLK_LSP_TEXT_DOCUMENT_CODE_ACTION, "textDocument range context", ""},
    {BLK_LSP_TEXT_DOCUMENT_CODE_LENS, "textDocument", ""},
    {BLK_LSP_TEXT_DOCUMENT_COLOR_PRESENTATION, "textDocument range", "color"},
    {BLK_LSP_TEXT_DOCUMENT_COMPLETION, "textDocument position", ""},
    {BLK_LSP_TEXT_DOCUMENT_DECLARATION, "textDocument position", ""},
    {BLK_LSP_TEXT_DOCUMENT_DEFINITION, "textDocument position", ""},
    {BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC, "textDocument", ""},
    {BLK_LSP_TEXT_DOCUMENT_DOCUMENT_COLOR, "textDocument", ""},
    {BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT, "textDocument position", ""},
    {BLK_LSP_TEXT_DOCUMENT_DOCUMENT_LINK, "textDocument", ""},
    {BLK_LSP_TEXT_DOCUMENT_DOCUMENT_SYMBOL, "textDocument", ""},
    {BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE, "textDocument", ""},
    {BLK_LSP_TEXT_DOCUMENT_FORMATTING, "textDocument options", ""},
    {BLK_LSP_TEXT_DOCUMENT_HOVER, "textDocument position", ""},
    {BLK_LSP_TEXT_DOCUMENT_IMPLEMENTATION, "textDocument position", ""},
    {BLK_LSP_TEXT_DOCUMENT_INLAY_HINT, "textDocument range", ""},
    {BLK_LSP_TEXT_DOCUMENT_INLINE_COMPLETION, "textDocument position context", ""},
    {BLK_LSP_TEXT_DOCUMENT_INLINE_VALUE, "textDocument range", "context"},
    {BLK_LSP_TEXT_DOCUMENT_LINKED_EDITING_RANGE, "textDocument position", ""},
    {BLK_LSP_TEXT_DOCUMENT_MONIKER, "textDocument position", ""},
    {BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING, "textDocument position ch options", ""},
    {BLK_LSP_TEXT_DOCUMENT_PREPARE_CALL_HIERARCHY, "textDocument position", ""},
    {BLK_LSP_TEXT_DOCUMENT_PREPARE_RENAME, "textDocument position", ""},
    {BLK_LSP_TEXT_DOCUMENT_PREPARE_TYPE_HIERARCHY, "textDocument position", ""},
    {BLK_LSP_TEXT_DOCUMENT_RANGE_FORMATTING, "textDocument range options", ""},
    {BLK_LSP_TEXT_DOCUMENT_RANGES_FORMATTING, "textDocument ranges options", ""},
    {BLK_LSP_TEXT_DOCUMENT_REFERENCES, "textDocument position context", ""},
    {BLK_LSP_TEXT_DOCUMENT_RENAME, "textDocument position newName", ""},
    {BLK_LSP_TEXT_DOCUMENT_SELECTION_RANGE, "textDocument positions", ""},
    {BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL, "textDocument", ""},
    {BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL_DELTA, "textDocument previousResultId", ""},
    {BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_RANGE, "textDocument range", ""},
    {BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP, "textDocument position", ""},
    {BLK_LSP_TEXT_DOCUMENT_TYPE_DEFINITION, "textDocument position", ""},
    {BLK_LSP_TEXT_DOCUMENT_WILL_SAVE, "textDocument reason", ""},
    {BLK_LSP_TEXT_DOCUMENT_WILL_SAVE_WAIT_UNTIL, "textDocument reason", ""},
    {BLK_LSP_TYPE_HIERARCHY_SUBTYPES, "", "item"},
    {BLK_LSP_TYPE_HIERARCHY_SUPERTYPES, "", "item"},
    {BLK_LSP_WINDOW_WORK_DONE_PROGRESS_CANCEL, "", "token"},
    {BLK_LSP_WORKSPACE_DIAGNOSTIC, "previousResultIds", ""},
    {BLK_LSP_WORKSPACE_DID_CHANGE_CONFIGURATION, "", "settings"},
    {BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES, "", "changes"},
    {BLK_LSP_WORKSPACE_DID_CHANGE_WORKSPACE_FOLDERS, "", "event"},
    {BLK_LSP_WORKSPACE_DID_CREATE_FILES, "", "files"},
    {BLK_LSP_WORKSPACE_DID_DELETE_FILES, "", "files"},
    {BLK_LSP_WORKSPACE_DID_RENAME_FILES, "", "files"},
    {BLK_LSP_WORKSPACE_EXECUTE_COMMAND, "", "command"},
    {BLK_LSP_WORKSPACE_SYMBOL, "query", ""},
    {BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT, "uri", ""},
    {BLK_LSP_WORKSPACE_WILL_CREATE_FILES, "", "files"},
    {BLK_LSP_WORKSPACE_WILL_DELETE_FILES, "", "files"},
    {BLK_LSP_WORKSPACE_WILL_RENAME_FILES, "", "files"},
    {BLK_LSP_WORKSPACE_SYMBOL_RESOLVE, "", "name kind location"},
};

// Whether the last message has all of these keys, with a space between them.
static bool has_keys(const char *keys) {
    char path[64];
    while (*keys != '\0') {
        const size_t bytes = strcspn(keys, " ");
        (void)snprintf(path, sizeof(path), "params.%.*s", (int32_t)bytes, keys);
        if (server_at(&world, path) == BK_JSON_NONE) return false;
        keys += bytes + (keys[bytes] == ' ' ? 1U : 0U);
    }
    return true;
}

// Nothing goes without a key that the protocol always wants.
static void what_is_needed(void) {
    bool is_there[BK_LSP_METHODS_COUNT] = {false};
    const blk_range range = {.start = 0, .end = 1};
    blk_lsp_question question = {
        .size = sizeof(question), .end = 1, .ranges = &range, .ranges_count = 1};
    for (uint32_t index = 0; index < sizeof(needs) / sizeof(needs[0]); index += 1) {
        const bk_lsp_method *method = bk_lsp_method_get(needs[index].method);
        (void)printf("  %s\n", method->name); // The last one is the one that failed.
        begin_with(needs[index].method);
        if (needs[index].method == BLK_LSP_WORKSPACE_DID_CHANGE_WATCHED_FILES) {
            say("client/registerCapability", 5, "params",
                "{'registrations':[{'id':'a','method':'workspace/didChangeWatchedFiles'}]}");
            TEST_CHECK(server_event(&world).kind == BLK_LSP_TOLD);
            server_expect(&world, NULL);
        }
        is_there[needs[index].method] = true;
        const bool has_document = bk_lsp_question_shape(needs[index].method) != BK_LSP_SHAPE_FREE;
        question.method = needs[index].method;
        question.document = has_document ? number : 0;
        question.json = (blk_piece){.text = NULL};
        uint32_t request = 0;
        uint32_t *into = method->is_request ? &request : NULL;
        const bool is_of_app = needs[index].of_app[0] != '\0';
        TEST_CHECK(
            blk_lsp_question_ask(world.lsp, &question, into) == (is_of_app ? BLK_INVALID : BLK_OK));
        if (is_of_app) {
            TEST_CHECK(!server_next(&world));
            question.json = piece("\"a\":1");
            TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, into) == BLK_OK);
        }
        server_expect(&world, method->name);
        TEST_CHECK(has_keys(needs[index].keys));
        end();
    }
    // Any other one is not for this function.
    begin("{" SYNC "}");
    for (uint32_t method = 0; method < BK_LSP_METHODS_COUNT; method += 1) {
        if (is_there[method]) continue;
        uint32_t request = 0;
        question = (blk_lsp_question){.size = sizeof(question), .method = method};
        TEST_CHECK(blk_lsp_question_ask(world.lsp, &question, &request) == BLK_INVALID);
    }
    end();
}

static void expect(uint32_t method) {
    server_expect(&world, bk_lsp_method_get(method)->name);
    is_seen[method] = true;
}

// What the client writes by itself, from the start of a server to its end.
static void a_life(void) {
    server_open(&world, 0, 0);
    const blk_lsp_start start = {.size = sizeof(start)};
    TEST_CHECK(blk_lsp_start_server(world.lsp, &start) == BLK_OK);
    expect(BLK_LSP_INITIALIZE);
    say(NULL, (int32_t)server_number(&world, "id"), "result",
        "{'capabilities':{'hoverProvider':true," SYNC "}}");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_READY);
    expect(BLK_LSP_INITIALIZED);
    blk_lsp_destroy(world.lsp);

    begin("{'hoverProvider':true," SYNC
          ",'notebookDocumentSync':{'notebookSelector':[{'notebook':'*'}],'save':true}}");
    expect(BLK_LSP_TEXT_DOCUMENT_DID_OPEN);
    const blk_edit edit = {.start = 0, .end = 1};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    TEST_CHECK(blk_lsp_document_changed(world.lsp, number) == BLK_OK);
    expect(BLK_LSP_TEXT_DOCUMENT_DID_CHANGE);
    const blk_lsp_question saving = {
        .size = sizeof(saving), .method = BLK_LSP_TEXT_DOCUMENT_WILL_SAVE, .document = number};
    TEST_CHECK(blk_lsp_question_ask(world.lsp, &saving, NULL) == BLK_OK);
    expect(BLK_LSP_TEXT_DOCUMENT_WILL_SAVE);
    TEST_CHECK(blk_lsp_document_saved(world.lsp, number) == BLK_OK);
    expect(BLK_LSP_TEXT_DOCUMENT_DID_SAVE);
    const row hover = {.method = BLK_LSP_TEXT_DOCUMENT_HOVER};
    uint32_t request = 0;
    TEST_CHECK(ask(&hover, &request) == BLK_OK);
    expect(BLK_LSP_TEXT_DOCUMENT_HOVER);
    TEST_CHECK(blk_lsp_cancel(world.lsp, request) == BLK_OK);
    expect(BLK_LSP_CANCEL_REQUEST);
    blk_lsp_document_close(world.lsp, number);
    expect(BLK_LSP_TEXT_DOCUMENT_DID_CLOSE);
    blk_lsp_cell cell = {.document = document,
        .address = piece("cell:a"),
        .language = piece("c"),
        .kind = BLK_LSP_CELL_CODE};
    const blk_lsp_notebook notebook = {.size = sizeof(notebook),
        .cells_count = 1,
        .cells = &cell,
        .address = piece("file:///b.nb"),
        .type = piece("jupyter")};
    TEST_CHECK(blk_lsp_notebook_open(world.lsp, &notebook, &number) == BLK_OK);
    expect(BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN);
    blk_lsp_document_close(world.lsp, cell.number);
    expect(BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE);
    TEST_CHECK(blk_lsp_notebook_saved(world.lsp, number) == BLK_OK);
    expect(BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE);
    blk_lsp_notebook_close(world.lsp, number);
    expect(BLK_LSP_NOTEBOOK_DOCUMENT_DID_CLOSE);
    TEST_CHECK(blk_lsp_stop_server(world.lsp) == BLK_OK);
    expect(BLK_LSP_SHUTDOWN);
    say(NULL, (int32_t)server_number(&world, "id"), "result", "null");
    TEST_CHECK(server_event(&world).kind == BLK_LSP_STOPPED);
    expect(BLK_LSP_EXIT);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    blk_lsp_destroy(world.lsp);
    TEST_CHECK(world.memory.alive == 0);
}

// The table of the repository says the same as this program, and nothing is left.
static void as_the_table_says(void) {
    static uint8_t text[1U << 16U];
    static bk_json_node nodes[8192];
    FILE *file = fopen(TEST_PARITY_FOLDER "/lsp.json", "rb");
    TEST_CHECK(file != NULL);
    const size_t bytes = fread(text, 1, sizeof(text), file);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(bytes > 0 && bytes < sizeof(text));
    bk_json json = {.text = text, .nodes = nodes, .text_bytes = (uint32_t)bytes, .nodes_max = 8192};
    TEST_CHECK(bk_json_read(&json) == BK_JSON_OK);
    const uint32_t methods = bk_json_member(&json, 0, "methods");
    TEST_CHECK(json.nodes[methods].count == BK_LSP_METHODS_COUNT);
    uint32_t line = bk_json_first(&json, methods);
    for (uint32_t method = 0; method < BK_LSP_METHODS_COUNT; method += 1) {
        const char *name = bk_lsp_method_get(method)->name;
        TEST_CHECK(bk_json_is_text(&json, bk_json_member(&json, line, "method"), name));
        const bool is_done = bk_json_is_text(&json, bk_json_member(&json, line, "state"), "done");
        if (is_done != is_seen[method]) (void)fprintf(stderr, "%s\n", name);
        TEST_CHECK(is_done == is_seen[method]);
        TEST_CHECK(is_done);
        line = json.nodes[line].next;
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_is_asked),
        TEST_CASE(what_is_told),
        TEST_CASE(what_a_server_says),
        TEST_CASE(what_is_needed),
        TEST_CASE(a_life),
        TEST_CASE(as_the_table_says),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
