// Written by `tools/rust` from `include/blinky_vim.h`. Do not edit it.
use crate::prelude::*;

#[repr(C)]
pub struct blk_vim {
    _inside: [u8; 0],
    _alone: Alone,
}
/// What the engine does besides what Vim does, in `flags`.
///
/// In Insert mode, what is typed closes the pairs of the language of the editor, by its settings and
/// as without Vim: the letter that closes goes after the cursor, typing it goes over it, Backspace
/// between both deletes both, and Enter between two brackets opens a line for the cursor. It is so
/// for each key, also of a macro and of `.`, and not in Replace mode, in a block or with a text that
/// comes whole. Without a language nothing closes.
pub const BLK_VIM_CLOSES_PAIRS: u32 = 1;
/// `f`, `t`, `F` and `T`, with `;` and `,`, go on in the other lines that the window shows, as the
/// plugin flash.nvim does. What is folded is not looked at. Without a view it is as in Vim, which
/// has only the line of the cursor.
pub const BLK_VIM_FINDS_LINES: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_vim_options {
    /// sizeof(blk_vim_options)
    pub size: u32,
    /// Of one command, with the lines it reads. 64 KiB at least. Zero is 256 MiB.
    pub work_bytes_max: u32,
    /// Of all the registers. Zero is 64 MiB.
    pub text_bytes_max: u32,
    /// That wait, with the ones of macros. Zero is 65,536.
    pub keys_max: u32,
    /// Of a macro, and of the change that `.` repeats. Zero is 16,384.
    pub repeat_keys_max: u32,
    /// Zero is 512.
    pub mappings_max: u32,
    /// Of all the mappings. Zero is 16,384.
    pub mapping_keys_max: u32,
    /// Of one insert, for `.`, `3i` and `".`. 16 at least. Zero is 64 KiB.
    pub insert_bytes_max: u32,
    /// Where `I`, `A` and `c` of a block write. Zero is 1,000,000.
    pub block_rows_max: u32,
    /// Zero is 16.
    pub windows_max: u32,
    /// That wait. Zero is 256.
    pub events_max: u32,
    /// Of their texts, but the one of a clipboard. 1 KiB at least. Zero is 64 KiB.
    pub event_bytes_max: u32,
    /// Of the app, with the names after `<Plug>`. Zero is 128.
    pub actions_max: u32,
    /// Of the app, as `:Name`. Zero is 64.
    pub commands_max: u32,
    /// Of the lines of `:`, and the same of `/`. 2 KiB at least. Zero is 64 KiB.
    pub history_bytes_max: u32,
    /// BLK_VIM_CLOSES_PAIRS and BLK_VIM_FINDS_LINES, or zero.
    pub flags: u32,
    pub allocator: blk_allocator,
}
sized!(blk_vim_options);
extern "C" {
    /// **Allocates**, twice: the engine, and the pattern of its search.
    pub fn blk_vim_create(options: *const blk_vim_options, vim: *mut *mut blk_vim) -> blk_result;
}
extern "C" {
    pub fn blk_vim_destroy(vim: *mut blk_vim);
}
/// The commands of a window go in the history of the document with a tag from this one on, so the
/// app uses smaller ones for its own.
pub const BLK_VIM_TAG_FIRST: u32 = 0x80000000;
extern "C" {
    /// A window is a cursor over a document. `editor` is of that document, and gets the selection after
    /// each call. `view` is of that editor and may be NULL: then nothing knows about the screen, CTRL-D
    /// counts lines, and `H` does nothing. A document has as many windows as the app wants, and its
    /// marks are of all of them. A window is closed before its document, its editor and its view, as
    /// destroying one of them first stops the program. BLK_INVALID if they are of other ones.
    ///
    /// If the editor has BLK_SETTING_READ_ONLY, no key of its window changes the text: the command fails
    /// with E21, as with `nomodifiable` in Vim, and no insert starts. The keys that only move, look or
    /// yank work, and so does another window of the document whose editor has not that setting. The app
    /// still gets its actions and its commands, but for `format`.
    ///
    /// It starts in Normal mode. `*window_number` is from 1 on. BLK_LIMIT_REACHED if there are
    /// `windows_max` already.
    pub fn blk_vim_window_open(vim: *mut blk_vim, document: *mut blk_document, editor: *mut blk_editor, view: *mut blk_view, window_number: *mut u32) -> blk_result;
}
extern "C" {
    pub fn blk_vim_window_close(vim: *mut blk_vim, window_number: u32) -> blk_result;
}
extern "C" {
    /// The name of the file of the document of a window, for all of its windows: in UTF-8, and as the
    /// app wants to get it back. It is for the marks \`A\` to \`Z\`, which are of all the files: \`mA\` in one
    /// and \`\` \`A \`\` in another one asks for \`edit\` with this name, with the line in \`count\` and with
    /// \`column\`. The mark goes with the text while the document has a window, and stays in its line and
    /// column after the last one closes. It goes back to the document that gets the same name later, so
    /// an app says it after each \`blk_vim_window_open\`, and again if the file has another name.
    ///
    /// Without a name nobody can go there from another file, and the marks go away with the document. An
    /// empty one takes it away. BLK_LIMIT_REACHED if it has more than 1,024 bytes.
    pub fn blk_vim_window_name(vim: *mut blk_vim, window_number: u32, name: blk_piece) -> blk_result;
}
extern "C" {
    /// The app changed the text or the selection by itself: a click, another cursor, an answer of a
    /// server. The marks and the cursor go with the text. A selection starts Visual mode, and an empty
    /// one ends it. In Insert mode another cursor in the same text is as a cursor key: what is typed
    /// after it is another insert. A key does the same by itself, so this is for the app that wants to
    /// draw before it. While a snippet is open (`blk_editor_snippet_state`), Insert mode and the
    /// selections of its places stay, and the keys that write do it in all of them: letters, Enter,
    /// Backspace, Delete and CTRL-W. Tab and Shift+Tab go to another place.
    /// With `is_jump`, CTRL-O comes back to where the cursor was.
    /// The screen goes to the cursor if the app moved it, or with `is_jump`. If only the text took it
    /// along, or nothing changed, the screen stays: somebody may have scrolled away to read.
    pub fn blk_vim_window_follow(vim: *mut blk_vim, window_number: u32, is_jump: u32) -> blk_result;
}
/// A key is the letter that it writes, as the layout of the keyboard gives it, or one of these. A
/// modifier is added over it. A letter has no BLK_VIM_SHIFT, as it is already in it: `A`, `{`. With
/// Control, `r` is CTRL-R and `R` is CTRL-SHIFT-R.
pub const BLK_VIM_KEY_ESCAPE: u32 = 0x110000;
pub const BLK_VIM_KEY_ENTER: u32 = 0x110001;
pub const BLK_VIM_KEY_TAB: u32 = 0x110002;
pub const BLK_VIM_KEY_BACKSPACE: u32 = 0x110003;
pub const BLK_VIM_KEY_DELETE: u32 = 0x110004;
pub const BLK_VIM_KEY_INSERT: u32 = 0x110005;
pub const BLK_VIM_KEY_HOME: u32 = 0x110006;
pub const BLK_VIM_KEY_END: u32 = 0x110007;
pub const BLK_VIM_KEY_PAGE_UP: u32 = 0x110008;
pub const BLK_VIM_KEY_PAGE_DOWN: u32 = 0x110009;
pub const BLK_VIM_KEY_LEFT: u32 = 0x11000A;
pub const BLK_VIM_KEY_RIGHT: u32 = 0x11000B;
pub const BLK_VIM_KEY_UP: u32 = 0x11000C;
pub const BLK_VIM_KEY_DOWN: u32 = 0x11000D;
/// F12 is this one and 11.
pub const BLK_VIM_KEY_F1: u32 = 0x11000E;
pub const BLK_VIM_SHIFT: u32 = 0x200000;
pub const BLK_VIM_CONTROL: u32 = 0x400000;
pub const BLK_VIM_ALT: u32 = 0x800000;
pub const BLK_VIM_SUPER: u32 = 0x1000000;
extern "C" {
    /// One key, and everything that it completes. `time_ms` is of any clock that does not go back. With
    /// `*is_unused` of 1 the key does nothing in this mode, and the app may use it for something else.
    /// `is_unused` may be NULL.
    ///
    /// BLK_LIMIT_REACHED if a command had no room, and the message of the window says of what, or that
    /// something else is writing in the text. That command ends where it was. The keys before it are
    /// done, and the ones after it are forgotten, so the app gives none of them again. BLK_BUSY while
    /// another window of the same `blk_vim` waits for an answer: this key is not done, and
    /// `blk_vim_answer` goes before, or `blk_vim_escape`.
    pub fn blk_vim_key(vim: *mut blk_vim, window_number: u32, key: u32, time_ms: u64, is_unused: *mut u32) -> blk_result;
}
extern "C" {
    /// A text that comes whole, as the one of an input method. In Insert mode it is written as it is,
    /// and in the others each letter is a key. A `\r\n` is one line break, as in a text of Windows. A
    /// letter of several code points, as an emoji with its tone of skin, has to come in one text: `f`,
    /// `t` and `r` take it whole, and with `blk_vim_key` they only have its first code point.
    /// BLK_LIMIT_REACHED if so many keys have no room to wait, and then none of them does anything. Also
    /// as `blk_vim_key`, with the keys before done, and BLK_BUSY as it too.
    pub fn blk_vim_text(vim: *mut blk_vim, window_number: u32, text: blk_piece, time_ms: u64) -> blk_result;
}
/// The mappings of the person see them.
pub const BLK_VIM_KEYS_MAP: u32 = 1;
/// They go before the ones that wait. While a command waits for the clipboard or for room it is half
/// done, and they go after it, as if they were typed then.
pub const BLK_VIM_KEYS_FIRST: u32 = 2;
extern "C" {
    /// Keys as Vim writes them: `ciw`, `<Esc>`, `<C-v>jI#<Esc>`. BLK_INVALID if they make no sense, and
    /// BLK_LIMIT_REACHED if so many have no room to wait: then none of them does anything. Also as
    /// `blk_vim_key`, with the keys before done, and BLK_BUSY as it too.
    pub fn blk_vim_keys(vim: *mut blk_vim, window_number: u32, keys: blk_piece, flags: u32, time_ms: u64) -> blk_result;
}
extern "C" {
    /// When the app has to call `blk_vim_wait_end`, if no key comes before: a mapping may be one of two.
    /// UINT64_MAX if nothing waits.
    pub fn blk_vim_wait_until(vim: *const blk_vim) -> u64;
}
extern "C" {
    /// BLK_NOTHING_TO_DO before that time, or if nothing waits. BLK_LIMIT_REACHED as `blk_vim_key`.
    pub fn blk_vim_wait_end(vim: *mut blk_vim, time_ms: u64) -> blk_result;
}
extern "C" {
    /// Back to Normal mode, as Escape does, without the mappings. The keys and the request that wait are
    /// forgotten, so an app that never answers does not stop it for ever. BLK_LIMIT_REACHED if what the
    /// insert does at its end had no room, as the lines of its count: it is in Normal mode then too.
    pub fn blk_vim_escape(vim: *mut blk_vim, window_number: u32, time_ms: u64) -> blk_result;
}
pub const BLK_VIM_NORMAL: u32 = 0;
pub const BLK_VIM_INSERT: u32 = 1;
pub const BLK_VIM_REPLACE: u32 = 2;
pub const BLK_VIM_VISUAL: u32 = 3;
pub const BLK_VIM_VISUAL_LINE: u32 = 4;
pub const BLK_VIM_VISUAL_BLOCK: u32 = 5;
/// A line of `:`, `/` or `?`, or a question.
pub const BLK_VIM_COMMAND_LINE: u32 = 6;
/// Over the letter.
pub const BLK_VIM_CURSOR_BLOCK: u32 = 0;
/// Before it.
pub const BLK_VIM_CURSOR_BAR: u32 = 1;
pub const BLK_VIM_CURSOR_UNDER: u32 = 2;
/// An operator waits.
pub const BLK_VIM_CURSOR_HALF: u32 = 3;
/// It is in the command line.
pub const BLK_VIM_CURSOR_HIDDEN: u32 = 4;
/// An operator waits for its motion.
pub const BLK_VIM_STATE_OPERATOR: u32 = 1;
/// A request has no answer yet, and the keys wait.
pub const BLK_VIM_STATE_WAITING: u32 = 2;
/// The matches of the search are shown: `'hlsearch'`.
pub const BLK_VIM_STATE_MATCHES: u32 = 4;
/// One command of Normal mode, after CTRL-O.
pub const BLK_VIM_STATE_ONE_COMMAND: u32 = 8;
/// The last key was a jump of `f`, to a letter whose first code point is `find_letter`.
pub const BLK_VIM_STATE_FINDING: u32 = 16;
/// The document was above 75% after the last edit. Who reserves now has no request in the middle of
/// a key.
pub const BLK_VIM_STATE_ALMOST_FULL: u32 = 32;
pub const BLK_VIM_SAYS: u32 = 0;
pub const BLK_VIM_WARNS: u32 = 1;
pub const BLK_VIM_FAILS: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_vim_state {
    /// sizeof(blk_vim_state)
    pub size: u32,
    /// BLK_VIM_NORMAL and the others.
    pub mode: u32,
    pub cursor_shape: u32,
    /// BLK_VIM_STATE_...
    pub flags: u32,
    /// In Visual mode, the end that moves.
    pub cursor: u64,
    /// The other one, or the cursor.
    pub anchor: u64,
    /// The register of `q`, or zero.
    pub recording: u32,
    pub find_letter: u32,
    /// `:`, `/` or `?`, or zero if it is a question.
    pub line_kind: u32,
    /// In bytes of `line`.
    pub line_cursor: u32,
    pub line: blk_piece,
    pub question: blk_piece,
    /// The ones of a command that is not complete, as `2d`.
    pub keys: blk_piece,
    pub message: blk_piece,
    /// BLK_VIM_SAYS and the others.
    pub message_level: u32,
    pub reserved: u32,
    /// What the document lacked in the last call with this window, for `blk_document_reserve`. Zero
    /// if nothing, or if a command was refused for another limit, which its message says.
    pub missing_bytes: u64,
}
sized!(blk_vim_state);
extern "C" {
    /// Its texts are good until the next call that is not only to look.
    pub fn blk_vim_state_get(vim: *mut blk_vim, window_number: u32, state: *mut blk_vim_state) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_vim_match {
    pub start: u64,
    pub end: u64,
    /// The cursor is on it.
    pub is_current: u32,
    pub reserved: u32,
}
plain!(blk_vim_match);
extern "C" {
    /// Copies the matches of the search, or of the one that is being typed, from `start` up to `end`. It
    /// answers how many there are, which may be more than `matches_max`. A window that is not open, or
    /// that waits for an answer, has none.
    pub fn blk_vim_matches(vim: *mut blk_vim, window_number: u32, start: u64, end: u64, matches: *mut blk_vim_match, matches_max: u32) -> u32;
}
pub const BLK_VIM_EVENT_MODE: u32 = 1;
/// The keys that wait, the command line or the recording.
pub const BLK_VIM_EVENT_STATE: u32 = 2;
/// `text` and `level`.
pub const BLK_VIM_EVENT_MESSAGE: u32 = 3;
pub const BLK_VIM_EVENT_BELL: u32 = 4;
/// The matches are others.
pub const BLK_VIM_EVENT_SEARCH: u32 = 5;
/// From `start` up to `end`.
pub const BLK_VIM_EVENT_YANK: u32 = 6;
/// An option of the window has now another value: `name` is the long one, and `text` the value,
/// which is `0` or `1` for the ones that are on or off. Only these are told, as what they do is of
/// the app: `tabstop`, `wrap`, `number`, `relativenumber`, `list`, `cursorline`, `colorcolumn`,
/// `signcolumn`, `showcmd` and `filetype`. The columns of Vim follow `tabstop` at once, so the app
/// gives it to its editors of that document. It hears the ones that it sets too.
pub const BLK_VIM_EVENT_OPTION: u32 = 7;
/// `f` and the others went to a letter that starts with `letter`. `count` is 1 if forward.
pub const BLK_VIM_EVENT_FIND: u32 = 8;
/// `request` says what.
pub const BLK_VIM_EVENT_REQUEST: u32 = 9;
/// It waits for the text.
pub const BLK_VIM_REQUEST_CLIPBOARD_READ: u32 = 1;
/// With what the register has when the request is taken. One waits for each clipboard: the last one.
pub const BLK_VIM_REQUEST_CLIPBOARD_WRITE: u32 = 2;
/// `name` is of an action.
pub const BLK_VIM_REQUEST_ACTION: u32 = 3;
/// `name` is of a line of `:`, and `text` what comes after. The names of Vim that only an app can do
/// come too, whole and also if nobody defined them: `write`, `update`, `wall`, `quit`, `qall`,
/// `quitall`, `wq`, `wqall`, `xit`, `exit`, `xall`, `edit`, `enew`, `buffer`, `bnext`, `bprevious`,
/// `bNext`, `bdelete`, `only`, `split`, `vsplit`, `new`, `vnew`, `tabedit`, `tabnew`, `colorscheme`,
/// `help` and `Open`. An app says which ones it does not have, and looks at `text` and at the range
/// before it writes a file: `:w copy.c` and `:2,3w` are not `:w`.
///
/// `gf` asks for `edit` with the name under the cursor, CTRL-W f for `split`, and CTRL-W gf for
/// `tabedit`. With BLK_VIM_EVENT_HAS_COUNT the file opens in the line `count`, from 1 on, as `gF`
/// wants it, and with BLK_VIM_EVENT_HAS_COLUMN in a column of it, as a mark does. `gx` asks for
/// `Open` with an address or a name, which another program shows.
pub const BLK_VIM_REQUEST_COMMAND: u32 = 4;
/// The document has no room for a command, an undo or a redo. It waits, and nothing of it is done
/// yet. The app calls `blk_document_reserve` with `missing_bytes`, or more, and answers: the same
/// command goes on, with its count and its register, also inside of a macro or of `:g`. There may be
/// another request after it. With `is_failed`, the app has no more: a letter that is typed and an
/// undo are done anyway, and forget the oldest undo or the redo, and any other command is refused.
/// It is not asked again until that command ends, with all of its lines, its count, and the keys
/// that it types by itself: the ones of a register, of a macro or of a mapping.
pub const BLK_VIM_REQUEST_ROOM: u32 = 5;
/// Nothing goes on until `blk_vim_answer`. A command that nobody defined waits if something comes
/// after it: another one after a `|`, or the keys of a mapping or of a macro. They are done with
/// what the app did, in the window of the answer.
pub const BLK_VIM_EVENT_WAITS: u32 = 1;
pub const BLK_VIM_EVENT_BANG: u32 = 2;
/// `start`, `end` and the lines have something.
pub const BLK_VIM_EVENT_HAS_RANGE: u32 = 4;
/// Somebody typed it, or it is the line of a file.
pub const BLK_VIM_EVENT_HAS_COUNT: u32 = 8;
pub const BLK_VIM_EVENT_HAS_COLUMN: u32 = 16;
/// Keys as \`gf\` or \`\` \`A \`\` asked for it, and not a line of \`:\`. The name is of the text, so there
/// may be no such file: \`:edit\` makes a new one then, and \`gf\` only says that it is not there.
pub const BLK_VIM_EVENT_OF_KEYS: u32 = 32;
pub const BLK_VIM_CHARS: u32 = 0;
pub const BLK_VIM_LINES: u32 = 1;
pub const BLK_VIM_BLOCK: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_vim_event {
    /// sizeof(blk_vim_event)
    pub size: u32,
    /// BLK_VIM_EVENT_MODE and the others.
    pub kind: u32,
    pub window_number: u32,
    /// BLK_VIM_REQUEST_...
    pub request: u32,
    /// For the answer.
    pub request_number: u32,
    /// BLK_VIM_EVENT_WAITS and the others.
    pub flags: u32,
    /// 1 if nobody typed it.
    pub count: u32,
    /// `+` or `*`, or the one after `"`. Zero is none.
    pub reg: u32,
    /// That an action asked for, or the one of `f`.
    pub letter: u32,
    /// Of a message.
    pub level: u32,
    /// BLK_VIM_CHARS and the others, of the range or of the clipboard.
    pub text_kind: u32,
    pub reserved: u32,
    pub start: u64,
    pub end: u64,
    /// From zero. Both are inside.
    pub line_first: u64,
    pub line_last: u64,
    pub name: blk_piece,
    pub text: blk_piece,
    /// Of BLK_VIM_REQUEST_ROOM.
    pub missing_bytes: u64,
    /// In bytes, from zero, with BLK_VIM_EVENT_HAS_COLUMN: of the line `count`.
    pub column: u64,
}
sized!(blk_vim_event);
extern "C" {
    /// Takes the next one. BLK_NOTHING_TO_DO if there is none. Its texts are good until the next call
    /// that is not only to look. If nobody takes them the oldest go away, but the requests: a command
    /// that needs one more is refused.
    pub fn blk_vim_event_next(vim: *mut blk_vim, event: *mut blk_vim_event) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_vim_reply {
    /// sizeof(blk_vim_reply)
    pub size: u32,
    /// 1 ends the command that waits. BLK_VIM_REQUEST_ROOM says what else.
    pub is_failed: u32,
    /// BLK_VIM_CHARS and the others.
    pub text_kind: u32,
    pub reserved: u32,
    /// Of the clipboard. A `\r\n` in it is one line break.
    pub text: blk_piece,
    /// For the last line. It may be empty.
    pub message: blk_piece,
    /// Of a command or an action: the window that the app shows by now, or zero for the one that
    /// asked.
    pub window_number: u32,
    pub reserved_more: u32,
}
sized!(blk_vim_reply);
extern "C" {
    /// Then it does what waited for it, where the cursor is by then: somebody may have clicked
    /// meanwhile. An insert that was being written again for its count ends with that click, and one
    /// that ended for a selection takes no register. A request that does not wait may be answered too,
    /// for its message, which shows in the window that made it. It shows nowhere if that window was
    /// closed, or after 64 more requests. BLK_INVALID if that request is not known.
    ///
    /// With `window_number`, what waited goes on in that window, as in Vim, where the keys are of who
    /// types and not of a window: the rest of a mapping, of a macro and of a line. So an app says it
    /// after any request that may show another file or move to another window, as `:edit`, `:split`,
    /// `gf` or an action of its own. That window starts in Normal mode, but an insert that waits for the
    /// command of its CTRL-O goes on there. A `:g` does no more lines if that text is another one. The
    /// message shows there too. Closing the window that asked forgets what waits: an app answers before
    /// it. BLK_INVALID if there is no such window, and then the request still waits. BLK_LIMIT_REACHED
    /// as `blk_vim_key`, if what waited had no room.
    pub fn blk_vim_answer(vim: *mut blk_vim, request_number: u32, reply: *const blk_vim_reply, time_ms: u64) -> blk_result;
}
extern "C" {
    /// One line as it is typed after `:`, with 1 KiB at most: `set ignorecase`, `nnoremap Y y$`,
    /// `%s/a/b/g`. BLK_UNSUPPORTED if it failed, and the message says why. BLK_BUSY while something
    /// waits for an answer, as the question of `:s/a/b/c`. BLK_LIMIT_REACHED as `blk_vim_key`.
    ///
    /// Only a `:setlocal` goes meanwhile, alone in its line and in another window than the one that
    /// waits. So the window of a file that `:edit` opened has its options before the keys that wait go
    /// on there. Then it takes only the options of a window or of its text, as `'tabstop'`.
    pub fn blk_vim_command(vim: *mut blk_vim, window_number: u32, line: blk_piece, time_ms: u64) -> blk_result;
}
pub const BLK_VIM_MAP_NORMAL: u32 = 1;
pub const BLK_VIM_MAP_VISUAL: u32 = 2;
pub const BLK_VIM_MAP_OPERATOR: u32 = 4;
pub const BLK_VIM_MAP_INSERT: u32 = 8;
pub const BLK_VIM_MAP_LINE: u32 = 16;
/// The keys of the right side may be mapped too, as `:map` does.
pub const BLK_VIM_MAP_AGAIN: u32 = 256;
/// Forgets a key of Vim itself, so the app gets it as unused.
pub const BLK_VIM_MAP_OWN: u32 = 512;
extern "C" {
    /// `:noremap` and `:unmap`, for the modes of `flags`. The right side may have the name of an action,
    /// as `<Plug>(name)`. BLK_INVALID if the keys make no sense, and BLK_LIMIT_REACHED if they have no
    /// room. To take away one that is not there is BLK_NOTHING_TO_DO.
    pub fn blk_vim_map(vim: *mut blk_vim, flags: u32, from: blk_piece, to: blk_piece) -> blk_result;
}
extern "C" {
    pub fn blk_vim_unmap(vim: *mut blk_vim, flags: u32, from: blk_piece) -> blk_result;
}
/// It waits for a motion, an object or the area.
pub const BLK_VIM_ACTION_OPERATOR: u32 = 1;
/// It asks for a letter more, with `question`.
pub const BLK_VIM_ACTION_LETTER: u32 = 2;
/// The keys after it wait for the answer.
pub const BLK_VIM_ACTION_WAITS: u32 = 4;
/// `.` does it again.
pub const BLK_VIM_ACTION_REPEATS: u32 = 8;
pub const BLK_VIM_ACTION_ENDS_VISUAL: u32 = 16;
extern "C" {
    /// An action of the app, for `<Plug>(name)`. 63 bytes at most, and the question too. The same name
    /// again changes it. BLK_LIMIT_REACHED if there are `actions_max` already.
    pub fn blk_vim_action_define(vim: *mut blk_vim, name: blk_piece, flags: u32, question: blk_piece) -> blk_result;
}
pub const BLK_VIM_COMMAND_RANGE: u32 = 1;
pub const BLK_VIM_COMMAND_BANG: u32 = 2;
pub const BLK_VIM_COMMAND_ARGUMENTS: u32 = 4;
/// What comes after it waits for the answer. One that may show another window has it, for what comes
/// after goes on there.
pub const BLK_VIM_COMMAND_WAITS: u32 = 8;
extern "C" {
    /// A command for `:`, which may be typed with its first `name_bytes_min` letters. It takes only what
    /// its flags say: lines before it, a `!`, or a text after it. With another thing it fails as in Vim,
    /// and the app gets no request. BLK_LIMIT_REACHED if there are `commands_max` already.
    pub fn blk_vim_command_define(vim: *mut blk_vim, name: blk_piece, name_bytes_min: u32, flags: u32) -> blk_result;
}
extern "C" {
    /// `*text` is good until the next call that is not only to look. The text of lines ends with a line
    /// break. BLK_NOTHING_TO_DO if it is empty, as `.` is after an insert longer than
    /// `insert_bytes_max`.
    pub fn blk_vim_register_get(vim: *mut blk_vim, name: u32, text: *mut blk_piece, text_kind: *mut u32) -> blk_result;
}
extern "C" {
    /// A capital letter adds to it. `"` is the register `0`, and `p` puts it, as `setreg` of Vim does.
    /// `+` and `*` only keep it here: nobody asks the clipboard. A `\r\n` is one line break in those
    /// two, and in the others a `\r` stays, as it is Enter in a macro. `text` may be the one that
    /// `blk_vim_register_get` gave, or a part of it. BLK_LIMIT_REACHED, and the register stays as it
    /// was, if the text has no room in `text_bytes_max`.
    pub fn blk_vim_register_set(vim: *mut blk_vim, name: u32, text: blk_piece, text_kind: u32) -> blk_result;
}
extern "C" {
    /// The value of an option as `:set` says it: `1`, `4`, `unnamedplus`. It is good until the next
    /// call. A window of zero is for the ones to come. BLK_INVALID if there is no such option, and
    /// BLK_LIMIT_REACHED if `work_bytes_max` has no room to write it.
    pub fn blk_vim_option_get(vim: *mut blk_vim, window_number: u32, name: blk_piece, value: *mut blk_piece) -> blk_result;
}

/// The size of each struct and the place of each field, for the tests.
#[doc(hidden)]
pub const LAYOUT: &[Layout] = &[
    ("blk_vim_options", size_of::<blk_vim_options>(), &[
        ("size", offset_of!(blk_vim_options, size)),
        ("work_bytes_max", offset_of!(blk_vim_options, work_bytes_max)),
        ("text_bytes_max", offset_of!(blk_vim_options, text_bytes_max)),
        ("keys_max", offset_of!(blk_vim_options, keys_max)),
        ("repeat_keys_max", offset_of!(blk_vim_options, repeat_keys_max)),
        ("mappings_max", offset_of!(blk_vim_options, mappings_max)),
        ("mapping_keys_max", offset_of!(blk_vim_options, mapping_keys_max)),
        ("insert_bytes_max", offset_of!(blk_vim_options, insert_bytes_max)),
        ("block_rows_max", offset_of!(blk_vim_options, block_rows_max)),
        ("windows_max", offset_of!(blk_vim_options, windows_max)),
        ("events_max", offset_of!(blk_vim_options, events_max)),
        ("event_bytes_max", offset_of!(blk_vim_options, event_bytes_max)),
        ("actions_max", offset_of!(blk_vim_options, actions_max)),
        ("commands_max", offset_of!(blk_vim_options, commands_max)),
        ("history_bytes_max", offset_of!(blk_vim_options, history_bytes_max)),
        ("flags", offset_of!(blk_vim_options, flags)),
        ("allocator", offset_of!(blk_vim_options, allocator)),
    ]),
    ("blk_vim_state", size_of::<blk_vim_state>(), &[
        ("size", offset_of!(blk_vim_state, size)),
        ("mode", offset_of!(blk_vim_state, mode)),
        ("cursor_shape", offset_of!(blk_vim_state, cursor_shape)),
        ("flags", offset_of!(blk_vim_state, flags)),
        ("cursor", offset_of!(blk_vim_state, cursor)),
        ("anchor", offset_of!(blk_vim_state, anchor)),
        ("recording", offset_of!(blk_vim_state, recording)),
        ("find_letter", offset_of!(blk_vim_state, find_letter)),
        ("line_kind", offset_of!(blk_vim_state, line_kind)),
        ("line_cursor", offset_of!(blk_vim_state, line_cursor)),
        ("line", offset_of!(blk_vim_state, line)),
        ("question", offset_of!(blk_vim_state, question)),
        ("keys", offset_of!(blk_vim_state, keys)),
        ("message", offset_of!(blk_vim_state, message)),
        ("message_level", offset_of!(blk_vim_state, message_level)),
        ("reserved", offset_of!(blk_vim_state, reserved)),
        ("missing_bytes", offset_of!(blk_vim_state, missing_bytes)),
    ]),
    ("blk_vim_match", size_of::<blk_vim_match>(), &[
        ("start", offset_of!(blk_vim_match, start)),
        ("end", offset_of!(blk_vim_match, end)),
        ("is_current", offset_of!(blk_vim_match, is_current)),
        ("reserved", offset_of!(blk_vim_match, reserved)),
    ]),
    ("blk_vim_event", size_of::<blk_vim_event>(), &[
        ("size", offset_of!(blk_vim_event, size)),
        ("kind", offset_of!(blk_vim_event, kind)),
        ("window_number", offset_of!(blk_vim_event, window_number)),
        ("request", offset_of!(blk_vim_event, request)),
        ("request_number", offset_of!(blk_vim_event, request_number)),
        ("flags", offset_of!(blk_vim_event, flags)),
        ("count", offset_of!(blk_vim_event, count)),
        ("reg", offset_of!(blk_vim_event, reg)),
        ("letter", offset_of!(blk_vim_event, letter)),
        ("level", offset_of!(blk_vim_event, level)),
        ("text_kind", offset_of!(blk_vim_event, text_kind)),
        ("reserved", offset_of!(blk_vim_event, reserved)),
        ("start", offset_of!(blk_vim_event, start)),
        ("end", offset_of!(blk_vim_event, end)),
        ("line_first", offset_of!(blk_vim_event, line_first)),
        ("line_last", offset_of!(blk_vim_event, line_last)),
        ("name", offset_of!(blk_vim_event, name)),
        ("text", offset_of!(blk_vim_event, text)),
        ("missing_bytes", offset_of!(blk_vim_event, missing_bytes)),
        ("column", offset_of!(blk_vim_event, column)),
    ]),
    ("blk_vim_reply", size_of::<blk_vim_reply>(), &[
        ("size", offset_of!(blk_vim_reply, size)),
        ("is_failed", offset_of!(blk_vim_reply, is_failed)),
        ("text_kind", offset_of!(blk_vim_reply, text_kind)),
        ("reserved", offset_of!(blk_vim_reply, reserved)),
        ("text", offset_of!(blk_vim_reply, text)),
        ("message", offset_of!(blk_vim_reply, message)),
        ("window_number", offset_of!(blk_vim_reply, window_number)),
        ("reserved_more", offset_of!(blk_vim_reply, reserved_more)),
    ]),
];

/// Each number of the header, for the tests.
#[doc(hidden)]
pub const NUMBERS: &[(&str, i64)] = &[
    ("BLK_VIM_CLOSES_PAIRS", BLK_VIM_CLOSES_PAIRS as i64),
    ("BLK_VIM_FINDS_LINES", BLK_VIM_FINDS_LINES as i64),
    ("BLK_VIM_TAG_FIRST", BLK_VIM_TAG_FIRST as i64),
    ("BLK_VIM_KEY_ESCAPE", BLK_VIM_KEY_ESCAPE as i64),
    ("BLK_VIM_KEY_ENTER", BLK_VIM_KEY_ENTER as i64),
    ("BLK_VIM_KEY_TAB", BLK_VIM_KEY_TAB as i64),
    ("BLK_VIM_KEY_BACKSPACE", BLK_VIM_KEY_BACKSPACE as i64),
    ("BLK_VIM_KEY_DELETE", BLK_VIM_KEY_DELETE as i64),
    ("BLK_VIM_KEY_INSERT", BLK_VIM_KEY_INSERT as i64),
    ("BLK_VIM_KEY_HOME", BLK_VIM_KEY_HOME as i64),
    ("BLK_VIM_KEY_END", BLK_VIM_KEY_END as i64),
    ("BLK_VIM_KEY_PAGE_UP", BLK_VIM_KEY_PAGE_UP as i64),
    ("BLK_VIM_KEY_PAGE_DOWN", BLK_VIM_KEY_PAGE_DOWN as i64),
    ("BLK_VIM_KEY_LEFT", BLK_VIM_KEY_LEFT as i64),
    ("BLK_VIM_KEY_RIGHT", BLK_VIM_KEY_RIGHT as i64),
    ("BLK_VIM_KEY_UP", BLK_VIM_KEY_UP as i64),
    ("BLK_VIM_KEY_DOWN", BLK_VIM_KEY_DOWN as i64),
    ("BLK_VIM_KEY_F1", BLK_VIM_KEY_F1 as i64),
    ("BLK_VIM_SHIFT", BLK_VIM_SHIFT as i64),
    ("BLK_VIM_CONTROL", BLK_VIM_CONTROL as i64),
    ("BLK_VIM_ALT", BLK_VIM_ALT as i64),
    ("BLK_VIM_SUPER", BLK_VIM_SUPER as i64),
    ("BLK_VIM_KEYS_MAP", BLK_VIM_KEYS_MAP as i64),
    ("BLK_VIM_KEYS_FIRST", BLK_VIM_KEYS_FIRST as i64),
    ("BLK_VIM_NORMAL", BLK_VIM_NORMAL as i64),
    ("BLK_VIM_INSERT", BLK_VIM_INSERT as i64),
    ("BLK_VIM_REPLACE", BLK_VIM_REPLACE as i64),
    ("BLK_VIM_VISUAL", BLK_VIM_VISUAL as i64),
    ("BLK_VIM_VISUAL_LINE", BLK_VIM_VISUAL_LINE as i64),
    ("BLK_VIM_VISUAL_BLOCK", BLK_VIM_VISUAL_BLOCK as i64),
    ("BLK_VIM_COMMAND_LINE", BLK_VIM_COMMAND_LINE as i64),
    ("BLK_VIM_CURSOR_BLOCK", BLK_VIM_CURSOR_BLOCK as i64),
    ("BLK_VIM_CURSOR_BAR", BLK_VIM_CURSOR_BAR as i64),
    ("BLK_VIM_CURSOR_UNDER", BLK_VIM_CURSOR_UNDER as i64),
    ("BLK_VIM_CURSOR_HALF", BLK_VIM_CURSOR_HALF as i64),
    ("BLK_VIM_CURSOR_HIDDEN", BLK_VIM_CURSOR_HIDDEN as i64),
    ("BLK_VIM_STATE_OPERATOR", BLK_VIM_STATE_OPERATOR as i64),
    ("BLK_VIM_STATE_WAITING", BLK_VIM_STATE_WAITING as i64),
    ("BLK_VIM_STATE_MATCHES", BLK_VIM_STATE_MATCHES as i64),
    ("BLK_VIM_STATE_ONE_COMMAND", BLK_VIM_STATE_ONE_COMMAND as i64),
    ("BLK_VIM_STATE_FINDING", BLK_VIM_STATE_FINDING as i64),
    ("BLK_VIM_STATE_ALMOST_FULL", BLK_VIM_STATE_ALMOST_FULL as i64),
    ("BLK_VIM_SAYS", BLK_VIM_SAYS as i64),
    ("BLK_VIM_WARNS", BLK_VIM_WARNS as i64),
    ("BLK_VIM_FAILS", BLK_VIM_FAILS as i64),
    ("BLK_VIM_EVENT_MODE", BLK_VIM_EVENT_MODE as i64),
    ("BLK_VIM_EVENT_STATE", BLK_VIM_EVENT_STATE as i64),
    ("BLK_VIM_EVENT_MESSAGE", BLK_VIM_EVENT_MESSAGE as i64),
    ("BLK_VIM_EVENT_BELL", BLK_VIM_EVENT_BELL as i64),
    ("BLK_VIM_EVENT_SEARCH", BLK_VIM_EVENT_SEARCH as i64),
    ("BLK_VIM_EVENT_YANK", BLK_VIM_EVENT_YANK as i64),
    ("BLK_VIM_EVENT_OPTION", BLK_VIM_EVENT_OPTION as i64),
    ("BLK_VIM_EVENT_FIND", BLK_VIM_EVENT_FIND as i64),
    ("BLK_VIM_EVENT_REQUEST", BLK_VIM_EVENT_REQUEST as i64),
    ("BLK_VIM_REQUEST_CLIPBOARD_READ", BLK_VIM_REQUEST_CLIPBOARD_READ as i64),
    ("BLK_VIM_REQUEST_CLIPBOARD_WRITE", BLK_VIM_REQUEST_CLIPBOARD_WRITE as i64),
    ("BLK_VIM_REQUEST_ACTION", BLK_VIM_REQUEST_ACTION as i64),
    ("BLK_VIM_REQUEST_COMMAND", BLK_VIM_REQUEST_COMMAND as i64),
    ("BLK_VIM_REQUEST_ROOM", BLK_VIM_REQUEST_ROOM as i64),
    ("BLK_VIM_EVENT_WAITS", BLK_VIM_EVENT_WAITS as i64),
    ("BLK_VIM_EVENT_BANG", BLK_VIM_EVENT_BANG as i64),
    ("BLK_VIM_EVENT_HAS_RANGE", BLK_VIM_EVENT_HAS_RANGE as i64),
    ("BLK_VIM_EVENT_HAS_COUNT", BLK_VIM_EVENT_HAS_COUNT as i64),
    ("BLK_VIM_EVENT_HAS_COLUMN", BLK_VIM_EVENT_HAS_COLUMN as i64),
    ("BLK_VIM_EVENT_OF_KEYS", BLK_VIM_EVENT_OF_KEYS as i64),
    ("BLK_VIM_CHARS", BLK_VIM_CHARS as i64),
    ("BLK_VIM_LINES", BLK_VIM_LINES as i64),
    ("BLK_VIM_BLOCK", BLK_VIM_BLOCK as i64),
    ("BLK_VIM_MAP_NORMAL", BLK_VIM_MAP_NORMAL as i64),
    ("BLK_VIM_MAP_VISUAL", BLK_VIM_MAP_VISUAL as i64),
    ("BLK_VIM_MAP_OPERATOR", BLK_VIM_MAP_OPERATOR as i64),
    ("BLK_VIM_MAP_INSERT", BLK_VIM_MAP_INSERT as i64),
    ("BLK_VIM_MAP_LINE", BLK_VIM_MAP_LINE as i64),
    ("BLK_VIM_MAP_AGAIN", BLK_VIM_MAP_AGAIN as i64),
    ("BLK_VIM_MAP_OWN", BLK_VIM_MAP_OWN as i64),
    ("BLK_VIM_ACTION_OPERATOR", BLK_VIM_ACTION_OPERATOR as i64),
    ("BLK_VIM_ACTION_LETTER", BLK_VIM_ACTION_LETTER as i64),
    ("BLK_VIM_ACTION_WAITS", BLK_VIM_ACTION_WAITS as i64),
    ("BLK_VIM_ACTION_REPEATS", BLK_VIM_ACTION_REPEATS as i64),
    ("BLK_VIM_ACTION_ENDS_VISUAL", BLK_VIM_ACTION_ENDS_VISUAL as i64),
    ("BLK_VIM_COMMAND_RANGE", BLK_VIM_COMMAND_RANGE as i64),
    ("BLK_VIM_COMMAND_BANG", BLK_VIM_COMMAND_BANG as i64),
    ("BLK_VIM_COMMAND_ARGUMENTS", BLK_VIM_COMMAND_ARGUMENTS as i64),
    ("BLK_VIM_COMMAND_WAITS", BLK_VIM_COMMAND_WAITS as i64),
];
