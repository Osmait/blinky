// Asks what `oracle/globs.mjs` asked Monaco, which says there how the file is.
//
// Usage: lsp_glob_replay [FILE]
#define BLK_UNSTABLE
#include "blinky.h"
#include "lsp/glob.h"
#include "lsp/json.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LINE_BYTES_MAX 65536U
#define NODES_MAX 256U

static blk_piece piece_of(const bk_json *json, uint32_t node) {
    TEST_CHECK(bk_json_is(json, node, BK_JSON_STRING));
    return (blk_piece){
        .text = &json->text[json->nodes[node].start], .text_bytes = json->nodes[node].count};
}

int main(int count, char **arguments) {
    static char line[LINE_BYTES_MAX];
    static bk_json_node nodes[NODES_MAX];
    const char *name = count > 1 ? arguments[1] : TEST_PARITY_FOLDER "/recorded/globs.jsonl";
    FILE *file = fopen(name, "rb");
    TEST_CHECK(file != NULL);
    uint32_t asked = 0;
    uint32_t wrong = 0;
    while (fgets(line, sizeof(line), file) != NULL) {
        bk_json json = {.text = (uint8_t *)line,
            .nodes = nodes,
            .text_bytes = (uint32_t)strlen(line),
            .nodes_max = NODES_MAX};
        TEST_CHECK(bk_json_read(&json) == BK_JSON_OK);
        const uint32_t pattern = bk_json_first(&json, 0);
        const uint32_t paths = nodes[pattern].next;
        const blk_piece answer = piece_of(&json, nodes[paths].next);
        TEST_CHECK(answer.text_bytes == nodes[paths].count);
        uint32_t path = paths + 1U;
        for (uint32_t index = 0; index < nodes[paths].count; index += 1) {
            const blk_piece one = piece_of(&json, path);
            const bool is = bk_lsp_glob_matches(piece_of(&json, pattern), one);
            path = nodes[path].next;
            asked += 1;
            if (is == (answer.text[index] == '1')) continue;
            wrong += 1;
            if (wrong > 20) continue;
            const blk_piece of = piece_of(&json, pattern);
            (void)fprintf(stderr, "%.*s and %.*s: %d\n", (int)of.text_bytes, (const char *)of.text,
                (int)one.text_bytes, (const char *)one.text, is);
        }
    }
    TEST_CHECK(fclose(file) == 0);
    (void)printf("%u paths, %u wrong\n", asked, wrong);
    TEST_CHECK(asked > 1000);
    TEST_CHECK(wrong == 0);
    return 0;
}
