// The word at a place of the text, as the language of the place says where words are.
#pragma once

#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "rules/language.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// `getWordAtPosition`: the word at a place of a line, whose text is given, as the language there
/// says, or as the one that ends there. False if there is none. The command that runs asks for the
/// tokens, and without them the line has the language of the text.
bool bk_word_at(bk_editor *editor, bk_name text, bk_spot spot, bk_word *word);

/// The same out of a command, with the tokens that are ready. BK_NOTHING_TO_DO if there is no word
/// there, and BK_LIMIT_REACHED if the line is longer than `line_bytes_max`.
bk_result bk_word_at_spot(bk_editor *editor, bk_spot spot, bk_word *word);

/// Whether the first word of a text is all of it, as the language at a place says where words are.
/// The text may be of anywhere. Out of a command, with the tokens that are ready.
bool bk_word_is_whole(bk_editor *editor, bk_spot spot, bk_name text);

/// The token at a place, as `findTokenIndexAtOffset`, and its `bk_code_kind`. Without tokens, all
/// of the line and plain. Out of a command, with the tokens that are ready.
bk_word bk_token_at_spot(bk_editor *editor, bk_spot spot, uint32_t *kind);
