#define BLK_UNSTABLE
#include "lsp/offers.h"

#include "base/arena.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/capabilities.h"
#include "lsp/json.h"
#include "lsp/method.h"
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

static _Alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[4096];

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

// The client says that it can do all that the list of the protocol asks for, but for these.
static bool is_left_out(const char *path) {
    static const char *const out[] = {"notebookDocument", "notebookDocument.synchronization"};
    for (uint32_t index = 0; index < sizeof(out) / sizeof(out[0]); index += 1) {
        if (strcmp(path, out[index]) == 0) return true;
    }
    return false;
}

static void what_the_client_can_do(void) {
    static uint8_t out[TEXT_BYTES_MAX];
    static uint8_t list[TEXT_BYTES_MAX];
    static bk_json_node list_nodes[NODES_MAX];
    bk_lsp_write write = bk_lsp_write_create(out, sizeof(out));
    bk_lsp_write_begin(&write);
    bk_lsp_capabilities_write(&write);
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
        if (is_left_out(path) || follow(&own, 0, path) != BK_JSON_NONE) continue;
        (void)fprintf(stderr, "the client does not say %s\n", path);
        missing += 1;
    }
    TEST_CHECK(missing == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_method_has_its_number),
        TEST_CASE(how_it_wants_the_changes),
        TEST_CASE(what_it_counts_in),
        TEST_CASE(what_it_has),
        TEST_CASE(what_the_client_can_do),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
