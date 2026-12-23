// What each method asks with, so that an app does not write any JSON for the usual ones.
#pragma once

#include "base/result.h"
#include "blinky_lsp.h"
#include "lsp/sync.h"
#include "lsp/write.h"

#include <stdint.h>

typedef enum bk_lsp_shape {
    BK_LSP_SHAPE_FREE,     // Only what the app writes.
    BK_LSP_SHAPE_DOCUMENT, // A document.
    BK_LSP_SHAPE_PLACE,    // And a place of it.
    BK_LSP_SHAPE_RANGE,    // And a range.
    BK_LSP_SHAPE_PLACES,   // And a place for each cursor.
    BK_LSP_SHAPE_RANGES,
} bk_lsp_shape;

bk_lsp_shape bk_lsp_question_shape(uint32_t method);

/// The key where a method has the text of the question, or NULL.
const char *bk_lsp_question_text(uint32_t method);

/// Writes the parameters. BK_INVALID, and part of it written, if a place is not one of the text.
/// `document` is NULL if the method has none.
bk_result bk_lsp_question_write(bk_lsp_write *write, const blk_lsp_question *question,
    const bk_lsp_document *document, uint32_t encoding);
