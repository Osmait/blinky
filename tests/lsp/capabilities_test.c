// What the client says that it can do when it starts. A server sends only that, so a wrong name
// fails nowhere: something just never comes. All of it is in `capabilities.txt`, a line for each
// thing, and each name is one of the protocol, which `parity/lsp-client.json` has.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_lsp.h"

#include "lsp/json.h"
#include "lsp/server.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_BYTES_MAX 65536U
#define NODES_MAX 1024U
#define PATH_BYTES 160U
#define DEPTH_MAX 8U

typedef struct lines {
    char text[TEXT_BYTES_MAX];
    uint32_t bytes;
} lines;

typedef struct place {
    uint32_t node; // The next key.
    uint32_t left; // Keys that were not seen.
    uint32_t path_bytes;
} place;

static uint32_t file_read(const char *name, uint8_t *text) {
    FILE *file = fopen(name, "rb");
    TEST_CHECK(file != NULL);
    const size_t bytes = fread(text, 1, TEXT_BYTES_MAX - 1U, file);
    TEST_CHECK(fclose(file) == 0);
    TEST_CHECK(bytes > 0 && bytes < TEXT_BYTES_MAX - 1U);
    text[bytes] = '\0';
    return (uint32_t)bytes;
}

static void lines_add(lines *self, const char *text, uint32_t bytes) {
    TEST_CHECK(self->bytes + bytes < sizeof(self->text));
    (void)memcpy(&self->text[self->bytes], text, bytes);
    self->bytes += bytes;
    self->text[self->bytes] = '\0';
}

static bool name_is_known(const bk_json *names, const char *path) {
    const uint32_t list = bk_json_member(names, 0, "names");
    TEST_CHECK(bk_json_is(names, list, BK_JSON_ARRAY));
    uint32_t node = bk_json_first(names, list);
    for (uint32_t index = 0; index < names->nodes[list].count; index += 1) {
        if (bk_json_is_text(names, node, path)) return true;
        node = names->nodes[node].next;
    }
    return false;
}

static void one_add(const bk_json *json, uint32_t node, lines *to) {
    const bk_json_node *one = &json->nodes[node];
    lines_add(to, " ", 1);
    if (one->kind == BK_JSON_TRUE) {
        lines_add(to, "true", 4);
    } else if (one->kind == BK_JSON_FALSE) {
        lines_add(to, "false", 5);
    } else {
        // Nothing else is said, and a list has no list inside.
        TEST_CHECK(one->kind == BK_JSON_NUMBER || one->kind == BK_JSON_STRING);
        lines_add(to, (const char *)&json->text[one->start], one->count);
    }
}

// A value that has no names inside.
static void value_add(const bk_json *json, uint32_t node, lines *to) {
    if (json->nodes[node].kind != BK_JSON_ARRAY) {
        one_add(json, node, to);
        return;
    }
    lines_add(to, " [", 2);
    uint32_t item = bk_json_first(json, node);
    for (uint32_t index = 0; index < json->nodes[node].count; index += 1) {
        one_add(json, item, to);
        item = json->nodes[item].next;
    }
    lines_add(to, " ]", 2);
}

// A line for each value, with its path. Each name on the way has to be one of the protocol.
static void capabilities_write(
    const bk_json *json, uint32_t root, const bk_json *names, lines *to) {
    char path[PATH_BYTES] = {0};
    place places[DEPTH_MAX] = {{.node = root + 1U, .left = json->nodes[root].count}};
    uint32_t depth = 1;
    uint32_t unknown = 0;
    while (depth > 0) {
        place *now = &places[depth - 1U];
        if (now->left == 0) {
            depth -= 1;
            continue;
        }
        const bk_json_node *key = &json->nodes[now->node];
        const uint32_t value = now->node + 1U;
        const uint32_t bytes = now->path_bytes + key->count;
        TEST_CHECK(bytes + 1U < sizeof(path));
        (void)memcpy(&path[now->path_bytes], &json->text[key->start], key->count);
        path[bytes] = '\0';
        if (!name_is_known(names, path)) {
            (void)fprintf(stderr, "the protocol does not have %s\n", path);
            unknown += 1;
        }
        now->node = json->nodes[value].next;
        now->left -= 1;
        if (json->nodes[value].kind == BK_JSON_OBJECT) {
            TEST_CHECK(depth < DEPTH_MAX);
            path[bytes] = '.';
            places[depth] = (place){
                .node = value + 1U, .left = json->nodes[value].count, .path_bytes = bytes + 1U};
            depth += 1;
            continue;
        }
        lines_add(to, path, bytes);
        value_add(json, value, to);
        lines_add(to, "\n", 1);
    }
    TEST_CHECK(unknown == 0);
}

// Says the first line that is another one.
static void lines_are(const lines *now, const char *kept) {
    const char *own = now->text;
    while (*own != '\0' || *kept != '\0') {
        const size_t own_bytes = strcspn(own, "\n");
        const size_t kept_bytes = strcspn(kept, "\n");
        if (own_bytes != kept_bytes || memcmp(own, kept, own_bytes) != 0) {
            (void)fprintf(stderr, "it says:       %.*s\nand it was:    %.*s\n", (int)own_bytes, own,
                (int)kept_bytes, kept);
            test_fail("what the client says is another thing", "tests/lsp/capabilities.txt", 0);
        }
        own += own_bytes + (own[own_bytes] == '\n' ? 1U : 0U);
        kept += kept_bytes + (kept[kept_bytes] == '\n' ? 1U : 0U);
    }
}

// What a client says when an app starts it with these flags.
static void client_says(uint32_t flags, lines *now) {
    static server self;
    static uint8_t names_text[TEXT_BYTES_MAX];
    static bk_json_node nodes[NODES_MAX];
    bk_json names = {.text = names_text, .nodes = nodes, .nodes_max = NODES_MAX};
    names.text_bytes = file_read(TEST_PARITY_FOLDER "/lsp-client.json", names_text);
    TEST_CHECK(bk_json_read(&names) == BK_JSON_OK);
    server_open(&self, 0, 0);
    const blk_lsp_start start = {.size = sizeof(start), .flags = flags};
    TEST_CHECK(blk_lsp_start_server(self.lsp, &start) == BLK_OK);
    server_expect(&self, "initialize");
    const uint32_t root = server_at(&self, "params.capabilities");
    TEST_CHECK(bk_json_is(&self.json, root, BK_JSON_OBJECT));
    now->bytes = 0;
    capabilities_write(&self.json, root, &names, now);
    server_close(&self);
}

static void all_that_the_client_says(void) {
    static lines now;
    static uint8_t kept[TEXT_BYTES_MAX];
    client_says(0, &now);
    // Whoever changes what the client says writes it again with this, and reads what changed.
    const char *write_to = getenv("BLINKY_CAPABILITIES_WRITE");
    if (write_to != NULL) {
        FILE *file = fopen(write_to, "wb");
        TEST_CHECK(file != NULL);
        TEST_CHECK(fwrite(now.text, 1, now.bytes, file) == now.bytes);
        TEST_CHECK(fclose(file) == 0);
    }
    (void)file_read(TEST_SOURCE_FOLDER "/tests/lsp/capabilities.txt", kept);
    lines_are(&now, (const char *)kept);
}

// A server that hears that it can be asked for the problems may send none by itself, so only an app
// that asks says it: these lines more, and nothing else.
static void only_an_app_that_asks_for_problems_says_it(void) {
    static const char *const more[] = {"workspace.diagnostics.refreshSupport true\n",
        "textDocument.diagnostic.dynamicRegistration true\n",
        "textDocument.diagnostic.relatedDocumentSupport true\n"};
    static lines usual;
    static lines asks;
    client_says(0, &usual);
    client_says(BLK_LSP_ASKS_PROBLEMS, &asks);
    for (uint32_t index = 0; index < sizeof(more) / sizeof(more[0]); index += 1) {
        TEST_CHECK(strstr(usual.text, more[index]) == NULL);
        char *there = strstr(asks.text, more[index]);
        TEST_CHECK(there != NULL);
        const size_t bytes = strlen(more[index]);
        (void)memmove(there, &there[bytes], strlen(&there[bytes]) + 1U);
        asks.bytes -= (uint32_t)bytes;
    }
    lines_are(&asks, usual.text);
}

static void other_flags_are_of_another_version(void) {
    static server self;
    server_open(&self, 0, 0);
    const blk_lsp_start start = {.size = sizeof(start), .flags = 2};
    TEST_CHECK(blk_lsp_start_server(self.lsp, &start) == BLK_UNSUPPORTED);
    server_close(&self);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(all_that_the_client_says),
        TEST_CASE(only_an_app_that_asks_for_problems_says_it),
        TEST_CASE(other_flags_are_of_another_version)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
