// The functions of `blinky_lsp.h` that say which files and documents a server is asked about.
#define BLK_UNSTABLE
#include "base/assert.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/answers.h"
#include "lsp/filter.h"
#include "lsp/json.h"
#include "lsp/objects.h" // IWYU pragma: keep, for what is inside of `blk_lsp`

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

uint32_t blk_lsp_pattern_has(const blk_lsp_answer *from, blk_piece address) {
    BK_ASSERT(from != NULL);
    BK_ASSERT(from->lsp != NULL);
    const bk_json *json = &from->lsp->client.json;
    bk_lsp_address read;
    if (from->reserved != 0 || from->value >= json->nodes_count) return 0;
    if (!bk_lsp_is_text(address)) return 0;
    if (!bk_lsp_address_read(&read, address)) return 0;
    return bk_lsp_filter_has_path(json, from->value, &read) ? 1 : 0;
}

uint32_t blk_lsp_selector_score_cell(const blk_lsp_answer *from, blk_piece address,
    blk_piece language, blk_piece notebook, blk_piece type) {
    BK_ASSERT(from != NULL);
    BK_ASSERT(from->lsp != NULL);
    const bk_json *json = &from->lsp->client.json;
    if (from->reserved != 0) return 0;
    if (!bk_lsp_is_text(address) || !bk_lsp_is_text(language)) return 0;
    if (!bk_lsp_is_text(notebook) || !bk_lsp_is_text(type)) return 0;
    bk_lsp_address read;
    bk_lsp_address read_notebook;
    if (from->value >= json->nodes_count || !bk_lsp_address_read(&read, address)) return 0;
    bk_lsp_candidate one = {.address = &read, .language = language, .type = type};
    if (notebook.text_bytes > 0) {
        if (!bk_lsp_address_read(&read_notebook, notebook)) return 0;
        one.notebook = &read_notebook;
    }
    if (bk_json_is(json, from->value, BK_JSON_STRING)) {
        return bk_lsp_filter_score(json, from->value, &one);
    }
    bk_lsp_list list = bk_lsp_list_of(from->lsp, from->value);
    uint32_t best = 0;
    uint32_t filter = 0;
    while (best < 10 && bk_lsp_list_next(&list, &filter)) {
        const uint32_t score = bk_lsp_filter_score(json, filter, &one);
        if (score > best) best = score;
    }
    return best;
}

uint32_t blk_lsp_selector_score(const blk_lsp_answer *from, blk_piece address, blk_piece language) {
    const blk_piece none = {.text = NULL};
    BK_ASSERT(from != NULL);
    BK_ASSERT(from->lsp != NULL);
    return blk_lsp_selector_score_cell(from, address, language, none, none);
}
