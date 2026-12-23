#include "edit/hint_place.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/tokens.h"
#include "edit/word_at.h"
#include "rules/language.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ONE_UNIT_BYTES_MAX 3U // A letter of four bytes has two units of UTF-16.

typedef struct line_tokens {
    const bk_token *tokens;
    uint32_t count;
    const uint8_t *text;
    uint32_t bytes;
} line_tokens;

static bk_word hint_token_at(const line_tokens *line, uint32_t index) {
    BK_ASSERT(index < line->count);
    const uint32_t next = index + 1U;
    // The first one is said to start before the line if a comment comes from the line before.
    const bk_word word = {.start = index == 0 ? 0 : line->tokens[index].start,
        .end = next == line->count ? line->bytes : line->tokens[next].start};
    BK_ASSERT(word.start <= word.end);
    return word;
}

static bool is_one_unit(const line_tokens *line, bk_word word) {
    BK_ASSERT(word.start <= word.end);
    BK_ASSERT(word.end <= line->bytes);
    const uint32_t size = word.end - word.start;
    if (size == 0 || size > ONE_UNIT_BYTES_MAX) return false;
    return bk_utf8_letter_bytes(&line->text[word.start], size) == size;
}

// The token of a place. If it has one letter, the one beside it.
static uint32_t token_near(const line_tokens *line, uint32_t at) {
    const uint32_t index = bk_tokens_at(line->tokens, line->count, at);
    BK_ASSERT(index < line->count);
    const bk_word word = hint_token_at(line, index);
    BK_ASSERT(word.start <= at);
    if (!is_one_unit(line, word)) return index;
    // Monaco does not look at the first token from the second one.
    if (word.start == at && index > 1U) return index - 1U;
    const bool is_next = word.end == at && index + 1U < line->count;
    return is_next ? index + 1U : index;
}

bk_hint_home bk_hint_home_at(bk_editor *editor, bk_spot spot) {
    const uint32_t at = spot.column;
    bk_word word = {.start = at, .end = at};
    const bk_result result = bk_word_at_spot(editor, spot, &word);
    BK_ASSERT(result == BK_OK || result == BK_NOTHING_TO_DO || result == BK_LIMIT_REACHED);
    if (result == BK_NOTHING_TO_DO) {
        // The line was copied to look for the word.
        const bk_reader reader = bk_document_reader(editor->document);
        const bk_line_bytes bytes = bk_reader_line(&reader, spot.line);
        line_tokens line = {.text = editor->lines, .bytes = bytes.end - bytes.start};
        editor->ask = (bk_tokens_ask){
            .tokens = &editor->tokens, .document = editor->document, .is_without_tokens = true};
        if (!bk_tokens_ask_line(&editor->ask, spot.line.at, &line.tokens, &line.count)) {
            line.tokens = bk_tokens_plain();
            line.count = 1;
        }
        editor->ask = (bk_tokens_ask){.tokens = &editor->tokens, .document = editor->document};
        word = hint_token_at(&line, token_near(&line, at));
    }
    const bool is_after = word.start < at;
    // The token before one of a single letter ends where it starts, so it is never far.
    const uint32_t end = word.end < at ? at : word.end;
    BK_ASSERT(is_after || end >= at);
    return is_after ? (bk_hint_home){.start = word.start, .end = at, .is_after = true}
                    : (bk_hint_home){.start = at, .end = end, .is_after = false};
}
