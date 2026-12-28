// The brackets of a text as a list, with the tree beside it, and random changes of both. Reading
// the list from its start is slow and simple, and it says what the tree has to answer.
#pragma once

#include "language/bracket_tree.h"
#include "rules/grammar.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>

#define ITEMS_MAX 20000U

typedef struct bracket_item {
    uint32_t key;
    uint32_t kind;
} bracket_item;

typedef struct bracket_items {
    app_memory memory;
    bk_languages *languages;
    void *place;
    uint64_t place_bytes;
    bk_bracket_tree tree;
    bracket_item list[ITEMS_MAX];
    uint32_t count;
    uint32_t size; // Of the text.
    test_random random;
} bracket_items;

/// Languages: 0 is plain text, 1 is HTML and 2 is Visual Basic.
void bracket_items_open(bracket_items *self, uint32_t items_max, uint64_t seed);
void bracket_items_close(bracket_items *self);

/// The kind of a text of a language.
uint32_t bracket_items_kind(const bracket_items *self, uint32_t language, const char *text);

/// Instead of the text from one byte to another there is one of `size` bytes with some brackets,
/// from those of one language. `chance` in 100 of the bytes has one.
void bracket_items_change(
    bracket_items *self, uint32_t start, uint32_t end, uint32_t size, uint32_t chance);

/// The text is empty again, as when a document gets another language.
void bracket_items_clear(bracket_items *self);

/// A random change, of any size.
void bracket_items_step(bracket_items *self);

/// Goes over the whole tree: how full it is, its sums, its rests, what its branches keep, and its
/// items against the list.
void bracket_items_check(bracket_items *self);
