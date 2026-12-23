#include "lsp/frame.h"

#include "base/assert.h"
#include "base/memory.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HEADERS_BYTES_MAX 4096U
#define LENGTH_DIGITS_MAX 18U // It fits in 64 bits.

bk_lsp_frame bk_lsp_frame_create(uint8_t *body, uint32_t body_bytes_max) {
    BK_ASSERT(body != NULL);
    BK_ASSERT(body_bytes_max >= BK_LSP_HEAD_BYTES);
    return (bk_lsp_frame){.body = body, .body_bytes_max = body_bytes_max};
}

static bool frame_is_blank(uint8_t letter) {
    return letter == ' ' || letter == '\t';
}

// Whether the line starts with `Content-Length:`, in any case.
static bool line_is_length(const uint8_t *line, uint32_t bytes) {
    static const char name[] = "content-length:";
    const uint32_t name_bytes = sizeof(name) - 1U;
    BK_ASSERT(line != NULL);
    _Static_assert(sizeof(name) <= sizeof(((bk_lsp_frame *)NULL)->line), "it fits in a line");
    if (bytes < name_bytes) return false;
    for (uint32_t at = 0; at < name_bytes; at += 1) {
        const uint8_t letter = line[at];
        const bool is_upper = letter >= 'A' && letter <= 'Z';
        if ((is_upper ? letter + 32U : letter) != (uint8_t)name[at]) return false;
    }
    return true;
}

// The number after the name. False if there is none, or if there is something else.
static bool line_length(const uint8_t *line, uint32_t bytes, uint64_t *length) {
    uint32_t at = 0;
    while (line[at] != ':') at += 1;
    at += 1;
    BK_ASSERT(at <= bytes);
    while (at < bytes && frame_is_blank(line[at])) at += 1;
    const uint32_t start = at;
    uint64_t sum = 0;
    while (at < bytes && line[at] >= '0' && line[at] <= '9') {
        if (at - start == LENGTH_DIGITS_MAX) return false;
        sum = (sum * 10U) + (uint64_t)(line[at] - '0');
        at += 1;
    }
    const bool has_digits = at > start;
    while (at < bytes && frame_is_blank(line[at])) at += 1;
    BK_ASSERT(at <= bytes);
    *length = sum;
    return has_digits && at == bytes;
}

// A line ended. False if it makes no sense.
static bool frame_line(bk_lsp_frame *self) {
    BK_ASSERT(!self->is_body);
    uint32_t bytes = self->line_bytes;
    self->line_bytes = 0;
    if (bytes > sizeof(self->line)) return !line_is_length(self->line, sizeof(self->line));
    // Every line ends with both letters, and a server that only writes the last one is understood.
    if (bytes > 0 && self->line[bytes - 1U] == '\r') bytes -= 1;
    if (bytes == 0) {
        self->is_body = self->has_length;
        return self->has_length;
    }
    if (line_is_length(self->line, bytes)) {
        if (self->has_length) return false;
        self->has_length = true;
        return line_length(self->line, bytes, &self->length);
    }
    BK_ASSERT(bytes <= sizeof(self->line));
    for (uint32_t at = 0; at < bytes; at += 1) {
        if (self->line[at] == ':') return true;
    }
    return false;
}

// Reads headers up to the start of the body. The number of bytes that it took.
static uint32_t frame_headers(bk_lsp_frame *self, const uint8_t *bytes, uint32_t bytes_count) {
    BK_ASSERT(!self->is_body);
    BK_ASSERT(!self->is_broken);
    uint32_t at = 0;
    while (at < bytes_count && !self->is_body) {
        const uint8_t letter = bytes[at];
        at += 1;
        self->header_bytes += 1;
        const bool is_good = letter != '\n' || frame_line(self);
        if (!is_good || self->header_bytes > HEADERS_BYTES_MAX) {
            self->is_broken = true;
            return at;
        }
        if (letter == '\n') continue;
        if (self->line_bytes < sizeof(self->line)) self->line[self->line_bytes] = letter;
        self->line_bytes += 1;
    }
    return at;
}

bk_lsp_framed bk_lsp_frame_read(
    bk_lsp_frame *self, const uint8_t *bytes, uint32_t bytes_count, uint32_t *taken) {
    BK_ASSERT(bytes != NULL || bytes_count == 0);
    BK_ASSERT(taken != NULL);
    *taken = 0;
    if (self->is_given) *self = bk_lsp_frame_create(self->body, self->body_bytes_max);
    if (self->is_broken) return BK_LSP_FRAMED_BROKEN;
    uint32_t at = 0;
    if (!self->is_body) at = frame_headers(self, bytes, bytes_count);
    *taken = at;
    if (self->is_broken) return BK_LSP_FRAMED_BROKEN;
    if (!self->is_body) return BK_LSP_FRAMED_MORE;

    const bool is_long = self->length > self->body_bytes_max;
    const uint64_t left = self->length - self->seen;
    const uint32_t count = left < bytes_count - at ? (uint32_t)left : bytes_count - at;
    const uint32_t kept_max = is_long ? BK_LSP_HEAD_BYTES : (uint32_t)self->length;
    BK_ASSERT(self->body_bytes <= kept_max);
    const uint32_t room = kept_max - self->body_bytes;
    const uint32_t kept = count < room ? count : room;
    if (kept > 0) bk_memory_copy(&self->body[self->body_bytes], &bytes[at], kept);
    self->body_bytes += kept;
    self->seen += count;
    *taken = at + count;
    if (self->seen < self->length) return BK_LSP_FRAMED_MORE;
    self->is_given = true;
    return is_long ? BK_LSP_FRAMED_SKIPPED : BK_LSP_FRAMED_MESSAGE;
}
