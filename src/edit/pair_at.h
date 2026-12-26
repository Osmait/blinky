// The pairs of a language for who writes the letters without a command, as the Vim module does:
// what typing a letter in a place does with them, and what the editor has to remember of it.
#pragma once

#include "edit/cursor.h"
#include "edit/editor.h"
#include "rules/names.h"

#include "base/result.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum bk_pair_does {
    BK_PAIR_DOES_NOTHING, // It is only a letter.
    BK_PAIR_CLOSES,       // `close` goes after it, and the cursor between both.
    BK_PAIR_GOES_OVER,    // The letter is there, and the cursor goes after it.
} bk_pair_does;

typedef struct bk_pair_typed {
    bk_pair_does does;
    bk_name close; // Of the languages of the editor.
} bk_pair_typed;

/// As if the only cursor of the editor was at `spot`. `BK_NEEDS_TOKENS` as typing.
bk_result bk_pair_typed_at(
    bk_editor *editor, bk_spot spot, bk_name letter, bool is_without_tokens, bk_pair_typed *typed);

/// Whether deleting the letter before `spot` deletes the one after it too, and then which text.
bool bk_pair_deleted_at(bk_editor *editor, bk_spot spot, bk_selection *range);

/// The one that asked wrote the pair, and `end` is after it. It is kept while the cursor is inside.
void bk_pair_closed_at(bk_editor *editor, bk_spot end, uint32_t open_bytes, uint32_t close_bytes);
