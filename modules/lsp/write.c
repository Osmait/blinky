#include "lsp/write.h"

#include "base/assert.h"
#include "base/memory.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DIGITS_MAX 20U // Of 64 bits, with the sign.

static const char head_name[] = "Content-Length: ";
#define HEAD_NAME_BYTES ((uint32_t)sizeof(head_name) - 1U)
#define HEAD_DIGITS 10U // All of them, with zeros in front, so that its size does not change.
#define HEAD_BYTES (HEAD_NAME_BYTES + HEAD_DIGITS + 4U)

bk_lsp_write bk_lsp_write_create(uint8_t *bytes, uint32_t bytes_max) {
    BK_ASSERT(bytes != NULL);
    BK_ASSERT(bytes_max > HEAD_BYTES);
    return (bk_lsp_write){.bytes = bytes, .bytes_max = bytes_max};
}

static void write_bytes(bk_lsp_write *self, const void *bytes, uint64_t count) {
    BK_ASSERT(self->is_open);
    BK_ASSERT(self->at <= self->bytes_max);
    if (self->is_full || count > self->bytes_max - self->at) {
        self->is_full = true;
        return;
    }
    bk_memory_copy(&self->bytes[self->at], bytes, count);
    self->at += (uint32_t)count;
}

static void write_letter(bk_lsp_write *self, char letter) {
    write_bytes(self, &letter, 1);
}

// Before each value or key.
static void write_comma(bk_lsp_write *self) {
    BK_ASSERT(self->is_open);
    if (self->needs_comma) write_letter(self, ',');
    self->needs_comma = true;
}

void bk_lsp_write_begin(bk_lsp_write *self) {
    BK_ASSERT(!self->is_open);
    BK_ASSERT(self->start <= self->end);
    // What was sent leaves its room when more than half of it is free, so each byte moves little.
    if (self->start > 0 && self->start >= self->end - self->start) {
        bk_memory_move(self->bytes, &self->bytes[self->start], self->end - self->start);
        self->end -= self->start;
        self->start = 0;
    }
    self->is_open = true;
    self->is_full = false;
    self->needs_comma = false;
    self->at = self->end;
    write_bytes(self, head_name, HEAD_NAME_BYTES);
    write_bytes(self, "0000000000\r\n\r\n", HEAD_DIGITS + 4U);
    self->head = self->at;
}

bool bk_lsp_write_end(bk_lsp_write *self) {
    BK_ASSERT(self->is_open);
    self->is_open = false;
    if (self->is_full) {
        self->at = self->end;
        return false;
    }
    BK_ASSERT(self->head == self->end + HEAD_BYTES);
    uint32_t left = self->at - self->head;
    for (uint32_t digit = HEAD_DIGITS; digit > 0; digit -= 1) {
        self->bytes[self->end + HEAD_NAME_BYTES + digit - 1U] = (uint8_t)('0' + (left % 10U));
        left /= 10U;
    }
    BK_ASSERT(left == 0);
    self->end = self->at;
    return true;
}

void bk_lsp_write_mark(bk_lsp_write *self, char mark) {
    BK_ASSERT(mark == '{' || mark == '}' || mark == '[' || mark == ']');
    const bool is_start = mark == '{' || mark == '[';
    if (is_start) write_comma(self);
    write_letter(self, mark);
    self->needs_comma = !is_start;
    BK_ASSERT(self->is_open);
}

static bool write_needs_escape(uint8_t letter) {
    return letter < ' ' || letter == '"' || letter == '\\';
}

void bk_lsp_write_name(bk_lsp_write *self, const char *text) {
    BK_ASSERT(text != NULL);
    uint32_t bytes = 0;
    while (text[bytes] != '\0') {
        BK_ASSERT(!write_needs_escape((uint8_t)text[bytes]));
        bytes += 1;
    }
    write_comma(self);
    write_letter(self, '"');
    write_bytes(self, text, bytes);
    write_letter(self, '"');
}

void bk_lsp_write_key(bk_lsp_write *self, const char *key) {
    BK_ASSERT(key[0] != '\0');
    bk_lsp_write_name(self, key);
    write_letter(self, ':');
    self->needs_comma = false;
    BK_ASSERT(self->is_open);
}

static void write_escape(bk_lsp_write *self, uint8_t letter) {
    static const char digits[] = "0123456789abcdef";
    BK_ASSERT(write_needs_escape(letter));
    char escape[6] = {'\\', (char)letter};
    uint32_t bytes = 2;
    switch (letter) {
    case '"':
    case '\\':
        break;
    case '\n':
        escape[1] = 'n';
        break;
    case '\r':
        escape[1] = 'r';
        break;
    case '\t':
        escape[1] = 't';
        break;
    default:
        escape[1] = 'u';
        escape[2] = '0';
        escape[3] = '0';
        escape[4] = digits[letter >> 4U];
        escape[5] = digits[letter & 15U];
        bytes = 6;
        break;
    }
    BK_ASSERT(bytes <= sizeof(escape));
    write_bytes(self, escape, bytes);
}

void bk_lsp_write_text_open(bk_lsp_write *self) {
    write_comma(self);
    write_letter(self, '"');
}

void bk_lsp_write_text_part(bk_lsp_write *self, const uint8_t *text, uint64_t bytes) {
    BK_ASSERT(text != NULL || bytes == 0);
    uint64_t done = 0;
    for (uint64_t at = 0; at < bytes; at += 1) {
        if (!write_needs_escape(text[at])) continue;
        if (at > done) write_bytes(self, &text[done], at - done);
        write_escape(self, text[at]);
        done = at + 1U;
    }
    BK_ASSERT(done <= bytes);
    if (bytes > done) write_bytes(self, &text[done], bytes - done);
}

void bk_lsp_write_text_close(bk_lsp_write *self) {
    write_letter(self, '"');
}

void bk_lsp_write_text(bk_lsp_write *self, const uint8_t *text, uint64_t bytes) {
    bk_lsp_write_text_open(self);
    bk_lsp_write_text_part(self, text, bytes);
    bk_lsp_write_text_close(self);
}

void bk_lsp_write_integer(bk_lsp_write *self, int64_t value) {
    // The lowest one has no positive of its size with a sign.
    uint64_t left = value < 0 ? UINT64_C(0) - (uint64_t)value : (uint64_t)value;
    char digits[DIGITS_MAX];
    uint32_t at = DIGITS_MAX;
    do {
        BK_ASSERT(at > 1);
        at -= 1;
        digits[at] = (char)('0' + (char)(left % 10U));
        left /= 10U;
    } while (left > 0);
    if (value < 0) {
        at -= 1;
        digits[at] = '-';
    }
    BK_ASSERT(at < DIGITS_MAX);
    write_comma(self);
    write_bytes(self, &digits[at], DIGITS_MAX - at);
}

void bk_lsp_write_raw(bk_lsp_write *self, const uint8_t *json, uint64_t bytes) {
    BK_ASSERT(json != NULL);
    BK_ASSERT(bytes > 0);
    write_comma(self);
    write_bytes(self, json, bytes);
}

void bk_lsp_write_bool(bk_lsp_write *self, bool value) {
    write_comma(self);
    write_bytes(self, value ? "true" : "false", value ? 4U : 5U);
}

const uint8_t *bk_lsp_write_pending(const bk_lsp_write *self, uint32_t *bytes) {
    BK_ASSERT(!self->is_open);
    BK_ASSERT(self->start <= self->end);
    BK_ASSERT(self->end <= self->bytes_max);
    *bytes = self->end - self->start;
    return &self->bytes[self->start];
}

void bk_lsp_write_sent(bk_lsp_write *self, uint32_t bytes) {
    BK_ASSERT(!self->is_open);
    BK_ASSERT(bytes <= self->end - self->start);
    self->start += bytes;
    if (self->start == self->end) {
        self->start = 0;
        self->end = 0;
    }
}
