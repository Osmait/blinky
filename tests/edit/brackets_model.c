#include "edit/brackets_model.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/brackets.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

void brackets_base_open(brackets_base *self, uint32_t line_bytes_max, const char *language) {
    self->memory = (app_memory){.allocations = 0};
    const blk_grammar *grammars[] = {blk_grammar_plaintext(), blk_grammar_vb()};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 2, &self->languages) == BK_OK);
    bk_arena arena = bk_arena_measure();
    (void)bk_brackets_create(&arena, line_bytes_max);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->brackets = bk_brackets_create(&arena, line_bytes_max);
    bk_arena_seal(&arena);
    const bk_name name = {.text = (const uint8_t *)language, .size = (uint32_t)strlen(language)};
    const uint32_t found = bk_languages_find(self->languages, name);
    TEST_CHECK(found != BK_INDEX_NONE);
    bk_brackets_language(&self->brackets, self->languages, found);
}

void brackets_base_close(brackets_base *self) {
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    bk_languages_destroy(self->languages);
}

uint32_t brackets_base_name(const brackets_base *self, const char *text) {
    const bk_name name = {.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
    const uint32_t found = bk_names_find(&self->languages->names, name);
    TEST_CHECK(found != BK_NAME_NONE);
    return found;
}

static char model_open_of(char close) {
    if (close == ')') return '(';
    if (close == ']') return '[';
    return close == '}' ? '{' : 0;
}

static uint32_t model_closed(
    const brackets_model *self, const uint32_t *stack, uint32_t depth, char close) {
    for (uint32_t index = depth; index > 0; index -= 1) {
        if (self->tokens[stack[index - 1U]].letter == model_open_of(close)) return index - 1U;
    }
    return BRACKETS_MODEL_NONE;
}

void brackets_model_read(brackets_model *self, const char *chars, uint32_t line_bytes_max) {
    self->count = 0;
    const uint32_t size = (uint32_t)strlen(chars);
    uint32_t line_start = 0;
    for (uint32_t at = 0; at <= size; at += 1) {
        if (at < size && chars[at] != '\n') continue;
        if (at - line_start <= line_bytes_max) {
            for (uint32_t place = line_start; place < at; place += 1) {
                const char letter = chars[place];
                if (strchr("()[]{}", letter) == NULL) continue;
                self->tokens[self->count] = (brackets_model_token){.start = place,
                    .end = BRACKETS_MODEL_NONE,
                    .letter = letter,
                    .is_close = model_open_of(letter) != 0};
                self->count += 1;
            }
        }
        line_start = at + 1U;
    }
    uint32_t stack[BRACKETS_TEXT_MAX];
    uint32_t depth = 0;
    for (uint32_t index = 0; index < self->count; index += 1) {
        brackets_model_token *token = &self->tokens[index];
        if (!token->is_close) {
            token->is_kept = depth < BK_BRACKETS_DEPTH_MAX;
            if (token->is_kept) stack[depth++] = index;
            continue;
        }
        const uint32_t closed = model_closed(self, stack, depth, token->letter);
        if (closed == BRACKETS_MODEL_NONE) continue;
        for (uint32_t above = closed + 1U; above < depth; above += 1) {
            self->tokens[stack[above]].end = token->start;
        }
        self->tokens[stack[closed]].end = token->start + 1U;
        depth = closed;
    }
}

bool brackets_model_open_at(
    const brackets_model *self, char close, uint32_t place, uint64_t *open) {
    bool found = false;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const brackets_model_token *token = &self->tokens[index];
        if (token->is_close || !token->is_kept || token->start > place) continue;
        if (token->letter != model_open_of(close) || token->end < place) continue;
        if (!found || token->start > *open) *open = token->start;
        found = true;
    }
    return found;
}

bool brackets_model_unmatched_after(const brackets_model *self, char open, uint32_t place) {
    uint32_t stack[BRACKETS_TEXT_MAX];
    uint32_t depth = 0;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const brackets_model_token *token = &self->tokens[index];
        if (!token->is_close) {
            if (token->is_kept) stack[depth++] = index;
            continue;
        }
        const uint32_t closed = model_closed(self, stack, depth, token->letter);
        if (closed != BRACKETS_MODEL_NONE) {
            depth = closed;
        } else if (token->start >= place && model_open_of(token->letter) == open) {
            return true;
        }
    }
    return false;
}
