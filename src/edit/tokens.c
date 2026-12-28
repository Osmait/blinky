#include "edit/tokens.h"

#include "base/assert.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/colours.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void bk_tokens_follow(const bk_tokens *tokens) {
    BK_ASSERT(tokens != NULL);
    BK_ASSERT(tokens->source != BK_TOKENS_COLOURS || tokens->colours != NULL);
    if (tokens->source == BK_TOKENS_COLOURS) bk_colours_follow(tokens->colours);
}

// Whether the tokens of a line are in order, and each one is of something that there is.
static bool tokens_are_good(const bk_token *first, uint32_t count, uint32_t languages_count) {
    BK_ASSERT(first != NULL || count == 0);
    BK_ASSERT(languages_count < BK_INDEX_NONE);
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_token *token = &first[index];
        if (index == 0 && token->start != 0) return false;
        if (index > 0 && token->start < first[index - 1U].start) return false;
        if (token->kind > BK_CODE_REGEX || token->type != 0) return false;
        const uint32_t language = bk_token_language(token, BK_INDEX_NONE);
        if (language != BK_INDEX_NONE && language >= languages_count) return false;
    }
    return true;
}

bool bk_tokens_check(bk_tokens *tokens, const bk_tokens_bounds *bounds) {
    BK_ASSERT(tokens->source == BK_TOKENS_GIVEN);
    BK_ASSERT(bounds->lines > 0);
    if (tokens->lines_count > bounds->lines) return false;
    if (tokens->tokens == NULL && bounds->tokens_count > 0) return false;
    if (tokens->line_first == NULL && tokens->lines_count > 0) return false;
    if (tokens->inserted == NULL && tokens->inserted_count > 0) return false;
    uint32_t ready = 0;
    for (uint32_t line = 0; line < tokens->lines_count; line += 1) {
        const uint32_t start = tokens->line_first[line];
        const uint32_t end = tokens->line_first[line + 1U];
        if (start > end || end > bounds->tokens_count) return false;
        if (start == end) continue;
        const uint32_t languages_count = bounds->languages_count;
        if (!tokens_are_good(&tokens->tokens[start], end - start, languages_count)) return false;
        if (ready == line) ready += 1;
    }
    for (uint32_t index = 0; index < tokens->inserted_count; index += 1) {
        const bk_tokens_inserted *one = &tokens->inserted[index];
        if (one->letter == 0 || one->kind > BK_CODE_REGEX) return false;
    }
    tokens->lines_ready = ready;
    tokens->is_complete = ready == bounds->lines;
    return true;
}

// The line is all in one piece of the text, as most of them are.
static bool tokens_are_in_piece(
    const bk_token *first, uint32_t count, const uint8_t *text, uint32_t size) {
    BK_ASSERT(first != NULL || count == 0);
    BK_ASSERT(text != NULL);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t start = first[index].start;
        if (start > size) return false;
        // What ends the line comes after a whole letter.
        if (start < size && bk_utf8_is_tail(text[start])) return false;
    }
    return true;
}

static bool tokens_are_in_line(
    const bk_token *first, uint32_t count, const bk_reader *reader, bk_line_bytes line) {
    BK_ASSERT(first != NULL || count == 0);
    BK_ASSERT(line.start <= line.end);
    const uint32_t size = line.end - line.start;
    bk_reader_near near = {.leaf = NULL};
    bk_chunk chunk = {.size_bytes = 0};
    uint32_t chunk_start = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint32_t start = first[index].start;
        if (start > size) return false;
        if (start == size) continue;
        while (start - chunk_start >= chunk.size_bytes) {
            chunk_start += chunk.size_bytes;
            chunk = bk_reader_chunk_near(reader, (bk_byte){line.start + chunk_start}, &near);
            BK_ASSERT(chunk.size_bytes > 0);
        }
        if (bk_utf8_is_tail(chunk.text[start - chunk_start])) return false;
    }
    return true;
}

bool bk_tokens_are_placed(const bk_tokens *tokens, const bk_reader *reader) {
    BK_ASSERT(tokens->source == BK_TOKENS_GIVEN);
    BK_ASSERT(tokens->lines_count <= bk_line_count(reader));
    bk_reader_near near = {.leaf = NULL};
    bk_chunk chunk = {.size_bytes = 0};
    uint32_t used = 0; // Of the piece.
    uint32_t start = 0;
    for (uint32_t line = 0; line < tokens->lines_count; line += 1) {
        if (used == chunk.size_bytes) {
            chunk = bk_reader_chunk_near(reader, (bk_byte){start}, &near);
            used = 0;
        }
        const uint32_t at = tokens->line_first[line];
        const uint32_t count = tokens->line_first[line + 1U] - at;
        const bk_token *first = count == 0 ? NULL : &tokens->tokens[at];
        const uint32_t left = chunk.size_bytes - used;
        const uint8_t *text = left == 0 ? NULL : &chunk.text[used];
        const uint32_t size = left == 0 ? 0 : (uint32_t)bk_utf8_find_byte(text, left, '\n');
        if (size < left) {
            if (!tokens_are_in_piece(first, count, text, size)) return false;
            used += size + 1U;
            start += size + 1U;
            continue;
        }
        const bk_line_bytes bytes = bk_reader_line(reader, (bk_line){line});
        if (!tokens_are_in_line(first, count, reader, bytes)) return false;
        chunk.size_bytes = 0;
        used = 0;
        start = bytes.end + 1U;
    }
    return true;
}

void bk_tokens_forget(bk_tokens *tokens) {
    BK_ASSERT(tokens != NULL);
    if (tokens->source != BK_TOKENS_GIVEN) return;
    *tokens = (bk_tokens){.source = BK_TOKENS_GIVEN, .version = tokens->version};
    BK_ASSERT(!tokens->is_complete);
}

bool bk_tokens_line(const bk_tokens *tokens, uint64_t version, uint32_t line,
    const bk_token **first, uint32_t *count) {
    BK_ASSERT(first != NULL);
    BK_ASSERT(count != NULL);
    *first = NULL;
    *count = 0;
    BK_ASSERT(tokens->source != BK_TOKENS_COLOURS);
    if (tokens->source == BK_TOKENS_NONE) return true;
    BK_ASSERT(tokens->source == BK_TOKENS_GIVEN);
    if (tokens->version != version || line >= tokens->lines_count) return false;
    BK_ASSERT(tokens->line_first != NULL);
    const uint32_t start = tokens->line_first[line];
    const uint32_t end = tokens->line_first[line + 1U];
    BK_ASSERT(start <= end);
    // A line has one token at least: one without any is not coloured yet.
    if (start == end) return false;
    *first = start == end ? NULL : &tokens->tokens[start];
    *count = end - start;
    for (uint32_t index = 1; index < *count; index += 1) {
        BK_ASSERT((*first)[index - 1U].start <= (*first)[index].start);
    }
    return true;
}

uint32_t bk_token_language(const bk_token *token, uint32_t own) {
    BK_ASSERT(token != NULL);
    BK_ASSERT(own != BLK_LANGUAGE_UNKNOWN);
    if (token->language == BK_INDEX_NONE) return own;
    return token->language == BLK_LANGUAGE_UNKNOWN ? BK_INDEX_NONE : token->language;
}

uint32_t bk_tokens_at(const bk_token *first, uint32_t count, int64_t byte) {
    BK_ASSERT(count > 0);
    BK_ASSERT(first != NULL);
    uint32_t low = 0;
    uint32_t high = count - 1U;
    // The last one that starts at the byte or before: each step halves what is left.
    while (low < high) {
        const uint32_t middle = low + ((high - low + 1U) / 2U);
        if ((int64_t)first[middle].start <= byte) {
            low = middle;
        } else {
            high = middle - 1U;
        }
    }
    BK_ASSERT(low == 0 || (int64_t)first[low].start <= byte);
    return low;
}

bool bk_tokens_inserting(
    const bk_tokens *tokens, uint64_t version, const bk_tokens_need *need, uint32_t *kind) {
    BK_ASSERT(need->letter != 0);
    BK_ASSERT(kind != NULL);
    *kind = BK_CODE_PLAIN;
    if (tokens->source == BK_TOKENS_NONE) return true;
    if (tokens->version != version) return false;
    BK_ASSERT(tokens->inserted != NULL || tokens->inserted_count == 0);
    for (uint32_t index = 0; index < tokens->inserted_count; index += 1) {
        const bk_tokens_inserted *one = &tokens->inserted[index];
        const bool is_same = one->line == need->line && one->column == need->column &&
                             one->letter == need->letter;
        if (!is_same) continue;
        BK_ASSERT(one->kind <= BK_CODE_REGEX);
        *kind = one->kind;
        return true;
    }
    return false;
}

// Monaco's default tokens: one plain token whose brackets are brackets.
static const bk_token tokens_plain = {
    .start = 0, .language = BK_INDEX_NONE, .kind = BK_CODE_PLAIN, .has_brackets = true};

static bool tokens_missing(bk_tokens_ask *ask, bk_tokens_need need) {
    BK_ASSERT(!ask->is_without_tokens);
    if (!ask->has_need) {
        ask->has_need = true;
        ask->need = need;
    }
    return false;
}

const bk_token *bk_tokens_plain(void) {
    BK_ASSERT(tokens_plain.kind == BK_CODE_PLAIN);
    BK_ASSERT(tokens_plain.has_brackets);
    return &tokens_plain;
}

// The tokens of a line from the source that it has.
static bool tokens_line_of(
    bk_tokens_ask *ask, uint32_t line, const bk_token **first, uint32_t *count) {
    const bk_tokens *tokens = ask->tokens;
    if (tokens->source != BK_TOKENS_COLOURS) {
        return bk_tokens_line(tokens, ask->document->version, line, first, count);
    }
    BK_ASSERT(tokens->colours != NULL);
    BK_ASSERT(tokens->colours->document == ask->document);
    return bk_colours_line(tokens->colours, line, &ask->lines, first, count);
}

bool bk_tokens_ask_line(
    bk_tokens_ask *ask, uint32_t line, const bk_token **first, uint32_t *count) {
    BK_ASSERT(ask->tokens != NULL);
    BK_ASSERT(ask->document != NULL);
    if (!tokens_line_of(ask, line, first, count)) {
        if (ask->is_without_tokens) return false;
        return tokens_missing(ask, (bk_tokens_need){.line = line});
    }
    if (*count == 0) {
        *first = &tokens_plain;
        *count = 1;
    }
    return true;
}

bool bk_tokens_ask_inserting(bk_tokens_ask *ask, bk_tokens_need need, uint32_t *kind) {
    BK_ASSERT(ask->tokens != NULL);
    BK_ASSERT(need.letter != 0);
    const bk_tokens *tokens = ask->tokens;
    if (tokens->source == BK_TOKENS_COLOURS) {
        if (bk_colours_inserting(tokens->colours, &need, &ask->lines, kind)) return true;
    } else if (bk_tokens_inserting(tokens, ask->document->version, &need, kind)) {
        return true;
    }
    if (ask->is_without_tokens) return false;
    return tokens_missing(ask, need);
}

bool bk_tokens_ask_complete(const bk_tokens_ask *ask) {
    BK_ASSERT(ask->tokens != NULL);
    BK_ASSERT(ask->document != NULL);
    const bk_tokens *tokens = ask->tokens;
    if (tokens->source == BK_TOKENS_NONE) return true;
    if (tokens->source == BK_TOKENS_COLOURS) {
        bk_colours_follow(tokens->colours);
        return bk_colours_is_complete(tokens->colours);
    }
    return tokens->is_complete && tokens->version == ask->document->version;
}

bool bk_tokens_ask_ready(bk_tokens_ask *ask, uint32_t line) {
    BK_ASSERT(ask->tokens != NULL);
    const bk_token *first = NULL;
    uint32_t count = 0;
    const bool is_ready = bk_tokens_ask_line(ask, line, &first, &count);
    BK_ASSERT(!is_ready || count > 0);
    return is_ready;
}
