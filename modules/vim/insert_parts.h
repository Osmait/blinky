// The pieces of Insert mode that its files share.
#pragma once

#include "vim/edits.h"
#include "vim/scratch.h"
#include "vim/structs.h"

#include <stdbool.h>
#include <stdint.h>

/// A key that did something: `.` does it again, and the register `".` has it.
void bk_vim_insert_record(bk_vim_window *window, uint32_t key);

/// A letter as it is, after the CTRL-V that was recorded.
void bk_vim_insert_record_letter(bk_vim_window *window, uint32_t letter);

/// A text that nobody typed key by key goes to the register `".`. It is read as keys, so CTRL-V
/// goes before each letter that would be another key.
void bk_vim_insert_raw_text(bk_vim_window *window, bk_vim_text text);

/// From here on only the first row of a block is written: with a cursor key, a line break or a key
/// that deletes other letters. What was typed goes away from the other rows until the end of the
/// insert, as Vim writes in them only then. `bytes` are the ones of the edit that comes. False if
/// there is no room, and nothing changed.
bool bk_vim_insert_rows_wait(bk_vim_window *window, uint32_t bytes);

/// The first key after an arrow, with nothing typed in the block: the rows that wait go there too.
void bk_vim_insert_rows_go(bk_vim_window *window);

/// The line of the cursor before a key.
typedef struct bk_vim_rows_before {
    uint32_t row;
    uint32_t column;
    uint32_t size;
    uint32_t blanks; // The bytes of its indentation, in a block.
} bk_vim_rows_before;

bk_vim_rows_before bk_vim_insert_rows_before(const bk_vim_window *window);

/// After a key: CTRL-T, CTRL-D and what deletes letters move the place of what was typed in the
/// first line of the rows that wait.
void bk_vim_insert_rows_follow(bk_vim_window *window, uint32_t key, bk_vim_rows_before before);

/// The end of the insert: the rows that wait get what their first line has more than before. They
/// get nothing if an insert ends in another line, or if the lines are not the same. False without
/// room.
bool bk_vim_insert_rows_end(bk_vim_window *window);
/// Which line `U` puts back after typing in a block: Vim types in the first one, and then in the
/// others.
bk_vim_edits_line bk_vim_insert_line(const bk_vim_window *window);

/// Where a text that comes whole starts and ends, for what types it again. Only an engine that
/// closes pairs records them.
void bk_vim_insert_paste(bk_vim_window *window, bool starts);

/// Writes a text where the cursor is, or over what is there in Replace mode.
bool bk_vim_insert_put(bk_vim_window *window, bk_vim_text text);

/// `'textwidth'`: breaks the line of the cursor if a letter that comes there goes past it. In a
/// block, only the first row goes on then. False if there is no room.
bool bk_vim_insert_break(bk_vim_window *window, uint32_t letter);

/// Writes a letter, after the line breaks that it asks for. False if there is no room.
bool bk_vim_insert_letter(bk_vim_window *window, uint32_t letter, bk_vim_text text);

/// Whether the line of the cursor is longer than `'textwidth'`, if `l` of `'formatoptions'` asks.
bool bk_vim_insert_is_long(const bk_vim_window *window);

/// What the keys after a CTRL-V make: a letter, as `u00e9`, or the next key as it is.
typedef struct bk_vim_literal {
    uint32_t code; // A line break is a NUL. BK_VIM_NOWHERE if the key writes no letter.
    uint32_t rest; // The key that ended a number, to type it again, or BK_VIM_NOWHERE.
} bk_vim_literal;

void bk_vim_literal_open(bk_vim_insert *insert);

/// False if it waits for more digits.
bool bk_vim_literal_key(bk_vim_insert *insert, uint32_t typed, bk_vim_literal *made);

/// The letter of a code, or U+FFFD if there is none.
uint32_t bk_vim_literal_letter(uint32_t code);

/// The key after CTRL-V, and the name of the register after CTRL-R.
bool bk_vim_insert_literal(bk_vim_window *window, uint32_t key);
bool bk_vim_insert_register(bk_vim_window *window, uint32_t key);

/// Whether a key would delete before the start of the text: it does nothing, also for `.`.
bool bk_vim_insert_is_idle(const bk_vim_window *window, uint32_t key);

/// A key that writes or deletes: any one but the ones that end the insert or move the cursor. With
/// `is_known` false, it is of no use here.
bool bk_vim_insert_act(bk_vim_window *window, uint32_t key, bool *is_known);

// What the letters of Replace mode took away. It is good while the cursor is after them.

void bk_vim_replaced_forget(bk_vim_insert *insert);

/// Whether there is room for some letters more, before the edit that takes the old ones away.
bool bk_vim_replaced_fits(const bk_vim_insert *insert, uint32_t letters, uint32_t old_bytes);

/// Some bytes were written up to the cursor, in the place of others.
void bk_vim_replaced_add(bk_vim_window *window, uint32_t inserted_bytes, bk_vim_text old);

/// A letter of one byte was written before the cursor, in the place of the last `typed` bytes, that
/// are gone, and of `old`. It gives back what was there before all of them.
void bk_vim_replaced_add_over(bk_vim_window *window, uint32_t typed, bk_vim_text old);

/// Some blanks were written after the cursor, in the place of nothing, and it goes after them.
/// Backspace takes them out one by one.
void bk_vim_replaced_add_blanks(bk_vim_window *window, uint32_t count);

/// A line break and what its line starts with, of `size` bytes, takes the place of the blanks from
/// `start` up to `end`. Backspace goes over it at once, and gives them back. The text is still as
/// it was, and there is room for it. Before the first of them, `bk_vim_replaced_here` forgets the
/// letters that are not just before the cursor.
void bk_vim_replaced_here(bk_vim_window *window);
void bk_vim_replaced_break(bk_vim_window *window, uint32_t start, uint32_t end, uint32_t size);

/// The blanks before the cursor were written again, and it goes to `cursor`. The ones that are more
/// took the place of nothing, and the last one of fewer gives back what all of them did.
void bk_vim_replaced_blanks_are(bk_vim_window *window, uint32_t cursor);

/// Another edit put `size` bytes from `start` up to `end`. The letters move with the text, and are
/// forgotten if it was in the middle of them.
void bk_vim_replaced_move(bk_vim_insert *insert, uint64_t start, uint64_t end, uint64_t size);

/// Goes back to a place, and gives back what was there.
bool bk_vim_replaced_back(bk_vim_window *window, uint32_t start);

/// The text of a block goes on only where the cursor is.
void bk_vim_insert_alone(bk_vim_window *window);
