// What Enter writes at a cursor, as `EnterOperation._enter` of Monaco: a line break, and the
// indentation that the line above or the rules of the language give the new line.

#pragma once

#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/moves.h"
#include "rules/names.h"

#include <stdint.h>

typedef struct bk_enter_plan {
    bk_selection range; // What it replaces: the selection, and maybe whitespace after it.
    uint32_t width;     // Of the indentation of the new line, with a stop every `indent_size`.
    bk_name rest;       // What a rule of the language writes after that indentation.
    uint32_t second;    // `BK_INDEX_NONE`, or the width of a third line that closes a block.
    bk_after after;     // `BK_AFTER_END`, or `BK_AFTER_MOVED` by `lines` and `bytes`.
    int32_t lines;
    int32_t bytes;
} bk_enter_plan;

/// For one cursor. It may copy lines into the editor, and match the rules of its language there.
bk_enter_plan bk_enter_plan_of(bk_editor *editor, const bk_moves *moves, bk_selection range);

/// `normalizeIndentation`: so many columns of whitespace as tabs and spaces, as the settings want.
/// Writes them to `to` if it is not NULL. Answers how many bytes.
uint32_t bk_enter_indentation(const bk_editor_settings *settings, uint32_t width, uint8_t *to);
