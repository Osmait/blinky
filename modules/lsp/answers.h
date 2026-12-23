// What the files that read answers share.
#pragma once

#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/json.h"

#include <stdbool.h>
#include <stdint.h>

/// The list where the items are, or BK_JSON_NONE.
typedef struct bk_lsp_list {
    const bk_json *json;
    uint32_t next; // The next item.
    uint32_t left;
} bk_lsp_list;

/// Of a list, or of one item alone. Of anything else it is empty.
bk_lsp_list bk_lsp_list_of(const blk_lsp *lsp, uint32_t value);

/// False if there are no more.
bool bk_lsp_list_next(bk_lsp_list *self, uint32_t *item);

/// The text of a string, or a NULL one.
blk_piece bk_lsp_text_of(const bk_json *json, uint32_t node);

/// A number that is not negative and fits in 32 bits.
bool bk_lsp_number_of(const bk_json *json, uint32_t node, uint32_t *number);

/// `start` and `end` of a range, as places of the text and as they are.
bool bk_lsp_range_of(const blk_lsp *lsp, uint32_t node, const blk_text *text, blk_range *range);
bool bk_lsp_positions_of(
    const bk_json *json, uint32_t node, blk_position *start, blk_position *end);

/// Counts one more, and says whether it fits.
bool bk_lsp_count(uint32_t *count, uint32_t count_max);

/// What a function that counted answers.
blk_result bk_lsp_counted(uint32_t count, uint32_t count_max);
