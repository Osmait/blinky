#include "lsp/json.h"

#include "base/assert.h"
#include "base/bytes.h"
#include "base/memory.h"
#include "base/utf8.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define WORD_BYTES 8U

typedef struct json_reader {
    bk_json *into;
    uint32_t at;
    uint32_t open;    // The array or object that did not end yet. Its `next` is the one around it.
    uint32_t escaped; // The last string with escapes. Its `next` is the one before it.
    bk_json_result result;
} json_reader;

// Zero at the end. It is not valid in any place, so nobody has to ask for the end apart.
static uint8_t reader_look(const json_reader *self) {
    BK_ASSERT(self->at <= self->into->text_bytes);
    return self->at < self->into->text_bytes ? self->into->text[self->at] : 0;
}

static void reader_skip_spaces(json_reader *self) {
    BK_ASSERT(self->at <= self->into->text_bytes);
    for (uint8_t now = reader_look(self); now == ' ' || now == '\t' || now == '\n' || now == '\r';
        now = reader_look(self)) {
        self->at += 1;
    }
    BK_ASSERT(self->at <= self->into->text_bytes);
}

static bool reader_skip(json_reader *self, uint8_t expected) {
    BK_ASSERT(expected != 0);
    if (reader_look(self) != expected) return false;
    self->at += 1;
    return true;
}

static bk_json_node *reader_add(json_reader *self, bk_json_kind kind) {
    bk_json *into = self->into;
    BK_ASSERT(into->nodes_count <= into->nodes_max);
    if (into->nodes_count == into->nodes_max) {
        self->result = BK_JSON_LARGE;
        return NULL;
    }
    bk_json_node *node = &into->nodes[into->nodes_count];
    into->nodes_count += 1;
    *node = (bk_json_node){.start = self->at, .next = into->nodes_count, .kind = kind};
    return node;
}

// Four digits. False if there are not.
static bool reader_unit(json_reader *self, uint32_t *unit) {
    BK_ASSERT(unit != NULL);
    uint32_t value = 0;
    for (uint32_t digit = 0; digit < 4; digit += 1) {
        const uint32_t hex = bk_byte_hex(reader_look(self));
        if (hex == BK_BYTE_NOT_HEX) return false;
        value = (value << 4U) | hex;
        self->at += 1;
    }
    BK_ASSERT(value <= UINT16_MAX);
    *unit = value;
    return true;
}

// What is after `\u`: one letter, that may need two of them.
static bool reader_point(json_reader *self, uint32_t *point) {
    uint32_t unit = 0;
    if (!reader_unit(self, &unit)) return false;
    *point = unit;
    if (unit < 0xD800 || unit > 0xDFFF) return true;
    *point = 0xFFFD;
    const uint32_t after = self->at;
    if (unit > 0xDBFF || !reader_skip(self, '\\') || !reader_skip(self, 'u')) {
        self->at = after;
        return true;
    }
    uint32_t second = 0;
    if (!reader_unit(self, &second)) return false;
    if (second < 0xDC00 || second > 0xDFFF) {
        // It is not its other half, and is read as a letter of its own.
        self->at = after;
        return true;
    }
    *point = 0x10000U + ((unit - 0xD800U) << 10U) + (second - 0xDC00U);
    BK_ASSERT(*point <= 0x10FFFF);
    return true;
}

static uint32_t json_encode(uint32_t point, uint8_t *letter) {
    BK_ASSERT(point <= 0x10FFFF);
    BK_ASSERT(letter != NULL);
    if (point < 0x80) {
        letter[0] = (uint8_t)point;
        return 1;
    }
    static const uint32_t heads[] = {0, 0, 0xC0, 0xE0, 0xF0};
    const uint32_t size = point < 0x800 ? 2U : point < 0x10000 ? 3U : 4U;
    for (uint32_t at = size - 1U; at > 0; at -= 1) {
        letter[at] = (uint8_t)(0x80U | (point & 0x3FU));
        point >>= 6U;
    }
    letter[0] = (uint8_t)(heads[size] | point);
    return size;
}

// The letter after a backslash.
static bool reader_escape(json_reader *self, uint32_t *point) {
    const uint8_t kind = reader_look(self);
    BK_ASSERT(self->at > 0);
    BK_ASSERT(point != NULL);
    self->at += kind == 0 ? 0U : 1U;
    switch (kind) {
    case '"':
    case '\\':
    case '/':
        *point = kind;
        return true;
    case 'b':
        *point = '\b';
        return true;
    case 'f':
        *point = '\f';
        return true;
    case 'n':
        *point = '\n';
        return true;
    case 'r':
        *point = '\r';
        return true;
    case 't':
        *point = '\t';
        return true;
    case 'u':
        return reader_point(self, point);
    default:
        return false;
    }
}

// How many bytes from here have no quote, no backslash and no control letter.
static uint32_t json_plain_bytes(const uint8_t *text, uint32_t count) {
    static const uint64_t ones = UINT64_C(0x0101010101010101);
    static const uint64_t highs = UINT64_C(0x8080808080808080);
    BK_ASSERT(text != NULL || count == 0);
    uint32_t at = 0;
    for (; count - at >= WORD_BYTES; at += WORD_BYTES) {
        uint64_t word = 0;
        bk_memory_copy(&word, &text[at], WORD_BYTES);
        const uint64_t quote = word ^ (ones * '"');
        const uint64_t slash = word ^ (ones * '\\');
        const uint64_t found = ((quote - ones) & ~quote) | ((slash - ones) & ~slash) |
                               ((word - (ones * ' ')) & ~word);
        if ((found & highs) != 0) break;
    }
    while (at < count && text[at] != '"' && text[at] != '\\' && text[at] >= ' ') at += 1;
    BK_ASSERT(at <= count);
    return at;
}

static bool reader_string(json_reader *self) {
    if (!reader_skip(self, '"')) return false;
    const uint32_t index = self->into->nodes_count;
    bk_json_node *node = reader_add(self, BK_JSON_STRING);
    if (node == NULL) return false;
    const uint8_t *text = self->into->text;
    bool has_escapes = false;
    while (true) {
        self->at += json_plain_bytes(&text[self->at], self->into->text_bytes - self->at);
        if (reader_skip(self, '"')) break;
        uint32_t point = 0;
        if (!reader_skip(self, '\\') || !reader_escape(self, &point)) return false;
        has_escapes = true;
    }
    BK_ASSERT(self->at > node->start);
    node->count = self->at - 1U - node->start;
    if (!has_escapes) return true;
    node->next = self->escaped;
    self->escaped = index;
    return true;
}

// Writes a string that is good again, in its place, without its escapes.
static void reader_unescape(json_reader *self, bk_json_node *node) {
    uint8_t *text = self->into->text;
    const uint32_t end = node->start + node->count;
    uint32_t to = node->start;
    BK_ASSERT(node->kind == BK_JSON_STRING);
    self->at = node->start;
    while (self->at < end) {
        const uint32_t plain = json_plain_bytes(&text[self->at], end - self->at);
        if (to != self->at && plain > 0) bk_memory_move(&text[to], &text[self->at], plain);
        to += plain;
        self->at += plain;
        if (self->at == end) break;
        uint32_t point = 0;
        const bool is_good = reader_skip(self, '\\') && reader_escape(self, &point);
        BK_ASSERT(is_good);
        // An escape is never shorter than its letter.
        to += json_encode(point, &text[to]);
        BK_ASSERT(to <= self->at);
    }
    node->count = to - node->start;
}

static bool reader_digits(json_reader *self) {
    const uint32_t start = self->at;
    while (reader_look(self) >= '0' && reader_look(self) <= '9') self->at += 1;
    BK_ASSERT(self->at >= start);
    return self->at > start;
}

static bool reader_number(json_reader *self) {
    const uint32_t start = self->at;
    (void)reader_skip(self, '-');
    // A zero is never before other digits.
    if (!reader_skip(self, '0') && !reader_digits(self)) return false;
    if (reader_skip(self, '.') && !reader_digits(self)) return false;
    if (reader_skip(self, 'e') || reader_skip(self, 'E')) {
        if (!reader_skip(self, '+')) (void)reader_skip(self, '-');
        if (!reader_digits(self)) return false;
    }
    bk_json_node *node = reader_add(self, BK_JSON_NUMBER);
    if (node == NULL) return false;
    node->start = start;
    node->count = self->at - start;
    BK_ASSERT(node->count > 0);
    return true;
}

static bool reader_word(json_reader *self, const char *word, bk_json_kind kind) {
    BK_ASSERT(word[0] != '\0');
    BK_ASSERT(kind <= BK_JSON_TRUE);
    if (reader_add(self, kind) == NULL) return false;
    for (uint32_t at = 0; word[at] != '\0'; at += 1) {
        if (!reader_skip(self, (uint8_t)word[at])) return false;
    }
    return true;
}

// One value that has nothing inside, or the start of one that does.
static bool reader_value(json_reader *self) {
    const uint8_t now = reader_look(self);
    if (now == '"') return reader_string(self);
    if (now == 't') return reader_word(self, "true", BK_JSON_TRUE);
    if (now == 'f') return reader_word(self, "false", BK_JSON_FALSE);
    if (now == 'n') return reader_word(self, "null", BK_JSON_NULL);
    if (now != '[' && now != '{') return reader_number(self);
    const uint32_t index = self->into->nodes_count;
    bk_json_node *node = reader_add(self, now == '[' ? BK_JSON_ARRAY : BK_JSON_OBJECT);
    if (node == NULL) return false;
    BK_ASSERT(self->open == BK_JSON_NONE || self->open < index);
    node->next = self->open;
    node->start = self->open;
    self->open = index;
    self->at += 1;
    return true;
}

// Ends every array and object that ends here.
static void reader_close(json_reader *self) {
    BK_ASSERT(self->into->nodes_count > 0);
    while (self->open != BK_JSON_NONE) {
        BK_ASSERT(self->open < self->into->nodes_count);
        bk_json_node *node = &self->into->nodes[self->open];
        reader_skip_spaces(self);
        if (!reader_skip(self, node->kind == BK_JSON_ARRAY ? ']' : '}')) return;
        self->open = node->next;
        node->next = self->into->nodes_count;
    }
}

static bool reader_key(json_reader *self) {
    BK_ASSERT(self->open != BK_JSON_NONE);
    if (!reader_string(self)) return false;
    reader_skip_spaces(self);
    if (!reader_skip(self, ':')) return false;
    reader_skip_spaces(self);
    BK_ASSERT(self->into->nodes[self->into->nodes_count - 1U].kind == BK_JSON_STRING);
    return true;
}

static bool reader_all(json_reader *self) {
    reader_skip_spaces(self);
    if (!reader_value(self)) return false;
    reader_close(self);
    while (self->open != BK_JSON_NONE) {
        bk_json_node *node = &self->into->nodes[self->open];
        BK_ASSERT(node->kind == BK_JSON_ARRAY || node->kind == BK_JSON_OBJECT);
        if (node->count > 0 && !reader_skip(self, ',')) return false;
        reader_skip_spaces(self);
        node->count += 1;
        if (node->kind == BK_JSON_OBJECT && !reader_key(self)) return false;
        if (!reader_value(self)) return false;
        reader_close(self);
    }
    reader_skip_spaces(self);
    BK_ASSERT(self->at <= self->into->text_bytes);
    return self->at == self->into->text_bytes;
}

bk_json_result bk_json_read(bk_json *self) {
    BK_ASSERT(self->text != NULL || self->text_bytes == 0);
    BK_ASSERT(self->nodes != NULL);
    BK_ASSERT(self->nodes_max < BK_JSON_NONE);
    self->nodes_count = 0;
    if (!bk_utf8_is_valid(self->text, self->text_bytes)) return BK_JSON_WRONG;
    json_reader reader = {
        .into = self, .open = BK_JSON_NONE, .escaped = BK_JSON_NONE, .result = BK_JSON_WRONG};
    if (!reader_all(&reader)) return reader.result;
    // Only now, so that one that is wrong is still as it came.
    while (reader.escaped != BK_JSON_NONE) {
        const uint32_t index = reader.escaped;
        BK_ASSERT(index < self->nodes_count);
        reader.escaped = self->nodes[index].next;
        self->nodes[index].next = index + 1U;
        reader_unescape(&reader, &self->nodes[index]);
    }
    return BK_JSON_OK;
}

bool bk_json_is(const bk_json *self, uint32_t node, bk_json_kind kind) {
    BK_ASSERT(node == BK_JSON_NONE || node < self->nodes_count);
    BK_ASSERT(kind <= BK_JSON_OBJECT);
    return node != BK_JSON_NONE && self->nodes[node].kind == kind;
}

bool bk_json_is_text(const bk_json *self, uint32_t node, const char *text) {
    BK_ASSERT(text != NULL);
    if (!bk_json_is(self, node, BK_JSON_STRING)) return false;
    const bk_json_node *string = &self->nodes[node];
    BK_ASSERT(string->count <= self->text_bytes - string->start);
    const uint8_t *there = &self->text[string->start];
    for (uint32_t at = 0; at < string->count; at += 1) {
        if (text[at] == '\0' || (uint8_t)text[at] != there[at]) return false;
    }
    return text[string->count] == '\0';
}

void bk_json_lines(const bk_json *self, uint32_t node) {
    BK_ASSERT(bk_json_is(self, node, BK_JSON_STRING));
    bk_json_node *string = &self->nodes[node];
    BK_ASSERT(string->count <= self->text_bytes - string->start);
    uint8_t *text = &self->text[string->start];
    uint32_t to = 0;
    for (uint32_t at = 0; at < string->count; at += 1) {
        const bool is_pair = text[at] == '\r' && at + 1U < string->count && text[at + 1U] == '\n';
        if (is_pair) continue;
        text[to] = text[at] == '\r' ? '\n' : text[at];
        to += 1;
    }
    string->count = to;
}

uint32_t bk_json_member(const bk_json *self, uint32_t object, const char *key) {
    BK_ASSERT(key != NULL);
    if (!bk_json_is(self, object, BK_JSON_OBJECT)) return BK_JSON_NONE;
    uint32_t at = object + 1U;
    for (uint32_t index = 0; index < self->nodes[object].count; index += 1) {
        BK_ASSERT(self->nodes[at].kind == BK_JSON_STRING);
        if (bk_json_is_text(self, at, key)) return at + 1U;
        at = self->nodes[at + 1U].next;
    }
    BK_ASSERT(at == self->nodes[object].next);
    return BK_JSON_NONE;
}

uint32_t bk_json_first(const bk_json *self, uint32_t array) {
    if (!bk_json_is(self, array, BK_JSON_ARRAY)) return BK_JSON_NONE;
    BK_ASSERT(self->nodes[array].next <= self->nodes_count);
    if (self->nodes[array].count == 0) return BK_JSON_NONE;
    BK_ASSERT(self->nodes[array].next > array + 1U);
    return array + 1U;
}

bool bk_json_is_huge(const bk_json *self, uint32_t node) {
    BK_ASSERT(self != NULL);
    if (!bk_json_is(self, node, BK_JSON_NUMBER)) return false;
    const uint8_t *text = &self->text[self->nodes[node].start];
    const uint32_t count = self->nodes[node].count;
    if (text[0] < '1' || text[0] > '9') return false;
    uint32_t at = 0;
    while (at < count && text[at] >= '0' && text[at] <= '9') at += 1;
    int64_t digits = at; // Before the point, which the exponent moves.
    while (at < count && text[at] != 'e' && text[at] != 'E') at += 1;
    at += 1;
    const bool is_negative = at < count && text[at] == '-';
    if (at < count && (text[at] == '-' || text[at] == '+')) at += 1;
    int64_t exponent = 0;
    for (; at < count; at += 1) {
        BK_ASSERT(text[at] >= '0');
        BK_ASSERT(text[at] <= '9');
        // With more than that it is over any number of digits that fit in a message.
        if (exponent <= UINT32_MAX) exponent = (exponent * 10) + (text[at] - '0');
    }
    digits += is_negative ? -exponent : exponent;
    return digits > 10;
}

bool bk_json_integer(const bk_json *self, uint32_t node, int64_t *value) {
    BK_ASSERT(value != NULL);
    if (!bk_json_is(self, node, BK_JSON_NUMBER)) return false;
    const uint8_t *text = &self->text[self->nodes[node].start];
    const uint32_t count = self->nodes[node].count;
    const bool is_negative = text[0] == '-';
    // The smallest one has no positive one.
    const uint64_t limit = (uint64_t)INT64_MAX + (is_negative ? 1U : 0U);
    uint64_t sum = 0;
    bool is_after_point = false;
    for (uint32_t at = is_negative ? 1U : 0U; at < count; at += 1) {
        if (is_after_point && text[at] == '0') continue;
        if (!is_after_point && text[at] == '.') {
            is_after_point = true;
            continue;
        }
        if (is_after_point || text[at] < '0' || text[at] > '9') return false;
        const uint32_t digit = text[at] - (uint32_t)'0';
        if (sum > (limit - digit) / 10U) return false;
        sum = (sum * 10U) + digit;
    }
    BK_ASSERT(sum <= limit);
    *value = is_negative && sum > 0 ? -(int64_t)(sum - 1U) - 1 : (int64_t)sum;
    return true;
}
