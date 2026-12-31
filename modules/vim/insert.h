// Insert and Replace mode: what is typed, the keys that do something there, and how it ends.
//
// The change that it belongs to is open since before it starts, and it is closed when it ends: all
// of it is one step of undo.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// Starts at the cursor. False in an editor that is read-only, and the change is still open.
bool bk_vim_insert_open(
    bk_vim_window *window, bk_vim_insert_kind kind, uint32_t count, bool replaces);

/// Where the text goes, one place for each row of a block.
typedef struct bk_vim_insert_rows {
    const uint32_t *places;
    uint32_t count;
    uint32_t main;
} bk_vim_insert_rows;

/// False if there are more rows than there is room for, or as the one before.
bool bk_vim_insert_open_rows(
    bk_vim_window *window, bk_vim_insert_kind kind, uint32_t count, const bk_vim_insert_rows *rows);

/// `o` and `O`.
bool bk_vim_insert_open_line(bk_vim_window *window, bool is_below, uint32_t count);

/// `I` and `A` over a block.
bool bk_vim_insert_block(
    bk_vim_window *window, const bk_vim_region *region, bool is_append, uint32_t count);

/// A key. `is_typed` says that a person did it, and not a mapping.
bool bk_vim_insert_key(bk_vim_window *window, uint32_t key, bool is_typed);

/// Some text as it is, as the one of an input method.
bool bk_vim_insert_text(bk_vim_window *window, bk_vim_text text);

/// Goes back to Normal mode, always. False if the count could not be done.
bool bk_vim_insert_close(bk_vim_window *window);

/// The same where nobody typed Escape, as a selection of the mouse: the count is forgotten.
void bk_vim_insert_leave(bk_vim_window *window);

/// A click takes the cursor to another place, as a cursor key does. It changes no text: the
/// indentation that nobody typed after goes away with the next key.
void bk_vim_insert_click(bk_vim_window *window, uint32_t place);

/// Something is written that no key of `bk_vim_insert_key` writes: in the places of a snippet, or a
/// register that came after a click. After a cursor key or a click it is another insert, for undo
/// and for `.`.
void bk_vim_insert_go_on(bk_vim_window *window);

/// Somebody else changed the text, and the cursor went with it: the indentation that nobody typed
/// is still the one of its line.
void bk_vim_insert_indent_goes(bk_vim_window *window);

/// A command ended just before `place`, which may be after the last letter of its line. After
/// CTRL-O the insert goes on there. Without one it does nothing.
void bk_vim_insert_goes_on(bk_vim_window *window, uint32_t place);

/// CTRL-O did a macro, whose keys are all commands, and this is after the last one. The insert goes
/// on, or it does after what is half done. If the macro left another insert, that one is it.
void bk_vim_insert_after_macro(bk_vim_window *window, bool replaces);

/// A call ends in the middle of the command: where the line of the insert is, if it was at its end,
/// in the text that the app may change now.
void bk_vim_insert_command_waits(bk_vim_window *window);

/// Somebody else changed the text, and that line starts here now.
void bk_vim_insert_command_goes(bk_vim_window *window, uint32_t start);

/// A `:normal` starts. If it is the command of CTRL-O, its frame remembers it, and an insert or a
/// CTRL-O of its keys is only of them.
void bk_vim_insert_command_leave(bk_vim_window *window, bk_vim_frame *frame);

/// It ended, also in the middle: the CTRL-O around it is there again, and none of its own.
void bk_vim_insert_command_back(bk_vim_window *window, const bk_vim_frame *frame);

/// The insert before a CTRL-O does not go on: a CTRL-\\ CTRL-N came in the place of its command.
void bk_vim_insert_leave_command(bk_vim_window *window);

/// After each key: the command of CTRL-O ended, so it goes back to insert.
void bk_vim_insert_after_command(bk_vim_window *window);

/// The app shows another window in the middle of an insert, or of the command of its CTRL-O. As in
/// Vim, the insert goes on there: `next` has it when that command ends.
void bk_vim_insert_go(bk_vim_window *window, bk_vim_window *next);

/// What `'autoindent'` puts in a new line, with the indentation of another one up to a column.
bk_vim_text bk_vim_insert_indent(const bk_vim_window *window, bk_vim_place place);
