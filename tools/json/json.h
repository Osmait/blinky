// Reads JSON into an array of nodes, without allocating. Each node says where its text is.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define JSON_NONE UINT32_MAX
#define JSON_DEPTH_MAX 64U

typedef enum json_kind {
    JSON_NULL,
    JSON_FALSE,
    JSON_TRUE,
    JSON_NUMBER,
    JSON_STRING,
    JSON_ARRAY,
    JSON_OBJECT,
} json_kind;

/// What is inside comes just after its node. In an object, each key is a string before its value.
typedef struct json_node {
    json_kind kind;
    uint32_t start; // In a string, after the quote.
    uint32_t end;
    uint32_t count; // Of items, or of keys.
    uint32_t next;  // The node after this one and everything inside.
} json_node;

typedef struct json {
    const char *text; // Both belong to whoever calls.
    uint32_t text_bytes;
    json_node *nodes;
    uint32_t nodes_max;
    uint32_t nodes_count;
} json;

/// The first node is the whole value. False if it is not JSON, is too deep or has too many nodes.
bool json_parse(json *self);

/// The value of a key, or `JSON_NONE`.
uint32_t json_member(const json *self, uint32_t object, const char *key);

/// An item of an array, or `JSON_NONE` if it is shorter. It goes over the ones before it.
uint32_t json_item(const json *self, uint32_t array, uint32_t at);

/// Whether a node is a string with this text.
bool json_is_text(const json *self, uint32_t node, const char *text);

/// Whole numbers that fit. False for anything else.
bool json_integer(const json *self, uint32_t node, int64_t *value);

/// Writes the letters of a string in UTF-8, and answers how many bytes it needed. Nothing is
/// written after `to_bytes`. Half a pair of UTF-16 becomes U+FFFD.
uint32_t json_text(const json *self, uint32_t node, char *to, uint32_t to_bytes);
