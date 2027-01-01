// Modal editing, as Vim does it, over a document, its editor and its view. It is a library of its
// own, and an app that does not link it pays nothing. Everything here may still change: it needs
// `BLK_UNSTABLE`.
//
// It never calls the app. The app gives it keys, looks at the state after them, and takes the
// events that wait. What only the app can do comes as a request: the clipboard, `:w`, a definition.
// It has no clock either: each key says when it was.
//
// All the memory is asked for once, when it is created. What does not fit is refused with
// BLK_LIMIT_REACHED, and the command that asked for it ends there: nothing is half written, but
// what it had already done stays, as one step of undo.
//
// One thread at a time uses a `blk_vim`, and it is the one of its documents.
#ifndef BLINKY_VIM_H
#define BLINKY_VIM_H

#include "blinky.h"

#ifdef BLK_UNSTABLE

#ifdef __cplusplus
extern "C" {
#endif

typedef struct blk_vim blk_vim;

// What the engine does besides what Vim does, in `flags`.
//
// In Insert mode, what is typed closes the pairs of the language of the editor, by its settings and
// as without Vim: the letter that closes goes after the cursor, typing it goes over it, Backspace
// between both deletes both, and Enter between two brackets opens a line for the cursor. It is so
// for each key, also of a macro and of `.`, and not in Replace mode, in a block or with a text that
// comes whole. Without a language nothing closes.
#define BLK_VIM_CLOSES_PAIRS 1U
// `f`, `t`, `F` and `T`, with `;` and `,`, go on in the other lines that the window shows, as the
// plugin flash.nvim does. What is folded is not looked at. Without a view it is as in Vim, which
// has only the line of the cursor.
#define BLK_VIM_FINDS_LINES 2U

typedef struct blk_vim_options {
    uint32_t size; // sizeof(blk_vim_options)
    // Of one command, with the lines it reads. 64 KiB at least. Zero is 256 MiB.
    uint32_t work_bytes_max;
    uint32_t text_bytes_max;   // Of all the registers. Zero is 64 MiB.
    uint32_t keys_max;         // That wait, with the ones of macros. Zero is 65,536.
    uint32_t repeat_keys_max;  // Of a macro, and of the change that `.` repeats. Zero is 16,384.
    uint32_t mappings_max;     // Zero is 512.
    uint32_t mapping_keys_max; // Of all the mappings. Zero is 16,384.
    uint32_t
        insert_bytes_max;    // Of one insert, for `.`, `3i` and `".`. 16 at least. Zero is 64 KiB.
    uint32_t block_rows_max; // Where `I`, `A` and `c` of a block write. Zero is 1,000,000.
    uint32_t windows_max;    // Zero is 16.
    uint32_t events_max;     // That wait. Zero is 256.
    // Of their texts, but the one of a clipboard. 1 KiB at least. Zero is 64 KiB.
    uint32_t event_bytes_max;
    uint32_t actions_max;  // Of the app, with the names after `<Plug>`. Zero is 128.
    uint32_t commands_max; // Of the app, as `:Name`. Zero is 64.
    // Of the lines of `:`, and the same of `/`. 2 KiB at least. Zero is 64 KiB.
    uint32_t history_bytes_max;
    uint32_t flags; // BLK_VIM_CLOSES_PAIRS and BLK_VIM_FINDS_LINES, or zero.
    blk_allocator allocator;
} blk_vim_options;

// **Allocates**, twice: the engine, and the pattern of its search.
blk_result blk_vim_create(const blk_vim_options *options, blk_vim **vim);
void blk_vim_destroy(blk_vim *vim);

// Windows -----------------------------------------------------------------------------------------

// The commands of a window go in the history of the document with a tag from this one on, so the
// app uses smaller ones for its own.
#define BLK_VIM_TAG_FIRST 0x80000000U

// A window is a cursor over a document. `editor` is of that document, and gets the selection after
// each call. `view` is of that editor and may be NULL: then nothing knows about the screen, CTRL-D
// counts lines, and `H` does nothing. A document has as many windows as the app wants, and its
// marks are of all of them. A window is closed before its document, its editor and its view, as
// destroying one of them first stops the program. BLK_INVALID if they are of other ones.
//
// If the editor has BLK_SETTING_READ_ONLY, no key of its window changes the text: the command fails
// with E21, as with `nomodifiable` in Vim, and no insert starts. The keys that only move, look or
// yank work, and so does another window of the document whose editor has not that setting. The app
// still gets its actions and its commands, but for `format`.
//
// It starts in Normal mode. `*window_number` is from 1 on. BLK_LIMIT_REACHED if there are
// `windows_max` already.
blk_result blk_vim_window_open(blk_vim *vim, blk_document *document, blk_editor *editor,
    blk_view *view, uint32_t *window_number);
blk_result blk_vim_window_close(blk_vim *vim, uint32_t window_number);

// The name of the file of the document of a window, for all of its windows: in UTF-8, and as the
// app wants to get it back. It is for the marks `A` to `Z`, which are of all the files: `mA` in one
// and `` `A `` in another one asks for `edit` with this name, with the line in `count` and with
// `column`. The mark goes with the text while the document has a window, and stays in its line and
// column after the last one closes. It goes back to the document that gets the same name later, so
// an app says it after each `blk_vim_window_open`, and again if the file has another name.
//
// Without a name nobody can go there from another file, and the marks go away with the document. An
// empty one takes it away. BLK_LIMIT_REACHED if it has more than 1,024 bytes.
blk_result blk_vim_window_name(blk_vim *vim, uint32_t window_number, blk_piece name);

// The app changed the text or the selection by itself: a click, another cursor, an answer of a
// server. The marks and the cursor go with the text. A selection starts Visual mode, and an empty
// one ends it. In Insert mode another cursor in the same text is as a cursor key: what is typed
// after it is another insert. A key does the same by itself, so this is for the app that wants to
// draw before it. While a snippet is open (`blk_editor_snippet_state`), Insert mode and the
// selections of its places stay, and the keys that write do it in all of them: letters, Enter,
// Backspace, Delete and CTRL-W. Tab and Shift+Tab go to another place.
// With `is_jump`, CTRL-O comes back to where the cursor was.
// The screen goes to the cursor if the app moved it, or with `is_jump`. If only the text took it
// along, or nothing changed, the screen stays: somebody may have scrolled away to read.
blk_result blk_vim_window_follow(blk_vim *vim, uint32_t window_number, uint32_t is_jump);

// Keys --------------------------------------------------------------------------------------------

// A key is the letter that it writes, as the layout of the keyboard gives it, or one of these. A
// modifier is added over it. A letter has no BLK_VIM_SHIFT, as it is already in it: `A`, `{`. With
// Control, `r` is CTRL-R and `R` is CTRL-SHIFT-R.
#define BLK_VIM_KEY_ESCAPE 0x110000U
#define BLK_VIM_KEY_ENTER 0x110001U
#define BLK_VIM_KEY_TAB 0x110002U
#define BLK_VIM_KEY_BACKSPACE 0x110003U
#define BLK_VIM_KEY_DELETE 0x110004U
#define BLK_VIM_KEY_INSERT 0x110005U
#define BLK_VIM_KEY_HOME 0x110006U
#define BLK_VIM_KEY_END 0x110007U
#define BLK_VIM_KEY_PAGE_UP 0x110008U
#define BLK_VIM_KEY_PAGE_DOWN 0x110009U
#define BLK_VIM_KEY_LEFT 0x11000AU
#define BLK_VIM_KEY_RIGHT 0x11000BU
#define BLK_VIM_KEY_UP 0x11000CU
#define BLK_VIM_KEY_DOWN 0x11000DU
#define BLK_VIM_KEY_F1 0x11000EU // F12 is this one and 11.

#define BLK_VIM_SHIFT 0x200000U
#define BLK_VIM_CONTROL 0x400000U
#define BLK_VIM_ALT 0x800000U
#define BLK_VIM_SUPER 0x1000000U

// One key, and everything that it completes. `time_ms` is of any clock that does not go back. With
// `*is_unused` of 1 the key does nothing in this mode, and the app may use it for something else.
// `is_unused` may be NULL.
//
// BLK_LIMIT_REACHED if a command had no room, and the message of the window says of what, or that
// something else is writing in the text. That command ends where it was. The keys before it are
// done, and the ones after it are forgotten, so the app gives none of them again. BLK_BUSY while
// another window of the same `blk_vim` waits for an answer: this key is not done, and
// `blk_vim_answer` goes before, or `blk_vim_escape`.
blk_result blk_vim_key(
    blk_vim *vim, uint32_t window_number, uint32_t key, uint64_t time_ms, uint32_t *is_unused);

// A text that comes whole, as the one of an input method. In Insert mode it is written as it is,
// and in the others each letter is a key. A `\r\n` is one line break, as in a text of Windows. A
// letter of several code points, as an emoji with its tone of skin, has to come in one text: `f`,
// `t` and `r` take it whole, and with `blk_vim_key` they only have its first code point.
// BLK_LIMIT_REACHED if so many keys have no room to wait, and then none of them does anything. Also
// as `blk_vim_key`, with the keys before done, and BLK_BUSY as it too.
blk_result blk_vim_text(blk_vim *vim, uint32_t window_number, blk_piece text, uint64_t time_ms);

#define BLK_VIM_KEYS_MAP 1U // The mappings of the person see them.
// They go before the ones that wait. While a command waits for the clipboard or for room it is half
// done, and they go after it, as if they were typed then.
#define BLK_VIM_KEYS_FIRST 2U

// Keys as Vim writes them: `ciw`, `<Esc>`, `<C-v>jI#<Esc>`. BLK_INVALID if they make no sense, and
// BLK_LIMIT_REACHED if so many have no room to wait: then none of them does anything. Also as
// `blk_vim_key`, with the keys before done, and BLK_BUSY as it too.
blk_result blk_vim_keys(
    blk_vim *vim, uint32_t window_number, blk_piece keys, uint32_t flags, uint64_t time_ms);

// When the app has to call `blk_vim_wait_end`, if no key comes before: a mapping may be one of two.
// UINT64_MAX if nothing waits.
uint64_t blk_vim_wait_until(const blk_vim *vim);
// BLK_NOTHING_TO_DO before that time, or if nothing waits. BLK_LIMIT_REACHED as `blk_vim_key`.
blk_result blk_vim_wait_end(blk_vim *vim, uint64_t time_ms);

// Back to Normal mode, as Escape does, without the mappings. The keys and the request that wait are
// forgotten, so an app that never answers does not stop it for ever. BLK_LIMIT_REACHED if what the
// insert does at its end had no room, as the lines of its count: it is in Normal mode then too.
blk_result blk_vim_escape(blk_vim *vim, uint32_t window_number, uint64_t time_ms);

// State -------------------------------------------------------------------------------------------

#define BLK_VIM_NORMAL 0U
#define BLK_VIM_INSERT 1U
#define BLK_VIM_REPLACE 2U
#define BLK_VIM_VISUAL 3U
#define BLK_VIM_VISUAL_LINE 4U
#define BLK_VIM_VISUAL_BLOCK 5U
#define BLK_VIM_COMMAND_LINE 6U // A line of `:`, `/` or `?`, or a question.

#define BLK_VIM_CURSOR_BLOCK 0U // Over the letter.
#define BLK_VIM_CURSOR_BAR 1U   // Before it.
#define BLK_VIM_CURSOR_UNDER 2U
#define BLK_VIM_CURSOR_HALF 3U   // An operator waits.
#define BLK_VIM_CURSOR_HIDDEN 4U // It is in the command line.

#define BLK_VIM_STATE_OPERATOR 1U    // An operator waits for its motion.
#define BLK_VIM_STATE_WAITING 2U     // A request has no answer yet, and the keys wait.
#define BLK_VIM_STATE_MATCHES 4U     // The matches of the search are shown: `'hlsearch'`.
#define BLK_VIM_STATE_ONE_COMMAND 8U // One command of Normal mode, after CTRL-O.
// The last key was a jump of `f`, to a letter whose first code point is `find_letter`.
#define BLK_VIM_STATE_FINDING 16U
// The document was above 75% after the last edit. Who reserves now has no request in the middle of
// a key.
#define BLK_VIM_STATE_ALMOST_FULL 32U

#define BLK_VIM_SAYS 0U
#define BLK_VIM_WARNS 1U
#define BLK_VIM_FAILS 2U

typedef struct blk_vim_state {
    uint32_t size; // sizeof(blk_vim_state)
    uint32_t mode; // BLK_VIM_NORMAL and the others.
    uint32_t cursor_shape;
    uint32_t flags;     // BLK_VIM_STATE_...
    uint64_t cursor;    // In Visual mode, the end that moves.
    uint64_t anchor;    // The other one, or the cursor.
    uint32_t recording; // The register of `q`, or zero.
    uint32_t find_letter;
    uint32_t line_kind;   // `:`, `/` or `?`, or zero if it is a question.
    uint32_t line_cursor; // In bytes of `line`.
    blk_piece line;
    blk_piece question;
    blk_piece keys; // The ones of a command that is not complete, as `2d`.
    blk_piece message;
    uint32_t message_level; // BLK_VIM_SAYS and the others.
    uint32_t reserved;
    // What the document lacked in the last call with this window, for `blk_document_reserve`. Zero
    // if nothing, or if a command was refused for another limit, which its message says.
    uint64_t missing_bytes;
} blk_vim_state;

// Its texts are good until the next call that is not only to look.
blk_result blk_vim_state_get(blk_vim *vim, uint32_t window_number, blk_vim_state *state);

typedef struct blk_vim_match {
    uint64_t start;
    uint64_t end;
    uint32_t is_current; // The cursor is on it.
    uint32_t reserved;
} blk_vim_match;

// Copies the matches of the search, or of the one that is being typed, from `start` up to `end`. It
// answers how many there are, which may be more than `matches_max`. A window that is not open, or
// that waits for an answer, has none.
uint32_t blk_vim_matches(blk_vim *vim, uint32_t window_number, uint64_t start, uint64_t end,
    blk_vim_match *matches, uint32_t matches_max);

// Events ------------------------------------------------------------------------------------------

#define BLK_VIM_EVENT_MODE 1U
#define BLK_VIM_EVENT_STATE 2U   // The keys that wait, the command line or the recording.
#define BLK_VIM_EVENT_MESSAGE 3U // `text` and `level`.
#define BLK_VIM_EVENT_BELL 4U
#define BLK_VIM_EVENT_SEARCH 5U // The matches are others.
#define BLK_VIM_EVENT_YANK 6U   // From `start` up to `end`.
// An option of the window has now another value: `name` is the long one, and `text` the value,
// which is `0` or `1` for the ones that are on or off. Only these are told, as what they do is of
// the app: `tabstop`, `wrap`, `number`, `relativenumber`, `list`, `cursorline`, `colorcolumn`,
// `signcolumn`, `showcmd` and `filetype`. The columns of Vim follow `tabstop` at once, so the app
// gives it to its editors of that document. It hears the ones that it sets too.
#define BLK_VIM_EVENT_OPTION 7U
// `f` and the others went to a letter that starts with `letter`. `count` is 1 if forward.
#define BLK_VIM_EVENT_FIND 8U
#define BLK_VIM_EVENT_REQUEST 9U // `request` says what.

#define BLK_VIM_REQUEST_CLIPBOARD_READ 1U // It waits for the text.
// With what the register has when the request is taken. One waits for each clipboard: the last one.
#define BLK_VIM_REQUEST_CLIPBOARD_WRITE 2U
#define BLK_VIM_REQUEST_ACTION 3U // `name` is of an action.
// `name` is of a line of `:`, and `text` what comes after. The names of Vim that only an app can do
// come too, whole and also if nobody defined them: `write`, `update`, `wall`, `quit`, `qall`,
// `quitall`, `wq`, `wqall`, `xit`, `exit`, `xall`, `edit`, `enew`, `buffer`, `bnext`, `bprevious`,
// `bNext`, `bdelete`, `only`, `split`, `vsplit`, `new`, `vnew`, `tabedit`, `tabnew`, `colorscheme`,
// `help` and `Open`. An app says which ones it does not have, and looks at `text` and at the range
// before it writes a file: `:w copy.c` and `:2,3w` are not `:w`.
//
// `gf` asks for `edit` with the name under the cursor, CTRL-W f for `split`, and CTRL-W gf for
// `tabedit`. With BLK_VIM_EVENT_HAS_COUNT the file opens in the line `count`, from 1 on, as `gF`
// wants it, and with BLK_VIM_EVENT_HAS_COLUMN in a column of it, as a mark does. `gx` asks for
// `Open` with an address or a name, which another program shows.
#define BLK_VIM_REQUEST_COMMAND 4U
// The document has no room for a command, an undo or a redo. It waits, and nothing of it is done
// yet. The app calls `blk_document_reserve` with `missing_bytes`, or more, and answers: the same
// command goes on, with its count and its register, also inside of a macro or of `:g`. There may be
// another request after it. With `is_failed`, the app has no more: a letter that is typed and an
// undo are done anyway, and forget the oldest undo or the redo, and any other command is refused.
// It is not asked again until that command ends, with all of its lines, its count, and the keys
// that it types by itself: the ones of a register, of a macro or of a mapping.
#define BLK_VIM_REQUEST_ROOM 5U

// Nothing goes on until `blk_vim_answer`. A command that nobody defined waits if something comes
// after it: another one after a `|`, or the keys of a mapping or of a macro. They are done with
// what the app did, in the window of the answer.
#define BLK_VIM_EVENT_WAITS 1U
#define BLK_VIM_EVENT_BANG 2U
#define BLK_VIM_EVENT_HAS_RANGE 4U // `start`, `end` and the lines have something.
#define BLK_VIM_EVENT_HAS_COUNT 8U // Somebody typed it, or it is the line of a file.
#define BLK_VIM_EVENT_HAS_COLUMN 16U
// Keys as `gf` or `` `A `` asked for it, and not a line of `:`. The name is of the text, so there
// may be no such file: `:edit` makes a new one then, and `gf` only says that it is not there.
#define BLK_VIM_EVENT_OF_KEYS 32U

#define BLK_VIM_CHARS 0U
#define BLK_VIM_LINES 1U
#define BLK_VIM_BLOCK 2U

typedef struct blk_vim_event {
    uint32_t size; // sizeof(blk_vim_event)
    uint32_t kind; // BLK_VIM_EVENT_MODE and the others.
    uint32_t window_number;
    uint32_t request;        // BLK_VIM_REQUEST_...
    uint32_t request_number; // For the answer.
    uint32_t flags;          // BLK_VIM_EVENT_WAITS and the others.
    uint32_t count;          // 1 if nobody typed it.
    uint32_t reg;            // `+` or `*`, or the one after `"`. Zero is none.
    uint32_t letter;         // That an action asked for, or the one of `f`.
    uint32_t level;          // Of a message.
    uint32_t text_kind;      // BLK_VIM_CHARS and the others, of the range or of the clipboard.
    uint32_t reserved;
    uint64_t start;
    uint64_t end;
    uint64_t line_first; // From zero. Both are inside.
    uint64_t line_last;
    blk_piece name;
    blk_piece text;
    uint64_t missing_bytes; // Of BLK_VIM_REQUEST_ROOM.
    uint64_t column; // In bytes, from zero, with BLK_VIM_EVENT_HAS_COLUMN: of the line `count`.
} blk_vim_event;

// Takes the next one. BLK_NOTHING_TO_DO if there is none. Its texts are good until the next call
// that is not only to look. If nobody takes them the oldest go away, but the requests: a command
// that needs one more is refused.
blk_result blk_vim_event_next(blk_vim *vim, blk_vim_event *event);

typedef struct blk_vim_reply {
    uint32_t size;      // sizeof(blk_vim_reply)
    uint32_t is_failed; // 1 ends the command that waits. BLK_VIM_REQUEST_ROOM says what else.
    uint32_t text_kind; // BLK_VIM_CHARS and the others.
    uint32_t reserved;
    blk_piece text;    // Of the clipboard. A `\r\n` in it is one line break.
    blk_piece message; // For the last line. It may be empty.
    // Of a command or an action: the window that the app shows by now, or zero for the one that
    // asked.
    uint32_t window_number;
    uint32_t reserved_more;
} blk_vim_reply;

// Then it does what waited for it, where the cursor is by then: somebody may have clicked
// meanwhile. An insert that was being written again for its count ends with that click, and one
// that ended for a selection takes no register. A request that does not wait may be answered too,
// for its message, which shows in the window that made it. It shows nowhere if that window was
// closed, or after 64 more requests. BLK_INVALID if that request is not known.
//
// With `window_number`, what waited goes on in that window, as in Vim, where the keys are of who
// types and not of a window: the rest of a mapping, of a macro and of a line. So an app says it
// after any request that may show another file or move to another window, as `:edit`, `:split`,
// `gf` or an action of its own. That window starts in Normal mode, but an insert that waits for the
// command of its CTRL-O goes on there. A `:g` does no more lines if that text is another one. The
// message shows there too. Closing the window that asked forgets what waits: an app answers before
// it. BLK_INVALID if there is no such window, and then the request still waits. BLK_LIMIT_REACHED
// as `blk_vim_key`, if what waited had no room.
blk_result blk_vim_answer(
    blk_vim *vim, uint32_t request_number, const blk_vim_reply *reply, uint64_t time_ms);

// What the app adds -------------------------------------------------------------------------------

// One line as it is typed after `:`, with 1 KiB at most: `set ignorecase`, `nnoremap Y y$`,
// `%s/a/b/g`. BLK_UNSUPPORTED if it failed, and the message says why. BLK_BUSY while something
// waits for an answer, as the question of `:s/a/b/c`. BLK_LIMIT_REACHED as `blk_vim_key`.
//
// Only a `:setlocal` goes meanwhile, alone in its line and in another window than the one that
// waits. So the window of a file that `:edit` opened has its options before the keys that wait go
// on there. Then it takes only the options of a window or of its text, as `'tabstop'`.
blk_result blk_vim_command(blk_vim *vim, uint32_t window_number, blk_piece line, uint64_t time_ms);

#define BLK_VIM_MAP_NORMAL 1U
#define BLK_VIM_MAP_VISUAL 2U
#define BLK_VIM_MAP_OPERATOR 4U
#define BLK_VIM_MAP_INSERT 8U
#define BLK_VIM_MAP_LINE 16U
#define BLK_VIM_MAP_AGAIN 256U // The keys of the right side may be mapped too, as `:map` does.
#define BLK_VIM_MAP_OWN 512U   // Forgets a key of Vim itself, so the app gets it as unused.

// `:noremap` and `:unmap`, for the modes of `flags`. The right side may have the name of an action,
// as `<Plug>(name)`. BLK_INVALID if the keys make no sense, and BLK_LIMIT_REACHED if they have no
// room. To take away one that is not there is BLK_NOTHING_TO_DO.
blk_result blk_vim_map(blk_vim *vim, uint32_t flags, blk_piece from, blk_piece to);
blk_result blk_vim_unmap(blk_vim *vim, uint32_t flags, blk_piece from);

#define BLK_VIM_ACTION_OPERATOR 1U // It waits for a motion, an object or the area.
#define BLK_VIM_ACTION_LETTER 2U   // It asks for a letter more, with `question`.
#define BLK_VIM_ACTION_WAITS 4U    // The keys after it wait for the answer.
#define BLK_VIM_ACTION_REPEATS 8U  // `.` does it again.
#define BLK_VIM_ACTION_ENDS_VISUAL 16U

// An action of the app, for `<Plug>(name)`. 63 bytes at most, and the question too. The same name
// again changes it. BLK_LIMIT_REACHED if there are `actions_max` already.
blk_result blk_vim_action_define(blk_vim *vim, blk_piece name, uint32_t flags, blk_piece question);

#define BLK_VIM_COMMAND_RANGE 1U
#define BLK_VIM_COMMAND_BANG 2U
#define BLK_VIM_COMMAND_ARGUMENTS 4U
// What comes after it waits for the answer. One that may show another window has it, for what comes
// after goes on there.
#define BLK_VIM_COMMAND_WAITS 8U

// A command for `:`, which may be typed with its first `name_bytes_min` letters. It takes only what
// its flags say: lines before it, a `!`, or a text after it. With another thing it fails as in Vim,
// and the app gets no request. BLK_LIMIT_REACHED if there are `commands_max` already.
blk_result blk_vim_command_define(
    blk_vim *vim, blk_piece name, uint32_t name_bytes_min, uint32_t flags);

// Registers and options ---------------------------------------------------------------------------

// `*text` is good until the next call that is not only to look. The text of lines ends with a line
// break. BLK_NOTHING_TO_DO if it is empty, as `.` is after an insert longer than
// `insert_bytes_max`.
blk_result blk_vim_register_get(blk_vim *vim, uint32_t name, blk_piece *text, uint32_t *text_kind);

// A capital letter adds to it. `"` is the register `0`, and `p` puts it, as `setreg` of Vim does.
// `+` and `*` only keep it here: nobody asks the clipboard. A `\r\n` is one line break in those
// two, and in the others a `\r` stays, as it is Enter in a macro. `text` may be the one that
// `blk_vim_register_get` gave, or a part of it. BLK_LIMIT_REACHED, and the register stays as it
// was, if the text has no room in `text_bytes_max`.
blk_result blk_vim_register_set(blk_vim *vim, uint32_t name, blk_piece text, uint32_t text_kind);

// The value of an option as `:set` says it: `1`, `4`, `unnamedplus`. It is good until the next
// call. A window of zero is for the ones to come. BLK_INVALID if there is no such option, and
// BLK_LIMIT_REACHED if `work_bytes_max` has no room to write it.
blk_result blk_vim_option_get(
    blk_vim *vim, uint32_t window_number, blk_piece name, blk_piece *value);

#ifdef __cplusplus
}
#endif

#endif // BLK_UNSTABLE

#endif // BLINKY_VIM_H
