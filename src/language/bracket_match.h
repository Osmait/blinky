// What an editor does with the pair of brackets at its cursors: `contrib/bracketMatching` of
// Monaco. Its commands jump to the other bracket, select up to it, or take both out, and the
// option `matchBrackets` shows both.
#pragma once

#include "base/arena.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "language/bracket_find.h"
#include "language/bracket_pairs.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_BRACKET_SHOWN_MAX 100U // With more cursors, Monaco shows none.

typedef enum bk_bracket_do {
    BK_BRACKET_JUMP,   // `editor.action.jumpToBracket`.
    BK_BRACKET_SELECT, // `editor.action.selectToBracket`, with the brackets.
    BK_BRACKET_INSIDE, // The same with `selectBrackets: false`.
    BK_BRACKET_REMOVE, // `editor.action.removeBrackets`.
} bk_bracket_do;

/// The selections of a command. One for each cursor of the editor that has more.
typedef struct bk_bracket_match {
    bk_selection *selections;
    uint32_t count_max;
} bk_bracket_match;

bk_bracket_match bk_bracket_match_create(bk_arena *arena, uint32_t cursors_max);

/// Runs a command over the brackets of the document of the editor. It reads first the lines that
/// are not known, as Monaco does. BK_NOTHING_TO_DO if no cursor has a pair to select or to remove.
bk_done bk_bracket_match_do(
    bk_bracket_match *match, bk_bracket_pairs *pairs, bk_editor *editor, bk_bracket_do what);

/// `matchBrackets`.
typedef enum bk_bracket_show {
    BK_BRACKET_SHOW_NEVER,
    BK_BRACKET_SHOW_NEAR,   // Only beside a bracket.
    BK_BRACKET_SHOW_ALWAYS, // Also the pair around the cursor.
} bk_bracket_show;

typedef struct bk_bracket_shown {
    bk_bracket_at open;
    bk_bracket_at close;
    bool has_ruler; // It is also in the ruler of the whole text: the cursor is beside one of them.
} bk_bracket_shown;

/// The pairs to show for the cursors, in the order of the text, in `shown`, which has room for
/// `BK_BRACKET_SHOWN_MAX`. How many. Monaco shows none while the editor has no focus, and looks
/// again 50 ms after a change: that is for the app.
uint32_t bk_bracket_match_show(bk_bracket_pairs *pairs, const bk_editor *editor,
    bk_bracket_show show, bk_bracket_shown *shown);
