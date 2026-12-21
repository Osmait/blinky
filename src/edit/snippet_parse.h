// From a template of TextMate to its tree, as `SnippetParser` of Monaco: what makes no sense is
// text, and never an error.
#pragma once

#include "edit/snippet.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// The tokens of a template.
typedef enum bk_snippet_token_kind {
    BK_SNIPPET_DOLLAR,
    BK_SNIPPET_COLON,
    BK_SNIPPET_COMMA,
    BK_SNIPPET_CURLY_OPEN,
    BK_SNIPPET_CURLY_CLOSE,
    BK_SNIPPET_BACKSLASH,
    BK_SNIPPET_SLASH,
    BK_SNIPPET_PIPE,
    BK_SNIPPET_NUMBER,
    BK_SNIPPET_WORD, // The name of a variable.
    BK_SNIPPET_OTHER,
    BK_SNIPPET_PLUS,
    BK_SNIPPET_DASH,
    BK_SNIPPET_QUESTION,
    BK_SNIPPET_END,
} bk_snippet_token_kind;

typedef struct bk_snippet_token {
    bk_snippet_token_kind kind;
    uint32_t start;
    uint32_t bytes;
} bk_snippet_token;

/// `Scanner.next` from a byte of a text.
bk_snippet_token bk_snippet_scan(bk_name text, uint32_t at);

typedef struct bk_snippet_final {
    bool is_inserted; // A final place at the end if there are others and none is the final one.
    bool is_enforced; // Also if there are no others.
} bk_snippet_final;

/// The root of the tree of a template.
uint32_t bk_snippet_parse(bk_snippet_room *room, bk_name source, bk_snippet_final final);

/// `parseFragment`: a template after what a tree has. The children from the number that it answers
/// on are new.
uint32_t bk_snippet_parse_after(bk_snippet_room *room, uint32_t root, bk_name source);

/// `ensureFinalTabstop`.
void bk_snippet_finish(bk_snippet_room *room, uint32_t root, bk_snippet_final final);
