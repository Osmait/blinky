#include "edit/word_at.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/moves.h"
#include "edit/tokens.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The word at a place of a part of a line that has one language.
static bool word_at_part(
    bk_editor *editor, bk_name line, bk_word part, uint32_t language, uint32_t at, bk_word *word) {
    BK_ASSERT(part.start <= at);
    BK_ASSERT(at <= part.end);
    BK_ASSERT(language == BK_INDEX_NONE || editor->languages != NULL);
    const bk_language *rules = language == BK_INDEX_NONE ? NULL
                                                         : &editor->languages->languages[language];
    const bk_name text = {.text = &line.text[part.start], .size = part.end - part.start};
    if (!bk_language_word(rules, &editor->room, text, at - part.start, word)) return false;
    word->start += part.start;
    word->end += part.start;
    return true;
}

bool bk_word_at(bk_editor *editor, bk_name text, bk_spot spot, bk_word *word) {
    const uint32_t at = spot.column;
    BK_ASSERT(at <= text.size);
    if (text.size == 0) return false;
    const bk_token *tokens = NULL;
    uint32_t count = 0;
    const bool has_language = editor->languages != NULL && editor->language != BK_INDEX_NONE;
    if (!has_language || !bk_tokens_ask_line(&editor->ask, spot.line.at, &tokens, &count)) {
        tokens = bk_tokens_plain();
        count = 1;
    }
    BK_ASSERT(count > 0);
    bool has_word = false;
    uint32_t index = bk_tokens_at(tokens, count, at);
    for (uint32_t tries = 0; tries < 2 && !has_word; tries += 1U) {
        const uint32_t language = tokens[index].language;
        uint32_t end = index + 1U;
        while (end < count && tokens[end].language == language) end += 1U;
        while (index > 0 && tokens[index - 1U].language == language) index -= 1U;
        const bk_word part = {.start = index == 0 ? 0U : tokens[index].start,
            .end = end == count ? text.size : tokens[end].start};
        const uint32_t rules = language == BK_INDEX_NONE ? editor->language : language;
        has_word = word_at_part(editor, text, part, rules, at, word);
        if (index == 0 || part.start != at) break;
        index -= 1U;
    }
    return has_word && word->start < word->end;
}

bk_result bk_word_at_spot(bk_editor *editor, bk_spot spot, bk_word *word) {
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    const uint32_t bytes = bk_moves_line_bytes(&moves, spot.line);
    BK_ASSERT(spot.column <= bytes);
    if (bytes > editor->line_bytes_max) return BK_LIMIT_REACHED;
    const bk_byte start = {bk_line_start(&reader, spot.line).of[BK_SUM_BYTES]};
    const uint64_t copied = bk_reader_copy(&reader, start, editor->lines, bytes);
    BK_ASSERT(copied == bytes);
    editor->ask = (bk_tokens_ask){
        .tokens = &editor->tokens, .document = editor->document, .is_without_tokens = true};
    const bk_name text = {.text = editor->lines, .size = bytes};
    const bool has_word = bk_word_at(editor, text, spot, word);
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens, .document = editor->document};
    return has_word ? BK_OK : BK_NOTHING_TO_DO;
}

// The tokens of a line that are ready, or the plain ones.
static const bk_token *tokens_ready(bk_editor *editor, bk_line line, uint32_t *count) {
    const bk_token *tokens = NULL;
    BK_ASSERT(count != NULL);
    editor->ask = (bk_tokens_ask){
        .tokens = &editor->tokens, .document = editor->document, .is_without_tokens = true};
    if (!bk_tokens_ask_line(&editor->ask, line.at, &tokens, count)) {
        tokens = bk_tokens_plain();
        *count = 1;
    }
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens, .document = editor->document};
    BK_ASSERT(*count > 0);
    return tokens;
}

bk_word bk_token_at_spot(bk_editor *editor, bk_spot spot, uint32_t *kind) {
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_line_bytes bytes = bk_reader_line(&reader, spot.line);
    uint32_t count = 0;
    const bk_token *tokens = tokens_ready(editor, spot.line, &count);
    BK_ASSERT(spot.column <= bytes.end - bytes.start);
    const uint32_t index = bk_tokens_at(tokens, count, spot.column);
    BK_ASSERT(index < count);
    *kind = tokens[index].kind;
    const bool is_last = index + 1U == count;
    return (bk_word){.start = index == 0 ? 0 : tokens[index].start,
        .end = is_last ? bytes.end - bytes.start : tokens[index + 1U].start};
}

bool bk_word_is_whole(bk_editor *editor, bk_spot spot, bk_name text) {
    BK_ASSERT(text.text != NULL);
    BK_ASSERT(text.size > 0);
    const bk_language *rules = NULL;
    if (editor->languages != NULL && editor->language != BK_INDEX_NONE) {
        uint32_t count = 0;
        const bk_token *tokens = tokens_ready(editor, spot.line, &count);
        const uint32_t own = tokens[bk_tokens_at(tokens, count, spot.column)].language;
        const uint32_t language = own == BK_INDEX_NONE ? editor->language : own;
        rules = &editor->languages->languages[language];
    }
    bk_word word = {.start = 0, .end = 0};
    if (!bk_language_word_next(rules, &editor->room, text, 0, &word)) return false;
    return word.start == 0 && word.end == text.size;
}
