// The tree of one document, inside of its block, and the parts of the text whose colours may have
// changed. It never sees the document: only a text that does not change, and a list of edits.
#pragma once

#include "text/reader.h"
#include "treesitter/block.h"

#include <stdbool.h>
#include <stdint.h>
#include <tree_sitter/api.h>

#define TS_EDITS_MAX 64U
#define TS_PARTS_MAX 64U

typedef enum ts_parse_result {
    TS_PARSE_DONE,
    TS_PARSE_MORE,    // It did its steps. Call again with the same text, from any thread.
    TS_PARSE_GAVE_UP, // The block is empty, and the colours of before are what there is.
} ts_parse_result;

/// Some bytes of the text.
typedef struct ts_part {
    uint32_t start;
    uint32_t end;
} ts_part;

typedef struct ts_edits {
    TSInputEdit list[TS_EDITS_MAX];
    uint32_t count;
    bool is_lost; // There were too many, so the tree starts from zero.
} ts_edits;

typedef struct ts_parse {
    ts_block block;
    const TSLanguage *grammar;
    TSParser *parser;            // Inside of the block, as the tree. NULL when it is empty.
    TSTree *tree;                // Of the last text that was parsed.
    ts_edits edits;              // Since that text.
    bool is_running;             // It did not end yet.
    uint32_t gave_up_bytes;      // The size of the text that did not fit, or zero.
    uint64_t steps_max;          // For one text. Each one is some 100 operations of tree-sitter.
    uint64_t steps_total;        // Of the text of now.
    uint32_t steps_left;         // Of this call.
    ts_part parts[TS_PARTS_MAX]; // In order, and none touches another.
    uint32_t parts_count;
} ts_parse;

/// Its block is open and empty.
void ts_parse_open(ts_parse *parse, const TSLanguage *grammar, uint64_t steps_max);

/// It costs a copy of a few numbers, so it may run inside of a key.
void ts_edits_add(ts_edits *edits, const TSInputEdit *edit);

/// Whether a text that did not fit has to wait. `is_asked` is that the app wants it anyway.
bool ts_parse_must_wait(const ts_parse *parse, uint32_t text_bytes, bool is_asked);

/// Starts with a new text, which had those edits since the last one.
void ts_parse_begin(ts_parse *parse, const ts_edits *edits);

/// Goes on. When it is done, `parts` says where the colours may be different.
ts_parse_result ts_parse_run(ts_parse *parse, const bk_reader *text, uint32_t steps);

/// Forgets the tree, after something else left the block empty.
void ts_parse_forget(ts_parse *parse, uint32_t text_bytes);
