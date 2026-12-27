// The word at a place of the text, as the language of the place says where words are.
#pragma once

#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "rules/language.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// `getWordAtPosition`: the word at a place of a line, as the language there says, or as the one
/// that ends there. False if there is none. `text` is the line from its byte `first` on: all of it,
/// or at least `BK_LANGUAGE_WORD_BYTES` before the place and after it. The command that runs asks
/// for the tokens, and without them the line has the language of the text.
bool bk_word_at(bk_editor *editor, bk_name text, uint32_t first, bk_spot spot, bk_word *word);

/// A line in the room of the editor for lines, for who asks about many of its places. It lasts
/// until something else uses that room, or changes the text.
typedef struct bk_word_line {
    bool has_text; // False at the start.
    bk_line line;
    uint32_t first; // The byte of the line where `text` starts. Only `bk_word_at` gives a part.
    bk_name text;
    // The last part of one language that somebody asked about. It is empty for none.
    bk_word part;
    uint32_t part_language; // Or BK_INDEX_NONE for the one of the text.
    uint32_t part_token;    // Its first token.
} bk_word_line;

/// Reads a line, unless it is the one that is there. False if it is longer than `line_bytes_max`.
bool bk_word_line_read(bk_editor *editor, bk_line line, bk_word_line *read);

/// As `bk_word_at_spot`, at a byte of a line that was read.
bk_result bk_word_in_line(bk_editor *editor, bk_word_line *read, uint32_t column, bk_word *word);

/// The same out of a command, with the tokens that are ready. BK_NOTHING_TO_DO if there is no word
/// there, and BK_LIMIT_REACHED if the line is longer than `line_bytes_max`.
bk_result bk_word_at_spot(bk_editor *editor, bk_spot spot, bk_word *word);

/// Whether the first word of a text is all of it, as the language at a place says where words are.
/// The text may be of anywhere. Out of a command, with the tokens that are ready.
bool bk_word_is_whole(bk_editor *editor, bk_spot spot, bk_name text);

/// The token at a place, as `findTokenIndexAtOffset`, and its `bk_code_kind`. Without tokens, all
/// of the line and plain. Out of a command, with the tokens that are ready.
bk_word bk_token_at_spot(bk_editor *editor, bk_spot spot, uint32_t *kind);
