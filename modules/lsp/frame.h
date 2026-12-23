// Cuts the bytes of a language server into messages: some headers, an empty line, and as many
// bytes as `Content-Length` says. The bytes may come cut anywhere.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BK_LSP_HEAD_BYTES 4096U // Of a message that is too long, what is kept of its start.

typedef enum bk_lsp_framed {
    BK_LSP_FRAMED_MORE,    // It took all the bytes, and there is no whole message.
    BK_LSP_FRAMED_MESSAGE, // `body` has one, until the next call.
    BK_LSP_FRAMED_SKIPPED, // One was too long: `body` has its first BK_LSP_HEAD_BYTES.
    BK_LSP_FRAMED_BROKEN,  // A header is wrong, and nobody knows where the next message starts.
} bk_lsp_framed;

typedef struct bk_lsp_frame {
    uint8_t *body; // Of whoever creates it.
    uint32_t body_bytes_max;
    uint32_t body_bytes;   // That are in `body`.
    uint64_t length;       // Of the message, as its header says.
    uint64_t seen;         // Of its bytes.
    uint32_t header_bytes; // Of all its headers, so that they end.
    uint32_t line_bytes;   // May be more than what fits in `line`.
    uint8_t line[64];      // The start of a header. Only `Content-Length` matters, and it fits.
    bool has_length;
    bool is_body;
    bool is_broken;
    bool is_given; // The message of `body` was given, and the next call starts another one.
} bk_lsp_frame;

/// `body` has room for the longest message, and at least for BK_LSP_HEAD_BYTES.
bk_lsp_frame bk_lsp_frame_create(uint8_t *body, uint32_t body_bytes_max);

/// Reads up to the end of one message. `*taken` is how many bytes it read, and whoever calls comes
/// back with the others. Once it is broken it stays so, and takes nothing.
bk_lsp_framed bk_lsp_frame_read(
    bk_lsp_frame *self, const uint8_t *bytes, uint32_t bytes_count, uint32_t *taken);
