// The colours that come from outside: the semantic tokens of a language server, or the ones of
// tree-sitter. They arrive late, move with every edit, and go over the ones of Monarch.
// `SparseTokensStore` of Monaco. `docs/budgets/given-tokens.md` says what they cost.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "base/arena.h"
#include "base/result.h"
#include "edit/tokens.h"
#include "text/marks.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_document bk_document;

#define BK_GIVEN_MAX (1U << 24U)
#define BK_GIVEN_BLOCK_TOKENS 128U
#define BK_GIVEN_CHANGES_MAX 256U
#define BK_GIVEN_NONE UINT32_MAX // No value: nobody gave a token here.
#define BK_GIVEN_LAYERS 2U       // One over another, in one view.

/// A token that somebody gives, in bytes of the text: the one of the app, whose arrays are read and
/// written where they are. `value` is of the app, but not `BK_GIVEN_NONE`.
typedef blk_given_token bk_given_token;

/// `start` is from the one of its block.
typedef struct bk_given_item {
    uint32_t start;
    uint32_t bytes;
    uint32_t value;
} bk_given_item;

typedef struct bk_given_block {
    bk_given_item items[BK_GIVEN_BLOCK_TOKENS];
} bk_given_block;

/// The blocks in order. Each one has something.
typedef struct bk_given_list {
    uint32_t *starts; // Of the text. The items of the block go from here.
    uint32_t *counts;
    uint32_t *blocks;
    uint32_t count;
    uint32_t tokens; // Of all of them.
} bk_given_list;

/// An edit that an answer may not know.
typedef struct bk_given_change {
    uint64_t version; // Of the document, with it.
    uint32_t start;
    uint32_t end_old;
    uint32_t end_new;
    bool has_break; // In what was written.
    bool is_word;   // One ASCII letter or digit was written.
} bk_given_change;

typedef struct bk_given {
    bk_document *document; // NULL if they follow none.
    bk_given_block *blocks;
    uint32_t *free; // The blocks that somebody used, and nobody does now.
    uint32_t free_count;
    uint32_t blocks_top; // From this one on, nobody has used them.
    uint32_t blocks_max;
    uint32_t count_max; // Tokens.
    bk_given_list shown;
    bk_given_list next; // An answer, while it goes through the changes that it missed.
    bk_given_change *changes;
    uint32_t changes_first; // The oldest one. They go around.
    uint32_t changes_count;
    uint64_t version_first; // An answer about an older text is refused.
    uint64_t version;       // It goes up when something changes, but for an edit.
    bool keeps_lines;
} bk_given;

/// With `keeps_lines`, a token may go on in the next lines, and a line break does not cut it.
bk_given bk_given_create(bk_arena *arena, uint32_t count_max, bool keeps_lines);

/// They follow a document until `bk_given_detach`, which leaves none. Their address cannot change
/// meanwhile. `BK_LIMIT_REACHED` if too many objects follow the document.
bk_result bk_given_attach(bk_given *given, bk_document *document);
void bk_given_detach(bk_given *given);

/// What somebody says of a part of the text.
typedef struct bk_given_answer {
    uint64_t version;             // Of the document that was asked about.
    bk_mark_range range;          // Of that text.
    const bk_given_token *tokens; // By where they start. What is over the one before is cut.
    uint32_t count;
} bk_given_answer;

/// Puts an answer in the place of what there was, as `setPartial`: the tokens that touch its range
/// are forgotten. With `keeps_lines` only the letters of the range are, and a token that goes out
/// of it keeps the others. The range grows to have all the new tokens. `*left_out` is how many did
/// not fit. `BK_INVALID` if the version is too old, or has not come yet: then nothing changes.
bk_result bk_given_set(bk_given *given, const bk_given_answer *answer, uint32_t *left_out);

/// Forgets all of them.
void bk_given_clear(bk_given *given);

/// Goes over the ones that touch some bytes of the text, without the ones that only end there.
typedef struct bk_given_walk {
    uint32_t block;
    uint32_t item;
    uint32_t end;
} bk_given_walk;

bk_given_walk bk_given_search(const bk_given *given, bk_mark_range range);
bool bk_given_next(const bk_given *given, bk_given_walk *walk, bk_given_token *found);

/// What each layer says of a token, or `BK_GIVEN_NONE`.
typedef struct bk_given_values {
    uint32_t of[BK_GIVEN_LAYERS];
} bk_given_values;

/// The colours of a part of a line.
typedef struct bk_given_line {
    uint32_t start; // Of the line in the text.
    uint32_t first; // The part, in bytes of the line.
    uint32_t end;
    const bk_token *tokens;        // Of the whole line, or at least of the part.
    const bk_given_values *values; // Of the layers below, or NULL.
    uint32_t count;
} bk_given_line;

/// Room for them with what was given.
typedef struct bk_given_merged {
    bk_token *tokens;
    bk_given_values *values;
    uint32_t max;
    uint32_t count;
    uint32_t left_out; // They had no room, so the last one goes on.
} bk_given_merged;

/// `addSparseTokens`: puts them over a part of a line, as one of the layers. The first token of
/// `to` starts at zero, whatever there is before the part.
void bk_given_merge(
    const bk_given *given, const bk_given_line *line, uint32_t layer, bk_given_merged *to);
