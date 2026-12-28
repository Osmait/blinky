#define BLK_UNSTABLE
#include "lsp/offers.h"

#include "base/arena.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/capabilities.h"
#include "lsp/filter.h"
#include "lsp/json.h"
#include "lsp/method.h"
#include "lsp/offers_model.h"
#include "lsp/write.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEXT_BYTES_MAX 65536U
#define NODES_MAX 8192U

static uint8_t text[TEXT_BYTES_MAX];
static bk_json_node nodes[NODES_MAX];

static bk_json read_json(const char *body) {
    const size_t bytes = strlen(body);
    TEST_CHECK(bytes < sizeof(text));
    for (size_t at = 0; at < bytes; at += 1) {
        text[at] = body[at] == '\'' ? (uint8_t)'"' : (uint8_t)body[at];
    }
    bk_json json = {
        .text = text, .nodes = nodes, .text_bytes = (uint32_t)bytes, .nodes_max = NODES_MAX};
    TEST_CHECK(bk_json_read(&json) == BK_JSON_OK);
    return json;
}

static _Alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[65536];

static bk_lsp_offers offers_of(const char *capabilities, bool is_good) {
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_lsp_offers self = bk_lsp_offers_create(&arena, 4);
    const bk_json json = read_json(capabilities);
    TEST_CHECK(bk_lsp_offers_start(&self, &json, 0) == is_good);
    return self;
}

static void every_method_has_its_number(void) {
    for (uint32_t method = 0; method < BK_LSP_METHODS_COUNT; method += 1) {
        const char *name = bk_lsp_method_get(method)->name;
        const uint32_t bytes = (uint32_t)strlen(name);
        TEST_CHECK(bk_lsp_method_find((const uint8_t *)name, bytes) == method);
        TEST_CHECK(bk_lsp_method_find((const uint8_t *)name, bytes - 1U) != method);
    }
    static const uint8_t longer[] = "textDocument/hover\0";
    TEST_CHECK(bk_lsp_method_find(longer, 18) == BLK_LSP_TEXT_DOCUMENT_HOVER);
    TEST_CHECK(bk_lsp_method_find(longer, 19) == BK_LSP_METHODS_COUNT);
    TEST_CHECK(bk_lsp_method_find(NULL, 0) == BK_LSP_METHODS_COUNT);
}

static void how_it_wants_the_changes(void) {
    static const struct {
        const char *capabilities;
        bk_lsp_sync_kind sync;
        bool opens;
        bool saves;
        bool wants_text;
    } rows[] = {
        {"{}", BK_LSP_SYNC_NONE, false, false, false},
        {"{'textDocumentSync':0}", BK_LSP_SYNC_NONE, false, false, false},
        {"{'textDocumentSync':1}", BK_LSP_SYNC_FULL, true, true, false},
        {"{'textDocumentSync':2}", BK_LSP_SYNC_CHANGES, true, true, false},
        {"{'textDocumentSync':{'openClose':true,'change':2}}", BK_LSP_SYNC_CHANGES, true, false,
            false},
        {"{'textDocumentSync':{'openClose':true,'change':1,'save':{'includeText':true}}}",
            BK_LSP_SYNC_FULL, true, true, true},
        {"{'textDocumentSync':{'openClose':false,'save':true}}", BK_LSP_SYNC_NONE, false, true,
            false},
    };
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        const bk_lsp_offers self = offers_of(rows[index].capabilities, true);
        TEST_CHECK(self.sync == rows[index].sync);
        TEST_CHECK(self.has[BLK_LSP_TEXT_DOCUMENT_DID_OPEN] == rows[index].opens);
        TEST_CHECK(self.has[BLK_LSP_TEXT_DOCUMENT_DID_CLOSE] == rows[index].opens);
        TEST_CHECK(self.has[BLK_LSP_TEXT_DOCUMENT_DID_SAVE] == rows[index].saves);
        TEST_CHECK(self.wants_text_saved == rows[index].wants_text);
        const bool changes = self.has[BLK_LSP_TEXT_DOCUMENT_DID_CHANGE];
        TEST_CHECK(changes == (rows[index].sync != BK_LSP_SYNC_NONE));
    }
}

static void what_it_counts_in(void) {
    TEST_CHECK(offers_of("{}", true).encoding == BLK_ENCODING_UTF16);
    TEST_CHECK(offers_of("{'positionEncoding':'utf-8'}", true).encoding == BLK_ENCODING_UTF8);
    TEST_CHECK(offers_of("{'positionEncoding':'utf-16'}", true).encoding == BLK_ENCODING_UTF16);
    TEST_CHECK(offers_of("{'positionEncoding':'utf-32'}", true).encoding == BLK_ENCODING_UTF32);
    (void)offers_of("{'positionEncoding':'ascii'}", false);
}

static void what_it_has(void) {
    const bk_lsp_offers self = offers_of(
        "{'hoverProvider':false,'definitionProvider':null,'referencesProvider':{},"
        "'completionProvider':{'resolveProvider':true},'codeLensProvider':{},"
        "'semanticTokensProvider':{'full':{'delta':true},'legend':{}},"
        "'typeHierarchyProvider':true,'renameProvider':{'prepareProvider':true},"
        "'workspace':{'fileOperations':{'didRename':{}}}}",
        true);
    static const struct {
        uint32_t method;
        bool is_there;
    } rows[] = {
        {BLK_LSP_TEXT_DOCUMENT_HOVER, false},
        {BLK_LSP_TEXT_DOCUMENT_DEFINITION, false},
        {BLK_LSP_TEXT_DOCUMENT_REFERENCES, true},
        {BLK_LSP_TEXT_DOCUMENT_COMPLETION, true},
        {BLK_LSP_COMPLETION_ITEM_RESOLVE, true},
        {BLK_LSP_TEXT_DOCUMENT_CODE_LENS, true},
        {BLK_LSP_CODE_LENS_RESOLVE, false},
        {BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL, true},
        {BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL_DELTA, true},
        {BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_RANGE, false},
        {BLK_LSP_TYPE_HIERARCHY_SUBTYPES, true},
        {BLK_LSP_TEXT_DOCUMENT_RENAME, true},
        {BLK_LSP_TEXT_DOCUMENT_PREPARE_RENAME, true},
        {BLK_LSP_WORKSPACE_DID_RENAME_FILES, true},
        {BLK_LSP_WORKSPACE_DID_CREATE_FILES, false},
        {BLK_LSP_SHUTDOWN, true},
    };
    for (uint32_t index = 0; index < sizeof(rows) / sizeof(rows[0]); index += 1) {
        TEST_CHECK(bk_lsp_offers_has(&self, rows[index].method) == rows[index].is_there);
    }
}

// The options of each provider, and with which name a server registers them later.
static const struct {
    const char *provider;
    const char *method;
    const char *options;
} later[] = {
    {"completionProvider", "textDocument/completion", "{'resolveProvider':true}"},
    {"completionProvider", "textDocument/completion", "{'resolveProvider':false}"},
    {"completionProvider", "textDocument/completion", "{}"},
    {"codeActionProvider", "textDocument/codeAction", "{'resolveProvider':true}"},
    {"codeLensProvider", "textDocument/codeLens", "{'resolveProvider':true}"},
    {"inlayHintProvider", "textDocument/inlayHint", "{'resolveProvider':true}"},
    {"documentLinkProvider", "textDocument/documentLink", "{'resolveProvider':true}"},
    {"workspaceSymbolProvider", "workspace/symbol", "{'resolveProvider':true}"},
    {"renameProvider", "textDocument/rename", "{'prepareProvider':true}"},
    {"callHierarchyProvider", "textDocument/prepareCallHierarchy", "{}"},
    {"typeHierarchyProvider", "textDocument/prepareTypeHierarchy", "{}"},
    {"semanticTokensProvider", "textDocument/semanticTokens", "{'full':{'delta':true}}"},
    {"semanticTokensProvider", "textDocument/semanticTokens", "{'full':true,'range':true}"},
    {"semanticTokensProvider", "textDocument/semanticTokens", "{'range':{}}"},
    {"semanticTokensProvider", "textDocument/semanticTokens", "{'full':false}"},
    {"colorProvider", "textDocument/documentColor", "{}"},
    {"diagnosticProvider", "textDocument/diagnostic", "{'workspaceDiagnostics':true}"},
    {"diagnosticProvider", "textDocument/diagnostic", "{'workspaceDiagnostics':false}"},
    {"documentRangeFormattingProvider", "textDocument/rangeFormatting", "{'rangesSupport':true}"},
    {"hoverProvider", "textDocument/hover", "{}"},
};

static uint32_t offers_count(const bk_lsp_offers *self) {
    uint32_t count = 0;
    for (uint32_t method = 0; method < BK_LSP_METHODS_COUNT; method += 1) {
        count += bk_lsp_offers_has(self, method) ? 1U : 0U;
    }
    return count;
}

// The same options give the same methods when it starts and later, and all of them go with their
// registration.
static void said_later(void) {
    const bk_lsp_offers none = offers_of("{}", true);
    const uint32_t always = offers_count(&none);
    for (uint32_t index = 0; index < sizeof(later) / sizeof(later[0]); index += 1) {
        char json[256];
        (void)snprintf(
            json, sizeof(json), "{'%s':%s}", later[index].provider, later[index].options);
        bool wanted[BK_LSP_METHODS_COUNT];
        const bk_lsp_offers first = offers_of(json, true);
        for (uint32_t method = 0; method < BK_LSP_METHODS_COUNT; method += 1) {
            wanted[method] = bk_lsp_offers_has(&first, method);
        }
        bk_lsp_offers self = offers_of("{}", true);
        (void)snprintf(json, sizeof(json),
            "{'registrations':[{'id':'a','method':'%s','registerOptions':%s}]}",
            later[index].method, later[index].options);
        bk_json read = read_json(json);
        TEST_CHECK(bk_lsp_offers_add(&self, &read, 0));
        for (uint32_t method = 0; method < BK_LSP_METHODS_COUNT; method += 1) {
            if (bk_lsp_offers_has(&self, method) == wanted[method]) continue;
            (void)fprintf(stderr, "%s with %s: %s\n", later[index].method, later[index].options,
                bk_lsp_method_get(method)->name);
            TEST_CHECK(false);
        }
        read = read_json("{'unregisterations':[{'id':'a'}]}");
        TEST_CHECK(bk_lsp_offers_remove(&self, &read, 0));
        TEST_CHECK(offers_count(&self) == always);
    }
    // Without options, and with a method that is only a part of what others bring.
    bk_lsp_offers self = offers_of("{}", true);
    bk_json read = read_json("{'registrations':[{'id':'a','method':'textDocument/completion'},"
                             "{'id':'b','method':'textDocument/didOpen'}]}");
    TEST_CHECK(bk_lsp_offers_add(&self, &read, 0));
    TEST_CHECK(bk_lsp_offers_has(&self, BLK_LSP_TEXT_DOCUMENT_COMPLETION));
    TEST_CHECK(bk_lsp_offers_has(&self, BLK_LSP_TEXT_DOCUMENT_DID_OPEN));
    TEST_CHECK(offers_count(&self) == always + 2U);
}

static bk_lsp_wanted wants(const bk_lsp_offers *self, const char *type, const char *language) {
    static const char address[] = "file:///a/b.nb";
    bk_lsp_address read;
    TEST_CHECK(bk_lsp_address_read(
        &read, (blk_piece){.text = (const uint8_t *)address, .text_bytes = sizeof(address) - 1U}));
    return bk_lsp_offers_wants(self, &read,
        (blk_piece){.text = (const uint8_t *)type, .text_bytes = strlen(type)},
        (blk_piece){.text = (const uint8_t *)language, .text_bytes = strlen(language)});
}

static bool choice_add(bk_lsp_offers *self, const char *id, const char *options) {
    static char params[BK_LSP_CHOICE_BYTES_MAX * 2U];
    const int32_t bytes = snprintf(params, sizeof(params),
        "{'registrations':[{'id':'%s','method':'notebookDocument/sync','registerOptions':%s}]}", id,
        options);
    TEST_CHECK(bytes > 0 && (size_t)bytes < sizeof(params));
    const bk_json json = read_json(params);
    return bk_lsp_offers_add(self, &json, 0);
}

// What is left out when it is registered is not a mistake when it is taken back.
static char id_of(char name) {
    return name >= 'A' && name <= 'Z' ? (char)(name - 'A' + 'a') : name;
}

static const char *method_of(char name) {
    return name == id_of(name) ? "textDocument/hover" : "textDocument/formatting";
}

// Several of them go at once, in any order, and the ones that stay keep theirs. A capital is the
// same name for another method, and only the one that is said goes.
static void some_go_and_the_others_stay(void) {
    static const char names[] = "abAc";
    static const struct {
        const char *gone;
        const char *left;
        bool are_all;
    } rows[] = {{"", "abAc", true}, {"a", "bAc", true}, {"A", "abc", true}, {"cA", "ab", true},
        {"aA", "bc", true}, {"Aa", "bc", true}, {"cba", "A", true}, {"abAc", "", true},
        {"cAab", "", true}, {"bxc", "aA", false}, {"aAa", "bc", false}, {"bb", "aAc", false},
        {"B", "abAc", false}};
    for (uint32_t row = 0; row < sizeof(rows) / sizeof(rows[0]); row += 1) {
        char body[512];
        bk_lsp_offers self = offers_of("{}", true);
        for (uint32_t index = 0; names[index] != '\0'; index += 1) {
            (void)snprintf(body, sizeof(body), "{'registrations':[{'id':'%c','method':'%s'}]}",
                id_of(names[index]), method_of(names[index]));
            const bk_json json = read_json(body);
            TEST_CHECK(bk_lsp_offers_add(&self, &json, 0));
        }
        size_t bytes = (size_t)snprintf(body, sizeof(body), "{'unregisterations':[");
        for (const char *name = rows[row].gone; *name != '\0'; name += 1) {
            bytes += (size_t)snprintf(&body[bytes], sizeof(body) - bytes,
                "%s{'id':'%c','method':'%s'}", name == rows[row].gone ? "" : ",", id_of(*name),
                method_of(*name));
        }
        (void)snprintf(&body[bytes], sizeof(body) - bytes, "]}");
        const bk_json json = read_json(body);
        TEST_CHECK(bk_lsp_offers_remove(&self, &json, 0) == rows[row].are_all);
        TEST_CHECK(self.registrations_count == strlen(rows[row].left));
        for (uint32_t index = 0; index < self.registrations_count; index += 1) {
            const char left = rows[row].left[index];
            TEST_CHECK(self.registrations[index].id[0] == (uint8_t)id_of(left));
            const uint32_t method = left == id_of(left) ? BLK_LSP_TEXT_DOCUMENT_HOVER
                                                        : BLK_LSP_TEXT_DOCUMENT_FORMATTING;
            TEST_CHECK(self.registrations[index].method == method);
        }
    }
}

static void any_order_is_as_a_list(void) {
    uint8_t bytes[400];
    test_random random = {.state = 1};
    for (uint32_t run = 0; run < 400; run += 1) {
        for (uint32_t at = 0; at < sizeof(bytes); at += 1) {
            bytes[at] = (uint8_t)(test_random_next(&random) >> 8U);
        }
        offers_model_run(bytes, sizeof(bytes));
    }
}

static void what_was_left_out(void) {
    static const char *const left_out[] = {"experimental/x", "", "notebookDocument/didOpen",
        "notebookDocument/didChange", "notebookDocument/didSave", "notebookDocument/didClose"};
    static const char *const known[] = {
        "textDocument/hover", "textDocument/semanticTokens", "notebookDocument/sync"};
    static char params[256];
    bk_lsp_offers self = offers_of("{}", true);
    bk_json json;
    for (uint32_t index = 0; index < sizeof(left_out) / sizeof(left_out[0]); index += 1) {
        (void)snprintf(params, sizeof(params),
            "{'registrations':[{'id':'h','method':'textDocument/hover'},{'id':'c','method':'%s'}]}",
            left_out[index]);
        json = read_json(params);
        TEST_CHECK(bk_lsp_offers_add(&self, &json, 0) && self.registrations_count == 1);
        (void)snprintf(params, sizeof(params),
            "{'unregisterations':[{'id':'c','method':'%s'},{'id':'h',"
            "'method':'textDocument/hover'}]}",
            left_out[index]);
        json = read_json(params);
        TEST_CHECK(bk_lsp_offers_remove(&self, &json, 0) && self.registrations_count == 0);
    }
    // Nobody registered these.
    for (uint32_t index = 0; index < sizeof(known) / sizeof(known[0]); index += 1) {
        (void)snprintf(params, sizeof(params), "{'unregisterations':[{'id':'c','method':'%s'}]}",
            known[index]);
        json = read_json(params);
        TEST_CHECK(!bk_lsp_offers_remove(&self, &json, 0));
    }
    static const char *const wrong[] = {"{'unregisterations':[{'id':'c'}]}",
        "{'unregisterations':[{'id':'c','method':7}]}",
        "{'unregisterations':[{'id':7,'method':'x/y'}]}", "{'unregisterations':[7]}"};
    for (uint32_t index = 0; index < sizeof(wrong) / sizeof(wrong[0]); index += 1) {
        json = read_json(wrong[index]);
        TEST_CHECK(!bk_lsp_offers_remove(&self, &json, 0));
    }
}

// Which notebooks a server wants, and that no choice stays when its registration goes.
static void which_notebooks(void) {
    bk_lsp_offers self = offers_of("{'notebookDocumentSync':{'notebookSelector':["
                                   "{'notebook':{'notebookType':'a'},'cells':[{'language':'c'}]},"
                                   "{'notebook':'b'},7,{},{'notebook':8}]}}",
        true);
    TEST_CHECK(bk_lsp_offers_has(&self, BLK_LSP_NOTEBOOK_DOCUMENT_DID_OPEN));
    TEST_CHECK(bk_lsp_offers_has(&self, BLK_LSP_NOTEBOOK_DOCUMENT_DID_CHANGE));
    TEST_CHECK(!bk_lsp_offers_has(&self, BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE));
    TEST_CHECK(wants(&self, "a", "c") == BK_LSP_WANTED_CELL);
    TEST_CHECK(wants(&self, "a", "d") == BK_LSP_WANTED_NOTEBOOK);
    TEST_CHECK(wants(&self, "a", "") == BK_LSP_WANTED_NOTEBOOK);
    TEST_CHECK(wants(&self, "b", "d") == BK_LSP_WANTED_CELL);
    TEST_CHECK(wants(&self, "b", "") == BK_LSP_WANTED_CELL);
    TEST_CHECK(wants(&self, "e", "c") == BK_LSP_WANTED_NOT);
    // One of its methods alone does not say which notebooks.
    bk_json json = read_json("{'registrations':[{'id':'x','method':'notebookDocument/didOpen'}]}");
    TEST_CHECK(bk_lsp_offers_add(&self, &json, 0) && self.registrations_count == 0);
    // There are three places left, and what does not fit is refused.
    static char large[BK_LSP_CHOICE_BYTES_MAX + 64U];
    (void)snprintf(large, sizeof(large), "{'notebookSelector':[{'notebook':'%0*u'}]}",
        (int32_t)BK_LSP_CHOICE_BYTES_MAX, 0U);
    for (uint32_t round = 0; round < 5; round += 1) {
        TEST_CHECK(choice_add(&self, "1", "{'notebookSelector':[{'notebook':'e'}],'save':true}"));
        TEST_CHECK(!choice_add(&self, "2", large));
        TEST_CHECK(!choice_add(&self, "2", "{}"));
        TEST_CHECK(choice_add(&self, "2", "{'notebookSelector':[]}"));
        TEST_CHECK(choice_add(&self, "3", "{'notebookSelector':[]}"));
        TEST_CHECK(!choice_add(&self, "4", "{'notebookSelector':[]}"));
        TEST_CHECK(bk_lsp_offers_has(&self, BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE));
        TEST_CHECK(wants(&self, "e", "c") == BK_LSP_WANTED_CELL);
        json = read_json("{'unregisterations':[{'id':'1'},{'id':'2'},{'id':'3'}]}");
        TEST_CHECK(bk_lsp_offers_remove(&self, &json, 0));
        TEST_CHECK(!bk_lsp_offers_has(&self, BLK_LSP_NOTEBOOK_DOCUMENT_DID_SAVE));
        TEST_CHECK(wants(&self, "e", "c") == BK_LSP_WANTED_NOT);
    }
    // If one of several is wrong, none is there, and their places are free.
    json = read_json("{'registrations':[{'id':'1','method':'notebookDocument/sync',"
                     "'registerOptions':{'notebookSelector':[]}},{'id':7}]}");
    for (uint32_t round = 0; round < 5; round += 1) {
        TEST_CHECK(!bk_lsp_offers_add(&self, &json, 0) && self.registrations_count == 0);
    }
    TEST_CHECK(choice_add(&self, "1", "{'notebookSelector':[]}"));
}

// Follows a path with points.
static uint32_t follow(const bk_json *json, uint32_t node, const char *path) {
    char key[96];
    uint32_t bytes = 0;
    for (; *path != '\0'; path += 1) {
        TEST_CHECK(bytes + 1U < sizeof(key));
        if (*path != '.') {
            key[bytes] = *path;
            bytes += 1;
        }
        if (*path != '.' && path[1] != '\0') continue;
        key[bytes] = '\0';
        bytes = 0;
        node = bk_json_member(json, node, key);
    }
    return node;
}

// The client says that it can do all that the list of the protocol asks for.
static void what_the_client_can_do(void) {
    static uint8_t out[TEXT_BYTES_MAX];
    static uint8_t list[TEXT_BYTES_MAX];
    static bk_json_node list_nodes[NODES_MAX];
    bk_lsp_write write = bk_lsp_write_create(out, sizeof(out));
    bk_lsp_write_begin(&write);
    bk_lsp_capabilities_write(&write, (blk_piece){.text = NULL}, true);
    TEST_CHECK(bk_lsp_write_end(&write));
    uint32_t bytes = 0;
    const char *message = (const char *)bk_lsp_write_pending(&write, &bytes);
    TEST_CHECK(bytes < sizeof(out));
    out[bytes] = '\0';
    const bk_json own = read_json(strstr(message, "{"));

    FILE *file = fopen(TEST_PARITY_FOLDER "/lsp.json", "rb");
    TEST_CHECK(file != NULL);
    const size_t list_bytes = fread(list, 1, sizeof(list), file);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(list_bytes > 0 && list_bytes < sizeof(list));
    bk_json json = {.text = list,
        .nodes = list_nodes,
        .text_bytes = (uint32_t)list_bytes,
        .nodes_max = NODES_MAX};
    TEST_CHECK(bk_json_read(&json) == BK_JSON_OK);
    const uint32_t methods = bk_json_member(&json, 0, "methods");
    uint32_t row = bk_json_first(&json, methods);
    uint32_t missing = 0;
    for (uint32_t index = 0; index < json.nodes[methods].count; index += 1) {
        const uint32_t client = bk_json_member(&json, row, "client");
        row = json.nodes[row].next;
        if (client == BK_JSON_NONE) continue;
        char path[96] = {0};
        TEST_CHECK(json.nodes[client].count < sizeof(path));
        (void)memcpy(path, &list[json.nodes[client].start], json.nodes[client].count);
        if (follow(&own, 0, path) != BK_JSON_NONE) continue;
        (void)fprintf(stderr, "the client does not say %s\n", path);
        missing += 1;
    }
    TEST_CHECK(missing == 0);
    // The values that a list may say once for all of its items are only the ones that
    // `blk_lsp_proposals_get` gives with each one: what goes back to the server is the item alone.
    char usual_path[] = "textDocument.completion.completionList.itemDefaults";
    const uint32_t usual = follow(&own, 0, usual_path);
    TEST_CHECK(bk_json_is(&own, usual, BK_JSON_ARRAY) && own.nodes[usual].count == 3);
    uint32_t one = bk_json_first(&own, usual);
    for (uint32_t index = 0; index < own.nodes[usual].count; index += 1) {
        TEST_CHECK(bk_json_is_text(&own, one, "editRange") ||
                   bk_json_is_text(&own, one, "insertTextFormat") ||
                   bk_json_is_text(&own, one, "insertTextMode"));
        one = own.nodes[one].next;
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_method_has_its_number),
        TEST_CASE(how_it_wants_the_changes),
        TEST_CASE(what_it_counts_in),
        TEST_CASE(what_it_has),
        TEST_CASE(said_later),
        TEST_CASE(some_go_and_the_others_stay),
        TEST_CASE(any_order_is_as_a_list),
        TEST_CASE(what_was_left_out),
        TEST_CASE(which_notebooks),
        TEST_CASE(what_the_client_can_do),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
