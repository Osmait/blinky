// The only door to the document. A command of Vim is one step of undo, however many edits it does.
#pragma once

#include "vim/scratch.h"
#include "vim/structs.h"

#include "blinky.h"

#include <stdbool.h>
#include <stdint.h>

/// Which line `U` puts back after a command.
typedef enum bk_vim_edits_line {
    BK_VIM_EDITS_OF_ONE,   // The one that changes, if it is one alone.
    BK_VIM_EDITS_OF_FIRST, // The first one of them.
    BK_VIM_EDITS_OF_LAST,
    BK_VIM_EDITS_OF_NONE, // It stays the one of before.
} bk_vim_edits_line;

/// The edits of a command, from the first place to the last one. Their texts live until they are
/// done, and none is of the document.
typedef struct bk_vim_edits {
    bk_vim_scratch *scratch;
    blk_edit *all;
    uint32_t count;
    uint32_t room;
    bool
        are_lines; // What goes in at the start of a line is whole lines: its marks go down with it.
    bool is_last_below; // The last one goes after the end of a line, and not before its start: in
                        // an empty line both are one place.
    bool are_joins;     // Each line break that goes away takes its line, also after an empty one.
    bool are_replaced;  // They are matches of `:s`: the lines of one become the first.
    bool are_breaks;    // The marks after a line break go with their letters to the new line.
    bool are_same;      // They are a step of undo that changes nothing: `. stays.
    bk_vim_edits_line line;
    bool is_region; // The cursor goes to its start first, and `U` goes there.
} bk_vim_edits;

bk_vim_edits bk_vim_edits_open(const bk_vim_window *window);
/// The same for a command over some rows. With more than one, `U` does not know it, also if only
/// one changes.
bk_vim_edits bk_vim_edits_open_rows(const bk_vim_window *window, uint32_t first, uint32_t last);
void bk_vim_edits_add(bk_vim_edits *edits, uint32_t start, uint32_t end, bk_vim_text text);

/// Does them all, or none. False if they do not fit, or something before did not: then the call of
/// the app says it, and the command ends.
bool bk_vim_edits_apply(bk_vim_window *window, const bk_vim_edits *edits);

/// Whether they fit, before a command that writes a register. False as `bk_vim_edits_apply`.
bool bk_vim_edits_fit(bk_vim_window *window, const bk_vim_edits *edits);

/// Where `. goes with the next edit, as the text is after it. If nobody says it before the edit,
/// nor `change_mark` after it, it is the cursor when the change ends.
void bk_vim_change_at(bk_vim_window *window, uint32_t place);

/// One edit.
bool bk_vim_change(bk_vim_window *window, uint32_t start, uint32_t end, bk_vim_text text);
/// A region that goes away.
bool bk_vim_change_gone(bk_vim_window *window, uint32_t start, uint32_t end);
/// Whole lines, before the one that starts there, or after the one that ends there with `is_below`.
bool bk_vim_change_lines(bk_vim_window *window, uint32_t place, bk_vim_text text, bool is_below);
bool bk_vim_change_fits(bk_vim_window *window, uint32_t start, uint32_t end, bk_vim_text text);

/// Where a place is after the edits. `goes_after` is for what is inserted just there.
uint32_t bk_vim_edits_move(const bk_vim_edits *edits, uint32_t place, bool goes_after);

/// What happens between both is one step of undo. They go one inside of another. A change after
/// another one is of the same step, as the ones of a mapping or a macro, until somebody types a key
/// or the text is another one.
void bk_vim_change_begin(bk_vim_window *window);
void bk_vim_change_end(bk_vim_window *window);

/// What comes now is another step of undo, also inside of the same change.
void bk_vim_change_again(bk_vim_window *window);

/// Before the first edit of a command that takes some lines as one, as Vim saves them: a redo goes
/// back to the cursor if it was in them, or beside them, also if its own line did not change.
void bk_vim_change_around(bk_vim_window *window, uint32_t first, uint32_t last);

/// The same before a key that a person types. In an insert it goes on with its step, but not after
/// a cursor key: `may_sync_undo` of Vim.
void bk_vim_change_typed(bk_vim_window *window);

/// Where the cursor was before a step of undo, or BK_VIM_NOWHERE if it is too old.
uint32_t bk_vim_undo_cursor_of(const bk_vim_window *window, uint32_t tag);

/// Whether that place was in the lines of its operator, or beside them.
bool bk_vim_undo_is_around(const bk_vim_window *window, uint32_t tag);

/// The moment from which `:earlier` and `:later` count: one second after a change that is new, or
/// the one of the step that was undone or done again.
void bk_vim_undo_second_after(bk_vim_window *window);
void bk_vim_undo_second_now(bk_vim_window *window, uint32_t tag);

uint64_t bk_vim_version(const bk_vim_window *window);

/// The text has no lines, as when all of them are deleted. The empty one that is there is not a
/// line, so no register gets it. After an undo or a redo that leaves it so, it has none again.
void bk_vim_lines_none_set(bk_vim_buffer *buffer);
bool bk_vim_lines_none(const bk_vim_window *window);

void bk_vim_mark_set(const bk_vim_window *window, bk_vim_mark *mark, uint32_t place);
void bk_vim_mark_clear(const bk_vim_window *window, bk_vim_mark *mark);

/// A mark that is set goes to a column of a row, or to the end of that line if it is shorter.
void bk_vim_mark_to_column(
    const bk_vim_window *window, bk_vim_mark *mark, uint32_t row, uint32_t column);

/// Whether it is `[, `] or `., which each change sets at its end.
static inline bool bk_vim_special_is_of_change(uint32_t special) {
    return special == BK_VIM_MARK_START || special == BK_VIM_MARK_END ||
           special == BK_VIM_MARK_CHANGE;
}

/// Whether it keeps its column when its line changes.
static inline bool bk_vim_special_keeps_column(uint32_t special) {
    return !bk_vim_special_is_of_change(special);
}

/// BK_VIM_NOWHERE if it is not set.
uint32_t bk_vim_mark_place(const bk_vim_window *window, const bk_vim_mark *mark);

/// `[ and `].
void bk_vim_change_marks(const bk_vim_window *window, uint32_t start, uint32_t end);
