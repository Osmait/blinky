#include "json.h"

#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct json_reader {
    json *into;
    uint32_t at;
    uint32_t open[JSON_DEPTH_MAX]; // The arrays and objects that did not end yet.
    uint32_t depth;
} json_reader;

// Zero at the end. It is not valid in any place, so nobody has to ask for the end apart.
static char reader_look(const json_reader *self) {
    BLK_ASSERT(self->at <= self->into->text_bytes);
    return self->at < self->into->text_bytes ? self->into->text[self->at] : '\0';
}

static void reader_skip_spaces(json_reader *self) {
    BLK_ASSERT(self->at <= self->into->text_bytes);
    for (char now = reader_look(self); now == ' ' || now == '\t' || now == '\n' || now == '\r';
        now = reader_look(self)) {
        self->at += 1;
    }
}

static bool reader_skip(json_reader *self, char expected) {
    BLK_ASSERT(expected != '\0');
    if (reader_look(self) != expected) return false;
    self->at += 1;
    return true;
}

static json_node *reader_add(json_reader *self, json_kind kind) {
    json *into = self->into;
    BLK_ASSERT(into->nodes_count <= into->nodes_max);
    if (into->nodes_count == into->nodes_max) return NULL;
    json_node *node = &into->nodes[into->nodes_count];
    into->nodes_count += 1;
    *node = (json_node){.kind = kind, .start = self->at, .next = into->nodes_count};
    return node;
}

static uint32_t hex_value(char digit) {
    if (digit >= '0' && digit <= '9') return (uint32_t)(digit - '0');
    if (digit >= 'a' && digit <= 'f') return (uint32_t)(digit - 'a') + 10U;
    if (digit >= 'A' && digit <= 'F') return (uint32_t)(digit - 'A') + 10U;
    return 16;
}

static bool reader_skip_escape(json_reader *self) {
    BLK_ASSERT(self->at > 0);
    const char kind = reader_look(self);
    if (kind == '\0') return false;
    self->at += 1;
    if (kind != 'u') return strchr("\"\\/bfnrt", kind) != NULL;
    for (uint32_t digit = 0; digit < 4; digit += 1) {
        if (hex_value(reader_look(self)) == 16) return false;
        self->at += 1;
    }
    return true;
}

static bool reader_string(json_reader *self) {
    if (!reader_skip(self, '"')) return false;
    json_node *node = reader_add(self, JSON_STRING);
    if (node == NULL) return false;
    while (self->at < self->into->text_bytes) {
        const char now = self->into->text[self->at];
        self->at += 1;
        if (now == '"') {
            node->end = self->at - 1U;
            BLK_ASSERT(node->end >= node->start);
            return true;
        }
        if ((unsigned char)now < 0x20) return false;
        if (now == '\\' && !reader_skip_escape(self)) return false;
    }
    return false;
}

static bool reader_digits(json_reader *self) {
    const uint32_t start = self->at;
    while (reader_look(self) >= '0' && reader_look(self) <= '9') self->at += 1;
    BLK_ASSERT(self->at >= start);
    return self->at > start;
}

static bool reader_number(json_reader *self) {
    json_node *node = reader_add(self, JSON_NUMBER);
    if (node == NULL) return false;
    (void)reader_skip(self, '-');
    // A zero is never before other digits.
    if (!reader_skip(self, '0') && !reader_digits(self)) return false;
    if (reader_skip(self, '.') && !reader_digits(self)) return false;
    if (reader_skip(self, 'e') || reader_skip(self, 'E')) {
        if (!reader_skip(self, '+')) (void)reader_skip(self, '-');
        if (!reader_digits(self)) return false;
    }
    node->end = self->at;
    BLK_ASSERT(node->end > node->start);
    return true;
}

static bool reader_word(json_reader *self, const char *word, json_kind kind) {
    const uint32_t size = (uint32_t)strlen(word);
    BLK_ASSERT(size > 0);
    if (self->into->text_bytes - self->at < size) return false;
    if (memcmp(&self->into->text[self->at], word, size) != 0) return false;
    json_node *node = reader_add(self, kind);
    if (node == NULL) return false;
    self->at += size;
    node->end = self->at;
    return true;
}

// One value that has nothing inside, or the start of one that does.
static bool reader_value(json_reader *self) {
    const char now = reader_look(self);
    if (now == '"') return reader_string(self);
    if (now == 't') return reader_word(self, "true", JSON_TRUE);
    if (now == 'f') return reader_word(self, "false", JSON_FALSE);
    if (now == 'n') return reader_word(self, "null", JSON_NULL);
    if (now != '[' && now != '{') return reader_number(self);
    if (self->depth == JSON_DEPTH_MAX) return false;
    if (reader_add(self, now == '[' ? JSON_ARRAY : JSON_OBJECT) == NULL) return false;
    self->open[self->depth] = self->into->nodes_count - 1U;
    self->depth += 1;
    self->at += 1;
    BLK_ASSERT(self->depth <= JSON_DEPTH_MAX);
    return true;
}

// Ends every array and object that ends here.
static void reader_close(json_reader *self) {
    BLK_ASSERT(self->depth <= JSON_DEPTH_MAX);
    while (self->depth > 0) {
        json_node *node = &self->into->nodes[self->open[self->depth - 1U]];
        reader_skip_spaces(self);
        if (!reader_skip(self, node->kind == JSON_ARRAY ? ']' : '}')) return;
        node->end = self->at;
        node->next = self->into->nodes_count;
        self->depth -= 1;
    }
}

static bool reader_key(json_reader *self) {
    BLK_ASSERT(self->depth > 0);
    if (!reader_string(self)) return false;
    reader_skip_spaces(self);
    if (!reader_skip(self, ':')) return false;
    reader_skip_spaces(self);
    return true;
}

bool json_parse(json *self) {
    BLK_ASSERT(self->text != NULL || self->text_bytes == 0);
    BLK_ASSERT(self->nodes != NULL);
    self->nodes_count = 0;
    json_reader reader = {.into = self};
    reader_skip_spaces(&reader);
    if (!reader_value(&reader)) return false;
    reader_close(&reader);
    while (reader.depth > 0) {
        json_node *node = &self->nodes[reader.open[reader.depth - 1U]];
        if (node->count > 0 && !reader_skip(&reader, ',')) return false;
        reader_skip_spaces(&reader);
        node->count += 1;
        if (node->kind == JSON_OBJECT && !reader_key(&reader)) return false;
        if (!reader_value(&reader)) return false;
        reader_close(&reader);
    }
    reader_skip_spaces(&reader);
    return reader.at == self->text_bytes;
}

uint32_t json_member(const json *self, uint32_t object, const char *key) {
    BLK_ASSERT(object < self->nodes_count);
    BLK_ASSERT(key != NULL);
    if (self->nodes[object].kind != JSON_OBJECT) return JSON_NONE;
    uint32_t at = object + 1U;
    for (uint32_t index = 0; index < self->nodes[object].count; index += 1) {
        BLK_ASSERT(self->nodes[at].kind == JSON_STRING);
        if (json_is_text(self, at, key)) return at + 1U;
        at = self->nodes[at + 1U].next;
    }
    return JSON_NONE;
}

uint32_t json_item(const json *self, uint32_t array, uint32_t at) {
    BLK_ASSERT(array < self->nodes_count);
    const json_node *node = &self->nodes[array];
    if (node->kind != JSON_ARRAY || at >= node->count) return JSON_NONE;
    uint32_t item = array + 1U;
    for (uint32_t index = 0; index < at; index += 1) item = self->nodes[item].next;
    BLK_ASSERT(item < node->next);
    return item;
}

bool json_is_text(const json *self, uint32_t node, const char *text) {
    BLK_ASSERT(text != NULL);
    if (node == JSON_NONE) return false;
    const json_node *string = &self->nodes[node];
    const size_t size = strlen(text);
    if (string->kind != JSON_STRING || string->end - string->start != size) return false;
    return memcmp(&self->text[string->start], text, size) == 0;
}

bool json_integer(const json *self, uint32_t node, int64_t *value) {
    BLK_ASSERT(value != NULL);
    if (node == JSON_NONE || self->nodes[node].kind != JSON_NUMBER) return false;
    uint32_t at = self->nodes[node].start;
    const bool is_negative = self->text[at] == '-';
    if (is_negative) at += 1;
    int64_t sum = 0;
    for (; at < self->nodes[node].end; at += 1) {
        const char digit = self->text[at];
        if (digit < '0' || digit > '9') return false;
        if (sum > (INT64_MAX - 9) / 10) return false;
        sum = (sum * 10) + (digit - '0');
    }
    BLK_ASSERT(sum >= 0);
    *value = is_negative ? -sum : sum;
    return true;
}

static uint32_t text_hex(const char *digits) {
    uint32_t value = 0;
    for (uint32_t at = 0; at < 4; at += 1) value = (value << 4U) | hex_value(digits[at]);
    BLK_ASSERT(value <= UINT16_MAX);
    return value;
}

// The letter after a backslash, and how much it takes.
static uint32_t text_escape(const char *escape, uint32_t rest_bytes, uint32_t *taken_bytes) {
    BLK_ASSERT(rest_bytes > 0);
    static const char names[] = "bfnrt";
    static const char letters[] = "\b\f\n\r\t";
    *taken_bytes = 1;
    const char *name = strchr(names, escape[0]);
    if (name != NULL) return (unsigned char)letters[name - names];
    if (escape[0] != 'u') return (unsigned char)escape[0];
    BLK_ASSERT(rest_bytes >= 5);
    *taken_bytes = 5;
    const uint32_t first = text_hex(&escape[1]);
    if (first < 0xD800 || first > 0xDFFF) return first;
    if (first > 0xDBFF || rest_bytes < 11) return 0xFFFD;
    if (escape[5] != '\\' || escape[6] != 'u') return 0xFFFD;
    const uint32_t second = text_hex(&escape[7]);
    if (second < 0xDC00 || second > 0xDFFF) return 0xFFFD;
    *taken_bytes = 11;
    return 0x10000U + ((first - 0xD800U) << 10U) + (second - 0xDC00U);
}

static uint32_t text_encode(uint32_t point, char *letter) {
    BLK_ASSERT(point <= 0x10FFFF);
    if (point < 0x80) {
        letter[0] = (char)point;
        return 1;
    }
    const uint32_t size = point < 0x800 ? 2U : point < 0x10000 ? 3U : 4U;
    static const uint32_t heads[] = {0, 0, 0xC0, 0xE0, 0xF0};
    for (uint32_t at = size - 1U; at > 0; at -= 1) {
        letter[at] = (char)(0x80U | (point & 0x3FU));
        point >>= 6U;
    }
    letter[0] = (char)(heads[size] | point);
    return size;
}

uint32_t json_text(const json *self, uint32_t node, char *to, uint32_t to_bytes) {
    BLK_ASSERT(node < self->nodes_count);
    BLK_ASSERT(self->nodes[node].kind == JSON_STRING);
    uint32_t at = self->nodes[node].start;
    const uint32_t end = self->nodes[node].end;
    uint32_t size = 0;
    while (at < end) {
        char letter[4] = {self->text[at]};
        uint32_t letter_bytes = 1;
        at += 1;
        if (letter[0] == '\\') {
            uint32_t taken_bytes = 0;
            const uint32_t point = text_escape(&self->text[at], end - at, &taken_bytes);
            letter_bytes = text_encode(point, letter);
            at += taken_bytes;
        }
        for (uint32_t byte = 0; byte < letter_bytes; byte += 1) {
            if (size < to_bytes) to[size] = letter[byte];
            size += 1;
        }
    }
    return size;
}
