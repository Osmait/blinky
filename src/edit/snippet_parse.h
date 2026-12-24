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

/// The first children of a root, and what the templates that come after have to know of them. So a
/// snippet of many edits does not go over all of its tree for each one.
typedef struct bk_snippet_front {
    uint32_t cell;          // The one of the last child that it has, or `BK_MARKER_NONE`.
    uint32_t children;      // How many.
    uint32_t defaults;      // The first ones of the room are theirs.
    uint32_t waiting_first; // The placeholders without a text, which nobody has given yet.
    uint32_t waiting_last;
    bk_slice text; // The last one.
    bool has_text;
    bk_slice written; // The last one with some letter, also of a choice.
    // A placeholder is inside of its own text. Then each template that comes, as in Monaco, puts
    // that text once more inside of what there was, so the front has no children any more.
    bool is_circular;
} bk_snippet_front;

/// No children.
bk_snippet_front bk_snippet_front_open(void);

/// Takes all the children that there are but the last one, which may still get more text.
void bk_snippet_front_advance(bk_snippet_front *front, bk_snippet_room *room, uint32_t root);

/// The first marker after it, to go on with `bk_marker_next`, or `BK_MARKER_NONE`.
uint32_t bk_snippet_front_next(
    const bk_snippet_front *front, const bk_snippet_room *room, uint32_t root);

/// `parseFragment`: a template after what a tree has. The children from the number that it answers
/// on are new. If something in the front changed, because a placeholder of before got its text, the
/// front has no children any more.
uint32_t bk_snippet_parse_after(
    bk_snippet_room *room, uint32_t root, bk_name source, bk_snippet_front *front);

/// `ensureFinalTabstop`.
void bk_snippet_finish(bk_snippet_room *room, uint32_t root, bk_snippet_final final);
