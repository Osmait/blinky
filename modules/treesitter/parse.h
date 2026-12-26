// The tree of one document, inside of its block, and the parts of the text whose colours may have
// changed. It never sees the document: only a text that does not change, and a list of edits.
#pragma once

#include "blinky.h"
#include "treesitter/block.h"

#include <stdbool.h>
#include <stdint.h>
#include <tree_sitter/api.h>

#define TS_EDITS_MAX 64U
#define TS_PARTS_MAX 64U

typedef enum bk_ts_parse_result {
    TS_PARSE_DONE,
    TS_PARSE_MORE,    // It did its steps. Call again with the same text, from any thread.
    TS_PARSE_GAVE_UP, // The block is empty, and the colours of before are what there is.
} bk_ts_parse_result;

/// Some bytes of the text.
typedef struct bk_ts_part {
    uint32_t start;
    uint32_t end;
} bk_ts_part;

typedef struct bk_ts_edits {
    TSInputEdit list[TS_EDITS_MAX];
    uint32_t count;
    bool is_lost; // There were too many, so the tree starts from zero.
} bk_ts_edits;

typedef struct bk_ts_parse {
    bk_ts_block block;
    const TSLanguage *grammar;
    TSParser *parser;      // Inside of the block, as the tree. NULL when it is empty.
    TSTree *tree;          // Of the last text that was parsed.
    TSQueryCursor *cursor; // Where the painting of a part paused, in the block too, or NULL.
    TSQueryCursorOptions painting;
    bk_ts_edits edits;      // Since that text.
    bool is_running;        // It did not end yet.
    uint32_t gave_up_bytes; // The size of the text that was too large, or zero.
    uint64_t steps_max;     // For one text, with its painting. Each one is some 100 operations.
    uint64_t steps_most;    // The ones that a text as long as the one of now may need, up to those.
    uint64_t steps_total;   // Of the text of now.
    uint32_t steps_left;    // Of this call.
    uint32_t operations;    // Of the conditions, that do not make a step yet.
    bool is_paused;         // This call used all of its steps.
    bk_ts_part parts[TS_PARTS_MAX]; // In order. None touches another until one is made longer.
    uint32_t parts_count;
    bk_ts_part reach;     // Of the matches that touch the last part, as far as they were found.
    bool is_reach_at_end; // Its start was looked at already.
    bool is_reach_done;   // The last part is as long as the conditions of its matches need.
} bk_ts_parse;

/// Its block is open and empty.
void bk_ts_parse_open(bk_ts_parse *parse, const TSLanguage *grammar, uint64_t steps_max);

/// It costs a copy of a few numbers, so it may run inside of a key.
void bk_ts_edits_add(bk_ts_edits *edits, const TSInputEdit *edit);

/// Whether a text that did not fit has to wait. `is_asked` is that the app wants it anyway.
bool bk_ts_parse_must_wait(const bk_ts_parse *parse, uint32_t text_bytes, bool is_asked);

/// Starts with a new text, which had those edits since the last one.
void bk_ts_parse_begin(bk_ts_parse *parse, const bk_ts_edits *edits);

/// Goes on. When it is done, `parts` says where the colours may be different.
bk_ts_parse_result bk_ts_parse_run(bk_ts_parse *parse, const blk_text *text, uint32_t steps);

/// Counts one step, and answers whether tree-sitter has to pause before it.
bool bk_ts_parse_pauses(bk_ts_parse *parse);

/// Takes what the conditions of a query did from the steps of this call, and not from the ones of
/// the text: each node has its own limit there, so they always end.
void bk_ts_parse_spend(bk_ts_parse *parse, uint32_t operations);

/// Forgets the tree, after something left the block empty and before it runs again. The text only
/// waits if its size is the reason: some short ones are wrong in a way that never ends.
void bk_ts_parse_forget(bk_ts_parse *parse, uint32_t text_bytes);
