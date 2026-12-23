// The functions of `blinky_lsp.h` that say which files and documents a server is asked about.
#define BLK_UNSTABLE
#include "base/assert.h"
#include "base/memory.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/answers.h"
#include "lsp/glob.h"
#include "lsp/json.h"
#include "lsp/objects.h" // IWYU pragma: keep, for what is inside of `blk_lsp`

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PATH_BYTES_MAX 2048U

// An address in its parts: `scheme:path`. The path has its letters, and not `%20`.
typedef struct selector_address {
    blk_piece scheme;
    uint32_t path_bytes;
    uint32_t reserved;
    uint8_t path[PATH_BYTES_MAX];
} selector_address;

static uint32_t digit_of(uint8_t letter) {
    if (letter >= '0' && letter <= '9') return letter - (uint32_t)'0';
    const uint8_t small = letter | 0x20U;
    return small >= 'a' && small <= 'f' ? small - (uint32_t)'a' + 10U : 16U;
}

static bool address_add(selector_address *self, uint8_t letter) {
    BK_ASSERT(self->path_bytes <= PATH_BYTES_MAX);
    if (self->path_bytes == PATH_BYTES_MAX) return false;
    self->path[self->path_bytes] = letter;
    self->path_bytes += 1;
    BK_ASSERT(self->path_bytes > 0);
    return true;
}

// The path of `text` from `at`, up to `?` or `#`.
static bool address_read_path(selector_address *self, blk_piece text, uint64_t at) {
    BK_ASSERT(at <= text.text_bytes);
    BK_ASSERT(self->path_bytes <= 2);
    while (at < text.text_bytes && text.text[at] != '?' && text.text[at] != '#') {
        uint8_t letter = text.text[at];
        at += 1;
        if (letter == '%' && text.text_bytes - at >= 2) {
            const uint32_t high = digit_of(text.text[at]);
            const uint32_t low = digit_of(text.text[at + 1U]);
            if (high < 16 && low < 16) {
                letter = (uint8_t)(high * 16U + low);
                at += 2;
            }
        }
        if (!address_add(self, letter)) return false;
    }
    return true;
}

// As `URI.fsPath`: `//host/path` if there is a host, and `c:/path` for a disk of Windows. False if
// it is no address, or if it is too long.
static bool address_read(selector_address *self, blk_piece text) {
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
    BK_ASSERT(self->path_bytes <= PATH_BYTES_MAX);
    return true;
}

static bool is_equal(blk_piece one, blk_piece other) {
    BK_ASSERT(one.text != NULL || one.text_bytes == 0);
    BK_ASSERT(other.text != NULL || other.text_bytes == 0);
    if (one.text_bytes != other.text_bytes) return false;
    return one.text_bytes == 0 || bk_memory_is_equal(one.text, other.text, one.text_bytes);
}

static bool pattern_has(const bk_json *json, uint32_t node, const selector_address *address) {
    blk_piece path = {.text = address->path, .text_bytes = address->path_bytes};
    BK_ASSERT(json != NULL);
    BK_ASSERT(address->path_bytes <= PATH_BYTES_MAX);
    if (bk_json_is(json, node, BK_JSON_STRING)) {
        const blk_piece pattern = bk_lsp_text_of(json, node);
        return is_equal(pattern, path) || bk_lsp_glob_matches(pattern, path);
    }
    // `RelativePattern`: what is after a folder, which is an address or a folder of the workspace.
    uint32_t base = bk_json_member(json, node, "baseUri");
    if (bk_json_is(json, base, BK_JSON_OBJECT)) base = bk_json_member(json, base, "uri");
    const uint32_t pattern = bk_json_member(json, node, "pattern");
    if (!bk_json_is(json, base, BK_JSON_STRING)) return false;
    if (!bk_json_is(json, pattern, BK_JSON_STRING)) return false;
    selector_address folder;
    if (!address_read(&folder, bk_lsp_text_of(json, base))) return false;
    uint32_t bytes = folder.path_bytes;
    if (bytes > 0 && folder.path[bytes - 1U] == '/') bytes -= 1;
    if (path.text_bytes <= bytes || path.text[bytes] != '/') return false;
    if (bytes > 0 && !bk_memory_is_equal(folder.path, path.text, bytes)) return false;
    path.text += bytes + 1U;
    path.text_bytes -= bytes + 1U;
    return bk_lsp_glob_matches(bk_lsp_text_of(json, pattern), path);
}

uint32_t blk_lsp_pattern_has(const blk_lsp_answer *from, blk_piece address) {
    BK_ASSERT(from != NULL);
    BK_ASSERT(from->lsp != NULL);
    selector_address read;
    if (!address_read(&read, address)) return 0;
    return pattern_has(&from->lsp->client.json, from->value, &read) ? 1 : 0;
}

// What a key of a filter says of a document: 10 if it is the same, 5 if any is, and 0 if it is
// another one. Without the key it is `before`.
static uint32_t filter_key(
    const bk_json *json, uint32_t filter, const char *key, blk_piece has, uint32_t before) {
    const blk_piece wanted = bk_lsp_text_of(json, bk_json_member(json, filter, key));
    BK_ASSERT(before <= 10);
    if (wanted.text_bytes == 0) return before;
    if (is_equal(wanted, has)) return 10;
    if (wanted.text_bytes != 1 || wanted.text[0] != '*') return 0;
    return before > 5 ? before : 5;
}

static uint32_t filter_score(
    const bk_json *json, uint32_t filter, const selector_address *address, blk_piece language) {
    static const blk_piece none = {.text = NULL};
    BK_ASSERT(filter < json->nodes_count);
    BK_ASSERT(address != NULL);
    if (bk_json_is(json, filter, BK_JSON_STRING)) {
        const blk_piece wanted = bk_lsp_text_of(json, filter);
        if (wanted.text_bytes == 1 && wanted.text[0] == '*') return 5;
        return wanted.text_bytes > 0 && is_equal(wanted, language) ? 10 : 0;
    }
    if (!bk_json_is(json, filter, BK_JSON_OBJECT)) return 0;
    // Blinky has no notebooks, so what is only for them is for nobody.
    if (bk_json_member(json, filter, "notebook") != BK_JSON_NONE) return 0;
    if (filter_key(json, filter, "notebookType", none, 1) != 1) return 0;
    // One key that says another thing is enough. A filter without any of them is for nobody.
    uint32_t score = filter_key(json, filter, "scheme", address->scheme, 1);
    if (score > 0) score = filter_key(json, filter, "language", language, score);
    if (score == 0) return 0;
    const uint32_t pattern = bk_json_member(json, filter, "pattern");
    const bool is_text = bk_json_is(json, pattern, BK_JSON_STRING);
    if (is_text ? json->nodes[pattern].count > 0 : bk_json_is(json, pattern, BK_JSON_OBJECT)) {
        return pattern_has(json, pattern, address) ? 10 : 0;
    }
    return score == 1 ? 0 : score;
}

uint32_t blk_lsp_selector_score(const blk_lsp_answer *from, blk_piece address, blk_piece language) {
    BK_ASSERT(from != NULL);
    BK_ASSERT(from->lsp != NULL);
    const bk_json *json = &from->lsp->client.json;
    selector_address read;
    if (from->value >= json->nodes_count || !address_read(&read, address)) return 0;
    if (bk_json_is(json, from->value, BK_JSON_STRING)) {
        return filter_score(json, from->value, &read, language);
    }
    bk_lsp_list list = bk_lsp_list_of(from->lsp, from->value);
    uint32_t best = 0;
    uint32_t filter = 0;
    while (best < 10 && bk_lsp_list_next(&list, &filter)) {
        const uint32_t score = filter_score(json, filter, &read, language);
        if (score > best) best = score;
    }
    return best;
}
