// Commands that write: typing and deleting, as `TypeOperations`, `DeleteOperations` and the
// editing commands of Monaco. Each one asks the executor for its edits.
#pragma once

#include "edit/editor.h"
#include "edit/indent.h"
#include "edit/moves.h"

#include <stdbool.h>
#include <stdint.h>

/// Runs BK_DO_TYPE, BK_DO_DELETE_LEFT or BK_DO_DELETE_RIGHT.
bk_done bk_typing_do(bk_editor *editor, const bk_do *command);

/// Runs what the executor has, and the cursors go where it says. The kind of the last edit only
/// changes if something was edited.
bk_done bk_typing_run(bk_editor *editor, bk_edit_kind kind);

/// `executeCommand` of Monaco, with one command in the executor, in a group of undo of its own:
/// only the primary cursor stays, before it and after it. If it does not go, all of them stay.
bk_done bk_typing_run_alone(bk_editor *editor);

/// `EnterOperation._enter` for one cursor: a command of the executor with a line break and the
/// indentation of the new line.
void bk_typing_enter_one(
    bk_editor *editor, const bk_moves *moves, bk_selection selection, bool is_plain);

/// The same with what `bk_indent_enter` said of that place, for the cursors that share it.
void bk_typing_enter_as(
    bk_editor *editor, const bk_moves *moves, bk_selection selection, const bk_indent_plan *plan);

/// `ReplaceOvertypeCommand`: the range that a text takes in overtype, from a selection.
bk_selection bk_typing_overtype(
    const bk_moves *moves, bk_selection selection, const uint8_t *text, uint32_t text_bytes);

/// `TypeWithAutoClosingCommand` at each cursor: the letter if `writes_typed`, and what closes the
/// pair. The cursor stays between them, and the editor remembers what it closed.
bk_done bk_typing_close(bk_editor *editor, bk_name typed, bk_name close, bool writes_typed);

/// `getTypingOperation`: the kind of edit that typing this text is, after `last`.
bk_edit_kind bk_typing_kind(const uint8_t *text, uint32_t text_bytes, bk_edit_kind last);

/// `shouldPushStackElementBetween`: whether a group of undo ends between two kinds of edit.
bool bk_typing_ends_group(bk_edit_kind last, bk_edit_kind next);

/// `getLeftDeleteOffset`: the byte of the line where deleting left from `spot` starts. An emoji
/// goes whole with its modifiers, and anything else one code point at a time.
uint32_t bk_typing_left_delete(const bk_reader *reader, bk_spot spot);
