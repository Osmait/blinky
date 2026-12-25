#include "language/block_at.h"

#include "base/assert.h"
#include "base/direction.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/tokens.h"
#include "language/bracket_find.h"
#include "language/bracket_pairs.h"
#include "rules/language.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/letters.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool block_of_brackets(const bk_reader *reader, bk_bracket_pairs *pairs, uint32_t line_start,
    uint32_t place, bk_inside *block) {
    BK_ASSERT(line_start <= place);
    BK_ASSERT(pairs->document != NULL);
    bk_bracket_pair pair;
    if (place > line_start) {
        bk_letters letters = bk_letters_open(reader, (bk_byte){place});
        uint32_t point = 0;
        const bool has_before = bk_letters_back(&letters, &point);
        BK_ASSERT(has_before);
        if (bk_bracket_find_match(pairs, letters.place.at, &pair) && pair.open.end == place) {
            *block = (bk_inside){.start = pair.open.end, .end = pair.close.start};
            return true;
        }
    }
    if (!bk_bracket_find_match(pairs, place, &pair) || pair.close.start != place) return false;
    *block = (bk_inside){.start = pair.open.end, .end = pair.close.start};
    return true;
}

static uint8_t block_byte(const bk_reader *reader, uint32_t place) {
    BK_ASSERT(place < bk_reader_end(reader).of[BK_SUM_BYTES]);
    uint8_t byte = 0;
    const uint64_t copied = bk_reader_copy(reader, (bk_byte){place}, &byte, 1);
    BK_ASSERT(copied == 1);
    return byte;
}

static bool block_has_right_to_left(const bk_reader *reader, const bk_inside *block) {
    BK_ASSERT(block->start <= block->end);
    bk_letters letters = bk_letters_open(reader, (bk_byte){block->start});
    uint32_t point = 0;
    while (letters.place.at < block->end && bk_letters_next(&letters, &point)) {
        if (bk_direction_is_right_to_left(point)) return true;
    }
    BK_ASSERT(letters.place.at == block->end);
    return false;
}

// The tokens around the place that are of a string are one string, if they start and end with the
// same quote. Monaco does not look at the one of the place, which may be a comment.
static bool block_of_string(bk_editor *editor, const bk_reader *reader, bk_line_bytes line,
    bk_spot spot, bk_inside *block) {
    BK_ASSERT(line.start + spot.column <= line.end);
    const bk_token *tokens = NULL;
    uint32_t count = 0;
    editor->ask = (bk_tokens_ask){
        .tokens = &editor->tokens, .document = editor->document, .is_without_tokens = true};
    const bool has_tokens = bk_tokens_ask_line(&editor->ask, spot.line.at, &tokens, &count);
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens, .document = editor->document};
    if (!has_tokens) return false;
    BK_ASSERT(count > 0);
    uint32_t first = bk_tokens_at(tokens, count, spot.column);
    if (tokens[first].kind != BK_CODE_STRING) return false;
    uint32_t last = first;
    while (first > 0 && tokens[first - 1U].kind == BK_CODE_STRING) first -= 1;
    while (last + 1U < count && tokens[last + 1U].kind == BK_CODE_STRING) last += 1;
    const uint32_t start = first == 0 ? line.start : line.start + tokens[first].start;
    const uint32_t end = last + 1U == count ? line.end : line.start + tokens[last + 1U].start;
    BK_ASSERT(start <= end);
    if (end - start < 2U) return false;
    const uint32_t place = line.start + spot.column;
    if (place != start + 1U && place != end - 1U) return false;
    const uint8_t quote = block_byte(reader, start);
    if (quote != '"' && quote != '\'' && quote != '`') return false;
    if (block_byte(reader, end - 1U) != quote) return false;
    *block = (bk_inside){.start = start + 1U, .end = end - 1U};
    return !block_has_right_to_left(reader, block);
}

bool bk_block_at(bk_editor *editor, bk_bracket_pairs *pairs, bk_spot spot, bk_inside *block) {
    BK_ASSERT(block != NULL);
    BK_ASSERT(pairs == NULL || pairs->document == editor->document);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_line_bytes line = bk_reader_line(&reader, spot.line);
    const uint32_t place = line.start + spot.column;
    BK_ASSERT(place <= line.end);
    if (pairs != NULL && block_of_brackets(&reader, pairs, line.start, place, block)) return true;
    return block_of_string(editor, &reader, line, spot, block);
}
