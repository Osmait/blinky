// The brackets of a language without an editor, and the model of what they answer.
#pragma once

#include "edit/brackets.h"
#include "rules/language.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>

#define BRACKETS_TEXT_MAX 400U // Bytes, so also brackets.
#define BRACKETS_MODEL_NONE UINT32_MAX

typedef struct brackets_base {
    app_memory memory;
    bk_languages *languages;
    void *place;
    uint64_t bytes;
    bk_brackets brackets;
} brackets_base;

/// `language` is `plaintext` or `vb`.
void brackets_base_open(brackets_base *self, uint32_t line_bytes_max, const char *language);
void brackets_base_close(brackets_base *self);

/// The name of the text of a bracket.
uint32_t brackets_base_name(const brackets_base *self, const char *text);

// The model: the whole text as a string, its brackets found one letter at a time, and the stack
// that pairs them.
typedef struct brackets_model_token {
    uint32_t start;
    uint32_t end; // Of its pair, for one that opens: `BRACKETS_MODEL_NONE` while it is open.
    char letter;
    bool is_close;
    bool is_kept; // An open one deeper than the stack has room for is text.
} brackets_model_token;

typedef struct brackets_model {
    brackets_model_token tokens[BRACKETS_TEXT_MAX];
    uint32_t count;
} brackets_model;

void brackets_model_read(brackets_model *self, const char *chars, uint32_t line_bytes_max);
bool brackets_model_open_at(const brackets_model *self, char close, uint32_t place, uint64_t *open);
bool brackets_model_unmatched_after(const brackets_model *self, char open, uint32_t place);
