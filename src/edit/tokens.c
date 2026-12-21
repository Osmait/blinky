#include "edit/tokens.h"

#include "base/assert.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "text/document.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool bk_tokens_line(const bk_tokens *tokens, uint64_t version, uint32_t line,
    const bk_token **first, uint32_t *count) {
    BK_ASSERT(first != NULL);
    BK_ASSERT(count != NULL);
    *first = NULL;
    *count = 0;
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
        const bool is_same = one->need.line == need->line && one->need.column == need->column &&
                             one->need.letter == need->letter;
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

bool bk_tokens_ask_line(
    bk_tokens_ask *ask, uint32_t line, const bk_token **first, uint32_t *count) {
    BK_ASSERT(ask->tokens != NULL);
    BK_ASSERT(ask->document != NULL);
    if (!bk_tokens_line(ask->tokens, ask->document->version, line, first, count)) {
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
    if (bk_tokens_inserting(ask->tokens, ask->document->version, &need, kind)) return true;
    if (ask->is_without_tokens) return false;
    return tokens_missing(ask, need);
}

bool bk_tokens_ask_complete(const bk_tokens_ask *ask) {
    BK_ASSERT(ask->tokens != NULL);
    BK_ASSERT(ask->document != NULL);
    const bk_tokens *tokens = ask->tokens;
    if (tokens->source == BK_TOKENS_NONE) return true;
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
