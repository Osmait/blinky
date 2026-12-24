// Looks at a message that is too long to be kept, as it comes, or at one that is not JSON, only to
// know whose it is: its number, and whether it is a request. A server may write its number after
// everything else.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BK_LSP_ID_BYTES_MAX 128U

typedef struct bk_lsp_glance {
    uint32_t depth;
    uint32_t key_bytes;
    uint32_t id_bytes; // Zero if it has no number, or if it is longer than BK_LSP_ID_BYTES_MAX.
    uint8_t key[8];    // The last one of the message. Only `id` and `method` matter.
    uint8_t id[BK_LSP_ID_BYTES_MAX]; // As it is written: a number, or a text with its quotes.
    bool is_key;                     // The next text is a key.
    bool is_id;                      // What comes is the number.
    bool is_text;
    bool is_escape;
    bool has_method;
} bk_lsp_glance;

/// Reads what comes next. It starts with zeros. If it is not JSON it may find anything.
void bk_lsp_glance_read(bk_lsp_glance *self, const uint8_t *bytes, uint32_t bytes_count);
