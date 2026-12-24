#define BLK_UNSTABLE
#include "lsp/filter.h"

#include "base/assert.h"
#include "base/memory.h"
#include "blinky.h"
#include "lsp/glob.h"
#include "lsp/json.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Empty if it is no string.
static blk_piece filter_text(const bk_json *json, uint32_t node) {
    BK_ASSERT(json != NULL);
    if (!bk_json_is(json, node, BK_JSON_STRING)) return (blk_piece){.text = NULL};
    const bk_json_node *text = &json->nodes[node];
    BK_ASSERT(text->start <= json->text_bytes);
    return (blk_piece){.text = &json->text[text->start], .text_bytes = text->count};
}

static uint32_t digit_of(uint8_t letter) {
    if (letter >= '0' && letter <= '9') return letter - (uint32_t)'0';
    const uint8_t small = letter | 0x20U;
    return small >= 'a' && small <= 'f' ? small - (uint32_t)'a' + 10U : 16U;
}

uint8_t bk_lsp_address_letter(blk_piece address, uint64_t *at) {
    BK_ASSERT(*at < address.text_bytes);
    const uint8_t letter = address.text[*at];
    *at += 1;
    if (letter != '%' || address.text_bytes - *at < 2) return letter;
    const uint32_t high = digit_of(address.text[*at]);
    const uint32_t low = digit_of(address.text[*at + 1U]);
    if (high >= 16 || low >= 16) return letter;
    *at += 2;
    BK_ASSERT(*at <= address.text_bytes);
    return (uint8_t)(high * 16U + low);
}

static bool address_add(bk_lsp_address *self, uint8_t letter) {
    BK_ASSERT(self->path_bytes <= BK_LSP_PATH_BYTES_MAX);
    if (self->path_bytes == BK_LSP_PATH_BYTES_MAX) return false;
    self->path[self->path_bytes] = letter;
    self->path_bytes += 1;
    BK_ASSERT(self->path_bytes > 0);
    return true;
}

// The path of `text` from `at`, up to `?` or `#`.
static bool address_read_path(bk_lsp_address *self, blk_piece text, uint64_t at) {
    BK_ASSERT(at <= text.text_bytes);
    BK_ASSERT(self->path_bytes <= 2);
    while (at < text.text_bytes && text.text[at] != '?' && text.text[at] != '#') {
        const uint8_t letter = bk_lsp_address_letter(text, &at);
        if (!address_add(self, letter)) return false;
    }
    return true;
}

bool bk_lsp_address_read(bk_lsp_address *self, blk_piece text) {
    uint64_t colon = 0;
    BK_ASSERT(text.text != NULL || text.text_bytes == 0);
    self->path_bytes = 0;
    while (colon < text.text_bytes && text.text[colon] != ':' && text.text[colon] != '/') {
        colon += 1;
    }
    if (colon == 0 || colon == text.text_bytes || text.text[colon] != ':') return false;
    self->scheme = (blk_piece){.text = text.text, .text_bytes = colon};
    uint64_t at = colon + 1U;
    if (text.text_bytes - at >= 2 && text.text[at] == '/' && text.text[at + 1U] == '/') {
        const bool has_host = text.text_bytes - at > 2 && text.text[at + 2U] != '/';
        if (!has_host) at += 2;
    }
    if (!address_read_path(self, text, at)) return false;
    const uint8_t *path = self->path;
    if (self->path_bytes >= 3 && path[0] == '/' && path[2] == ':') {
        const uint8_t disk = path[1] | 0x20U;
        if (disk >= 'a' && disk <= 'z') {
            self->path_bytes -= 1;
            bk_memory_move(self->path, &self->path[1], self->path_bytes);
            self->path[0] = disk;
        }
    }
    BK_ASSERT(self->path_bytes <= BK_LSP_PATH_BYTES_MAX);
    return true;
}

static bool is_equal(blk_piece one, blk_piece other) {
    BK_ASSERT(one.text != NULL || one.text_bytes == 0);
    BK_ASSERT(other.text != NULL || other.text_bytes == 0);
    if (one.text_bytes != other.text_bytes) return false;
    return one.text_bytes == 0 || bk_memory_is_equal(one.text, other.text, one.text_bytes);
}

bool bk_lsp_filter_has_path(const bk_json *json, uint32_t node, const bk_lsp_address *address) {
    blk_piece path = {.text = address->path, .text_bytes = address->path_bytes};
    BK_ASSERT(json != NULL);
    BK_ASSERT(address->path_bytes <= BK_LSP_PATH_BYTES_MAX);
    if (bk_json_is(json, node, BK_JSON_STRING)) {
        const blk_piece pattern = filter_text(json, node);
        return is_equal(pattern, path) || bk_lsp_glob_matches(pattern, path);
    }
    // `RelativePattern`: what is after a folder, which is an address or a folder of the workspace.
    uint32_t base = bk_json_member(json, node, "baseUri");
    if (bk_json_is(json, base, BK_JSON_OBJECT)) base = bk_json_member(json, base, "uri");
    const uint32_t pattern = bk_json_member(json, node, "pattern");
    if (!bk_json_is(json, base, BK_JSON_STRING)) return false;
    if (!bk_json_is(json, pattern, BK_JSON_STRING)) return false;
    bk_lsp_address folder;
    if (!bk_lsp_address_read(&folder, filter_text(json, base))) return false;
    uint32_t bytes = folder.path_bytes;
    if (bytes > 0 && folder.path[bytes - 1U] == '/') bytes -= 1;
    if (path.text_bytes <= bytes || path.text[bytes] != '/') return false;
    if (bytes > 0 && !bk_memory_is_equal(folder.path, path.text, bytes)) return false;
    path.text += bytes + 1U;
    path.text_bytes -= bytes + 1U;
    return bk_lsp_glob_matches(filter_text(json, pattern), path);
}

// What a key of a filter says of a document: 10 if it is the same, 5 if any is, and 0 if it is
// another one. Without the key it is `before`.
static uint32_t filter_says(blk_piece wanted, blk_piece has, uint32_t before) {
    BK_ASSERT(before <= 10);
    if (wanted.text_bytes == 0) return before;
    if (is_equal(wanted, has)) return 10;
    if (wanted.text_bytes != 1 || wanted.text[0] != '*') return 0;
    BK_ASSERT(wanted.text != NULL);
    return before > 5 ? before : 5;
}

uint32_t bk_lsp_filter_score(const bk_json *json, uint32_t filter, const bk_lsp_candidate *one) {
    BK_ASSERT(filter < json->nodes_count);
    BK_ASSERT(one->address != NULL);
    if (bk_json_is(json, filter, BK_JSON_STRING)) {
        const blk_piece wanted = filter_text(json, filter);
        if (wanted.text_bytes == 1 && wanted.text[0] == '*') return 5;
        return wanted.text_bytes > 0 && is_equal(wanted, one->language) ? 10 : 0;
    }
    if (!bk_json_is(json, filter, BK_JSON_OBJECT)) return 0;
    // `notebook` has the type of a notebook, or an object with all but the language. Monaco has the
    // type next to the others.
    const uint32_t notebook = bk_json_member(json, filter, "notebook");
    const bool is_object = bk_json_is(json, notebook, BK_JSON_OBJECT);
    const uint32_t from = is_object ? notebook : filter;
    const uint32_t type = is_object || notebook == BK_JSON_NONE
                              ? bk_json_member(json, from, "notebookType")
                              : notebook;
    const blk_piece wanted = filter_text(json, type);
    const bool is_cell = notebook != BK_JSON_NONE || wanted.text_bytes > 0;
    if (is_cell && one->notebook == NULL) return 0;
    // The address of a cell means nothing, so it is the one of its notebook.
    const bk_lsp_address *address = is_cell ? one->notebook : one->address;
    // One key that says another thing is enough. A filter without any of them is for nobody.
    uint32_t score = filter_says(
        filter_text(json, bk_json_member(json, from, "scheme")), address->scheme, 1);
    if (score > 0) {
        score = filter_says(
            filter_text(json, bk_json_member(json, filter, "language")), one->language, score);
    }
    if (score > 0) score = filter_says(wanted, one->type, score);
    if (score == 0) return 0;
    const uint32_t pattern = bk_json_member(json, from, "pattern");
    const bool is_text = bk_json_is(json, pattern, BK_JSON_STRING);
    if (is_text ? json->nodes[pattern].count > 0 : bk_json_is(json, pattern, BK_JSON_OBJECT)) {
        return bk_lsp_filter_has_path(json, pattern, address) ? 10 : 0;
    }
    return score == 1 ? 0 : score;
}

// Whether `NotebookDocumentFilter`, or a type alone, is for a notebook.
static bool filter_has_notebook(
    const bk_json *json, uint32_t filter, const bk_lsp_address *notebook, blk_piece type) {
    BK_ASSERT(notebook != NULL);
    BK_ASSERT(filter < json->nodes_count);
    if (bk_json_is(json, filter, BK_JSON_STRING)) {
        return filter_says(filter_text(json, filter), type, 0) > 0;
    }
    if (!bk_json_is(json, filter, BK_JSON_OBJECT)) return false;
    const blk_piece its = filter_text(json, bk_json_member(json, filter, "notebookType"));
    const blk_piece scheme = filter_text(json, bk_json_member(json, filter, "scheme"));
    if (filter_says(its, type, 1) == 0) return false;
    if (filter_says(scheme, notebook->scheme, 1) == 0) return false;
    const uint32_t pattern = bk_json_member(json, filter, "pattern");
    return pattern == BK_JSON_NONE || bk_lsp_filter_has_path(json, pattern, notebook);
}

static bool filter_has_language(const bk_json *json, uint32_t cells, blk_piece language) {
    uint32_t node = bk_json_first(json, cells);
    BK_ASSERT(cells < json->nodes_count);
    if (node == BK_JSON_NONE) return false;
    for (uint32_t index = 0; index < json->nodes[cells].count; index += 1) {
        BK_ASSERT(node < json->nodes_count);
        const blk_piece wanted = filter_text(json, bk_json_member(json, node, "language"));
        if (language.text_bytes > 0 && filter_says(wanted, language, 0) > 0) return true;
        node = json->nodes[node].next;
    }
    return false;
}

bk_lsp_wanted bk_lsp_filter_notebook(const bk_json *json, uint32_t options,
    const bk_lsp_address *notebook, blk_piece type, blk_piece language) {
    const uint32_t list = bk_json_member(json, options, "notebookSelector");
    bk_lsp_wanted best = BK_LSP_WANTED_NOT;
    BK_ASSERT(notebook != NULL);
    if (!bk_json_is(json, list, BK_JSON_ARRAY)) return best;
    uint32_t node = bk_json_first(json, list);
    for (uint32_t index = 0; index < json->nodes[list].count; index += 1) {
        const uint32_t filter = bk_json_member(json, node, "notebook");
        const uint32_t cells = bk_json_member(json, node, "cells");
        const bool has_cells = bk_json_is(json, cells, BK_JSON_ARRAY);
        const bool is_filter = bk_json_is(json, node, BK_JSON_OBJECT) &&
                               (filter != BK_JSON_NONE || has_cells);
        node = json->nodes[node].next;
        if (!is_filter) continue;
        if (filter != BK_JSON_NONE && !filter_has_notebook(json, filter, notebook, type)) continue;
        best = BK_LSP_WANTED_NOTEBOOK;
        if (!has_cells || filter_has_language(json, cells, language)) return BK_LSP_WANTED_CELL;
    }
    BK_ASSERT(best != BK_LSP_WANTED_CELL);
    return best;
}
