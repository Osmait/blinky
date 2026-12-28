#include "edit/word_at.h"

#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/tokens.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The word at a place of a part of a text that has one language.
static bool word_at_part(
    bk_editor *editor, bk_name line, bk_word part, uint32_t language, uint32_t at, bk_word *word) {
    BK_ASSERT(part.start <= at);
    BK_ASSERT(at <= part.end);
    BK_ASSERT(part.end <= line.size);
    BK_ASSERT(language == BK_INDEX_NONE || editor->languages != NULL);
    const bk_language *rules = language == BK_INDEX_NONE ? NULL
                                                         : &editor->languages->languages[language];
    const bk_name text = {.text = &line.text[part.start], .size = part.end - part.start};
    if (!bk_language_word(rules, &editor->room, text, at - part.start, word)) return false;
    word->start += part.start;
    word->end += part.start;
    return true;
}

// The part of some tokens of a line, in a text that is only from its byte `first` on.
static bk_word word_part(const bk_word_line *read, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end >= read->first);
    const uint32_t size = end - read->first;
    return (bk_word){.start = start > read->first ? start - read->first : 0,
        .end = size < read->text.size ? size : read->text.size};
}

// The part of one language around a token of a line. The tokens of a line may be thousands, and all
// of them of one language, so whoever asks about many places keeps the last part.
static void word_part_find(const bk_editor *editor, bk_word_line *read, const bk_token *tokens,
    uint32_t count, uint32_t index) {
    BK_ASSERT(index < count);
    BK_ASSERT(read->has_text);
    const uint32_t language = tokens[index].language;
    uint32_t end = index + 1U;
    while (end < count && tokens[end].language == language) end += 1U;
    while (index > 0 && tokens[index - 1U].language == language) index -= 1U;
    read->part = word_part(
        read, index == 0 ? 0U : tokens[index].start, end == count ? UINT32_MAX : tokens[end].start);
    read->part_language = bk_token_language(&tokens[index], editor->language);
    read->part_token = index;
}

// `bk_word_at`, in a line that was read.
static bool word_at_line(bk_editor *editor, bk_word_line *read, uint32_t column, bk_word *word) {
    BK_ASSERT(column >= read->first);
    const uint32_t at = column - read->first;
    BK_ASSERT(at <= read->text.size);
    if (read->text.size == 0) return false;
    const bk_token *tokens = NULL;
    uint32_t count = 0;
    const bool has_language = editor->languages != NULL && editor->language != BK_INDEX_NONE;
    if (!has_language || !bk_tokens_ask_line(&editor->ask, read->line.at, &tokens, &count)) {
        tokens = bk_tokens_plain();
        count = 1;
    }
    BK_ASSERT(count > 0);
    const bool is_seen = read->part.start <= at && at < read->part.end;
    if (!is_seen) word_part_find(editor, read, tokens, count, bk_tokens_at(tokens, count, column));
    for (uint32_t tries = 0; tries < 2; tries += 1U) {
        const uint32_t rules = read->part_language;
        const bk_word part = read->part;
        if (word_at_part(editor, read->text, part, rules, at, word)) {
            word->start += read->first;
            word->end += read->first;
            return word->start < word->end;
        }
        // The word that ends there may be of the language before.
        if (read->part_token == 0 || part.start != at) return false;
        if (tries == 0) word_part_find(editor, read, tokens, count, read->part_token - 1U);
    }
    return false;
}

bool bk_word_at(bk_editor *editor, bk_name text, uint32_t first, bk_spot spot, bk_word *word) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(spot.column >= first);
    bk_word_line read = {.has_text = true, .line = spot.line, .first = first, .text = text};
    return word_at_line(editor, &read, spot.column, word);
}

bool bk_word_line_read(bk_editor *editor, bk_line line, bk_word_line *read) {
    BK_ASSERT(read != NULL);
    if (read->has_text && read->line.at == line.at) return true;
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_line_bytes place = bk_reader_line(&reader, line);
    const uint32_t bytes = place.end - place.start;
    if (bytes > editor->line_bytes_max) return false;
    const uint64_t copied = bk_reader_copy(&reader, (bk_byte){place.start}, editor->lines, bytes);
    BK_ASSERT(copied == bytes);
    *read = (bk_word_line){
        .has_text = true, .line = line, .text = {.text = editor->lines, .size = bytes}};
    return true;
}

bk_result bk_word_in_line(bk_editor *editor, bk_word_line *read, uint32_t column, bk_word *word) {
    BK_ASSERT(read->has_text);
    BK_ASSERT(read->text.text == editor->lines);
    BK_ASSERT(column <= read->text.size);
    editor->ask = (bk_tokens_ask){
        .tokens = &editor->tokens, .document = editor->document, .is_without_tokens = true};
    const bool has_word = word_at_line(editor, read, column, word);
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens, .document = editor->document};
    return has_word ? BK_OK : BK_NOTHING_TO_DO;
}

bk_result bk_word_at_spot(bk_editor *editor, bk_spot spot, bk_word *word) {
    bk_word_line read = {.has_text = false};
    if (!bk_word_line_read(editor, spot.line, &read)) return BK_LIMIT_REACHED;
    return bk_word_in_line(editor, &read, spot.column, word);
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
        const bk_token *token = &tokens[bk_tokens_at(tokens, count, spot.column)];
        const uint32_t language = bk_token_language(token, editor->language);
        if (language != BK_INDEX_NONE) rules = &editor->languages->languages[language];
    }
    bk_word word = {.start = 0, .end = 0};
    if (!bk_language_word_next(rules, &editor->room, text, 0, &word)) return false;
    return word.start == 0 && word.end == text.size;
}
