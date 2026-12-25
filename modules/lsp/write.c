#include "lsp/write.h"

#include "base/assert.h"
#include "base/memory.h"
#include "lsp/json.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DIGITS_MAX 20U // Of 64 bits, with the sign.

static const char head_name[] = "Content-Length: ";
#define HEAD_NAME_BYTES ((uint32_t)sizeof(head_name) - 1U)
#define HEAD_DIGITS                                                                                \
    10U // The most that a length takes. The body goes back over the ones it did not.
#define HEAD_BYTES (HEAD_NAME_BYTES + HEAD_DIGITS + 4U)

bk_lsp_write bk_lsp_write_create(uint8_t *bytes, uint32_t bytes_max) {
    BK_ASSERT(bytes != NULL);
    BK_ASSERT(bytes_max > HEAD_BYTES);
    return (bk_lsp_write){.bytes = bytes, .bytes_max = bytes_max};
}

bk_lsp_write bk_lsp_write_plain(uint8_t *bytes, uint32_t bytes_max) {
    BK_ASSERT(bytes != NULL || bytes_max == 0);
    const bk_lsp_write self = {.bytes = bytes, .bytes_max = bytes_max, .is_open = true};
    BK_ASSERT(self.is_open);
    return self;
}

// What waits goes to the start, over what was sent. The message that is being written goes with it.
static void write_move(bk_lsp_write *self) {
    const uint32_t start = self->start;
    BK_ASSERT(start <= self->end);
    BK_ASSERT(self->end <= self->at);
    bk_memory_move(self->bytes, &self->bytes[start], self->at - start);
    self->end -= start;
    self->at -= start;
    self->head -= self->head >= start ? start : self->head;
    self->start = 0;
}

static void write_bytes(bk_lsp_write *self, const void *bytes, uint64_t count) {
    BK_ASSERT(self->is_open);
    BK_ASSERT(self->at <= self->bytes_max);
    const uint32_t left = self->bytes_max - self->at;
    BK_ASSERT(count <= UINT64_MAX - self->wanted);
    self->wanted += count;
    // At most once for each message, as then nothing is before it.
    if (!self->is_full && count > left && count - left <= self->start) write_move(self);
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
    self->at = self->end;
    self->head = self->end;
    self->wanted = 0;
    if (self->start > 0 && self->start >= self->end - self->start) write_move(self);
    self->is_open = true;
    self->is_full = false;
    self->needs_comma = false;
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
    const uint32_t body_bytes = self->at - self->head;
    uint32_t digits = 1;
    for (uint32_t left = body_bytes / 10U; left > 0; left /= 10U) digits += 1;
    BK_ASSERT(digits <= HEAD_DIGITS);
    uint8_t *head = &self->bytes[self->end + HEAD_NAME_BYTES];
    uint32_t left = body_bytes;
    for (uint32_t digit = digits; digit > 0; digit -= 1) {
        head[digit - 1U] = (uint8_t)('0' + (left % 10U));
        left /= 10U;
    }
    // With the empty line. Servers do not agree on zeros or blanks before the number.
    bk_memory_move(&head[digits], &head[HEAD_DIGITS], body_bytes + 4U);
    self->at -= HEAD_DIGITS - digits;
    self->end = self->at;
    return true;
}

void bk_lsp_write_cancel(bk_lsp_write *self) {
    BK_ASSERT(self->is_open);
    self->is_open = false;
    self->at = self->end;
    BK_ASSERT(self->end <= self->bytes_max);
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

void bk_lsp_write_letters(bk_lsp_write *self, const uint8_t *text, uint64_t bytes) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(bytes > 0);
    write_bytes(self, text, bytes);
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

uint64_t bk_lsp_write_text_bytes(const uint8_t *text, uint64_t bytes) {
    BK_ASSERT(text != NULL || bytes == 0);
    uint64_t all = bytes;
    for (uint64_t at = 0; at < bytes; at += 1) {
        const uint8_t letter = text[at];
        if (!write_needs_escape(letter)) continue;
        const bool is_short = letter >= ' ' || letter == '\n' || letter == '\r' || letter == '\t';
        all += is_short ? 1U : 5U;
    }
    BK_ASSERT(all >= bytes);
    return all;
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

// Whatever has nothing inside.
static void write_leaf(bk_lsp_write *self, const bk_json *json, const bk_json_node *node) {
    BK_ASSERT(node->kind < BK_JSON_ARRAY);
    BK_ASSERT(self->is_open);
    if (node->kind == BK_JSON_STRING) {
        bk_lsp_write_text(self, &json->text[node->start], node->count);
    } else if (node->kind == BK_JSON_NUMBER) {
        bk_lsp_write_raw(self, &json->text[node->start], node->count);
    } else if (node->kind == BK_JSON_NULL) {
        bk_lsp_write_raw(self, (const uint8_t *)"null", 4);
    } else {
        bk_lsp_write_bool(self, node->kind == BK_JSON_TRUE);
    }
}

void bk_lsp_write_value(bk_lsp_write *self, const bk_json *json, uint32_t node) {
    BK_ASSERT(node < json->nodes_count);
    const uint32_t end = json->nodes[node].next;
    BK_ASSERT(end <= json->nodes_count);
    uint32_t group = BK_JSON_NONE; // The one that is open.
    bool is_value = false;         // A key was written, and its value comes.
    for (uint32_t at = node; at < end; at += 1) {
        const bk_json_node *one = &json->nodes[at];
        // In an object, keys and values take turns, and a key is never the last one.
        const bool is_object = group != BK_JSON_NONE && json->nodes[group].kind == BK_JSON_OBJECT;
        if (is_object && !is_value) {
            write_leaf(self, json, one);
            write_letter(self, ':');
            self->needs_comma = false;
            is_value = true;
            continue;
        }
        is_value = false;
        if (one->kind < BK_JSON_ARRAY) {
            write_leaf(self, json, one);
        } else {
            bk_lsp_write_mark(self, one->kind == BK_JSON_ARRAY ? '[' : '{');
            group = at;
        }
        while (group != BK_JSON_NONE && json->nodes[group].next == at + 1U) {
            bk_lsp_write_mark(self, json->nodes[group].kind == BK_JSON_ARRAY ? ']' : '}');
            group = group == node ? BK_JSON_NONE : json->nodes[group].start;
        }
    }
}

const uint8_t *bk_lsp_write_pending(const bk_lsp_write *self, uint32_t *bytes) {
    BK_ASSERT(!self->is_open);
    BK_ASSERT(self->start <= self->end);
    BK_ASSERT(self->end <= self->bytes_max);
    *bytes = self->end - self->start;
    return &self->bytes[self->start];
}

bool bk_lsp_write_is_quiet(const bk_lsp_write *self) {
    BK_ASSERT(!self->is_open);
    BK_ASSERT(self->start <= self->end);
    return self->start == self->end;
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
