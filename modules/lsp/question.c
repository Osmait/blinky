#define BLK_UNSTABLE
#include "lsp/question.h"

#include "base/assert.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_lsp.h"
#include "lsp/method.h"
#include "lsp/sync.h"
#include "lsp/write.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_lsp_shape bk_lsp_question_shape(uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    BK_ASSERT(bk_lsp_method_get(method)->from != BK_LSP_FROM_SERVER);
    switch (method) {
    case BLK_LSP_TEXT_DOCUMENT_CODE_LENS:
    case BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC:
    case BLK_LSP_TEXT_DOCUMENT_DOCUMENT_COLOR:
    case BLK_LSP_TEXT_DOCUMENT_DOCUMENT_LINK:
    case BLK_LSP_TEXT_DOCUMENT_DOCUMENT_SYMBOL:
    case BLK_LSP_TEXT_DOCUMENT_FOLDING_RANGE:
    case BLK_LSP_TEXT_DOCUMENT_FORMATTING:
    case BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL:
    case BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL_DELTA:
    case BLK_LSP_TEXT_DOCUMENT_WILL_SAVE:
    case BLK_LSP_TEXT_DOCUMENT_WILL_SAVE_WAIT_UNTIL:
        return BK_LSP_SHAPE_DOCUMENT;
    case BLK_LSP_TEXT_DOCUMENT_COMPLETION:
    case BLK_LSP_TEXT_DOCUMENT_DECLARATION:
    case BLK_LSP_TEXT_DOCUMENT_DEFINITION:
    case BLK_LSP_TEXT_DOCUMENT_DOCUMENT_HIGHLIGHT:
    case BLK_LSP_TEXT_DOCUMENT_HOVER:
    case BLK_LSP_TEXT_DOCUMENT_IMPLEMENTATION:
    case BLK_LSP_TEXT_DOCUMENT_INLINE_COMPLETION:
    case BLK_LSP_TEXT_DOCUMENT_LINKED_EDITING_RANGE:
    case BLK_LSP_TEXT_DOCUMENT_MONIKER:
    case BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING:
    case BLK_LSP_TEXT_DOCUMENT_PREPARE_CALL_HIERARCHY:
    case BLK_LSP_TEXT_DOCUMENT_PREPARE_RENAME:
    case BLK_LSP_TEXT_DOCUMENT_PREPARE_TYPE_HIERARCHY:
    case BLK_LSP_TEXT_DOCUMENT_REFERENCES:
    case BLK_LSP_TEXT_DOCUMENT_RENAME:
    case BLK_LSP_TEXT_DOCUMENT_SIGNATURE_HELP:
    case BLK_LSP_TEXT_DOCUMENT_TYPE_DEFINITION:
        return BK_LSP_SHAPE_PLACE;
    case BLK_LSP_TEXT_DOCUMENT_CODE_ACTION:
    case BLK_LSP_TEXT_DOCUMENT_COLOR_PRESENTATION:
    case BLK_LSP_TEXT_DOCUMENT_INLAY_HINT:
    case BLK_LSP_TEXT_DOCUMENT_INLINE_VALUE:
    case BLK_LSP_TEXT_DOCUMENT_RANGE_FORMATTING:
    case BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_RANGE:
        return BK_LSP_SHAPE_RANGE;
    case BLK_LSP_TEXT_DOCUMENT_SELECTION_RANGE:
        return BK_LSP_SHAPE_PLACES;
    case BLK_LSP_TEXT_DOCUMENT_RANGES_FORMATTING:
        return BK_LSP_SHAPE_RANGES;
    default:
        return BK_LSP_SHAPE_FREE;
    }
}

const char *bk_lsp_question_text(uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    BK_ASSERT(bk_lsp_method_get(method)->from != BK_LSP_FROM_SERVER);
    switch (method) {
    case BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC:
    case BLK_LSP_TEXT_DOCUMENT_SEMANTIC_TOKENS_FULL_DELTA:
        return "previousResultId";
    case BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING:
        return "ch";
    case BLK_LSP_TEXT_DOCUMENT_RENAME:
        return "newName";
    case BLK_LSP_WORKSPACE_SYMBOL:
        return "query";
    case BLK_LSP_WORKSPACE_TEXT_DOCUMENT_CONTENT:
        return "uri";
    default:
        return NULL;
    }
}

// What the protocol wants always, when the app says nothing.
static const char *question_usual(uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    BK_ASSERT(bk_lsp_method_get(method)->from != BK_LSP_FROM_SERVER);
    switch (method) {
    case BLK_LSP_TEXT_DOCUMENT_CODE_ACTION:
        return "\"context\":{\"diagnostics\":[]}";
    case BLK_LSP_TEXT_DOCUMENT_INLINE_COMPLETION:
        return "\"context\":{\"triggerKind\":2}";
    case BLK_LSP_TEXT_DOCUMENT_REFERENCES:
        return "\"context\":{\"includeDeclaration\":true}";
    case BLK_LSP_TEXT_DOCUMENT_WILL_SAVE:
    case BLK_LSP_TEXT_DOCUMENT_WILL_SAVE_WAIT_UNTIL:
        return "\"reason\":1";
    case BLK_LSP_WORKSPACE_DIAGNOSTIC:
        return "\"previousResultIds\":[]";
    default:
        return NULL;
    }
}

// Whether it has a key that the protocol wants always and that only the app knows: a color, where a
// program stopped, or for a method without a document all that it is about.
static bool question_needs_json(uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    BK_ASSERT(bk_lsp_method_get(method)->from != BK_LSP_FROM_SERVER);
    if (method == BLK_LSP_TEXT_DOCUMENT_COLOR_PRESENTATION) return true;
    if (method == BLK_LSP_TEXT_DOCUMENT_INLINE_VALUE) return true;
    return bk_lsp_question_shape(method) == BK_LSP_SHAPE_FREE &&
           bk_lsp_question_text(method) == NULL && question_usual(method) == NULL;
}

static bool question_formats(uint32_t method) {
    BK_ASSERT(method < BK_LSP_METHODS_COUNT);
    BK_ASSERT(BLK_LSP_TEXT_DOCUMENT_FORMATTING < BK_LSP_METHODS_COUNT);
    return method == BLK_LSP_TEXT_DOCUMENT_FORMATTING ||
           method == BLK_LSP_TEXT_DOCUMENT_RANGE_FORMATTING ||
           method == BLK_LSP_TEXT_DOCUMENT_RANGES_FORMATTING ||
           method == BLK_LSP_TEXT_DOCUMENT_ON_TYPE_FORMATTING;
}

static void write_range(
    bk_lsp_write *write, const blk_text *text, blk_range range, uint32_t encoding) {
    BK_ASSERT(range.start <= range.end);
    BK_ASSERT(write->is_open);
    bk_lsp_write_mark(write, '{');
    bk_lsp_sync_place(write, "start", text, range.start, encoding);
    bk_lsp_sync_place(write, "end", text, range.end, encoding);
    bk_lsp_write_mark(write, '}');
}

static bool text_has(const blk_text *text, blk_range range) {
    blk_place place = {.byte = 0};
    BK_ASSERT(text != NULL);
    if (range.start > range.end) return false;
    BK_ASSERT(range.start <= range.end);
    return blk_text_place(text, range.start, &place) == BLK_OK &&
           blk_text_place(text, range.end, &place) == BLK_OK;
}

static bk_result write_places(bk_lsp_write *write, const blk_lsp_question *question,
    const blk_text *text, uint32_t encoding) {
    const bk_lsp_shape shape = bk_lsp_question_shape(question->method);
    const bool are_many = shape == BK_LSP_SHAPE_PLACES || shape == BK_LSP_SHAPE_RANGES;
    const blk_range one = {.start = question->start,
        .end = shape == BK_LSP_SHAPE_PLACE ? question->start : question->end};
    const blk_range *ranges = are_many ? question->ranges : &one;
    const uint32_t count = are_many ? question->ranges_count : 1;
    BK_ASSERT(write->is_open);
    BK_ASSERT(shape > BK_LSP_SHAPE_DOCUMENT);
    if (count == 0 || ranges == NULL) return BK_INVALID;
    for (uint32_t index = 0; index < count; index += 1) {
        if (!text_has(text, ranges[index])) return BK_INVALID;
    }
    if (shape == BK_LSP_SHAPE_PLACE) {
        bk_lsp_sync_place(write, "position", text, one.start, encoding);
        return BK_OK;
    }
    if (shape == BK_LSP_SHAPE_RANGE) {
        bk_lsp_write_key(write, "range");
        write_range(write, text, one, encoding);
        return BK_OK;
    }
    bk_lsp_write_key(write, shape == BK_LSP_SHAPE_PLACES ? "positions" : "ranges");
    bk_lsp_write_mark(write, '[');
    for (uint32_t index = 0; index < count; index += 1) {
        if (shape == BK_LSP_SHAPE_PLACES) {
            bk_lsp_sync_place(write, NULL, text, ranges[index].start, encoding);
        } else {
            write_range(write, text, ranges[index], encoding);
        }
    }
    bk_lsp_write_mark(write, ']');
    return BK_OK;
}

bk_result bk_lsp_question_write(bk_lsp_write *write, const blk_lsp_question *question,
    const bk_lsp_document *document, uint32_t encoding) {
    const uint32_t method = question->method;
    const bk_lsp_shape shape = bk_lsp_question_shape(method);
    BK_ASSERT(write->is_open);
    BK_ASSERT((shape == BK_LSP_SHAPE_FREE) == (document == NULL));
    if (question->json.text_bytes == 0 && question_needs_json(method)) return BK_INVALID;
    bk_lsp_write_mark(write, '{');
    if (document != NULL) {
        bk_lsp_sync_address(write, document, false);
        bk_lsp_write_mark(write, '}');
    }
    if (shape > BK_LSP_SHAPE_DOCUMENT) {
        const blk_text *text = blk_document_text(document->document);
        const bk_result placed = write_places(write, question, text, encoding);
        if (placed != BK_OK) return placed;
    }
    const char *key = bk_lsp_question_text(method);
    // Without the last answer, a server gives all of its problems.
    const bool is_optional = method == BLK_LSP_TEXT_DOCUMENT_DIAGNOSTIC;
    if (key != NULL && (question->text.text_bytes > 0 || !is_optional)) {
        bk_lsp_write_key(write, key);
        bk_lsp_write_text(write, question->text.text, question->text.text_bytes);
    }
    if (question_formats(method)) {
        bk_lsp_write_key(write, "options");
        bk_lsp_write_mark(write, '{');
        bk_lsp_write_key(write, "tabSize");
        bk_lsp_write_integer(write, question->tab_size == 0 ? 4 : question->tab_size);
        bk_lsp_write_key(write, "insertSpaces");
        bk_lsp_write_bool(write, question->uses_tabs == 0);
        bk_lsp_write_mark(write, '}');
    }
    const char *usual = question_usual(method);
    if (question->json.text_bytes > 0) {
        bk_lsp_write_raw(write, question->json.text, question->json.text_bytes);
    } else if (usual != NULL) {
        uint32_t bytes = 0;
        while (usual[bytes] != '\0') bytes += 1;
        bk_lsp_write_raw(write, (const uint8_t *)usual, bytes);
    }
    bk_lsp_write_mark(write, '}');
    return BK_OK;
}
