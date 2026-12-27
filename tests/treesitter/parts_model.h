// What a parse says that changed, against a slow way to know it: all the words of both trees.
#pragma once

#include "blinky_treesitter.h"
#include "text/app.h"
#include "treesitter/parse.h"

#include <stdbool.h>
#include <stdint.h>

#define PARTS_TEXT_MAX 4096U
#define PARTS_WORDS 32U

typedef struct parts_model {
    app_memory memory;
    blk_document *document;
    bk_ts_parse parse;
    uint16_t kinds[PARTS_TEXT_MAX]; // Of the word that has each byte in the last tree, or zero.
} parts_model;

/// C++ where the same letters are read as types or as values, for what is before them.
extern const char parts_templates[];

/// Only one at a time. False if the text has no tree, and then it is closed already.
bool parts_open(parts_model *self, const blk_ts_grammar *grammar, const char *text);
void parts_close(parts_model *self);

/// Writes one of the `PARTS_WORDS` words instead of some bytes, parses, and ends the test if a word
/// that was there is of another kind and is not in a part. False as in `parts_open`.
bool parts_edit(parts_model *self, uint32_t place, uint32_t bytes, uint32_t word);
