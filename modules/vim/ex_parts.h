// What the files with the commands of `:` share.
#pragma once

#include "vim/ex.h"
#include "vim/notation.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum bk_vim_ex_id {
    BK_VIM_EX_NONE,
    BK_VIM_EX_APP, // It is of the app, and it goes there as a request.
    BK_VIM_EX_SUBSTITUTE,
    BK_VIM_EX_SAME,       // `:&`.
    BK_VIM_EX_SAME_FLAGS, // `:&&`.
    BK_VIM_EX_SAME_TEXT,  // `:~`.
    BK_VIM_EX_GLOBAL,
    BK_VIM_EX_SORT,
    BK_VIM_EX_PUT,
    BK_VIM_EX_PUT_INDENTED, // `:iput`.
    BK_VIM_EX_RETAB,
    BK_VIM_EX_DELETE,
    BK_VIM_EX_YANK,
    BK_VIM_EX_JOIN,
    BK_VIM_EX_MOVE,
    BK_VIM_EX_COPY,
    BK_VIM_EX_RIGHT,
    BK_VIM_EX_LEFT,
    BK_VIM_EX_UNDO,
    BK_VIM_EX_REDO,
    BK_VIM_EX_EARLIER,
    BK_VIM_EX_LATER,
    BK_VIM_EX_NORMAL,
    BK_VIM_EX_PRINT,
    BK_VIM_EX_NUMBER,
    BK_VIM_EX_NO_HIGHLIGHT, // From here on, the ones that do not touch the text nor the cursor.
    BK_VIM_EX_SET,
    BK_VIM_EX_SET_LOCAL,
    BK_VIM_EX_SET_GLOBAL,
    BK_VIM_EX_REGISTERS,
    BK_VIM_EX_MARKS,
    BK_VIM_EX_FORGET_MARKS,
    BK_VIM_EX_MARK,
    BK_VIM_EX_CHANGES,
    BK_VIM_EX_LET,
    BK_VIM_EX_LINES, // `:=`.
    BK_VIM_EX_MAP,
    BK_VIM_EX_MAP_ONCE, // `:noremap`.
    BK_VIM_EX_UNMAP,
    BK_VIM_EX_MAP_CLEAR,
} bk_vim_ex_id;

/// Rows, both inside.
typedef struct bk_vim_ex_range {
    uint32_t first;
    uint32_t last;
    uint32_t given; // How many addresses there were, up to 2.
    bool is_turned; // The last one was before the first one.
    bool is_zero;   // The last one is the row before the first of the text, and `last` is 0.
    bool has_place; // One of them is a mark or a search, which is always a line of the text.
} bk_vim_ex_range;

/// A command that was read.
typedef struct bk_vim_ex_command {
    bk_vim_ex_id id;
    bk_vim_text name; // The long one.
    uint32_t flags;   // Of the table.
    uint32_t modes;   // Of a mapping, or BLK_VIM_COMMAND_... if the app defined it.
    bool is_defined;  // By the app, with the flags of `modes`.
    bk_vim_ex_range range;
    bool has_skipped; // There was another range after it, which counts for nothing.
    bool has_bang;
    bk_vim_text argument;
    bool has_rest;   // A comment or a `|` after the argument, which does not have it.
    uint32_t line;   // Where the file of its argument opens, from 1 on, or zero.
    uint32_t column; // And in which column of it.
    bool has_column;
    bool is_of_keys;      // Asked by keys as `gf`, and not by a line of `:`.
    bk_vim_frame *global; // Not NULL if it does many of its lines at once. It has no range then.
} bk_vim_ex_command;

/// A line while it is read.
typedef struct bk_vim_ex_reader {
    bk_vim_window *window;
    bk_vim_text text;
    uint32_t at;
    bool has_first; // An address was read before, so `+1` counts from the end of a closed fold.
    bool has_place; // One that was read is a mark or a search.
} bk_vim_ex_reader;

uint8_t bk_vim_ex_letter(const bk_vim_ex_reader *reader); // Zero at the end.
void bk_vim_ex_blanks(bk_vim_ex_reader *reader);

/// An address, from a row on: `.`, `$`, `'a`, `/x/` or `12`, with `+3` after it. The row -1 is the
/// one before the first. False if it failed. `is_there` says if there was one.
bool bk_vim_ex_address(bk_vim_ex_reader *reader, int64_t from, int64_t *row, bool *is_there);

/// None is the row of the cursor.
bool bk_vim_ex_range_read(bk_vim_ex_reader *reader, bk_vim_ex_range *range);

/// A line of a closed fold in a range is all the fold. `is_whole` is that the command says so with
/// one address too, or with none.
void bk_vim_ex_range_folds(const bk_vim_window *window, bk_vim_ex_range *range, bool is_whole);

/// True if nothing was written after the name of a command that takes nothing. If not, it says it.
bool bk_vim_ex_nothing(bk_vim_window *window, bk_vim_text written);

/// `:earlier` and `:later`.
bool bk_vim_ex_undo_far(bk_vim_window *window, const bk_vim_ex_command *command);

/// `:d 3`: the count makes a range that starts in the last row of the other one.
bool bk_vim_ex_count(bk_vim_window *window, bk_vim_ex_range *range, bk_vim_text written);

/// The last row that a command may join when its range ends in `row`. If that is not the empty one
/// after the last line break, the line break stays.
uint32_t bk_vim_ex_row_last(const bk_vim_window *window, uint32_t row);

/// Whether the text ends with a line break that stays, for the line after it is not of the range.
bool bk_vim_ex_leaves_end(const bk_vim_window *window, const bk_vim_ex_range *range);

/// The cursor goes to the first letter of a row.
void bk_vim_ex_go(bk_vim_window *window, uint32_t row);

/// The cursor goes to the same column of a row.
void bk_vim_ex_go_same(bk_vim_window *window, uint32_t row);

/// What goes between two signs, as the `b` of `:s/a/b/` from the second sign on. `at` ends after
/// the last one. A sign with a backslash is one more letter.
bk_vim_text bk_vim_ex_between(bk_vim_text text, uint32_t *at);

/// The same for a pattern, where a sign inside of `[...]` is a letter too.
bk_vim_text bk_vim_ex_pattern(const bk_vim_window *window, bk_vim_text text, uint32_t *at);

/// The pattern of a `\\/`, a `\\?` or a `\\&`, by the sign after the backslash. False, with a
/// message, if there is none yet or it is another sign.
bool bk_vim_ex_pattern_last(bk_vim_window *window, uint8_t sign, bk_vim_text *pattern);

/// The commands. False if they failed.
bool bk_vim_ex_edit_lines(bk_vim_window *window, const bk_vim_ex_command *command);
bool bk_vim_ex_substitute(bk_vim_window *window, const bk_vim_ex_command *command);
bool bk_vim_ex_sort(bk_vim_window *window, const bk_vim_ex_command *command);

/// Whether a byte of the argument of `:sort` starts a pattern, which goes up to the same one.
bool bk_vim_sort_is_sign(uint8_t byte);

bool bk_vim_ex_global(bk_vim_window *window, const bk_vim_ex_command *command);
bool bk_vim_ex_normal(bk_vim_window *window, const bk_vim_ex_command *command);

/// What `:put` needs before anything changes: its register, and the clipboard if it is that one.
/// False if something else is written there, or if the clipboard has to come first.
bool bk_vim_ex_put_opens(bk_vim_window *window, const bk_vim_ex_command *command, uint32_t *reg);
bool bk_vim_ex_put(bk_vim_window *window, const bk_vim_ex_command *command, uint32_t reg);

bool bk_vim_ex_retab(bk_vim_window *window, const bk_vim_ex_command *command);

/// Some keys that are not mapped, as with `:normal!`. What is left of the command waits for them.
bool bk_vim_ex_type_keys(bk_vim_window *window, const bk_vim_keys *keys);

/// Whether what `:s` does in a line of a `:g` does not depend on the lines before it.
bool bk_vim_ex_substitute_is_apart(const bk_vim_window *window, bk_vim_text argument);

/// Whether the lines of a `:g` can be done with few edits of the document. All that is left after
/// it is as if its command went to them one by one.
bool bk_vim_ex_goes_at_once(bk_vim_window *window, bk_vim_text line);

/// Does the next lines of a `:g`. False if it failed.
bool bk_vim_ex_do_at_once(bk_vim_window *window, bk_vim_frame *frame);

/// How many lines it does at once: at least one, and not more than what the scratch has room for.
uint32_t bk_vim_ex_lines_at_once(const bk_vim_window *window, const bk_vim_frame *frame);

/// Where a line of a `:g` starts now.
uint32_t bk_vim_ex_global_line(const bk_vim_frame *frame, uint32_t index);
bool bk_vim_ex_state(bk_vim_window *window, const bk_vim_ex_command *command);
bool bk_vim_ex_map(bk_vim_window *window, const bk_vim_ex_command *command);

/// The next command between the `|` of a line.
bk_vim_progress bk_vim_ex_next(bk_vim_window *window, bk_vim_frame *frame);

/// Whether a `:g` is going on.
bool bk_vim_ex_in_global(const bk_vim_window *window);

/// The column where a command that goes to another line leaves the cursor. In a line that was
/// opened from an area it is the one of the end that moved, until something else takes the cursor
/// away.
uint32_t bk_vim_ex_want(bk_vim_window *window);

/// A `:s` changed something. The `:g` that it is in, if any, ends at the first letter of a line.
void bk_vim_ex_global_replaced(bk_vim_window *window);

/// Whether the keys of now are of a `:g` or of a `:normal` that leaves the last line break.
bool bk_vim_ex_keeps_end(const bk_vim_window *window);

/// A number that ends in a column.
void bk_vim_ex_number(bk_vim_build *build, uint32_t number, uint32_t columns);

/// Says something. What the commands of a `:g` say is one message, at its end.
void bk_vim_ex_say(bk_vim_window *window, bk_vim_text text);
