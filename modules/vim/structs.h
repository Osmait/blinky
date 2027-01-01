// Everything that the engine remembers. `docs/budgets/vim.md` says who owns what and how much it
// takes. Places are bytes of the text.
#pragma once

#include "blinky.h"
#include "blinky_vim.h"
#include "vim/scratch.h"

#include <stdbool.h>
#include <stdint.h>

/// The end of a line, wherever it is: `$`, and MAXCOL of Vim.
#define BK_VIM_COLUMN_MAX UINT32_MAX
#define BK_VIM_NOWHERE UINT32_MAX
#define BK_VIM_JUMPS_MAX 100U
#define BK_VIM_CHANGES_MAX 100U
#define BK_VIM_UNDO_CURSORS 1024U    // A power of two.
#define BK_VIM_LAST_LINE_BYTES 4096U // Of the line that `U` puts back.
#define BK_VIM_UNDO_MOVED 64U        // The same.
#define BK_VIM_UNDO_MARKS 32U        // The same.
#define BK_VIM_ASKED 64U             // The requests that may wait for a message. A power of two.
#define BK_VIM_NAME_BYTES 64U
#define BK_VIM_LINE_BYTES 1024U // Of a command line, a pattern or a message.
#define BK_VIM_REGISTERS 42U
#define BK_VIM_FRAMES_MAX 32U
#define BK_VIM_PENDING_KEYS 64U

/// A line, and a byte of it. The column may be the end of the line, where Vim has its NUL.
typedef struct bk_vim_place {
    uint32_t row;
    uint32_t column;
} bk_vim_place;

typedef enum bk_vim_mode {
    BK_VIM_NORMAL,
    BK_VIM_INSERT,
    BK_VIM_REPLACE,
    BK_VIM_VISUAL,
    BK_VIM_VISUAL_LINE,
    BK_VIM_VISUAL_BLOCK,
    BK_VIM_COMMAND_LINE,
} bk_vim_mode;

static inline bool bk_vim_is_visual(bk_vim_mode mode) {
    return mode >= BK_VIM_VISUAL && mode <= BK_VIM_VISUAL_BLOCK;
}

/// Of a region, and of the text of a register.
typedef enum bk_vim_kind { BK_VIM_CHARS, BK_VIM_LINES, BK_VIM_BLOCK } bk_vim_kind;

/// What an operator works on.
typedef struct bk_vim_region {
    bk_vim_place start;
    bk_vim_place end;
    uint32_t left; // Of a block, in columns of the screen. Both are inside.
    uint32_t right;
    bk_vim_kind kind;
    bool is_inclusive; // `end` is inside.
    bool is_visual;
    bool is_adjusted; // The rule of the exclusive motions moved its end.
    bool is_big;      // A delete goes to `"1`, however small it is.
    bool has_break;   // In Visual mode, it took the end of the last line, and `end` is in the next.
} bk_vim_region;

/// A text that stays, in a room that never grows.
typedef struct bk_vim_kept {
    uint8_t *bytes;
    uint32_t size;
    uint32_t room;
} bk_vim_kept;

/// A mark. Without a place, nobody set it.
typedef struct bk_vim_mark {
    blk_anchor anchor;
    uint32_t next; // Where it goes with the edits that are being done. Zero is none.
    uint32_t over; // The columns after the end of its line, which got shorter. It may grow again.
    bool is_set;
    bool is_leaving; // Its line goes away with the next edits.
    bool is_in_line; // They change only letters of its line, and `next` is its column and one more.
} bk_vim_mark;

/// `'iskeyword'`, for the first 256 letters. The others have their class.
typedef struct bk_vim_keywords {
    uint64_t bits[4];
} bk_vim_keywords;

typedef struct bk_vim_buffer_options {
    uint32_t tab_size;
    uint32_t shift_width;
    int32_t soft_tab;
    uint32_t text_width;
    bool expands_tab;
    bool indents;
    bool indents_smartly; // `'smartindent'`: by the rules of the language of the editor.
    bk_vim_keywords keywords;
    uint8_t keywords_text[BK_VIM_NAME_BYTES * 2U];
    uint8_t file_type[BK_VIM_NAME_BYTES];
    uint8_t comment[BK_VIM_NAME_BYTES];
    uint8_t formats[BK_VIM_NAME_BYTES]; // `'formatoptions'`: each letter once.
} bk_vim_buffer_options;

typedef struct bk_vim_window_options {
    uint32_t scroll_off;
    uint32_t scroll;
    bool has_numbers;
    bool has_relative_numbers;
    bool wraps;
    bool shows_blanks;
    bool shows_cursor_line;
    uint8_t color_column[BK_VIM_NAME_BYTES];
    uint8_t sign_column[BK_VIM_NAME_BYTES];
} bk_vim_window_options;

/// `'nrformats'`, `'whichwrap'` and `'clipboard'`, as bits.
#define BK_VIM_NUMBER_BIN 1U
#define BK_VIM_NUMBER_OCTAL 2U
#define BK_VIM_NUMBER_HEX 4U
#define BK_VIM_NUMBER_ALPHA 8U
#define BK_VIM_NUMBER_UNSIGNED 16U // This one and the next one do nothing.
#define BK_VIM_NUMBER_BLANK 32U
#define BK_VIM_WRAP_BACKSPACE 1U
#define BK_VIM_WRAP_SPACE 2U
#define BK_VIM_WRAP_H 4U
#define BK_VIM_WRAP_L 8U
#define BK_VIM_WRAP_LEFT 16U
#define BK_VIM_WRAP_RIGHT 32U
#define BK_VIM_WRAP_TILDE 64U
#define BK_VIM_WRAP_INSERT_LEFT 128U
#define BK_VIM_WRAP_INSERT_RIGHT 256U
#define BK_VIM_CLIPBOARD_STAR 1U
#define BK_VIM_CLIPBOARD_PLUS 2U

typedef struct bk_vim_options {
    bool ignores_case;
    bool smart_case;
    bool highlights;
    bool searches_typing;
    bool wraps_scan;
    bool is_javascript; // `'pcre'` of libeditor: patterns are of JavaScript.
    bool magic;
    bool has_timeout;
    bool joins_spaces;
    bool starts_line;
    bool shows_command;
    bool shift_round;
    bool smart_tab; // `'smarttab'`: in the indentation, Tab and Backspace go by `'shiftwidth'`.
    bool surround_vim;
    bool tilde_operator;
    bool global_default;
    bool selects_exclusive;
    uint32_t timeout_ms;
    uint32_t insert_timeout_ms;
    uint32_t numbers;   // BK_VIM_NUMBER_...
    uint32_t wraps;     // BK_VIM_WRAP_...
    uint32_t clipboard; // BK_VIM_CLIPBOARD_...
    uint32_t map_depth_max;
    uint32_t report;
    uint32_t undo_levels;
    uint32_t history;
    // As a register has the keys. With nothing, each one is a backslash.
    uint8_t leader[BK_VIM_NAME_BYTES];
    uint8_t local_leader[BK_VIM_NAME_BYTES];
} bk_vim_options;

/// The special marks of a buffer.
typedef enum bk_vim_special {
    BK_VIM_MARK_START,  // `[
    BK_VIM_MARK_END,    // `]
    BK_VIM_MARK_CHANGE, // `.
    BK_VIM_MARK_INSERT, // `^
    BK_VIM_MARK_QUOTE,  // `"
    BK_VIM_MARK_VISUAL_START,
    BK_VIM_MARK_VISUAL_END,
    BK_VIM_MARK_SPECIALS,
} bk_vim_special;

/// The last visual area. Its ends are two of the special marks.
typedef struct bk_vim_visual {
    bk_vim_mode mode;
    uint32_t start;
    uint32_t end;
    uint32_t want; // The column that `j` wants. After `$` a block takes each line up to its end.
    bool is_set;
} bk_vim_visual;

typedef struct bk_vim_undo_cursor {
    uint32_t tag; // Zero is no one.
    uint32_t cursor;
    uint32_t second; // Of its first edit.
    bool is_around;  // The cursor was in the lines of an operator, or beside them: a redo goes back
                     // there also if those did not change, as the empty ones of `4>>`.
} bk_vim_undo_cursor;

/// Whole lines that go to another place of the text, as `:m` does it. In bytes, and as if the last
/// line had a line break too.
typedef struct bk_vim_lines_moved {
    uint32_t start;
    uint32_t bytes;
    uint32_t to; // Where they go in the text of before: not inside of them.
} bk_vim_lines_moved;

/// A step of undo that only moved lines: the marks go back with them.
typedef struct bk_vim_undo_moved {
    uint32_t tag; // Zero is no one.
    bk_vim_lines_moved moved;
} bk_vim_undo_moved;

#define BK_VIM_MARKS_SMALL 26U // `a` to `z`.
#define BK_VIM_MARKS_FAR 26U   // `A` to `Z`: each one is in one document, whichever it is.
#define BK_VIM_MARKS 52U       // Of a document: the small ones, and then the others.
#define BK_VIM_FILE_BYTES 1024U

/// Where the marks of letters, and the area of `gv`, were on the other side of a step of undo:
/// before it while it is done, and after it while it is undone.
typedef struct bk_vim_undo_marks {
    uint32_t tag;     // Zero is no one.
    uint32_t content; // The number of that text. If others wrote, it does not come back.
    uint64_t version; // Of the document then: long after it, the same number is of another text.
    uint32_t places[BK_VIM_MARKS];
    uint32_t stamps[BK_VIM_MARKS];
    bk_vim_visual visual;
} bk_vim_undo_marks;

/// Where the last line that was looked for is. A command asks for the same one several times, and
/// then for the next one, so it remembers the piece of the document where they are too.
typedef struct bk_vim_line_found {
    uint64_t version; // Of the document then.
    uint32_t row;
    uint32_t start;
    uint32_t end;
    uint32_t text_size;
    const uint8_t *letters; // Of the document, and valid while `letters_turn` is the one of Vim.
    uint64_t letters_turn;
    uint32_t letters_start; // Where they are in the text.
    uint32_t letters_end;
    bool is_known;
} bk_vim_line_found;

/// The last line that was changed, as it was before its changes: what `U` puts back.
typedef struct bk_vim_last_line {
    uint8_t bytes[BK_VIM_LAST_LINE_BYTES];
    uint32_t size;
    uint32_t row; // It stays when lines come or go before it, as in Vim.
    uint32_t column;
    uint64_t version; // Of the document: what changed it until then is of the keys, or not there.
    bool is_known;
    bool is_too_long; // For `bytes`.
} bk_vim_last_line;

/// The name of a file, as the app says it. Without bytes there is none.
typedef struct bk_vim_file {
    uint32_t size;
    uint8_t bytes[BK_VIM_FILE_BYTES];
} bk_vim_file;

/// One of `A` to `Z` whose document has no window.
typedef struct bk_vim_far_mark {
    uint32_t row;
    uint32_t column;
    uint32_t column_first; // The first letter of its line that was not blank.
    bool is_set;
    bk_vim_file file;
} bk_vim_far_mark;

typedef struct bk_vim_buffer {
    blk_document *document; // NULL if the place is free.
    uint32_t windows;
    bk_vim_buffer_options options;
    bk_vim_mark marks[BK_VIM_MARKS];
    uint32_t mark_stamps[BK_VIM_MARKS]; // Another one when somebody sets it, not when it moves.
    bk_vim_mark specials[BK_VIM_MARK_SPECIALS];
    bk_vim_mark changes[BK_VIM_CHANGES_MAX]; // For `g;`: where each change was, the last one last.
    uint32_t changes_count;
    uint32_t changes_tag; // The step of undo of the last one.
    bool change_is_new;   // No change of that step was far enough to be one more.
    bk_vim_visual visual;
    bk_vim_undo_cursor undo_cursors[BK_VIM_UNDO_CURSORS];
    uint32_t undo_second; // From when `:earlier` and `:later` count.
    bk_vim_last_line last_line;
    bk_vim_undo_moved undo_moved[BK_VIM_UNDO_MOVED];
    bk_vim_undo_marks undo_marks[BK_VIM_UNDO_MARKS];
    bool has_leaving;         // Some mark `is_leaving`.
    bool is_almost_full;      // As the last edit left the document.
    uint64_t version_emptied; // The last time that it had no lines: every one was deleted, or it
    uint32_t content_emptied; // came so. UINT64_MAX if there was none.
    bk_vim_line_found line_found;
    bk_vim_file file;
} bk_vim_buffer;

typedef enum bk_vim_insert_kind {
    BK_VIM_INSERT_PLAIN,
    BK_VIM_INSERT_END, // `A`.
    BK_VIM_INSERT_BELOW,
    BK_VIM_INSERT_ABOVE,
    BK_VIM_INSERT_CHANGE,
    BK_VIM_INSERT_BLOCK,
    BK_VIM_INSERT_BLOCK_END,
    BK_VIM_INSERT_BLOCK_CHANGE,
} bk_vim_insert_kind;

/// What a letter typed in Replace mode took away.
typedef struct bk_vim_replaced {
    uint32_t inserted_bytes;
    uint32_t old_first;
    uint32_t old_bytes;
} bk_vim_replaced;

/// What comes after CTRL-R in Insert mode and in the line of `:`.
typedef enum bk_vim_paste {
    BK_VIM_PASTE_NONE,
    BK_VIM_PASTE_NAME,     // The name of a register.
    BK_VIM_PASTE_LETTERS,  // The name, after a second CTRL-R: each letter as it is.
    BK_VIM_PASTE_PUT,      // After CTRL-O: as `gP` does.
    BK_VIM_PASTE_INDENTED, // After CTRL-P: with the indentation of the line too.
    BK_VIM_PASTE_SUM,      // The rest of an expression, after `=`. There are none here.
} bk_vim_paste;

typedef struct bk_vim_insert {
    bk_vim_insert_kind kind;
    uint32_t count;
    uint32_t count_want; // The column of before an insert with a count, or BK_VIM_NOWHERE.
    bk_vim_kept raw;     // The keys, as the register `".` has them.
    uint32_t start;
    uint32_t start_typed; // The `start` of before the last cursor keys, for CTRL-G `j` and `k`.
    uint32_t start_first; // `Insstart_orig`: where CTRL-W and CTRL-U stop once.
    bk_vim_replaced *replaced;
    uint32_t replaced_count;
    uint32_t replaced_max;
    bk_vim_kept replaced_text;
    uint32_t replaced_bytes; // How many bytes of the text took their place, all together,
    uint32_t replaced_end;   // and where the last one ends. With the cursor there they are good.
    uint32_t indent_row;     // The line whose indentation nobody typed, or BK_VIM_NOWHERE.
    uint32_t left_row;       // The same, after a click in another line, until the next key.
    uint32_t left_tag;       // The step of undo that wrote it,
    uint64_t left_version;   // and the text where it is. In another one it stays.
    uint32_t indent_next;    // The columns of the next line after `^` CTRL-D, or BK_VIM_NOWHERE.
    uint32_t key_last;       // The last key that was not of a cursor, and the one before it.
    uint32_t key_before;
    uint32_t block_count;
    uint32_t block_main;
    uint32_t block_origin;
    uint32_t rows_waiting; // The rows that get at the end what the first one has then, or zero.
    uint32_t rows_first;   // That line, and how large it is without what was typed.
    uint32_t rows_size;
    uint32_t rows_start; // Where what was typed starts in it, and how many bytes are after that.
    uint32_t rows_tail;
    uint32_t rows_columns; // Where the text of an `A` goes: a shorter line gets blanks before it.
    bool rows_at_end;      // It goes at the end of each line: `$A`.
    bool rows_are_out;     // A key deleted what was before the start: they stay as they are.
    bool rows_moved;       // An arrow went to another place of the line before anything was typed:
    uint32_t rows_column;  // to this column, with so many after it.
    uint32_t rows_after;
    uint32_t rows_last;   // The last line, and the bytes of all the lines but the first one: with
    uint32_t rows_rest;   // others, something else changed, and those rows stay as they are.
    uint32_t one_command; // CTRL-O: 1 after the key, 2 when the command may have ended.
    uint32_t one_command_row;
    uint32_t one_command_start;   // Where that line starts when a call ends, or BK_VIM_NOWHERE.
    uint32_t one_command_frames;  // How many commands were around it.
    uint32_t one_command_keys;    // `.` is not done while more keys than these wait.
    uint32_t one_command_place;   // Where the command goes on after a letter, or BK_VIM_NOWHERE.
    uint64_t one_command_version; // Of the text, before the command.
    uint32_t literal_value;
    uint32_t literal_digits;
    uint32_t literal_bases; // The ones that were typed after CTRL-V, all together.
    uint32_t prefix;        // CTRL-G, CTRL-K or CTRL-X, that wait for more keys. Zero is none.
    uint32_t prefix_left;   // How many.
    uint32_t completes;     // The key of the last CTRL-X, which may come again. Zero is none.
    bool has_changed;
    bool has_kept_line; // For `U`: only the first change after a cursor key keeps it.
    bool is_first_kept; // The cursor went after `start_first`, which only goes back from then on.
    bool has_space;     // One was typed, and Backspace takes spaces one by one. Not after a Tab.
    bool one_command_replaces;
    bool one_command_at_end;
    bool one_command_repeats; // What was typed before it is for `.`, if the command is no change.
    bool is_literal;
    bool is_pasting;    // What comes is of a register or of the app, and closes no pair.
    bk_vim_paste paste; // What CTRL-R waits for.
    bool is_repeating;
    bool has_moved;   // A cursor key, and nothing typed since.
    bool has_jumped;  // `has_moved` with a Tab between two places of a snippet, and no step ends.
    bool has_parts;   // A cursor key or a CTRL-O, and maybe something typed since.
    bool is_raw_full; // Something typed did not fit in `raw`, so it is not done again.
    bool has_left_block; // The line where the block starts was joined with the one before.
    // No line can be broken before the cursor: the text and the place where that was so, and what a
    // line starts with there. The version is zero if nobody knows.
    uint64_t unbroken_version;
    uint32_t unbroken_end;
    uint32_t unbroken_least;
    // The letters just before the cursor that a snippet of the app put there, so `.` does not have
    // them, and how many were written after them, which it has.
    uint32_t apart;
    uint32_t apart_after;
    bool is_long;  // Its first line was longer than `'textwidth'`: with `l` it stays whole.
    bool is_whole; // What comes is of some lines, which are not broken nor go on a comment.
} bk_vim_insert;

typedef enum bk_vim_operator {
    BK_VIM_OP_NONE,
    BK_VIM_OP_DELETE,
    BK_VIM_OP_CHANGE,
    BK_VIM_OP_YANK,
    BK_VIM_OP_LEFT,
    BK_VIM_OP_RIGHT,
    BK_VIM_OP_TILDE,
    BK_VIM_OP_LOWER,
    BK_VIM_OP_UPPER,
    BK_VIM_OP_ROT13,
    BK_VIM_OP_FORMAT, // The app does it.
    BK_VIM_OP_WRAP,   // `gw` with a `'textwidth'`.
    BK_VIM_OP_JOIN,
    BK_VIM_OP_FILTER,  // `!`: the line of a command opens with the rows.
    BK_VIM_OP_MISSING, // One that is not here. It takes its motion, and does nothing.
    BK_VIM_OP_COMMENT,
    BK_VIM_OP_SURROUND,
    BK_VIM_OP_ACTION,
} bk_vim_operator;

/// What the next key is for.
typedef enum bk_vim_await {
    BK_VIM_AWAIT_NONE,
    BK_VIM_AWAIT_REGISTER,
    BK_VIM_AWAIT_LETTER, // Of `f`, `r`, `m` and the others in `letter_for`.
    BK_VIM_AWAIT_G,
    BK_VIM_AWAIT_Z,
    BK_VIM_AWAIT_BIG_Z,
    BK_VIM_AWAIT_BRACKET, // After `[` or `]`, which is `prefix`.
    BK_VIM_AWAIT_OBJECT,  // After `i` or `a`, which is `prefix`.
    BK_VIM_AWAIT_WINDOW,  // CTRL-W.
    BK_VIM_AWAIT_SURROUND_OLD,
    BK_VIM_AWAIT_SURROUND_NEW,
} bk_vim_await;

/// What `.` does again.
typedef struct bk_vim_repeat {
    uint32_t *keys;
    uint32_t count;
    uint32_t max;
    uint32_t reg;
    uint32_t times;
    bk_vim_mode visual; // Normal if it was not over an area.
    uint32_t rows;      // Of the area, after the first one.
    uint32_t columns;   // After the first one, or the last one if it has some rows of letters.
    bool to_end;        // The columns are up to the end of each line.
    bool is_full;
    bool is_selection; // Its keys make the area too, so its size counts for nothing.
} bk_vim_repeat;

/// As in Neovim. What comes after so many bytes is of another letter.
#define BK_VIM_LETTER_BYTES 32U

/// The letter after `f`, `t` or `r`: what a person sees as one, as an emoji with its tone of skin.
typedef struct bk_vim_letter {
    uint32_t point; // The first one.
    uint32_t size;
    uint8_t bytes[BK_VIM_LETTER_BYTES];
} bk_vim_letter;

typedef struct bk_vim_pending {
    uint32_t count_before; // Of the operator. Zero is none.
    uint32_t count;
    uint32_t reg; // Zero is none.
    bk_vim_operator op;
    uint32_t op_key;
    uint32_t op_action; // The action that is an operator.
    uint32_t force;     // `v`, `V` or CTRL-V after the operator.
    bk_vim_await await;
    uint32_t prefix;
    uint32_t letter_for;
    uint32_t letter_action;
    uint32_t keys[BK_VIM_PENDING_KEYS]; // What was typed of this command.
    uint32_t keys_count;
    uint64_t repeats; // Which ones `.` does again: not a count, nor a register.
    uint32_t surround_old;
    bk_vim_letter letter;     // Of `f`, `t` or `r`, if more of it comes.
    bool is_literal;          // CTRL-V before the letter of `r`.
    uint32_t letters_missing; // Of a digraph, CTRL-K, which is not here.
    bk_vim_text line;         // What was typed after the `:` or the `/` of an operator.
    uint32_t line_at;         // How many of the keys go before it.
    bk_vim_repeat area;       // What the command is over, for `.`, if it left Visual mode already.
    bool is_of_area;
} bk_vim_pending;

/// What is surrounded once the next letter says with what. Its two places move with the text, and
/// are of whole lines for a block.
typedef struct bk_vim_surround {
    uint32_t start;
    uint32_t end;
    bk_vim_kind kind;
    uint32_t left;
    uint32_t right;
    bool is_special;
    bool has_text; // If it has none later, somebody else took it away.
} bk_vim_surround;

/// An operator that waits for the end of the command of `d:`, which is its motion.
typedef struct bk_vim_held {
    bk_vim_pending pending;
    bk_vim_place from;  // What the command itself changes does not move it, as in Vim.
    uint32_t from_byte; // The same when a call ends, or BK_VIM_NOWHERE if the text has none there.
    uint32_t frames;    // How many commands go around it.
    uint32_t want;      // The column that was wanted before it, and not by a key of its command.
    bool is_held;
} bk_vim_held;

typedef struct bk_vim_command_line {
    uint32_t kind; // `:`, `/` or `?`.
    bk_vim_kept text;
    uint32_t cursor;
    uint32_t history_at;       // The line of before that it shows, or BK_VIM_NOWHERE.
    bk_vim_kept history_start; // What was typed before looking in the history.
    uint32_t origin;           // Where the cursor was.
    uint32_t count;
    bool is_literal;
    uint32_t letters_missing; // The ones of a CTRL-K, that are taken and write nothing.
    bk_vim_paste paste;
    bool is_confirm; // It is the question of `:s///c`.
    bool has_typed;  // A person typed some of its keys, and not only a mapping or a macro.
    bool has_area;   // It was opened from an area, and `want` is the column of that one.
} bk_vim_command_line;

/// A text that goes before a place of the document, and is not the one that the document has there.
typedef struct bk_vim_before {
    bk_vim_text text;
    uint32_t start;     // The place.
    uint32_t cut_bytes; // The first ones of the text, that only say that there was more.
} bk_vim_before;

typedef struct bk_vim_match {
    uint32_t start; // As `\zs` and `\ze` leave it.
    uint32_t end;
    uint32_t starts[10]; // Of the whole match and of `\1` to `\9`, or BK_VIM_NOWHERE.
    uint32_t ends[10];
    // A group of a look behind may start, or be, in a text that is not in the document yet. How
    // many bytes there are from there to the end of that text, or zero.
    bk_vim_text behind;
    uint16_t behind_starts[10];
    uint16_t behind_ends[10];
    bool takes_end; // The end of the last line is of it, though the text has no line break there.
} bk_vim_match;

/// A substitution that asks for each match.
typedef struct bk_vim_confirm {
    bk_vim_match match;  // The one that it asks for.
    uint32_t after;      // How many bytes there are after the lines where it looks.
    uint32_t done;       // How many it put.
    uint32_t last;       // Where the last one is.
    uint32_t origin;     // Where the cursor was.
    uint32_t first;      // Where it started to look.
    uint32_t match_case; // One of bk_vim_case.
    bool is_global;
    bool keeps_end; // The last line break of the text stays.
    bk_vim_kept pattern;
    bk_vim_kept replacement;
} bk_vim_confirm;

/// How far somebody looked in a line, match by match. With a long line, the next look starts there
/// and not at the start of the line.
typedef struct bk_vim_looked {
    uint64_t version; // Of the document then.
    uint32_t pattern; // `compiled_number` then. Zero is no one.
    uint32_t line;    // Where the line starts.
    uint32_t from;    // Where the next match is looked for, after the ones before.
    uint32_t slow;    // The pattern takes too long from here on, or BK_VIM_NOWHERE.
} bk_vim_looked;

typedef struct bk_vim_window {
    struct blk_vim *vim;
    bk_vim_buffer *buffer; // NULL if the place is free.
    blk_editor *editor;
    blk_view *view; // It may be NULL.
    uint32_t id;
    bk_vim_window_options options;
    bk_vim_mode mode;
    uint32_t cursor;
    uint32_t anchor;
    uint32_t want; // `curswant`: the column that `j` and `k` want.
    uint32_t command_want;
    bool wants_again; // `want` has to be measured again.
    bool area_is_new; // No motion was done since Visual mode started.
    /// The columns and the cursor of a block that `.` made: it may end inside of a letter. Without
    /// columns there is none.
    uint32_t block_columns;
    uint32_t block_cursor;
    bk_vim_pending pending;
    bk_vim_held held;
    bk_vim_surround surround;
    bk_vim_insert insert;
    bk_vim_command_line line;
    bk_vim_mode line_mode; // The one to go back to.
    bk_vim_confirm confirm;
    bk_vim_looked looked;
    bk_vim_mark jumps[BK_VIM_JUMPS_MAX];
    uint32_t jumps_count;
    uint32_t jump_at;
    bk_vim_mark jump_mark;        // `''`.
    bk_vim_mark jump_mark_before; // The one before a jump of the command that goes on, or none.
    uint32_t change_at; // Of the changes of its document, for `g;`. After the last one it is all.
    uint64_t version;   // The one of the document that it saw.
    uint32_t selected_cursor;
    uint32_t selected_anchor;
    uint32_t selected_count;
    blk_anchor selected_sides[2]; // Of `selected_cursor`: before what is written there, and after.
    bool has_sides;               // Only with a screen, and if the document had room for both.
    bool shows_places;            // It left the ones of a snippet the last time.
    bool keeps_selections; // `bk_vim_show` leaves the ones of the editor, once: a snippet has them.
    bool wrote_places;     // The editor did the last key, and the window has to follow it.
    // The editor joins the letters that it writes in one step of undo until it is told, and it does
    // not know when a step of this window ends.
    bool has_places_step;
    bool ends_places_step;
    uint32_t change_depth;
    uint32_t change_cursor;
    uint32_t change_next_cursor; // For the next step of undo, or BK_VIM_NOWHERE.
    bool change_is_undone;       // After an undo in it, its step starts where the next edit does.
    bool change_has_others;      // Somebody else wrote after its last edit.
    uint32_t typed_cursor;       // Where the last command was typed: undo goes back there.
    bool has_typed_cursor;       // Nothing changed the text since then.
    uint32_t change_mark;        // Where `. goes, or BK_VIM_NOWHERE.
    uint32_t change_next_mark;   // The one of the next edit, or BK_VIM_NOWHERE.
    uint32_t change_tag;
    uint64_t change_version; // The text after the last change, if what comes is of its step. Or 0.
    bool change_has_edits;   // Its step has some, also the ones of a change before.
    bool change_is_joined;   // The step is the one of a change before.
    bool change_has_own;     // It did some itself.
    bool change_is_around;   // For `is_around` of its cursor.
    bk_vim_kept shown;       // The keys of a command that is not complete, as text.
    bk_vim_kept message;
    uint32_t message_level;
    bool message_stays;
    uint32_t find_letter;
    bool is_finding; // Quick-scope: `f`, `t`, `F` or `T` waits for its letter.
    bool is_peeking;
    uint64_t status;
    bk_vim_mode mode_told;
    bool is_unhandled;   // The last key did nothing here.
    bool has_slash;      // The last key was a CTRL-\\, which waits for another one.
    bool is_failed;      // The line of `:` that the app gave could not be done.
    uint32_t screen_row; // With the cursor here and this first line, `'scrolloff'` is already done.
    uint32_t screen_top;
    uint64_t screen_version;
    bool is_screen_known;
    bool is_screen_late; // The last commands moved the cursor, and the screen did not go with them.
    uint64_t missing_bytes; // How much the document lacked in the last call, or zero.
} bk_vim_window;

typedef struct bk_vim_register {
    uint32_t first; // In the room of all of them.
    uint32_t size;
    bk_vim_kind kind;
    uint32_t width;  // Of a block.
    bool is_written; // Also with nothing.
} bk_vim_register;

typedef struct bk_vim_registers {
    bk_vim_register all[BK_VIM_REGISTERS];
    uint8_t *bytes;
    uint32_t used;
    uint32_t room;
    uint32_t unnamed; // The register that `""` is now, or zero.
} bk_vim_registers;

typedef struct bk_vim_typed {
    uint32_t key;
    bool can_map;
    bool is_typed; // By a person, and not by a mapping or a macro.
    bool is_again; // It was already taken once, and the clipboard came for its command.
    bool is_turns; // No key: more turns of a macro come, and `key` is how many (`typeahead.c`).
} bk_vim_typed;

/// The keys that wait. The next one is the last of the array, so the ones of a mapping go in and
/// out at the end.
typedef struct bk_vim_typeahead {
    bk_vim_typed *keys;
    uint32_t count;
    uint32_t max;
} bk_vim_typeahead;

/// The modes of a mapping.
#define BK_VIM_MAP_NORMAL 1U
#define BK_VIM_MAP_VISUAL 2U
#define BK_VIM_MAP_OPERATOR 4U
#define BK_VIM_MAP_INSERT 8U
#define BK_VIM_MAP_LINE 16U
#define BK_VIM_MAP_USUAL 7U
#define BK_VIM_MAP_ALL 31U

typedef struct bk_vim_mapping {
    uint32_t modes; // Zero is a free place.
    uint32_t from_first;
    uint32_t from_count;
    uint32_t to_first;
    uint32_t to_count;
    bool can_map;      // `:map`, and not `:noremap`.
    bool is_forgotten; // `:unmap` of a key that the engine has: it does nothing.
} bk_vim_mapping;

typedef struct bk_vim_mappings {
    bk_vim_mapping *all;
    uint32_t count;
    uint32_t max;
    uint32_t *keys;
    uint32_t keys_count;
    uint32_t keys_max;
} bk_vim_mappings;

typedef struct bk_vim_history {
    bk_vim_kept text; // One after another, each one with its size and its sign before.
    uint32_t count;
} bk_vim_history;

/// The keys that made the area of Visual mode (`area_keys.c`).
typedef struct bk_vim_area_keys {
    bk_vim_repeat record;
    uint32_t kept;   // The ones of the commands that are done. The rest is of the one that goes on.
    uint32_t window; // Whose they are.
    uint32_t below;  // How many keys waited before the ones of a `.` over an area.
    uint32_t count;  // The one of that `.`, or zero.
    uint32_t line;   // How many are up to the end of a `:` whose keys go on now, or zero.
    bool is_lost;    // They do not make the area again.
    bool is_line;    // The last key was of the line of a search,
    bool is_line_done; // and it was the one that does it.
    bool is_repeated;  // `.` types them now.
    bool has_line;     // The keys that go on now are of a `:`, also if it did not fit.
} bk_vim_area_keys;

/// Which groups of the pattern of JavaScript are the ones of Vim. Zero is none.
typedef struct bk_vim_pattern_groups {
    uint8_t all[10];   // `\1` to `\9`.
    uint32_t starts;   // A bit for each `\zs`: an empty one, whose place is where the match starts.
    uint32_t ends;     // The same for `\ze`.
    bool has_breaks;   // As many line breaks as there are, as `\n\+`.
    bool has_ends;     // As many letters and line breaks, as `\_s\+`, and nothing after them.
    bool takes_some;   // It takes something always, so one without letters is the end of the text.
    bool takes_end;    // One that ends with the text may have the end of the last line, as `two\n`.
    uint8_t end_group; // The one that takes part if it has that end, or zero if none says it.
    uint32_t end_breaks; // If none does, it has that end with fewer line breaks than these.
} bk_vim_pattern_groups;

/// Where the cursor goes from a match: `e+1` and the others.
typedef struct bk_vim_search_offset {
    int32_t moved;
    bool is_line; // It counts lines. If not, letters.
    bool is_end;  // From the last letter of the match, and not from the first one.
} bk_vim_search_offset;

typedef struct bk_vim_search {
    bk_vim_kept pattern;
    bk_vim_search_offset offset; // Of the last pattern: `n` goes on with it.
    bk_vim_kept typing;          // The one of `'incsearch'`.
    bk_vim_kept sub_pattern;
    bk_vim_kept slash;           // The last one that was not of a `:s`, which `\\/` looks for.
    bk_vim_kept sub_replacement; // As it was written: each time has its own `~`.
    bk_vim_kept sub_text;        // The last one that is no expression, which a `~` stands for.
    bk_vim_kept sub_flags;
    blk_pattern *compiled;
    uint8_t compiled_key[BK_VIM_LINE_BYTES];
    uint32_t compiled_size;
    uint32_t compiled_flags;
    bk_vim_keywords compiled_keywords;
    bk_vim_pattern_groups compiled_groups;
    bool is_compiled;
    uint32_t compiled_number; // Another one for each pattern.
    uint32_t typing_start;
    uint32_t typing_end;
    bool is_forward;
    bool is_shown;
    bool is_typing;
    bool has_sub;
} bk_vim_search;

/// An event that waits. Its texts are in the room of the events.
typedef struct bk_vim_event {
    uint32_t kind; // BLK_VIM_EVENT_...
    uint32_t window;
    uint32_t request; // BLK_VIM_REQUEST_...
    uint32_t number;  // Of the request.
    uint32_t flags;
    uint32_t name_first;
    uint32_t name_bytes;
    uint32_t text_first;
    uint32_t text_bytes;
    uint32_t level;
    uint32_t count;
    uint32_t reg;
    uint32_t text_kind;
    uint32_t letter;
    uint32_t start;
    uint32_t end;
    uint32_t line_first;
    uint32_t line_last;
    uint32_t column;
    uint64_t missing_bytes;
} bk_vim_event;

typedef struct bk_vim_events {
    bk_vim_event *all;
    uint32_t count;
    uint32_t max;
    uint8_t *bytes;
    uint32_t bytes_used;
    uint32_t bytes_max;
    uint32_t unit_count; // The last ones, which the unit that is open added.
} bk_vim_events;

/// The request that nothing goes on without.
typedef struct bk_vim_blocked {
    uint32_t number; // Zero is none.
    uint32_t window;
    uint32_t request;
    uint32_t reg;
    uint32_t keys_again; // How many keys of the command wait to be done again.
    bool is_unit;        // All of the unit of `room.h` is done again, and not only its keys.
    bool is_line;        // A command of a line, and not of keys as `gf`.
    bool is_quiet;       // After a `:silent!`: if it fails, nothing around it hears of it.
} bk_vim_blocked;

typedef enum bk_vim_frame_kind {
    BK_VIM_FRAME_LINE,   // The commands between the `|` of a line.
    BK_VIM_FRAME_TEXT,   // What the app writes at once in an insert.
    BK_VIM_FRAME_REPEAT, // The keys of an insert, for its count: `lines_count` times more.
    BK_VIM_FRAME_NORMAL, // `:normal`, for each line of a range.
    BK_VIM_FRAME_GLOBAL, // `:g`, for each line that has the pattern.
} bk_vim_frame_kind;

/// A command that types keys, or does other commands, for some lines. What it needs is in the room
/// of the key, which is not emptied below it.
typedef struct bk_vim_frame {
    bk_vim_frame_kind kind;
    uint32_t window;
    uint32_t keys_below; // How many keys wait below its own.
    uint32_t scratch_used;
    uint32_t change_depth; // How many changes were open before its own keys.
    bk_vim_text command;   // The one of `:g`, or what is left of a line or of a text.
    uint32_t *keys;        // The ones of `:normal`.
    uint32_t keys_count;
    uint32_t *lines; // Where each line starts. NULL if there are none, or if they are rows.
    uint32_t lines_count;
    uint32_t line_at; // The next line. With `has_rows` it is a row, up to the count.
    int64_t moved;    // How much the lines that are left moved, all of them the same.
    uint32_t origin;
    bk_vim_kept output; // What `:g/x/p` says.
    bool can_map;
    bool has_started;
    bool is_lost;      // The app changed the text more than once: nobody knows where its lines are.
    bool goes_at_once; // Its command does many of the lines with one edit of the document.
    bool has_rows;     // A `:normal` with a range, which goes by the numbers of the lines.
    bool keeps_end;    // The last line break is not of its range, and stays.
    bool has_replaced; // A `:s` of a `:g` changed something, so it ends at a first letter.
    bool has_failed;   // A key of a `:normal` of a `:g` said an error, so no other line is done.
    // The CTRL-O that a `:normal` is the command of, which its own keys know nothing about.
    bool one_command_replaces;
    bool is_quiet;     // After a `:silent!`, or inside of one.
    bool ends_command; // With it ends a line that was typed, or that a macro types.
    bool is_rest;      // Its keys are what is left of a command: if they fail, that one does.
    uint32_t one_command;
    uint32_t one_command_frames;
    uint32_t one_command_keys;
} bk_vim_frame;

typedef struct bk_vim_action {
    uint8_t name[BK_VIM_NAME_BYTES];
    uint32_t name_bytes;
    uint32_t flags; // BLK_VIM_ACTION_...
    uint8_t question[BK_VIM_NAME_BYTES];
    uint32_t question_bytes;
    bool is_defined; // The app has it. The others are only a name after `<Plug>`.
} bk_vim_action;

typedef struct bk_vim_command {
    uint8_t name[BK_VIM_NAME_BYTES];
    uint32_t name_bytes;
    uint32_t name_min;
    uint32_t flags; // BLK_VIM_COMMAND_...
} bk_vim_command;

/// Why something did not fit.
typedef enum bk_vim_lack {
    BK_VIM_LACK_NONE,  // It is larger than the rooms of the engine.
    BK_VIM_LACK_ROOM,  // The document has to be larger.
    BK_VIM_LACK_STEPS, // The document cannot undo so many edits at once.
    BK_VIM_LACK_TURN,  // Nothing lacks: something else is in the middle of writing.
    BK_VIM_LACK_LEAVE, // Nothing lacks: the editor is read-only.
} bk_vim_lack;

/// Where a mark was: the text has not changed since then.
typedef struct bk_vim_mark_before {
    uint32_t place; // BK_VIM_NOWHERE if it was not set.
    uint32_t over;  // As in the mark: its column, past the end of a line that is shorter now.
} bk_vim_mark_before;

/// Where the jumps of a window were.
typedef struct bk_vim_jumps_before {
    bk_vim_mark_before places[BK_VIM_JUMPS_MAX];
    uint32_t count;
    uint32_t at;
    bk_vim_mark_before mark;        // `''`.
    bk_vim_mark_before mark_before; // Of the command.
    bool is_kept;
} bk_vim_jumps_before;

/// What a unit may change before its first edit, as it was (`room.h`).
typedef struct bk_vim_room {
    bk_vim_window window;
    bk_vim_jumps_before jumps;          // Only if the unit changed them.
    uint8_t pattern[BK_VIM_LINE_BYTES]; // The last one before the unit, if it has another one.
    uint32_t pattern_size;
    uint8_t slash[BK_VIM_LINE_BYTES]; // The one of `\\/`, with it.
    uint32_t slash_size;
    bk_vim_search_offset offset;
    bool has_pattern;
    bool is_forward;
    bk_vim_frame frames[BK_VIM_FRAMES_MAX];
    uint32_t frames_count;
    uint32_t keys_count;
    bk_vim_typed key;
    bk_vim_repeat recorded;
    uint32_t recorded_last;
    bk_vim_repeat repeat;
    bk_vim_repeat repeat_next;
    bk_vim_repeat area;
    bk_vim_area_keys area_keys;
    uint32_t block_window;
    uint32_t repeat_window;
    bk_vim_lack lack;
    bool has_key;
    bool is_repeat_recording;
    bool clipboard_is_fresh;
    bool is_open;
    bool is_asked;     // The document has room for all that the unit does.
    bool has_edits;    // Something was done, so it cannot start again.
    bool is_lacking;   // It has to start again.
    bool has_said;     // There is another message.
    bool is_last;      // The app has no more room.
    bool is_last_next; // The same, for the unit that comes now.
    uint32_t reg;      // The clipboard that it lacks, or zero if it is room.
    bool is_refused;   // The app has no clipboard for it.
    bool is_refused_next;
} bk_vim_room;

/// Which window made a request that does not wait.
typedef struct bk_vim_asked {
    uint32_t number; // Zero is none.
    uint32_t window;
} bk_vim_asked;

struct blk_vim {
    blk_allocator allocator;
    uint64_t size_bytes;
    bk_vim_scratch scratch;
    bk_vim_window *windows;
    bk_vim_buffer *buffers;
    uint64_t letters_turn; // It goes up when a document may have moved its letters.
    uint32_t windows_max;
    bk_vim_options options;
    bk_vim_buffer_options buffer_options; // Of the next buffer.
    bk_vim_window_options window_options;
    bk_vim_registers registers;
    bk_vim_mappings mappings;
    bk_vim_typeahead typeahead;
    uint32_t keys_window; // The one that they are for, or zero.
    bk_vim_frame frames[BK_VIM_FRAMES_MAX];
    uint32_t frames_count;
    bk_vim_history commands_done;
    bk_vim_history searches_done;
    bk_vim_events events;
    bk_vim_action *actions;
    uint32_t actions_count;
    uint32_t actions_max;
    bk_vim_command *commands;
    uint32_t commands_count;
    uint32_t commands_max;
    bk_vim_blocked blocked;
    uint32_t request_next;
    bk_vim_asked asked[BK_VIM_ASKED]; // By its number, for the message of its answer.
    uint64_t time_ms;
    uint64_t time_key_ms; // Of the last key.
    bool waits_mapping;
    bool closes_pairs; // BLK_VIM_CLOSES_PAIRS.
    bool finds_lines;  // BLK_VIM_FINDS_LINES.
    uint32_t map_depth;
    uint64_t keys_done;
    uint64_t keys_budget;
    uint32_t recording; // The register, or zero.
    bk_vim_repeat recorded;
    uint32_t recorded_last; // How many of its keys were typed for the last one that was done.
    uint32_t macro_last;
    bk_vim_repeat repeat;
    bk_vim_repeat repeat_next;
    bk_vim_repeat area; // How large the last area of an operator was, for `1v`. It has no keys.
    bk_vim_area_keys area_keys;
    uint32_t repeat_window; // The one of the last change that was recorded for `.`.
    bool is_repeat_recording;
    uint32_t find_command; // `f`, `t`, `F` or `T`, and its letter.
    bk_vim_letter find_letter;
    bk_vim_search search;
    bk_vim_kept option_value; // The last one that the app asked for.
    bk_vim_kept insert_last;
    bool has_insert_last;  // Nothing may be what was typed in it.
    bool lost_insert_last; // It was longer than the room, so it is as if nobody had typed one.
    bk_vim_kept command_last;
    // The line that somebody typed, until a line ends: what runs inside of it sees the one before.
    bk_vim_kept command_next;
    bool has_command_next;
    bool is_command_again; // The line of now is of `@:`.
    bool is_quiet;         // The command of `:` of now has `:silent!`, and not after it.
    bool is_key_typed;     // The key of now, and not of a mapping nor of a macro.
    bool clipboard_is_fresh;
    uint32_t tag_next;
    uint32_t stamp_last; // Of the marks of letters.
    bk_vim_far_mark far_marks[BK_VIM_MARKS_FAR];
    uint32_t *block_places; // Where the text of a block goes, one for each row.
    uint32_t block_places_max;
    uint32_t block_window; // The window that has them, or zero.
    bk_vim_room room;
};
