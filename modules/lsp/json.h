// Reads one message of a server into an array of nodes. The text is changed: each string is
// written again in its place without its escapes, so nobody copies it to use it.
//
// `tools/json` is another reader, for the files of the tests. That one does not change its text,
// and nobody sends it anything on purpose to break it.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BK_JSON_NONE UINT32_MAX

typedef enum bk_json_kind {
    BK_JSON_NULL,
    BK_JSON_FALSE,
    BK_JSON_TRUE,
    BK_JSON_NUMBER,
    BK_JSON_STRING,
    BK_JSON_ARRAY,
    BK_JSON_OBJECT,
} bk_json_kind;

/// What is inside comes just after its node. In an object, each key is a string before its value.
typedef struct bk_json_node {
    uint32_t start; // In the text. In a string, after the quote. In an array or an object, the one
                    // around it, or BK_JSON_NONE.
    uint32_t count; // Bytes of a string or a number, items of an array, or keys of an object.
    uint32_t next;  // The node after this one and everything inside.
    bk_json_kind kind;
} bk_json_node;

typedef struct bk_json {
    uint8_t *text; // Both belong to whoever calls.
    bk_json_node *nodes;
    uint32_t text_bytes;
    uint32_t nodes_max;
    uint32_t nodes_count;
} bk_json;

typedef enum bk_json_result {
    BK_JSON_OK,
    BK_JSON_WRONG, // It is not JSON, or not UTF-8.
    BK_JSON_LARGE, // It has too many nodes. There is no limit of depth.
} bk_json_result;

/// The first node is the whole value. A half of a pair of UTF-16 becomes U+FFFD.
/// If it is not good, the text is as it was.
bk_json_result bk_json_read(bk_json *self);

/// The value of a key: the first one, if it is there twice. BK_JSON_NONE if it is not there, or if
/// `object` is another thing or BK_JSON_NONE, so that several of these can be joined.
uint32_t bk_json_member(const bk_json *self, uint32_t object, const char *key);

/// The first item of an array, or BK_JSON_NONE if it has none or it is another thing.
/// `nodes[item].next` is the one after it, and there are `nodes[array].count`.
uint32_t bk_json_first(const bk_json *self, uint32_t array);

/// Whether a node is there and is of a kind.
bool bk_json_is(const bk_json *self, uint32_t node, bk_json_kind kind);

/// Whether a node is a string with this text.
bool bk_json_is_text(const bk_json *self, uint32_t node, const char *text);

/// Every line break of a string is one byte then, as in a document. The second time does nothing.
void bk_json_lines(const bk_json *self, uint32_t node);

/// A whole number that fits, also with a point and only zeros after it. False for anything else.
bool bk_json_integer(const bk_json *self, uint32_t node, int64_t *value);

/// A number of ten thousand million or more, however it is written: `1e+21` too.
bool bk_json_is_huge(const bk_json *self, uint32_t node);
