// Written by `tools/rust` from `include/blinky.h`. Do not edit it.
use crate::prelude::*;

pub const BLK_VERSION_MAJOR: u32 = 0;
pub const BLK_VERSION_MINOR: u32 = 8;
pub const BLK_VERSION_PATCH: u32 = 0;
/// The three in one number, to compare: 1002003 is the version 1.2.3.
pub const BLK_VERSION: u32 = (BLK_VERSION_MAJOR * 1000000) + (BLK_VERSION_MINOR * 1000) + BLK_VERSION_PATCH;
pub type blk_result = i32;
pub const BLK_OK: blk_result = 0;
/// A limit given when the object was created is full. Nothing changed, unless `text_done`
/// of `blk_editor_answer` says so.
pub const BLK_LIMIT_REACHED: blk_result = -1;
/// A place outside of the text or inside of a letter, text that is not UTF-8, a limit that is too
/// large, or a `size` that no version of its struct had. It is a mistake of the app. Three functions
/// say BLK_LIMIT_REACHED of a limit that is too large, and so does the comment of each one:
/// `blk_document_create`, `blk_suggestions_create` and `blk_smaller_create`.
pub const BLK_INVALID: blk_result = -2;
/// There would be room without the oldest snapshot.
pub const BLK_SNAPSHOT_HOLDS_MEMORY: blk_result = -3;
pub const BLK_NOTHING_TO_DO: blk_result = -4;
/// The allocator of the app gave nothing.
pub const BLK_OUT_OF_MEMORY: blk_result = -5;
/// Something that depends on the object is still alive.
pub const BLK_BUSY: blk_result = -6;
/// A command needs tokens of the text that are not ready. Nothing changed, unless `is_open` or
/// `text_done` of `blk_editor_answer` say so.
pub const BLK_NEEDS_TOKENS: blk_result = -7;
/// This version does not have it, and a later one may: a struct with more fields, a command, a flag
/// or a value that it does not know, a `reserved` that is not zero, or a grammar for another
/// version. Nothing changed. If something else is wrong too, it may be BLK_INVALID.
pub const BLK_UNSUPPORTED: blk_result = -8;
/// A view needs the width of some letters, which the app has. Nothing changed.
pub const BLK_NEEDS_WIDTHS: blk_result = -9;
/// The memory of the app. Only the thread that writes in a document calls its allocator.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_allocator {
    pub context: *mut c_void,
    /// NULL if there is none.
    pub allocate: Option<unsafe extern "C" fn(context: *mut c_void, size_bytes: u64, alignment_bytes: u64) -> *mut c_void>,
    /// With the same size and alignment as when it was asked for.
    pub release: Option<unsafe extern "C" fn(context: *mut c_void, memory: *mut c_void, size_bytes: u64, alignment_bytes: u64)>,
}
plain!(blk_allocator);
#[repr(C)]
pub struct blk_document {
    _inside: [u8; 0],
    _alone: Alone,
}
#[repr(C)]
pub struct blk_snapshot {
    _inside: [u8; 0],
    _alone: Alone,
}
/// What is not UTF-8 becomes U+FFFD. Without it, that text is refused.
pub const BLK_DOCUMENT_REPLACES_INVALID: u32 = 1;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_document_options {
    /// sizeof(blk_document_options)
    pub size: u32,
    pub flags: u32,
    pub allocator: blk_allocator,
    /// Copied. It may be NULL if there is none.
    pub text: *const u8,
    pub text_bytes: u64,
    /// Of the text and its undo together, up to 3,900,000,000: with the room that it needs around
    /// them, places take 32 bits. It may not be zero. All of it is reserved now.
    pub text_bytes_max: u64,
    /// Edits that can be undone, of 32 bytes: a word typed with 100 cursors is 100 of them, and one
    /// that is deleted letter by letter may be 100 for each letter. A command with more edits is
    /// refused, and more memory does not help it. So is one that goes on with a step of undo that
    /// would have more, unless it may forget. Zero is 65,536.
    pub undo_steps_max: u32,
    /// How many changes of one command are told one by one. With more, the lines between them are
    /// new for who follows the text, as the colours, so it should not be less than the cursors of a
    /// person. Up to so many in its step of undo, a command that may forget undo never lacks
    /// anything but bytes, and neither does its undo. With more, as a word typed with thousands of
    /// cursors, it may be BLK_LIMIT_REACHED before it forgets the first edits of its own step, and
    /// it fits after reserving.
    ///
    /// **Each one takes 1 KiB**, nearly all of it for that promise: 16,384 are 16 MiB for each
    /// document. Zero is not the same as any number: 16,384 changes are told, of 48 bytes, and the
    /// promise is for 1,000 edits. It is less than 2 MiB. The lines of the file are for the
    /// `edits_max` of an editor, and not for this one.
    pub edits_max: u32,
    /// The places that follow the text, of 12 bytes. An editor needs two for each cursor, two more
    /// while a command keeps the selections, and three for each pair that it closed. A snippet needs
    /// two for each of its places at each cursor, and linked ranges two for each one. Zero is
    /// 131,072: 10,000 cursors with all of that.
    pub anchors_max: u32,
    /// Zero.
    pub reserved: u32,
}
sized!(blk_document_options);
extern "C" {
    /// **Allocates**, once. `*document` lives until it is destroyed. The text may start with a byte
    /// order mark, and end its lines with `\n`, `\r\n` or `\r`. BLK_LIMIT_REACHED if the text is longer
    /// than `text_bytes_max`, and also if a limit is too large, or if that one is zero.
    pub fn blk_document_create(options: *const blk_document_options, document: *mut *mut blk_document) -> blk_result;
}
extern "C" {
    /// Releases its memory. BLK_BUSY, and nothing happens, while it has snapshots, or while something
    /// that was made for it is alive: an editor, colours, brackets, decorations.
    pub fn blk_document_destroy(document: *mut blk_document) -> blk_result;
}
extern "C" {
    /// **Allocates**: once for the text, and once for each one of its colours, its brackets and its
    /// indentation, with the allocator that each one has. Room for so many bytes more, and in those
    /// three for the lines and the brackets that may come with them, also if the app chose their limit.
    /// What was known stays so, and what was folded too: an app does nothing else. All of them grow or
    /// none does: with BLK_OUT_OF_MEMORY nothing changed. One that `is_full` gets room for the lines
    /// that the text has, and twice as many brackets.
    /// It can be done 31 times, and `missing_bytes` asks for more each time, so a document can grow to
    /// some 3.6 GiB.
    pub fn blk_document_reserve(document: *mut blk_document, text_bytes: u64) -> blk_result;
}
pub const BLK_NEWLINE_LF: u32 = 0;
pub const BLK_NEWLINE_CRLF: u32 = 1;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_document_info {
    /// sizeof(blk_document_info)
    pub size: u32,
    /// BLK_NEWLINE_...: how lines end when saving. The kind that most had.
    pub newline: u32,
    /// It goes up with each change.
    pub version: u64,
    /// The same number means the same text: after undo it is the old one. After 4,294,967,296 edits
    /// the numbers start again. So who keeps one for that long keeps `version` with it: two that are
    /// the same are of one text if their versions are less than 4,294,967,296 apart.
    pub content: u32,
    /// The file started with a byte order mark.
    pub has_mark: u8,
    /// The file had more than one kind of line ending.
    pub newline_mixed: u8,
    pub can_undo: u8,
    pub can_redo: u8,
    /// All the memory that it asked for.
    pub reserved_bytes: u64,
}
sized!(blk_document_info);
extern "C" {
    pub fn blk_document_info_get(document: *const blk_document, info: *mut blk_document_info) -> blk_result;
}
/// The anchors that touch the edit go to the end of the new text, also the ones that would stay.
pub const BLK_EDIT_MOVES_ANCHORS: u32 = 1;
/// Changes the bytes from `start` to `end` for a text, which is not the one that `blk_text_chunk`
/// gives of this same document: that is BLK_INVALID.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_edit {
    pub start: u64,
    pub end: u64,
    /// Copied. It may be NULL if it has no bytes.
    pub text: *const u8,
    pub text_bytes: u64,
    pub flags: u32,
    /// Zero.
    pub reserved: u32,
}
plain!(blk_edit);
/// It is undone together with the command before it.
pub const BLK_COMMAND_CONTINUES: u32 = 1;
/// It may forget the oldest undo to have room, as a key has to. But not the start of the step that
/// it goes on with, while the document can grow: then it is BLK_LIMIT_REACHED, with `missing_bytes`.
pub const BLK_COMMAND_FORGETS: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_command {
    /// sizeof(blk_command)
    pub size: u32,
    pub flags: u32,
    /// From the first place to the last one, and without two over the same text. All the places are
    /// the ones of the text before the command.
    pub edits: *const blk_edit,
    pub count: u32,
    /// Of the app. Undo gives it back, to undo the same command in other documents.
    pub tag: u32,
}
sized!(blk_command);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_answer {
    /// sizeof(blk_answer)
    pub size: u32,
    /// How many of the oldest edits cannot be undone any more. With undo and redo, also the ones
    /// that cannot be redone: undo gives the text back also if it has no room to keep them.
    pub undo_forgotten: u32,
    /// How much to reserve so that it fits. With BLK_LIMIT_REACHED, zero if that does not help: the
    /// command, or its step of undo, has more edits than `undo_steps_max`. With
    /// BLK_SNAPSHOT_HOLDS_MEMORY, it is the other way to go on without waiting. Nothing was
    /// forgotten for a command that is refused for good.
    pub missing_bytes: u64,
    /// With undo and redo: the one of that command.
    pub tag: u32,
    /// Above 75%. It is better to reserve now than in the middle of a key.
    pub is_almost_full: u32,
}
sized!(blk_answer);
extern "C" {
    /// All of it is done, or nothing is. `answer` may be NULL.
    ///
    /// In any text that goes in, a `\r` alone is a line break, as `\n` and `\r\n` are. But in a document
    /// of BLK_NEWLINE_CRLF, the last `\r` of a text that goes in where a line ends is half of the break
    /// that is there, and it is not written. It is so for what a person types or pastes too, and at the
    /// end of the document, as in Monaco, but not for a snippet. With BLK_HOW_KEYBOARD each letter goes
    /// in alone, so it is so for each `\r` there. A terminal sends `\r` for Enter and for each break of
    /// a paste: its app gives a `\n` for each one.
    pub fn blk_document_edit(document: *mut blk_document, command: *const blk_command, answer: *mut blk_answer) -> blk_result;
}
extern "C" {
    /// Changes how lines end when saving. Of the flags, only BLK_COMMAND_CONTINUES, and with it, it may
    /// be BLK_LIMIT_REACHED as an edit.
    pub fn blk_document_newline_set(document: *mut blk_document, newline: u32, flags: u32, answer: *mut blk_answer) -> blk_result;
}
extern "C" {
    /// BLK_NOTHING_TO_DO if there is none. `answer` may be NULL.
    pub fn blk_document_undo(document: *mut blk_document, answer: *mut blk_answer) -> blk_result;
}
extern "C" {
    pub fn blk_document_redo(document: *mut blk_document, answer: *mut blk_answer) -> blk_result;
}
extern "C" {
    /// The `tag` of what undo would take out now, or of what redo would put back. An edit of several
    /// documents has the same one in all of them: while each one says it, all can be undone, each one
    /// with its own undo or with the one of its editor. If one says another, it was edited later, and
    /// only the other ones can. BLK_NOTHING_TO_DO if there is nothing.
    pub fn blk_document_undo_tag(document: *const blk_document, is_redo: u32, tag: *mut u32) -> blk_result;
}
/// A place, counted in every way.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_place {
    pub byte: u64,
    pub line: u64,
    /// Of Unicode.
    pub point: u64,
    /// Of UTF-16.
    pub unit: u64,
}
plain!(blk_place);
/// What the last command did, of the document or of an editor, which may make several edits. The
/// places of each change are the ones of its own moment, so they can be applied one after the other.
/// The text that one adds may go away in a later one: what is left of it is in the text at the end.
/// If there are more than `edits_max`, some are told as one that covers them. A command that changed
/// nothing leaves the ones from before: the `version` of the document says it.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_change {
    pub start: blk_place,
    pub end_old: blk_place,
    pub end_new: blk_place,
}
plain!(blk_change);
extern "C" {
    /// Copies the changes of the last command, undo or redo, and answers how many there are. With
    /// `changes` NULL it only counts.
    pub fn blk_document_changes(document: *const blk_document, changes: *mut blk_change, changes_max: u32) -> u32;
}
extern "C" {
    /// The same from the one number `first` on, to read them some at a time. It also answers how many
    /// there are in all.
    pub fn blk_document_changes_from(document: *const blk_document, first: u32, changes: *mut blk_change, changes_max: u32) -> u32;
}
extern "C" {
    /// The `version` that the document had before the first of those changes. One command of an editor
    /// may add several to it, as typing some letters at once. Who follows the text and saw that version
    /// missed nothing. If not, there was another command.
    pub fn blk_document_changes_since(document: *const blk_document) -> u64;
}
/// A place that follows the text in every edit, undo and redo.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_anchor {
    pub index: u32,
    pub age: u32,
}
plain!(blk_anchor);
/// Where an anchor stays when something is inserted just there.
pub const BLK_SIDE_BEFORE: u32 = 0;
pub const BLK_SIDE_AFTER: u32 = 1;
extern "C" {
    pub fn blk_anchor_add(document: *mut blk_document, byte: u64, side: u32, anchor: *mut blk_anchor) -> blk_result;
}
extern "C" {
    /// BLK_INVALID if it was already removed.
    pub fn blk_anchor_remove(document: *mut blk_document, anchor: blk_anchor) -> blk_result;
}
extern "C" {
    pub fn blk_anchor_place(document: *const blk_document, anchor: blk_anchor, byte: *mut u64) -> blk_result;
}
/// A text that does not change.
#[repr(C)]
pub struct blk_text {
    _inside: [u8; 0],
    _alone: Alone,
}
extern "C" {
    /// The text as it is now. Valid until the next call that may change the document, also if nothing
    /// changes: an edit that is refused, `blk_document_edit_room` and `blk_document_reserve` may move
    /// its letters to recover memory. Ask for it again after them. What has to live longer is a
    /// snapshot.
    pub fn blk_document_text(document: *mut blk_document) -> *const blk_text;
}
extern "C" {
    /// Keeps the text as it is now. It costs the same for any size. BLK_LIMIT_REACHED if there are
    /// already 16. `*snapshot` lives until it is released.
    pub fn blk_snapshot_take(document: *mut blk_document, snapshot: *mut *mut blk_snapshot) -> blk_result;
}
extern "C" {
    /// From any thread. It never waits.
    pub fn blk_snapshot_release(snapshot: *mut blk_snapshot);
}
extern "C" {
    /// From any thread. Valid until the snapshot is released.
    pub fn blk_snapshot_text(snapshot: *const blk_snapshot) -> *const blk_text;
}
extern "C" {
    /// The place after the last letter, so also how long the text is. It has one line more than this
    /// one.
    pub fn blk_text_end(text: *const blk_text) -> blk_place;
}
extern "C" {
    /// Some letters in a row from a byte on, without copying. Valid as long as the text. At the end
    /// there are zero bytes.
    pub fn blk_text_chunk(text: *const blk_text, byte: u64, letters: *mut *const u8, letters_bytes: *mut u64) -> blk_result;
}
extern "C" {
    /// Copies from a byte as much as fits, and says how much. It may cut the last letter.
    pub fn blk_text_read(text: *const blk_text, byte: u64, buffer: *mut u8, buffer_bytes: u64, copied_bytes: *mut u64) -> blk_result;
}
extern "C" {
    /// Everything about a byte. BLK_INVALID if it is not between two letters.
    pub fn blk_text_place(text: *const blk_text, byte: u64, place: *mut blk_place) -> blk_result;
}
extern "C" {
    /// Where a line starts, and where it ends without its line break. BLK_INVALID if there is none.
    pub fn blk_text_line(text: *const blk_text, line: u64, start_byte: *mut u64, end_byte: *mut u64) -> blk_result;
}
extern "C" {
    /// Whether it has separators of lines or paragraphs of Unicode, U+2028 or U+2029, which Monaco calls
    /// unusual line terminators: 1 or 0. It reads the text up to the first one, so an app asks once when
    /// it opens a file, and then of what it inserts. BLK_DO_UNUSUAL_BREAKS removes them.
    pub fn blk_text_has_unusual_breaks(text: *const blk_text) -> u32;
}
extern "C" {
    /// The indentation that the text already has: the size of a tab, and 1 to insert spaces or 0 for
    /// tabs. The app gives the usual ones, and what the text says nothing about stays as it was. An app
    /// asks once when it opens a file, before it makes the editor, as `detectIndentation` of Monaco,
    /// which also takes the size for `indent_size`. It looks at the first 10,000 lines.
    pub fn blk_text_guess_indentation(text: *const blk_text, tab_size: *mut u32, inserts_spaces: *mut u32);
}
/// The units of a column. Monaco uses UTF-16, and a server of the LSP says which one it wants.
pub const BLK_ENCODING_UTF8: u32 = 0;
pub const BLK_ENCODING_UTF16: u32 = 1;
pub const BLK_ENCODING_UTF32: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_position {
    pub line: u64,
    pub column: u64,
}
plain!(blk_position);
extern "C" {
    /// A position always gives a place: the end of the line if the column is too long, the end of the
    /// text if there is no such line, and the start of a letter if it is inside of one.
    pub fn blk_text_position_find(text: *const blk_text, position: blk_position, encoding: u32, byte: *mut u64) -> blk_result;
}
extern "C" {
    pub fn blk_text_position_of(text: *const blk_text, byte: u64, encoding: u32, position: *mut blk_position) -> blk_result;
}
extern "C" {
    /// Both places of a range, in any order. The letters that it cuts are inside.
    pub fn blk_text_range_find(text: *const blk_text, first: blk_position, last: blk_position, encoding: u32, start_byte: *mut u64, end_byte: *mut u64) -> blk_result;
}
extern "C" {
    /// The next place, or the one before, where a cursor can be. At the ends of the text it stays.
    pub fn blk_text_grapheme_after(text: *const blk_text, byte: u64, after: *mut u64) -> blk_result;
}
extern "C" {
    pub fn blk_text_grapheme_before(text: *const blk_text, byte: u64, before: *mut u64) -> blk_result;
}
/// With a byte order mark.
pub const BLK_SAVE_MARK: u32 = 1;
/// How far a text is written. The app fills the first three, and the rest with zeros.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_save {
    /// sizeof(blk_save)
    pub size: u32,
    /// BLK_NEWLINE_...
    pub newline: u32,
    /// BLK_SAVE_...
    pub flags: u32,
    pub stage: u32,
    pub byte: u64,
}
sized!(blk_save);
extern "C" {
    /// Writes the next part of a file, and says how many bytes. Zero at the end, so there is room for
    /// one at least. With BLK_SAVE_MARK the first part needs room for four, or it is BLK_INVALID.
    pub fn blk_text_save(text: *const blk_text, save: *mut blk_save, buffer: *mut u8, buffer_bytes: u64, written_bytes: *mut u64) -> blk_result;
}
/// The letters of another case are the same, as Unicode says for one letter by one letter.
pub const BLK_SEARCH_IGNORES_CASE: u32 = 1;
/// A word also ends where the range does.
pub const BLK_SEARCH_APART: u32 = 2;
/// Everything here belongs to the app, and has to last as long as the search.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_search_options {
    /// sizeof(blk_search_options)
    pub size: u32,
    pub flags: u32,
    /// With `\n` in each line break.
    pub pattern: *const u8,
    pub pattern_bytes: u64,
    /// Only whole words: the letters that end one, besides spaces and line breaks. NULL for any.
    pub separators: *const u8,
    pub separators_bytes: u64,
    pub start: u64,
    pub end: u64,
}
sized!(blk_search_options);
/// The app gives its memory, and does not look inside.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_search {
    pub inside: [u64; 32],
}
plain!(blk_search);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_match {
    pub start: u64,
    pub end: u64,
}
plain!(blk_match);
extern "C" {
    /// The search is valid as long as the text. BLK_LIMIT_REACHED if the pattern or the separators have
    /// 4 GiB or more.
    pub fn blk_search_open(text: *const blk_text, options: *const blk_search_options, search: *mut blk_search) -> blk_result;
}
/// There are no more.
pub const BLK_SEARCH_END: u32 = 0;
/// The next call looks for the one after it.
pub const BLK_SEARCH_FOUND: u32 = 1;
/// It did its work, and there is text left.
pub const BLK_SEARCH_MORE: u32 = 2;
extern "C" {
    /// Looks at `work_bytes` more or less, and answers one of those three.
    pub fn blk_search_next(search: *mut blk_search, work_bytes: u32, r#match: *mut blk_match) -> u32;
}
/// How the code of a language is coloured, as data. `blinky_grammars.h` has the ones of Monaco. What
/// is inside is not for the app.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_grammar {
    /// sizeof(blk_grammar)
    pub size: u32,
    pub numbers_count: u32,
    pub numbers: *const u32,
    pub text: *const u8,
    pub text_bytes: u64,
}
sized!(blk_grammar);
/// What is known about some languages: their colours, their words and their files. It never
/// changes, so every document and every thread can use the same one. A language is its place in the
/// list of grammars.
#[repr(C)]
pub struct blk_languages {
    _inside: [u8; 0],
    _alone: Alone,
}
extern "C" {
    /// **Allocates** twice, and gives one back before it ends. The grammars are not used after it.
    /// BLK_INVALID if the data of one is not good, and BLK_UNSUPPORTED if it was made for another
    /// version. `*languages` lives until it is destroyed.
    pub fn blk_languages_create(allocator: *const blk_allocator, grammars: *const *const blk_grammar, grammars_count: u32, languages: *mut *mut blk_languages) -> blk_result;
}
extern "C" {
    /// Everything that was made with them goes first, and the editors that have one of them. If not, the
    /// program stops here, and so it does with anything below that says who leaves it or goes first.
    pub fn blk_languages_destroy(languages: *mut blk_languages);
}
extern "C" {
    /// By its id, as `cpp`, one of its other names, as `C++`, or its type, as `text/css`.
    /// BLK_NOTHING_TO_DO if there is none.
    pub fn blk_language_find(languages: *const blk_languages, name: *const u8, name_bytes: u64, language: *mut u32) -> blk_result;
}
extern "C" {
    /// Its id. Valid as long as the languages.
    pub fn blk_language_name(languages: *const blk_languages, language: u32, name: *mut *const u8, name_bytes: *mut u64) -> blk_result;
}
/// Colours code, line by line. Each line starts with the state at the end of the one before it. A
/// state and a type are numbers of this object, and the same number always means the same: when a
/// line ends as it did before, the lines after it keep their colours.
#[repr(C)]
pub struct blk_lexer {
    _inside: [u8; 0],
    _alone: Alone,
}
extern "C" {
    /// **Allocates**, once, 1.6 MiB. `*lexer` lives until it is destroyed.
    pub fn blk_lexer_create(allocator: *const blk_allocator, languages: *const blk_languages, lexer: *mut *mut blk_lexer) -> blk_result;
}
extern "C" {
    pub fn blk_lexer_destroy(lexer: *mut blk_lexer);
}
extern "C" {
    /// Forgets every state and every type that it gave.
    pub fn blk_lexer_clear(lexer: *mut blk_lexer);
}
extern "C" {
    /// The state before the first line of a text. BLK_LIMIT_REACHED if there is no room for more states:
    /// `blk_lexer_clear` makes it.
    pub fn blk_lexer_start(lexer: *mut blk_lexer, language: u32, state: *mut u32) -> blk_result;
}
/// It is not one of the languages: the rest of the number is its name, as a type.
///
/// Alone, it is a text without a language, for everything that takes `languages` and `language`.
/// NULL as `languages` says the same, and then the number is not looked at. Any other number is one
/// of them, or it is BLK_INVALID.
pub const BLK_LANGUAGE_UNKNOWN: u32 = 0x80000000;
/// From here to the next one, or to the end of the line.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_token {
    /// A byte of the line.
    pub start: u32,
    pub r#type: u32,
    /// The one that coloured it, as CSS inside of HTML.
    pub language: u32,
}
plain!(blk_token);
pub const BLK_COLOURS_GOOD: u32 = 0;
/// Without these, the line has one token without a colour, and the next line starts as this one.
/// 20,000 letters, as in Monaco.
pub const BLK_COLOURS_TOO_LONG: u32 = 1;
/// The grammar has a mistake there.
pub const BLK_COLOURS_WRONG: u32 = 2;
/// It asked for too much work.
pub const BLK_COLOURS_SLOW: u32 = 3;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_line_colours {
    /// sizeof(blk_line_colours)
    pub size: u32,
    /// The one before the line. It comes back as the one after it.
    pub state: u32,
    pub text_bytes: u64,
    /// The line, without its line break.
    pub text: *const u8,
    /// The room for them. An empty line may have none.
    pub tokens: *mut blk_token,
    pub tokens_max: u32,
    pub tokens_count: u32,
    /// BLK_COLOURS_...
    pub outcome: u32,
    /// There were more tokens than room. The state is good.
    pub is_cut: u32,
}
sized!(blk_line_colours);
extern "C" {
    /// BLK_LIMIT_REACHED if there is no room for more states, and `state` stays as it was. If the lexer
    /// coloured other texts before, `blk_lexer_clear` makes room, and the text is coloured again from
    /// its start. But a text may need more than the 4,096 that there are: in JSON each way to be inside
    /// of lists and objects is one. Then it stops at the same line again. The app leaves that line
    /// without colours and gives the next one with the same `state`, as `blk_document_colours` does.
    pub fn blk_lexer_line(lexer: *mut blk_lexer, colours: *mut blk_line_colours) -> blk_result;
}
extern "C" {
    /// The name of a type, as `string.escape.cpp`. A theme looks for its longest start. Valid until the
    /// next call with this object.
    pub fn blk_lexer_type(lexer: *const blk_lexer, r#type: u32, name: *mut *const u8, name_bytes: *mut u64) -> blk_result;
}
extern "C" {
    /// The language of a file, by its name, and then by its first line. BLK_NOTHING_TO_DO if nobody
    /// knows. Each text may be NULL if it has no bytes. A name is known whole or by its end, so for a
    /// file as `Dockerfile.dev` an app asks `blk_language_find` for the language that it wants.
    pub fn blk_lexer_language_of_file(lexer: *mut blk_lexer, path: *const u8, path_bytes: u64, first_line: *const u8, first_line_bytes: u64, language: *mut u32) -> blk_result;
}
/// Called once, when the library finds that it is wrong or that it is used wrong, before the program
/// stops. The text lives until it returns.
pub type blk_failure_handler = Option<unsafe extern "C" fn(context: *mut c_void, condition: *const c_char, file: *const c_char, line: u32)>;
extern "C" {
    /// For the whole process. Call it before anything else. NULL removes it.
    pub fn blk_failure_handler_set(handler: blk_failure_handler, context: *mut c_void);
}
extern "C" {
    /// BLK_VERSION of the library that is running, which may be newer than this header. Any thread may
    /// ask for it.
    pub fn blk_version() -> u32;
}
extern "C" {
    /// "BLK_INVALID" for BLK_INVALID, to write it in a log, or "unknown". It is never NULL, and it lives
    /// as long as the library. Any thread may ask for it.
    pub fn blk_result_name(result: blk_result) -> *const c_char;
}
extern "C" {
    /// The size of each struct and the place of each field, as JSON, for languages that cannot read this
    /// file. The ones that load a library while they run use the target `blinky_shared` of CMake.
    /// Copies as much as fits, and answers how many bytes it has. `buffer` may be NULL.
    pub fn blk_layout_json(buffer: *mut c_char, buffer_bytes: u64) -> u64;
}
/// For the `flags` of `blk_document_options`: undo and redo do nothing, here and in its editors, as
/// if there were none. The app has an undo of its own, because the places of this one say nothing to
/// it: the document of `blinky_large.h` is only a part of a file, and not always the same one.
pub const BLK_DOCUMENT_REFUSES_UNDO: u32 = 2;
extern "C" {
    /// Whether a command would fit now, for who can still wait: the text does not change. After BLK_OK
    /// the same command is done, and so are `more_edits` after it that add `more_bytes` in all: 65,535
    /// at most, and less than 1 GiB. If not, `answer` is as the one of the command. With
    /// BLK_COMMAND_FORGETS the oldest undo may go away already. `answer` may be NULL.
    ///
    /// One that changes nothing asks only for the others, and opens no step of undo. So the first of
    /// them has to come with the `flags` of the command: with a BLK_COMMAND_CONTINUES that the command
    /// did not have it goes on in the step of before, which was not counted, and it may not fit.
    pub fn blk_document_edit_room(document: *mut blk_document, command: *const blk_command, more_edits: u32, more_bytes: u64, answer: *mut blk_answer) -> blk_result;
}
extern "C" {
    /// The same for undo, or for redo with `is_redo`. Undo without room is done too, but then nothing
    /// can be redone, so here it is BLK_LIMIT_REACHED. BLK_NOTHING_TO_DO if there is none.
    pub fn blk_document_undo_room(document: *mut blk_document, is_redo: u32, answer: *mut blk_answer) -> blk_result;
}
extern "C" {
    /// The tags of all the steps of undo, or of redo with `is_redo`, one after another, for who goes to
    /// a moment: `blinky_vim` keeps when each step was done. With `place` at zero it is the tag of
    /// `blk_document_undo_tag`, and each call leaves in `place` where the step after it is, further from
    /// now. BLK_NOTHING_TO_DO after the last one. A place is good until the document changes, and
    /// BLK_INVALID is for one that no call gave.
    pub fn blk_document_undo_step(document: *const blk_document, is_redo: u32, place: *mut u32, tag: *mut u32) -> blk_result;
}
/// A command that is not of the person of this document: undo does not know it, and what can be done
/// again stays. BLK_INVALID without an author.
///
/// What others did may change nothing in this text, as deleting what this person deleted too. Then a
/// command without edits says it: `content` and `version` stay, but undo and redo do not give back a
/// `content` of before, as its text would not be the same.
///
/// What others write at an end of a selection of an editor is not selected, and a cursor stays
/// before it. What a command without this writes there is selected.
/// Alone in `blk_document_newline_set`, others changed how the lines end.
pub const BLK_COMMAND_OF_OTHERS: u32 = 4;
/// What `undo` of an author is asked for.
pub const BLK_AUTHOR_REDO: u32 = 1;
/// Of the calls of this step.
pub const BLK_AUTHOR_IS_LAST: u32 = 2;
/// Only whether it fits: nothing changes.
pub const BLK_AUTHOR_ONLY_ROOM: u32 = 4;
/// Who keeps what the person of this document does, to undo it when others write in the same text.
/// The document still says what a step of undo is. It keeps two counts for each one: the author
/// counts one for each byte that this person takes out or writes, in the order that it is done.
///
/// These functions may read the document. Only `undo` writes in it.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_author {
    /// sizeof(blk_author)
    pub size: u32,
    /// Zero.
    pub reserved: u32,
    pub context: *mut c_void,
    /// Before a command, with nothing changed yet: whether the author has room for it, and for
    /// `more_edits` after it, that write and delete so many bytes in all. The texts are as the app
    /// gave them, so a document may write a little less. Any answer but BLK_OK refuses the command:
    /// BLK_BUSY, BLK_INVALID and BLK_SNAPSHOT_HOLDS_MEMORY are what the app gets, and any other one
    /// is BLK_LIMIT_REACHED for it.
    /// After `blk_document_edit_room` nobody knows what the next edits delete, and it is zero.
    pub fits: Option<unsafe extern "C" fn(context: *mut c_void, edits: *const blk_edit, count: u32, more_edits: u32, more_written: u64, more_deleted: u64) -> blk_result>,
    /// Before each change of a command, from the last one of the text to the first, while the old
    /// text can be read. It cannot refuse. It answers what the count was before the change. With
    /// `starts`, undo may be asked later to come back to here.
    pub change: Option<unsafe extern "C" fn(context: *mut c_void, start: u64, end: u64, written_bytes: u64, starts: u32) -> u32>,
    /// Undoes what goes from one count to another, or does it again, with commands that have
    /// BLK_COMMAND_OF_OTHERS. A step may need several calls. Everything is done in the last one, or
    /// nothing, if it does not answer BLK_OK. The app gets the same answers as from `fits`, and also
    /// BLK_NOTHING_TO_DO as it is. `missing_bytes` goes to the answer of the document.
    pub undo: Option<unsafe extern "C" fn(context: *mut c_void, first: u32, end: u32, flags: u32, missing_bytes: *mut u64) -> blk_result>,
}
sized!(blk_author);
extern "C" {
    /// Sets who it is, or takes it away with NULL. What there was to undo is forgotten. The document
    /// cannot be destroyed until it is taken away. BLK_BUSY in the middle of a sequence of an editor.
    pub fn blk_document_author_set(document: *mut blk_document, author: *const blk_author) -> blk_result;
}
extern "C" {
    /// Something that is not of this header keeps the document, as `blinky_lsp.h`, and it left it.
    /// Between both, destroying the document is BLK_BUSY. Each start has its end.
    pub fn blk_document_use_start(document: *mut blk_document);
}
extern "C" {
    pub fn blk_document_use_end(document: *mut blk_document);
}
/// Cursors over a document, and the commands of Monaco that move them and edit. Only with
/// `BLK_UNSTABLE`: this part may change in any version until it is stable.
#[repr(C)]
pub struct blk_editor {
    _inside: [u8; 0],
    _alone: Alone,
}
/// What a cursor selects: from the place where the selection started to the one of the cursor.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_selection {
    pub anchor: u64,
    pub cursor: u64,
}
plain!(blk_selection);
/// Compares two lines to sort them, as a collator does: below zero if `a` goes first.
pub type blk_line_compare = Option<unsafe extern "C" fn(context: *mut c_void, a: *const u8, a_bytes: u64, b: *const u8, b_bytes: u64) -> i32>;
/// What differs from Monaco. Zero is what Monaco does.
/// `insertSpaces` off: indentation is tabs.
pub const BLK_SETTING_TABS: u32 = 1;
/// `stickyTabStops`.
pub const BLK_SETTING_STICKY_TAB_STOPS: u32 = 2;
/// `multiCursorMergeOverlapping` off.
pub const BLK_SETTING_KEEPS_OVERLAPS: u32 = 4;
/// `useTabStops` off.
pub const BLK_SETTING_IGNORES_TAB_STOPS: u32 = 8;
/// The input mode `overtype`.
pub const BLK_SETTING_OVERTYPE: u32 = 16;
/// `trimAutoWhitespace` off.
pub const BLK_SETTING_KEEPS_AUTO_SPACES: u32 = 32;
/// `overtypeOnPaste` off.
pub const BLK_SETTING_PASTE_INSERTS: u32 = 64;
/// `emptySelectionClipboard` off.
pub const BLK_SETTING_EMPTY_CUTS_NOTHING: u32 = 128;
/// `comments.insertSpace` off.
pub const BLK_SETTING_COMMENT_NO_SPACE: u32 = 256;
/// `comments.ignoreEmptyLines` off.
pub const BLK_SETTING_COMMENT_BLANKS: u32 = 512;
/// `readOnly`: commands that edit do nothing.
pub const BLK_SETTING_READ_ONLY: u32 = 1024;
/// `autoIndentOnPaste`: a paste with BLK_HOW_KEYBOARD is a sequence, the paste and then the
/// indentation of what it wrote, as two groups of undo.
pub const BLK_SETTING_PASTE_INDENTS: u32 = 2048;
/// `autoIndentOnPasteWithinString` off.
pub const BLK_SETTING_PASTE_STRINGS_KEPT: u32 = 4096;
/// `trimWhitespaceOnDelete`.
pub const BLK_SETTING_TRIMS_ON_DELETE: u32 = 8192;
/// `autoIndent`.
pub const BLK_INDENT_FULL: u32 = 0;
pub const BLK_INDENT_ADVANCED: u32 = 1;
pub const BLK_INDENT_BRACKETS: u32 = 2;
pub const BLK_INDENT_KEEP: u32 = 3;
pub const BLK_INDENT_NONE: u32 = 4;
/// `autoClosingBrackets`, `autoClosingQuotes` and `autoClosingComments`.
pub const BLK_CLOSE_BY_LANGUAGE: u32 = 0;
pub const BLK_CLOSE_ALWAYS: u32 = 1;
pub const BLK_CLOSE_BEFORE_WHITESPACE: u32 = 2;
pub const BLK_CLOSE_NEVER: u32 = 3;
/// `autoClosingOvertype` and `autoClosingDelete`.
pub const BLK_CLOSED_AUTO: u32 = 0;
pub const BLK_CLOSED_ALWAYS: u32 = 1;
pub const BLK_CLOSED_NEVER: u32 = 2;
/// `autoSurround`.
pub const BLK_SURROUND_BY_LANGUAGE: u32 = 0;
pub const BLK_SURROUND_QUOTES: u32 = 1;
pub const BLK_SURROUND_BRACKETS: u32 = 2;
pub const BLK_SURROUND_NEVER: u32 = 3;
/// `multiCursorPaste`.
pub const BLK_PASTE_SPREAD: u32 = 0;
pub const BLK_PASTE_FULL: u32 = 1;
/// `selectedTextMatchMode`: how the occurrences of a selection compare letters.
/// `findOptions`: as find does.
pub const BLK_MATCH_FIND: u32 = 0;
/// `caseSensitive`.
pub const BLK_MATCH_CASE: u32 = 1;
/// `caseInsensitive`.
pub const BLK_MATCH_ANY_CASE: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_editor_settings {
    /// sizeof(blk_editor_settings)
    pub size: u32,
    /// BLK_SETTING_...
    pub flags: u32,
    /// Zero is 4.
    pub tab_size: u32,
    /// Zero is the size of a tab.
    pub indent_size: u32,
    /// `multiCursorLimit`. Zero is 10,000.
    pub cursors_limit: u32,
    /// Lines that a page moves. Zero is the one of its view, or one.
    pub page_size: u32,
    /// BLK_INDENT_...
    pub auto_indent: u32,
    /// BLK_CLOSE_...
    pub close_brackets: u32,
    pub close_quotes: u32,
    pub close_comments: u32,
    /// BLK_CLOSED_...
    pub overtype_closed: u32,
    pub delete_closed: u32,
    /// BLK_SURROUND_...
    pub surround: u32,
    /// BLK_PASTE_...
    pub multi_paste: u32,
    /// BLK_MATCH_...: `selectedTextMatchMode`.
    pub match_mode: u32,
    /// Zero.
    pub reserved: u32,
    /// `wordSeparators`, of the app while the editor lives or until others are set. NULL for the
    /// ones of Monaco.
    pub word_separators_bytes: u64,
    pub word_separators: *const u8,
    /// For sorting lines, as `Intl.Collator`. NULL compares code points.
    pub compare: blk_line_compare,
    pub compare_context: *mut c_void,
}
sized!(blk_editor_settings);
/// Each limit is reserved when the editor is made. Zero is the usual one, and BLK_INVALID if one is
/// above 1,073,741,822.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_editor_options {
    /// sizeof(blk_editor_options)
    pub size: u32,
    /// 10,000.
    pub cursors_max: u32,
    pub allocator: blk_allocator,
    /// `anchors_max` says the room that it needs.
    pub document: *mut blk_document,
    /// Of one command: 16,384.
    pub edits_max: u32,
    /// That one command writes, besides the text of the app: 1 MiB.
    pub text_bytes_max: u32,
    /// 1,000.
    pub undo_groups_max: u32,
    /// Kept before and after the groups of undo: 16,384.
    pub undo_selections_max: u32,
    /// Of a line that the rules of the language read: 64 KiB.
    pub line_bytes_max: u32,
    /// Pairs that it closed and remembers: `cursors_max`, or 1,024.
    pub closed_max: u32,
    /// The lines of the cursors when a composition starts: 64 KiB.
    pub compose_bytes_max: u32,
    /// That sorting lines looks at: 100,000.
    pub sort_lines_max: u32,
    /// Of `cursorUndo` and of `cursorRedo`: 16,384.
    pub cursor_undo_selections_max: u32,
    /// Of the text that find or the occurrences search: 16 KiB.
    pub find_bytes_max: u32,
    /// Of a snippet, with all of its cursors and the ones inside of it: 65,536 texts, places and
    /// variables, two at least, and 1 MiB of their text. Each place needs two anchors of the
    /// document.
    pub snippet_markers_max: u32,
    pub snippet_bytes_max: u32,
    /// Of `blk_snippet`: 1,024.
    pub snippet_edits_max: u32,
    /// Of `blk_editor_link`: 1,024.
    pub linked_ranges_max: u32,
    /// Only read while it is made. NULL is the usual ones.
    pub settings: *const blk_editor_settings,
}
sized!(blk_editor_options);
extern "C" {
    /// **Allocates**, once. The editor has one cursor at the start of the text. `*editor` lives until it
    /// is destroyed, and its document longer.
    pub fn blk_editor_create(options: *const blk_editor_options, editor: *mut *mut blk_editor) -> blk_result;
}
extern "C" {
    /// Its anchors leave its document, and its memory goes back.
    pub fn blk_editor_destroy(editor: *mut blk_editor);
}
extern "C" {
    /// The document that it was made with.
    pub fn blk_editor_document(editor: *const blk_editor) -> *mut blk_document;
}
extern "C" {
    /// Something that is not of this header keeps the editor, as a window of `blinky_vim.h`, and it left
    /// it. Destroying the editor between both stops the program there, and not later, when somebody
    /// reads memory that went back. Each start has its end.
    pub fn blk_editor_use_start(editor: *mut blk_editor);
}
extern "C" {
    pub fn blk_editor_use_end(editor: *mut blk_editor);
}
extern "C" {
    pub fn blk_editor_settings_set(editor: *mut blk_editor, settings: *const blk_editor_settings) -> blk_result;
}
extern "C" {
    /// The ones that it has now, as they were given: what was zero is zero. To change one of them, the
    /// app gets them, changes it and gives them back. The app fills `size` first.
    pub fn blk_editor_settings_get(editor: *const blk_editor, settings: *mut blk_editor_settings) -> blk_result;
}
extern "C" {
    /// The language of its text, for words, indentation, pairs and comments. `languages` may be NULL
    /// for none, whatever `language` is, and else lives longer than the editor.
    pub fn blk_editor_language_set(editor: *mut blk_editor, languages: *const blk_languages, language: u32) -> blk_result;
}
extern "C" {
    /// Whether the editor has the keyboard. Undo gives back the selections that it saved only then: what
    /// the editor takes back by itself, as a sequence that is cancelled, gives them always. Without it,
    /// a find that is revealed has what the occurrences search.
    pub fn blk_editor_focus_set(editor: *mut blk_editor, has_focus: u32);
}
/// The state of find, as `FindReplaceState` of Monaco: the find widget of the app changes it, and
/// the occurrences of a selection (BLK_DO_ADD_NEXT_MATCH and the ones beside it) read it, and
/// change its text and how its options look while they last.
pub const BLK_FIND_TEXT: u32 = 1;
pub const BLK_FIND_REVEALED: u32 = 2;
pub const BLK_FIND_REGEX: u32 = 4;
pub const BLK_FIND_WHOLE_WORD: u32 = 8;
pub const BLK_FIND_MATCHING_CASE: u32 = 16;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_find {
    /// sizeof(blk_find)
    pub size: u32,
    /// BLK_FIND_...: what a change gives. Reading gives them all.
    pub fields: u32,
    pub text_bytes: u64,
    pub text: *const u8,
    pub is_revealed: u32,
    pub is_regex: u32,
    pub is_whole_word: u32,
    pub is_matching_case: u32,
}
sized!(blk_find);
extern "C" {
    /// Changes the fields that `find` gives; the options look as they are again. BLK_LIMIT_REACHED if
    /// the text is longer than `find_bytes_max`, and nothing changes.
    pub fn blk_editor_find_set(editor: *mut blk_editor, find: *const blk_find) -> blk_result;
}
extern "C" {
    /// What find has, with its options as they look. The text is valid until the editor changes.
    pub fn blk_editor_find_get(editor: *mut blk_editor, find: *mut blk_find) -> blk_result;
}
extern "C" {
    /// Copies as many selections as fit, the main one first, and answers how many there are.
    pub fn blk_editor_selections(editor: *mut blk_editor, selections: *mut blk_selection, selections_max: u32) -> u32;
}
/// A part of the text.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_range {
    pub start: u64,
    pub end: u64,
}
plain!(blk_range);
/// Lines from `start` up to the one before `end`. It is not a `blk_range`, so that nobody gives
/// lines where bytes go.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_line_range {
    pub start: u32,
    pub end: u32,
}
plain!(blk_line_range);
/// How many bytes the first word of a text has, wherever it is, or zero if there is none. The text
/// is valid until it returns.
pub type blk_first_word = Option<unsafe extern "C" fn(context: *mut c_void, text: *const u8, text_bytes: u64) -> u64>;
extern "C" {
    /// Linked editing: ranges with the same text, as the two names of an HTML tag, that change together.
    /// The app asks its language server for them, and gives them here instead of the ones before; none
    /// ends it, as Escape does. What this editor writes in the range of the cursor goes to the others,
    /// in the same step of undo.
    ///
    /// `first_word` is for the pattern that the server may send, and lives with `context` as long as the
    /// ranges; NULL takes the words of the language. When the range of the cursor is not one word any
    /// more, or the cursor leaves it, or there is another cursor, or something does not fit, they end.
    /// So they do when another change leaves one of them with a text that is not the one of the others.
    /// The app asks again when the cursor moves and there are none, and after any change of the text
    /// that was not made in the range of the cursor.
    ///
    /// BLK_NOTHING_TO_DO if the only cursor is not in one of them, and BLK_LIMIT_REACHED if there are
    /// more than `linked_ranges_max` or the document has no room for their anchors: there are none then.
    /// BLK_BUSY, and nothing changes, while a sequence is open.
    pub fn blk_editor_link(editor: *mut blk_editor, ranges: *const blk_range, ranges_count: u32, first_word: blk_first_word, context: *mut c_void) -> blk_result;
}
extern "C" {
    /// Copies as many linked ranges as fit, the one of the cursor first, and answers how many there are.
    /// While a sequence is open the others may still have the text of before it.
    pub fn blk_editor_linked(editor: *mut blk_editor, ranges: *mut blk_range, ranges_max: u32) -> u32;
}
extern "C" {
    /// `getWordAtPosition`: the word at a place, or that ends there, as the language of the place says
    /// where words are. An app asks for it to rename or to look something up. BLK_NOTHING_TO_DO if there
    /// is none, and BLK_LIMIT_REACHED if the line is longer than `line_bytes_max`.
    pub fn blk_editor_word(editor: *mut blk_editor, place: u64, word: *mut blk_range) -> blk_result;
}
extern "C" {
    /// `doubleClickSelectsBlock`: what a double click selects just inside of a bracket or of a quote,
    /// which is everything up to the other one, and may be empty. The brackets are the ones of
    /// `blk_editor_brackets_set`. BLK_NOTHING_TO_DO anywhere else, and then BLK_DO_WORD_SELECT is for
    /// that click.
    pub fn blk_editor_block(editor: *mut blk_editor, place: u64, block: *mut blk_range) -> blk_result;
}
extern "C" {
    /// The indentation, in columns, that the rules of the language give to the line that starts if a
    /// line break goes in at `place`, with tabs of `tab_size` and levels of `indent_size`, up to 100.
    /// Zero is the one of the settings of the editor, but an indentation of zero with a tab size is one
    /// tab. Who writes the line itself may have other sizes than the editor. It is the one of Enter, for
    /// an app that writes the line break by itself, as the Vim module does, without what a rule writes
    /// after it, as the star of a comment. But where a tab is not as wide as a level, Enter takes each
    /// tab of the line for one level, as Monaco does: with tabs of 8 and levels of 4, after a tab and a
    /// bracket that opens, it writes 8 blanks, or two tabs. This is 12, one level more than what is
    /// seen. Between two brackets, where Enter writes two line breaks, it is the one of the bracket that
    /// closes. BLK_NOTHING_TO_DO if the language says nothing of that place: the line keeps the
    /// indentation of the one before. BLK_NEEDS_TOKENS as `blk_editor_do`, but not with
    /// BLK_HOW_WITHOUT_TOKENS in `flags`, which takes no other.
    pub fn blk_editor_new_line_indent(editor: *mut blk_editor, place: u64, tab_size: u32, indent_size: u32, flags: u32, columns: *mut u32) -> blk_result;
}
/// Between two brackets, or two tags, Enter writes two line breaks. These are the columns of the
/// line of the cursor, which is inside, and of the one of the bracket that closes.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_block_indent {
    pub inside: u32,
    pub after: u32,
}
plain!(blk_block_indent);
extern "C" {
    /// As `blk_editor_new_line_indent`. BLK_NOTHING_TO_DO where Enter writes one line break.
    pub fn blk_editor_new_block_indent(editor: *mut blk_editor, place: u64, tab_size: u32, indent_size: u32, flags: u32, indent: *mut blk_block_indent) -> blk_result;
}
/// A part of what the selections copy. An empty one copies its line, once for all the ones there,
/// with a line break after it that is not in the range, as the last line of a text has none. If
/// another one has some text of that line, the empty one copies nothing, and BLK_DO_CUT leaves the
/// rest there.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_copied {
    pub start: u64,
    pub end: u64,
    pub is_line: u32,
    pub reserved: u32,
}
plain!(blk_copied);
extern "C" {
    /// What goes to the clipboard, in the order of the text: copies as many parts as fit, and answers
    /// how many there are. The clipboard has the parts with a line break between each two of them. For a
    /// paste, `texts` is each part if there are more than one, and BLK_HOW_WHOLE_LINE_TEXT says that
    /// one empty selection was all there was. With BLK_SETTING_EMPTY_CUTS_NOTHING, empty ones copy
    /// nothing.
    pub fn blk_editor_copied(editor: *mut blk_editor, copied: *mut blk_copied, copied_max: u32) -> u32;
}
/// `limit_full` of `blk_editor_answer`: which limit refused a command with BLK_LIMIT_REACHED. Only
/// the first one that was found: with that one larger, there may be another.
/// It was refused by none, or it was done.
pub const BLK_FULL_NONE: u32 = 0;
/// The same for everybody, as the steps of a snippet.
pub const BLK_FULL_FIXED: u32 = 1;
/// `text_bytes_max` of the document: see `missing_bytes`.
pub const BLK_FULL_TEXT: u32 = 2;
/// `undo_steps_max` of the document.
pub const BLK_FULL_UNDO_STEPS: u32 = 3;
/// `anchors_max` of the document.
pub const BLK_FULL_ANCHORS: u32 = 4;
/// `edits_max` of the editor, as all of the next ones.
pub const BLK_FULL_EDITS: u32 = 5;
/// `text_bytes_max`.
pub const BLK_FULL_EDITS_TEXT: u32 = 6;
/// `line_bytes_max`.
pub const BLK_FULL_LINE: u32 = 7;
/// `sort_lines_max`.
pub const BLK_FULL_SORT_LINES: u32 = 8;
/// `find_bytes_max`.
pub const BLK_FULL_FIND: u32 = 9;
/// `snippet_markers_max`.
pub const BLK_FULL_SNIPPET_MARKERS: u32 = 10;
/// `snippet_bytes_max`.
pub const BLK_FULL_SNIPPET_BYTES: u32 = 11;
/// `snippet_edits_max`.
pub const BLK_FULL_SNIPPET_EDITS: u32 = 12;
/// `edits_max` of `blk_suggestions_options`.
pub const BLK_FULL_OTHER_EDITS: u32 = 13;
/// What `blk_document_author_set` gave has no room.
pub const BLK_FULL_AUTHOR: u32 = 14;
/// What a command did.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_editor_answer {
    /// sizeof(blk_editor_answer)
    pub size: u32,
    /// Over the limit of cursors.
    pub cursors_left_out: u32,
    /// With BLK_LIMIT_REACHED from the document, or BLK_SNAPSHOT_HOLDS_MEMORY: how much to reserve.
    /// Zero if it is another limit, which `limit_full` says, and then more memory does not help.
    pub missing_bytes: u64,
    /// Of the document, as `blk_answer`.
    pub undo_forgotten: u32,
    pub is_almost_full: u32,
    /// With BLK_NEEDS_TOKENS: the line whose tokens were not ready.
    pub line_needed: u32,
    /// 1 with BLK_NEEDS_TOKENS: the command is a sequence that stays open. Its first part changed
    /// the text, and only BLK_DO_SEQUENCE_CONTINUE or BLK_DO_SEQUENCE_CANCEL end it.
    pub is_open: u32,
    /// 1 when the find widget should show its options a moment (`highlightFindOptions`).
    pub is_showing_find_options: u32,
    /// BLK_DO_TYPE with BLK_HOW_KEYBOARD is one command for each letter. If one is refused, the
    /// bytes of the letters before it, which went in: the app types the rest, or not.
    pub text_done: u32,
    /// The transforms of a snippet whose text does not fit. The rest of the command was done.
    pub transforms_left_out: u32,
    /// Zero.
    pub reserved: u32,
    /// 1 if the text is another one than before the call: `content` of `blk_document_info` changed.
    /// Also when it is not BLK_OK, as after a part of a text that was typed.
    pub is_edited: u32,
    /// With BLK_LIMIT_REACHED: BLK_FULL_..., which one. Else zero.
    pub limit_full: u32,
}
sized!(blk_editor_answer);
extern "C" {
    /// The selections, which have to be places of the text. `answer` may be NULL. BLK_BUSY, and nothing
    /// changes, while a sequence is open. The screen and the folds stay as they are: to go to a place,
    /// `blk_folds_reveal` and `blk_view_reveal` come after it.
    pub fn blk_editor_select(editor: *mut blk_editor, selections: *const blk_selection, count: u32, answer: *mut blk_editor_answer) -> blk_result;
}
/// The commands. Each one is a command of Monaco, which the comment names. BLK_DO_MOVE_TO is a
/// click: from a place that is hidden the cursor goes to one that is seen, so `blk_editor_select` is
/// what goes to any line. BLK_DO_COLUMN_SELECT starts a rectangle, and with BLK_HOW_CONTINUING goes
/// on with it, as each move of the mouse does.
/// `_moveTo`: the main cursor goes to `place`.
pub const BLK_DO_MOVE_TO: u32 = 0;
/// `_lastCursorMoveToSelect`.
pub const BLK_DO_LAST_MOVE_TO: u32 = 1;
/// `cursorMove` left, `count` units of UTF-16.
pub const BLK_DO_LEFT: u32 = 2;
/// `cursorMove` right.
pub const BLK_DO_RIGHT: u32 = 3;
/// `cursorMove` left by half a line.
pub const BLK_DO_LEFT_HALF: u32 = 4;
/// `cursorMove` right by half a line.
pub const BLK_DO_RIGHT_HALF: u32 = 5;
/// `cursorMove` up, `count` lines.
pub const BLK_DO_UP: u32 = 6;
/// `cursorMove` down.
pub const BLK_DO_DOWN: u32 = 7;
/// `cursorMove` to `prevBlankLine`.
pub const BLK_DO_BLANK_BEFORE: u32 = 8;
/// `cursorMove` to `nextBlankLine`.
pub const BLK_DO_BLANK_AFTER: u32 = 9;
/// `cursorMove` to `wrappedLineStart`.
pub const BLK_DO_ROW_START: u32 = 10;
/// `wrappedLineFirstNonWhitespaceCharacter`.
pub const BLK_DO_ROW_FIRST_TEXT: u32 = 11;
/// `wrappedLineColumnCenter`.
pub const BLK_DO_ROW_CENTER: u32 = 12;
/// `wrappedLineEnd`.
pub const BLK_DO_ROW_END: u32 = 13;
/// `wrappedLineLastNonWhitespaceCharacter`.
pub const BLK_DO_ROW_LAST_TEXT: u32 = 14;
/// `cursorHome`.
pub const BLK_DO_HOME: u32 = 15;
/// `cursorEnd`; with BLK_HOW_STICKY it stays at the ends.
pub const BLK_DO_END: u32 = 16;
/// `cursorLineStart`.
pub const BLK_DO_LINE_START: u32 = 17;
/// `cursorLineEnd`.
pub const BLK_DO_LINE_END: u32 = 18;
/// `cursorTop`.
pub const BLK_DO_TOP: u32 = 19;
/// `cursorBottom`.
pub const BLK_DO_BOTTOM: u32 = 20;
/// `SelectAll`.
pub const BLK_DO_SELECT_ALL: u32 = 21;
/// `_lineSelect`, and `_lineSelectDrag` when selecting.
pub const BLK_DO_LINE_SELECT: u32 = 22;
/// `lastCursorLineSelect`.
pub const BLK_DO_LAST_LINE_SELECT: u32 = 23;
/// `expandLineSelection`.
pub const BLK_DO_EXPAND_LINE: u32 = 24;
/// `columnSelect`: from `visible` of the line of `place`.
pub const BLK_DO_COLUMN_SELECT: u32 = 25;
/// `cursorColumnSelectLeft`.
pub const BLK_DO_COLUMN_LEFT: u32 = 26;
/// `cursorColumnSelectRight`.
pub const BLK_DO_COLUMN_RIGHT: u32 = 27;
/// `cursorColumnSelectUp`, a page with BLK_HOW_PAGED.
pub const BLK_DO_COLUMN_UP: u32 = 28;
/// `cursorColumnSelectDown`.
pub const BLK_DO_COLUMN_DOWN: u32 = 29;
/// `editor.action.insertCursorAbove`.
pub const BLK_DO_ADD_UP: u32 = 30;
/// `editor.action.insertCursorBelow`.
pub const BLK_DO_ADD_DOWN: u32 = 31;
/// `createCursor` at `place`.
pub const BLK_DO_CREATE_CURSOR: u32 = 32;
/// `cursorWord*Left*`, by `way`: BLK_WORD_...
pub const BLK_DO_WORD_LEFT: u32 = 33;
/// `cursorWord*Right*`.
pub const BLK_DO_WORD_RIGHT: u32 = 34;
/// `_wordSelect`, and `_wordSelectDrag` when selecting.
pub const BLK_DO_WORD_SELECT: u32 = 35;
/// `lastCursorWordSelect`.
pub const BLK_DO_LAST_WORD_SELECT: u32 = 36;
/// `cancelSelection`. The Escape of Monaco is BLK_DO_ONE_CURSOR if there are several cursors, this
/// if something is selected, and if not, nothing: both of them end the group of undo.
pub const BLK_DO_CANCEL: u32 = 37;
/// `removeSecondaryCursors`.
pub const BLK_DO_ONE_CURSOR: u32 = 38;
/// `type`: `text`. Enter is `\n`: `blk_document_edit` says why.
pub const BLK_DO_TYPE: u32 = 39;
/// `deleteLeft`.
pub const BLK_DO_DELETE_LEFT: u32 = 40;
/// `deleteRight`.
pub const BLK_DO_DELETE_RIGHT: u32 = 41;
/// `paste`: `text`. And also `texts` if several selections copied it: they are used if there is one
/// for each cursor, and if not, `text` has all of them, with a line break between each two.
pub const BLK_DO_PASTE: u32 = 42;
/// `cut`.
pub const BLK_DO_CUT: u32 = 43;
/// `tab`.
pub const BLK_DO_TAB: u32 = 44;
/// `outdent`. Each line once, whatever cursors it has.
pub const BLK_DO_OUTDENT: u32 = 45;
/// `editor.action.indentLines`. The same.
pub const BLK_DO_INDENT: u32 = 46;
/// What an input method writes letter by letter. The start and the end have BLK_HOW_KEYBOARD, or
/// what is done when a word is typed, as closing a pair, is not done at the end. A cursor with a
/// selection is left as it is by a BLK_DO_COMPOSE that edits: the first letters go over it with
/// BLK_DO_TYPE. Without `text`, `units_before` and `units_after` it only moves the cursors by
/// `units_moved`, and then every one of them loses its selection.
/// `startComposition`.
pub const BLK_DO_COMPOSE_START: u32 = 47;
/// `compositionType`: `text` in place of units around.
pub const BLK_DO_COMPOSE: u32 = 48;
/// `endComposition`.
pub const BLK_DO_COMPOSE_END: u32 = 49;
/// `deleteWord*Left`, by `way`.
pub const BLK_DO_WORD_DELETE_LEFT: u32 = 50;
/// `deleteWord*Right`.
pub const BLK_DO_WORD_DELETE_RIGHT: u32 = 51;
/// `deleteInsideWord`.
pub const BLK_DO_DELETE_WORD: u32 = 52;
/// `editor.action.copyLines*Action`.
pub const BLK_DO_COPY_LINES: u32 = 53;
/// `editor.action.duplicateSelection`: a line once.
pub const BLK_DO_DUPLICATE: u32 = 54;
/// `editor.action.moveLines*Action`.
pub const BLK_DO_MOVE_LINES: u32 = 55;
/// `editor.action.sortLines*`.
pub const BLK_DO_SORT_LINES: u32 = 56;
/// `editor.action.removeDuplicateLines`.
pub const BLK_DO_DELETE_DUPLICATES: u32 = 57;
/// `editor.action.reverseLines`.
pub const BLK_DO_REVERSE_LINES: u32 = 58;
/// `editor.action.deleteLines`.
pub const BLK_DO_DELETE_LINES: u32 = 59;
/// `editor.action.insertLineBefore`.
pub const BLK_DO_LINE_BEFORE: u32 = 60;
/// `editor.action.insertLineAfter`.
pub const BLK_DO_LINE_AFTER: u32 = 61;
/// `deleteAllLeft`.
pub const BLK_DO_DELETE_ALL_LEFT: u32 = 62;
/// `deleteAllRight`.
pub const BLK_DO_DELETE_ALL_RIGHT: u32 = 63;
/// `editor.action.joinLines`.
pub const BLK_DO_JOIN_LINES: u32 = 64;
/// `editor.action.transpose`.
pub const BLK_DO_TRANSPOSE: u32 = 65;
/// `editor.action.moveCarretLeftAction`.
pub const BLK_DO_CARET_LEFT: u32 = 66;
/// `editor.action.moveCarretRightAction`.
pub const BLK_DO_CARET_RIGHT: u32 = 67;
/// `editor.action.transposeLetters`.
pub const BLK_DO_TRANSPOSE_LETTERS: u32 = 68;
/// `editor.action.transformTo*`, by `way`: BLK_CASE_...
pub const BLK_DO_CASE: u32 = 69;
/// The line comments, by `way`: BLK_COMMENT_...
pub const BLK_DO_LINE_COMMENT: u32 = 70;
/// `editor.action.blockComment`.
pub const BLK_DO_BLOCK_COMMENT: u32 = 71;
/// `editor.action.trimTrailingWhitespace`.
pub const BLK_DO_TRIM_WHITESPACE: u32 = 72;
/// `cursorUndo`.
pub const BLK_DO_CURSOR_UNDO: u32 = 73;
/// `cursorRedo`.
pub const BLK_DO_CURSOR_REDO: u32 = 74;
/// `undo`.
pub const BLK_DO_UNDO: u32 = 75;
/// `redo`.
pub const BLK_DO_REDO: u32 = 76;
/// The indentation of the whole text, kept to the first selection. The app changes its setting.
/// `editor.action.indentationToSpaces`.
pub const BLK_DO_INDENTATION_TO_SPACES: u32 = 77;
/// `editor.action.indentationToTabs`.
pub const BLK_DO_INDENTATION_TO_TABS: u32 = 78;
/// By the indentation rules of the language, in one group of undo. BLK_NEEDS_TOKENS as typing.
/// `editor.action.reindentlines`: all the lines.
pub const BLK_DO_REINDENT: u32 = 79;
/// `editor.action.reindentselectedlines`.
pub const BLK_DO_REINDENT_SELECTED: u32 = 80;
/// The end of a sequence that answered BLK_NEEDS_TOKENS with `is_open`: the rest of it, now
/// that the tokens are ready or with BLK_HOW_WITHOUT_TOKENS, or undo of all of it. Until then the
/// editor answers BLK_BUSY to any other command, and its document to whatever would change it. So
/// does what works for that editor and has to read its cursors or to write: links, proposals,
/// suggestions, arguments, folds, hints and formats. Both of these work also if the editor became
/// read-only while the sequence waited.
pub const BLK_DO_SEQUENCE_CONTINUE: u32 = 81;
pub const BLK_DO_SEQUENCE_CANCEL: u32 = 82;
/// The occurrences of the selection, or of the word at the caret, or of what find searches when it
/// has the focus. They select only; BLK_UNSUPPORTED for the regular expressions of find. For one
/// without special letters, as `foo`, only selecting all of them says so.
/// `editor.action.addSelectionToNextFindMatch` (Ctrl+D).
pub const BLK_DO_ADD_NEXT_MATCH: u32 = 83;
/// `editor.action.addSelectionToPreviousFindMatch`.
pub const BLK_DO_ADD_PREVIOUS_MATCH: u32 = 84;
/// `editor.action.moveSelectionToNextFindMatch`.
pub const BLK_DO_MOVE_NEXT_MATCH: u32 = 85;
/// `editor.action.moveSelectionToPreviousFindMatch`.
pub const BLK_DO_MOVE_PREVIOUS_MATCH: u32 = 86;
/// `editor.action.selectHighlights`. BLK_UNSUPPORTED if it is for a find with a pattern: then the
/// box of find does it, with BLK_FINDING_SELECT_ALL.
pub const BLK_DO_SELECT_MATCHES: u32 = 87;
/// The snippet that `blk_editor_snippet` left open. BLK_NOTHING_TO_DO if there is none.
/// `jumpToNextSnippetPlaceholder`.
pub const BLK_DO_SNIPPET_NEXT: u32 = 88;
/// `jumpToPrevSnippetPlaceholder`.
pub const BLK_DO_SNIPPET_PREVIOUS: u32 = 89;
/// `SnippetController2.finish`: to the last place.
pub const BLK_DO_SNIPPET_FINISH: u32 = 90;
/// `leaveSnippet`: only the main cursor stays.
pub const BLK_DO_SNIPPET_LEAVE: u32 = 91;
/// The mark of a selection: a place that follows the text. BLK_NOTHING_TO_DO if there is none. It
/// is one anchor of the document, and BLK_LIMIT_REACHED says that there was no room for it.
/// `editor.action.setSelectionAnchor`: at the main cursor.
pub const BLK_DO_MARK_SET: u32 = 92;
/// `editor.action.goToSelectionAnchor`.
pub const BLK_DO_MARK_GO: u32 = 93;
/// `editor.action.selectFromAnchorToCursor`: the mark goes.
pub const BLK_DO_MARK_SELECT: u32 = 94;
/// `editor.action.cancelSelectionAnchor`.
pub const BLK_DO_MARK_CANCEL: u32 = 95;
/// The mouse over text that is selected. With the button down there, the app waits: if it moves, it
/// drags the text, and BLK_DO_DROP does the rest when the button goes up. If not, it was a click.
/// The click, at `place`; with BLK_HOW_SELECTING if Shift is down.
pub const BLK_DO_DROP_NOTHING: u32 = 96;
/// `DragAndDropCommand`: the selection at `from` goes to `place`.
pub const BLK_DO_DROP: u32 = 97;
/// The next value of the main selection, or of the word there: a number, `true`, `public`...
/// `editor.action.inPlaceReplace.up`.
pub const BLK_DO_VALUE_PREVIOUS: u32 = 98;
/// `editor.action.inPlaceReplace.down`.
pub const BLK_DO_VALUE_NEXT: u32 = 99;
/// `editor.action.insertFinalNewLine`.
pub const BLK_DO_FINAL_BREAK: u32 = 100;
/// `removeUnusualLineTerminators`: U+2028 and U+2029 go.
pub const BLK_DO_UNUSUAL_BREAKS: u32 = 101;
/// These read the brackets of `blk_editor_brackets_set`, and without them there is nothing to do.
/// Lines that nobody read yet are read first.
/// `editor.action.jumpToBracket`: to the other one.
pub const BLK_DO_BRACKET_JUMP: u32 = 102;
/// `editor.action.selectToBracket`.
pub const BLK_DO_BRACKET_SELECT: u32 = 103;
/// The same without the brackets.
pub const BLK_DO_BRACKET_SELECT_INSIDE: u32 = 104;
/// `editor.action.removeBrackets`: both of the pair.
pub const BLK_DO_BRACKET_REMOVE: u32 = 105;
/// These need `blk_editor_growing_set`, and without it there is nothing to do.
/// `editor.action.smartSelect.expand`.
pub const BLK_DO_GROW: u32 = 106;
/// `editor.action.smartSelect.shrink`.
pub const BLK_DO_SHRINK: u32 = 107;
/// Cursors in other lines. As many as fit, from the closest line to the farthest one.
/// `editor.action.insertCursorAtEndOfEachLineSelected`.
pub const BLK_DO_ADD_LINE_ENDS: u32 = 108;
/// `editor.action.addCursorsToBottom`.
pub const BLK_DO_ADD_TO_BOTTOM: u32 = 109;
/// `editor.action.addCursorsToTop`.
pub const BLK_DO_ADD_TO_TOP: u32 = 110;
/// Another cursor is the main one, in the order in which they were made.
/// `editor.action.focusNextCursor`.
pub const BLK_DO_NEXT_CURSOR: u32 = 111;
/// `editor.action.focusPreviousCursor`.
pub const BLK_DO_PREVIOUS_CURSOR: u32 = 112;
/// `lineBreakInsert`: Enter, and the cursor stays before it.
pub const BLK_DO_LINE_BREAK: u32 = 113;
/// How a command goes.
/// It selects as it moves.
pub const BLK_HOW_SELECTING: u32 = 1;
/// BLK_DO_END keeps the cursor at the ends of the lines.
pub const BLK_HOW_STICKY: u32 = 2;
/// Up and down go by pages.
pub const BLK_HOW_PAGED: u32 = 4;
/// BLK_DO_CREATE_CURSOR selects a line.
pub const BLK_HOW_WHOLE_LINE: u32 = 8;
/// Column selection goes on from the last one.
pub const BLK_HOW_CONTINUING: u32 = 16;
/// Typed, so Enter, brackets and quotes do more.
pub const BLK_HOW_KEYBOARD: u32 = 32;
/// `pasteOnNewLine`: a line copied without a selection.
pub const BLK_HOW_WHOLE_LINE_TEXT: u32 = 64;
/// The pasted text was a column selection.
pub const BLK_HOW_BLOCK: u32 = 128;
/// `whitespaceHeuristics` of deleting words.
pub const BLK_HOW_SPACING: u32 = 256;
/// `onlyWord` of `deleteInsideWord`.
pub const BLK_HOW_WORD_ONLY: u32 = 512;
/// Lines go down, or sort descending.
pub const BLK_HOW_DOWN: u32 = 1024;
/// `reason: 'auto-save'` of trimming.
pub const BLK_HOW_AUTO_SAVE: u32 = 2048;
/// After BLK_NEEDS_TOKENS: it goes on as Monaco does with a line that is too far to colour. Enter
/// keeps the indentation, and pairs do not close.
pub const BLK_HOW_WITHOUT_TOKENS: u32 = 4096;
/// BLK_DO_DROP leaves the text also where it was.
pub const BLK_HOW_COPYING: u32 = 8192;
/// `files.trimTrailingWhitespaceInRegexAndStrings` when it is false: trimming leaves the blanks at
/// the end of a line in a string or a regex. It needs the tokens of the lines that end in blanks.
pub const BLK_HOW_KEEPING_STRINGS: u32 = 16384;
/// The ways of words.
pub const BLK_WORD_START: u32 = 0;
pub const BLK_WORD_START_FAST: u32 = 1;
pub const BLK_WORD_END: u32 = 2;
pub const BLK_WORD_ACCESSIBLE: u32 = 3;
pub const BLK_WORD_PART: u32 = 4;
/// The ways of cases.
pub const BLK_CASE_UPPER: u32 = 0;
pub const BLK_CASE_LOWER: u32 = 1;
pub const BLK_CASE_TITLE: u32 = 2;
pub const BLK_CASE_SNAKE: u32 = 3;
pub const BLK_CASE_CAMEL: u32 = 4;
pub const BLK_CASE_PASCAL: u32 = 5;
pub const BLK_CASE_KEBAB: u32 = 6;
/// The ways of line comments.
pub const BLK_COMMENT_TOGGLE: u32 = 0;
pub const BLK_COMMENT_ADD: u32 = 1;
pub const BLK_COMMENT_REMOVE: u32 = 2;
/// A text of the app, until the call returns. It has at most 2 GiB. If it is to be written in a
/// document, it is not one that `blk_text_chunk` gives of that same document, as in `blk_edit`: the
/// app gives a copy, or it may be BLK_INVALID.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_piece {
    pub text: *const u8,
    pub text_bytes: u64,
}
plain!(blk_piece);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_editor_command {
    /// sizeof(blk_editor_command)
    pub size: u32,
    /// BLK_DO_...
    pub kind: u32,
    /// BLK_HOW_...
    pub flags: u32,
    /// Of units or lines. Zero is one.
    pub count: u32,
    /// Where the mouse is: a place of the text.
    pub place: u64,
    /// Of BLK_DO_DROP: where the button went down.
    pub from: u64,
    pub text_bytes: u64,
    /// The visible column of the mouse, for column selection.
    pub visible: u32,
    /// Of words, cases or comments, by the command.
    pub way: u32,
    pub texts_count: u32,
    /// `replacePrevCharCnt` of a composition, in units of UTF-16.
    pub units_before: u32,
    /// `replaceNextCharCnt`.
    pub units_after: u32,
    /// `positionDelta`: where the cursor ends, from the end of the text.
    pub units_moved: i32,
    /// Of `place`, as `blk_view_hit` gives it. Zero without a view.
    pub aside: u32,
    /// Zero.
    pub reserved: u32,
    /// As a `blk_piece`. It may be NULL if it has no bytes.
    pub text: *const u8,
    /// `multicursorText`: one for each selection, or NULL.
    pub texts: *const blk_piece,
}
sized!(blk_editor_command);
extern "C" {
    /// BLK_NOTHING_TO_DO when there was nothing to do, as undo without a step, or a command that edits
    /// in a read-only editor. BLK_INVALID when the edits of two cursors overlap, as when two of them
    /// change the case of one word. BLK_NEEDS_TOKENS when the tokens of a line that it reads are not
    /// ready: the app colours more lines and calls it again, or calls it with BLK_HOW_WITHOUT_TOKENS.
    /// BLK_NEEDS_WIDTHS as `blk_view_frame`, when it moves the cursors of an editor with a view. Any
    /// result but BLK_OK changed nothing, except what `is_open` and `text_done` say. `answer` may be
    /// NULL.
    pub fn blk_editor_do(editor: *mut blk_editor, command: *const blk_editor_command, answer: *mut blk_editor_answer) -> blk_result;
}
/// What a letter does with the pairs of the language, for an app that writes it by itself.
/// It is only a letter.
pub const BLK_PAIR_DOES_NOTHING: u32 = 0;
/// `close` goes after it, and the cursor between both.
pub const BLK_PAIR_CLOSES: u32 = 1;
/// The same letter is there, and the cursor goes after it.
pub const BLK_PAIR_GOES_OVER: u32 = 2;
extern "C" {
    /// What BLK_DO_TYPE would do with `letter`, which is one, with the only cursor at `place`: by the
    /// settings of the editor, and with its pairs. `close` is of the languages of the editor.
    /// BLK_NEEDS_TOKENS as `blk_editor_do`, but not with BLK_HOW_WITHOUT_TOKENS in `flags`, which takes
    /// no other. An app that closes a pair says it with `blk_editor_pair_closed`.
    pub fn blk_editor_pair_typed(editor: *mut blk_editor, place: u64, letter: blk_piece, flags: u32, does: *mut u32, close: *mut blk_piece) -> blk_result;
}
extern "C" {
    /// The two letters of a pair, if deleting the one before `place` deletes both. If not,
    /// BLK_NOTHING_TO_DO.
    pub fn blk_editor_pair_deleted(editor: *mut blk_editor, place: u64, pair: *mut blk_range) -> blk_result;
}
extern "C" {
    /// The app wrote a pair, and what closes it starts at `place`. From then on it is as one that the
    /// editor closed: typing what closes it goes over it, and deleting what opens it deletes both, as
    /// long as the cursor stays inside. So the cursor goes there before, with `blk_editor_select`.
    /// BLK_BUSY while a sequence is open, and BLK_INVALID if `place` is not inside of the pair, or if
    /// the pair is not in one line.
    pub fn blk_editor_pair_closed(editor: *mut blk_editor, place: u64, pair: blk_range) -> blk_result;
}
extern "C" {
    /// How many of them the editor remembers, its own ones too. It forgets a pair when a cursor is not
    /// inside. So with zero, an app that writes the letters by itself may leave the cursor of the editor
    /// where it was until it has written them all.
    pub fn blk_editor_pairs_count(editor: *const blk_editor) -> u32;
}
/// What the app does before it runs the command again.
/// Nothing goes next: the result says how it went.
pub const BLK_NEXT_END: u32 = 0;
/// Gives the widths of `blk_view_widths_missing`.
pub const BLK_NEXT_WIDTHS: u32 = 1;
/// Colours more lines, up to `line_needed`, or stops waiting for them.
pub const BLK_NEXT_COLOURS: u32 = 2;
/// Reserves `missing_bytes` or more, or leaves it.
pub const BLK_NEXT_ROOM: u32 = 3;
extern "C" {
    /// After `blk_editor_do`: changes the command to the one that goes next, and says BLK_NEXT_... An
    /// app has a loop around both, until BLK_NEXT_END. What is left is only the text after `text_done`,
    /// and after `is_open` it is BLK_DO_SEQUENCE_CONTINUE. The app decides how long a key waits: when it
    /// does not wait for colours any more, it adds BLK_HOW_WITHOUT_TOKENS to `flags`.
    pub fn blk_editor_command_next(command: *mut blk_editor_command, result: blk_result, answer: *const blk_editor_answer) -> u32;
}
extern "C" {
    /// Edits of the app or of a server, as `executeEdits` of Monaco, in any order and with the places of
    /// the text as it is now. They are one step of undo, and each cursor goes with its text. With
    /// `blk_document_edit` it does too, but only from here does undo give back the cursors that there
    /// were, to an editor with the focus (`blk_editor_focus_set`).
    ///
    /// BLK_INVALID if two of them overlap, or if a text is one of the same document. BLK_NOTHING_TO_DO
    /// if they change nothing, or if the editor is read-only: then an app uses `blk_document_edit`.
    /// BLK_LIMIT_REACHED with more than `edits_max` of the editor. BLK_BUSY while a sequence waits. With
    /// any result but BLK_OK, the text is as it was. `answer` may be NULL.
    pub fn blk_editor_edit(editor: *mut blk_editor, edits: *const blk_edit, count: u32, answer: *mut blk_editor_answer) -> blk_result;
}
extern "C" {
    /// A text that somebody types with the keyboard and that the app writes by itself, with
    /// `blk_document_edit` and `blk_editor_select`, as `blinky_vim` does in Insert mode. What it does
    /// between the two calls is for the proposals, the arguments and the format what BLK_DO_TYPE with
    /// BLK_HOW_KEYBOARD is, and with an empty text what BLK_DO_DELETE_LEFT is. As there, a proposal that
    /// `text` accepts goes in first. Whoever starts it ends it: until then they hear nothing. BLK_BUSY
    /// if it had started, or while a sequence is open.
    pub fn blk_editor_typing_start(editor: *mut blk_editor, text: blk_piece) -> blk_result;
}
extern "C" {
    pub fn blk_editor_typing_end(editor: *mut blk_editor);
}
/// How a snippet goes in.
/// Not `adjustWhitespace`: its lines are not indented.
pub const BLK_SNIPPET_KEEPING_BLANKS: u32 = 1;
/// Not `undoStopBefore`.
pub const BLK_SNIPPET_JOINED_TO_LAST: u32 = 2;
/// Not `undoStopAfter`.
pub const BLK_SNIPPET_JOINED_TO_NEXT: u32 = 4;
/// `time_ms` and `offset_minutes` are known.
pub const BLK_SNIPPET_HAS_TIME: u32 = 8;
/// `random_first` and `random_second` are.
pub const BLK_SNIPPET_HAS_RANDOM: u32 = 16;
/// The paths have `\` and letters of drives.
pub const BLK_SNIPPET_WINDOWS_PATHS: u32 = 32;
/// As BLK_HOW_WITHOUT_TOKENS.
pub const BLK_SNIPPET_WITHOUT_TOKENS: u32 = 64;
/// `keepWhitespace` of an edit.
/// As the snippet.
pub const BLK_BLANKS_USUAL: u32 = 0;
pub const BLK_BLANKS_ADJUSTED: u32 = 1;
pub const BLK_BLANKS_KEPT: u32 = 2;
/// `ISnippetEdit`: a template in place of a range.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_snippet_edit {
    pub start: u64,
    pub end: u64,
    pub text: blk_piece,
    /// BLK_BLANKS_...
    pub blanks: u32,
    /// Zero.
    pub reserved: u32,
}
plain!(blk_snippet_edit);
/// A template of VS Code and TextMate for every cursor, or edits that are one snippet together
/// (`SnippetController2.insert` and `apply`). What only the app knows is for its variables: a piece
/// without a text is not known, and its variable is worth what the template has inside of it.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_snippet {
    /// sizeof(blk_snippet)
    pub size: u32,
    /// BLK_SNIPPET_...
    pub flags: u32,
    pub text: blk_piece,
    /// None for `text`. Without a text, NULL is an empty one.
    pub edits: *const blk_snippet_edit,
    pub edits_count: u32,
    /// `overwriteBefore` of each cursor, in units of UTF-16.
    pub units_before: u32,
    /// `overwriteAfter`.
    pub units_after: u32,
    /// From the local time to UTC, as `getTimezoneOffset`.
    pub offset_minutes: i32,
    /// Since 1970, in UTC.
    pub time_ms: i64,
    /// Any two numbers, others for each snippet: `RANDOM` and `UUID`.
    pub random_first: u64,
    pub random_second: u64,
    /// `TM_FILEPATH`, and the names in it.
    pub path: blk_piece,
    /// `RELATIVE_FILEPATH`.
    pub relative_path: blk_piece,
    /// `WORKSPACE_NAME`.
    pub workspace_name: blk_piece,
    /// `WORKSPACE_FOLDER`.
    pub workspace_folder: blk_piece,
    /// `CLIPBOARD`.
    pub clipboard: blk_piece,
    /// `CURRENT_TIMEZONE_NAME`.
    pub timezone: blk_piece,
}
sized!(blk_snippet);
extern "C" {
    /// Writes a snippet and goes to its first place. It stays open until the last place, until a
    /// selection leaves the places, until undo takes it out, or until BLK_DO_SNIPPET_LEAVE. A template
    /// goes inside of the snippet that is open. BLK_INVALID if two edits overlap; BLK_UNSUPPORTED for a
    /// pattern that only JavaScript has; and BLK_LIMIT_REACHED if it does not fit, also for a pattern
    /// that is too large. Nothing changes then.
    /// BLK_NOTHING_TO_DO for a list without edits.
    /// The transforms of the place that it leaves are apart: `transforms_left_out`. `answer` may be
    /// NULL.
    pub fn blk_editor_snippet(editor: *mut blk_editor, snippet: *const blk_snippet, answer: *mut blk_editor_answer) -> blk_result;
}
/// The snippet that is open: `inSnippetMode`, `hasPrevTabstop` and `hasNextTabstop` of Monaco, and
/// the choice at its active place, if it has options.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_snippet_state {
    /// sizeof(blk_snippet_state)
    pub size: u32,
    pub is_open: u32,
    pub has_previous: u32,
    pub has_next: u32,
    pub options_count: u32,
    pub reserved: u32,
    pub choice_start: u64,
    pub choice_end: u64,
}
sized!(blk_snippet_state);
extern "C" {
    pub fn blk_editor_snippet_state(editor: *mut blk_editor, state: *mut blk_snippet_state) -> blk_result;
}
extern "C" {
    /// One option of that choice. Its text is valid until the editor changes. BLK_INVALID if there is no
    /// such option, or no choice there.
    pub fn blk_editor_snippet_option(editor: *mut blk_editor, index: u32, option: *mut blk_piece) -> blk_result;
}
/// The colours of the lines of a document, for the commands that read tokens: the state of Monarch
/// before each line, and up to which line it is right. The editors of that document share it, and it
/// follows every change, whoever makes it. Without colours, nor tokens of the app, a command reads
/// no tokens.
#[repr(C)]
pub struct blk_document_colours {
    _inside: [u8; 0],
    _alone: Alone,
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_document_colours_options {
    /// sizeof(blk_document_colours_options)
    pub size: u32,
    /// Lines after it are plain. Zero is one for each 8 bytes of room, and
    /// 1,000. `blk_document_reserve` adds more, here and in the two below.
    pub lines_max: u32,
    /// That one command may colour: 1,000.
    pub command_lines: u32,
    /// Or BLK_LANGUAGE_UNKNOWN.
    pub language: u32,
    pub allocator: blk_allocator,
    /// They live longer. Or NULL: every line is plain.
    pub languages: *const blk_languages,
    /// It lives longer.
    pub document: *mut blk_document,
}
sized!(blk_document_colours_options);
extern "C" {
    /// **Allocates**, once, 2.5 MiB and 4 bytes for each line. `*colours` lives until it is destroyed.
    /// BLK_LIMIT_REACHED if too many objects follow the document: `BLK_FOLLOWERS_MAX`.
    pub fn blk_document_colours_create(options: *const blk_document_colours_options, colours: *mut *mut blk_document_colours) -> blk_result;
}
extern "C" {
    /// The editors that use them leave them first.
    pub fn blk_document_colours_destroy(colours: *mut blk_document_colours);
}
extern "C" {
    /// Another language of the same ones, or the same one again, from the start of the text.
    /// `editor.action.forceRetokenize` is this, and then `blk_document_colours_run` with all the lines.
    pub fn blk_document_colours_language_set(colours: *mut blk_document_colours, language: u32) -> blk_result;
}
extern "C" {
    /// Colours up to `lines` more lines. A long one counts as one more for each 256 bytes that it has,
    /// so a number of lines takes more or less the same time in any text: here, in `command_lines`, and
    /// in `colour_lines` of a view. At least one is coloured, if `lines` is not zero. 1 when every line
    /// is right, as Monaco after the tokenizer ends, or when the next ones have no room.
    pub fn blk_document_colours_run(colours: *mut blk_document_colours, lines: u32) -> u32;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_document_colours_info {
    /// sizeof(blk_document_colours_info)
    pub size: u32,
    /// The colours of these lines, the first ones, are right.
    pub lines_known: u32,
    /// The lines after these ones are plain: they have no room.
    pub lines_max: u32,
    /// 1 if the text has more lines than that.
    pub is_full: u32,
}
sized!(blk_document_colours_info);
extern "C" {
    pub fn blk_document_colours_info_get(colours: *mut blk_document_colours, info: *mut blk_document_colours_info) -> blk_result;
}
extern "C" {
    /// The colours that the commands of an editor read, of the same document. NULL for none.
    pub fn blk_editor_colours_set(editor: *mut blk_editor, colours: *mut blk_document_colours) -> blk_result;
}
extern "C" {
    /// The type of a token of a frame, as `keyword.js`, which says its colour. It is valid until the
    /// next frame.
    pub fn blk_document_colours_type(colours: *const blk_document_colours, r#type: u32, name: *mut *const u8, name_bytes: *mut u64) -> blk_result;
}
/// The brackets of a document, and which ones are pairs. The editors and the views of that document
/// share them, if they have the same `tab_size`: the guides have the one of the last editor that
/// took them or changed its settings. An editor with another size needs its own, with its own
/// colours. With them, what is typed never reads the text from its start to find a bracket, and a
/// view can paint each pair by how deep it is.
#[repr(C)]
pub struct blk_document_brackets {
    _inside: [u8; 0],
    _alone: Alone,
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_document_brackets_options {
    /// sizeof(blk_document_brackets_options)
    pub size: u32,
    /// Zero is one for each 10 bytes of room, and 1,000.
    pub brackets_max: u32,
    pub allocator: blk_allocator,
    /// The ones in strings and comments are not brackets, and the language is the one of the
    /// colours. They live longer, and only one object reads them. Or NULL.
    pub colours: *mut blk_document_colours,
    /// Without colours. They live longer. Or NULL.
    pub languages: *const blk_languages,
    /// It lives longer.
    pub document: *mut blk_document,
    /// Without colours. Or BLK_LANGUAGE_UNKNOWN: it has none.
    pub language: u32,
    pub reserved: u32,
}
sized!(blk_document_brackets_options);
extern "C" {
    /// **Allocates**, once, up to 14 bytes for each one of `brackets_max`, and 240 KB. BLK_BUSY if the
    /// colours have others, and BLK_LIMIT_REACHED if too many objects follow the document.
    pub fn blk_document_brackets_create(options: *const blk_document_brackets_options, brackets: *mut *mut blk_document_brackets) -> blk_result;
}
extern "C" {
    /// The editors that use them leave them first.
    pub fn blk_document_brackets_destroy(brackets: *mut blk_document_brackets);
}
extern "C" {
    /// Reads up to `lines` lines more. 1 when there is nothing left to read. It is called after each
    /// change of the text and after `blk_document_colours_run`, and a first time before the colours: a
    /// line without them is read much faster, and then its colours correct it. An edit that brings more
    /// than 1,024 lines leaves the ones from there on to be read by this, unless they are 4,096 at most
    /// and there is more text than that below them.
    /// After a command in thousands of lines these are the first ones that it reads. If more than
    /// `lines` wait, and hundreds of them for their colours, it colours so many instead, which gives
    /// their brackets too. A question, or a command that needs the brackets, reads all of them at once.
    pub fn blk_document_brackets_run(brackets: *mut blk_document_brackets, lines: u32) -> u32;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_document_brackets_info {
    /// sizeof(blk_document_brackets_info)
    pub size: u32,
    /// The brackets of these lines, the first ones, are known.
    pub lines_known: u32,
    /// It goes up when some bracket or some pair may be another one.
    pub version: u64,
    /// 1 if the ones of the next lines have no room.
    pub is_full: u32,
    pub reserved: u32,
}
sized!(blk_document_brackets_info);
extern "C" {
    pub fn blk_document_brackets_info_get(brackets: *const blk_document_brackets, info: *mut blk_document_brackets_info) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_bracket_pair {
    pub open: blk_range,
    /// Empty, at `end`, if nothing closes it.
    pub close: blk_range,
    /// Where the pair ends: with no closing one, with the pair around it.
    pub end: u64,
    /// How many pairs are around it.
    pub level: u32,
    /// How many of those open with the same text.
    pub level_same: u32,
    pub is_closed: u32,
    pub reserved: u32,
}
plain!(blk_bracket_pair);
/// `matchBracket`: a closed one, with a bracket at the place.
pub const BLK_BRACKET_BESIDE: u32 = 0;
/// `findEnclosingBrackets`: the closest closed one around it.
pub const BLK_BRACKET_ENCLOSING: u32 = 1;
/// The closest one around it, also if nothing closes it.
pub const BLK_BRACKET_AROUND: u32 = 2;
extern "C" {
    /// A pair of a place. BLK_NOTHING_TO_DO if there is none in the lines that are known.
    pub fn blk_document_brackets_pair(brackets: *mut blk_document_brackets, how: u32, place: u64, pair: *mut blk_bracket_pair) -> blk_result;
}
extern "C" {
    /// The bracket of the text after a place, or before it if `is_back`. BLK_NOTHING_TO_DO if there is
    /// none in the lines that are known.
    pub fn blk_document_brackets_next(brackets: *mut blk_document_brackets, place: u64, is_back: u32, bracket: *mut blk_range) -> blk_result;
}
extern "C" {
    /// The brackets of its document that an editor uses, or NULL for none. Its `tabSize` is the one of
    /// their guides. NULL before they are destroyed.
    pub fn blk_editor_brackets_set(editor: *mut blk_editor, brackets: *mut blk_document_brackets) -> blk_result;
}
/// An app with its own lexer says here what the colours of a document would say: which parts of each
/// line are comments, strings or regular expressions. The commands and the brackets read it, and
/// nothing is painted with it: `blk_given` does that.
pub const BLK_CODE_PLAIN: u32 = 0;
pub const BLK_CODE_COMMENT: u32 = 1;
pub const BLK_CODE_STRING: u32 = 2;
pub const BLK_CODE_REGEX: u32 = 3;
/// The one of the editor or of the brackets.
pub const BLK_LANGUAGE_OF_TEXT: u32 = 0xFFFFFFFF;
/// From here to the next one, or to the end of the line.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_code_token {
    /// A byte of its line where a letter starts, or its end. It is 0 for the first one of a line.
    pub start: u32,
    /// BLK_LANGUAGE_OF_TEXT, or another one of the same `blk_languages`, or BLK_LANGUAGE_UNKNOWN
    /// for one that is not in them: there the commands have no comments, brackets or rules.
    pub language: u32,
    /// BLK_CODE_...
    pub kind: u32,
    /// Zero.
    pub r#type: u32,
    /// 1 if the brackets in it are brackets, for plain code. It is the usual.
    pub has_brackets: u32,
}
plain!(blk_code_token);
/// The kind that a letter would have if it were inserted in a place.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_code_inserted {
    pub line: u32,
    /// In bytes.
    pub column: u32,
    /// A code point.
    pub letter: u32,
    /// BLK_CODE_...
    pub kind: u32,
}
plain!(blk_code_inserted);
/// The arrays are of the app, and nobody copies them. They stay as they are until the text changes,
/// or until the app gives others or takes these out: after that nobody reads them.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_code_tokens {
    /// sizeof(blk_code_tokens)
    pub size: u32,
    /// The lines from here on are not ready.
    pub lines_count: u32,
    /// Of the document. After an edit, no line is ready until there are others.
    pub version: u64,
    /// Of every line, one after another.
    pub tokens: *const blk_code_token,
    /// `lines_count + 1` of them: the line L has the tokens from `line_first[L]` to before
    /// `line_first[L + 1]`. A line without any is not ready: an empty line has one too.
    pub line_first: *const u32,
    /// What commands asked for (`blk_editor_tokens_need`).
    pub inserted: *const blk_code_inserted,
    pub tokens_count: u32,
    pub inserted_count: u32,
}
sized!(blk_code_tokens);
extern "C" {
    /// The tokens that the commands of an editor read, in the place of its colours, or NULL for none.
    /// They are checked, all of them: BLK_INVALID, and nothing changes, if the version is not the one of
    /// the text, if something is out of its place, or if the editor does not have a language. A command
    /// that needs a line that is not ready answers BLK_NEEDS_TOKENS. `blk_editor_language_set` leaves
    /// every line not ready.
    pub fn blk_editor_tokens_set(editor: *mut blk_editor, tokens: *const blk_code_tokens) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_code_need {
    /// sizeof(blk_code_need)
    pub size: u32,
    pub line: u32,
    /// With a letter, where it would go.
    pub column: u32,
    /// A code point: its kind goes in `inserted`. Or 0: the tokens of the line.
    pub letter: u32,
}
sized!(blk_code_need);
extern "C" {
    /// What the last command that answered BLK_NEEDS_TOKENS asked for. The app adds it to what it gave,
    /// and calls the command again. With many cursors, each one may ask for the same letter in its own
    /// place, and the app may give all of them at once. BLK_NOTHING_TO_DO if the text changed since.
    pub fn blk_editor_tokens_need(editor: *mut blk_editor, need: *mut blk_code_need) -> blk_result;
}
extern "C" {
    /// The same tokens for the brackets of a document that were made without colours: with them it is
    /// BLK_INVALID. The lines from `line_start` to before `line_end` have other tokens than before, or
    /// have them for the first time; the ones that an edit touched need not be there. Each line is
    /// compared with the same line before the edits, which `blk_document_changes` tells: several edits
    /// move the lines by different numbers. Telling more lines is right too. The first time,
    /// and with NULL, every line is read again. `blk_document_brackets_run` goes after it. Until a line
    /// has tokens it is plain, and until there are tokens for an edit no line more is read. Typing finds
    /// a bracket in them, and not from the start of the text, if the editor has the same `tokens`.
    pub fn blk_document_brackets_tokens_set(brackets: *mut blk_document_brackets, tokens: *const blk_code_tokens, line_start: u32, line_end: u32) -> blk_result;
}
/// Two numbers of something that was added: a decoration, a hint, a zone. One that was removed is
/// never the same as another one.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_mark {
    pub index: u32,
    pub age: u32,
}
plain!(blk_mark);
/// What a mark does when something is written just at its ends. Without these, both ends stay before
/// it: the mark grows at its start. `stickiness` of Monaco.
/// Its start goes after the new text.
pub const BLK_MARK_START_AFTER: u32 = 1;
/// Its end goes after it, so the mark grows.
pub const BLK_MARK_END_AFTER: u32 = 2;
/// When all of it is replaced, it stays empty.
pub const BLK_MARK_COLLAPSES: u32 = 4;
/// What a decoration paints. In Monaco each of these is the name of a class.
/// The letters: `inlineClassName`.
pub const BLK_PAINT_TEXT: u32 = 1;
/// A box behind or over them: `className`.
pub const BLK_PAINT_BACK: u32 = 2;
/// One box for all its rows: `blockClassName`.
pub const BLK_PAINT_BLOCK: u32 = 4;
/// Something before it: `beforeContentClassName`.
pub const BLK_PAINT_BEFORE: u32 = 8;
/// `afterContentClassName`.
pub const BLK_PAINT_AFTER: u32 = 16;
/// `glyphMarginClassName`.
pub const BLK_PAINT_GLYPH: u32 = 32;
/// Between the numbers and the text: `linesDecorations...`.
pub const BLK_PAINT_LINES: u32 = 64;
/// The same, only in its first line.
pub const BLK_PAINT_FIRST_LINE: u32 = 128;
/// `marginClassName`.
pub const BLK_PAINT_MARGIN: u32 = 256;
/// `lineNumberClassName`.
pub const BLK_PAINT_NUMBER: u32 = 512;
/// `overviewRuler`.
pub const BLK_PAINT_RULER: u32 = 1024;
pub const BLK_PAINT_MINIMAP: u32 = 2048;
pub const BLK_DECORATION_WHOLE_LINE: u32 = 1;
/// `showIfCollapsed`.
pub const BLK_DECORATION_SHOW_EMPTY: u32 = 2;
/// Its letters may be wider or narrower than the others, so only the app knows where they are.
pub const BLK_DECORATION_MOVES_LETTERS: u32 = 4;
pub const BLK_DECORATION_HIDE_IN_COMMENT: u32 = 8;
pub const BLK_DECORATION_HIDE_IN_STRING: u32 = 16;
/// An error or a warning, which a view may leave out.
pub const BLK_DECORATION_IS_PROBLEM: u32 = 32;
/// Another font, which a view may leave out too.
pub const BLK_DECORATION_IS_FONT: u32 = 64;
/// Every line has the lane of its glyph.
pub const BLK_DECORATION_KEEPS_LANE: u32 = 128;
/// The lines that it touches go to one side, whatever it paints, in a view that has `bidi_bytes_max`
/// and only if it is of `blk_decorations`: `textDirection`. With several, the most of them win.
pub const BLK_DECORATION_FROM_LEFT: u32 = 256;
pub const BLK_DECORATION_FROM_RIGHT: u32 = 512;
/// One over another, in one view.
pub const BLK_GIVEN_LAYERS: u32 = 2;
/// A token that the app gives: the semantic tokens of a language server, or the ones of another
/// parser. The value is a number of the app, which knows what colour it is, but not
/// BLK_PIECE_NO_TYPE.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_given_token {
    /// Bytes of the text.
    pub start: u32,
    pub end: u32,
    pub value: u32,
}
plain!(blk_given_token);
/// What somebody says of a part of a document, which may have changed since it was asked.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_given_answer {
    /// sizeof(blk_given_answer)
    pub size: u32,
    /// Of the tokens.
    pub count: u32,
    /// Of the document that it is about.
    pub version: u64,
    /// The part of that text. The tokens that touch it are forgotten.
    pub start: u64,
    pub end: u64,
    /// By where they start. What is over the one before is cut.
    pub tokens: *const blk_given_token,
}
sized!(blk_given_answer);
/// A token may go on in the next lines, as a comment does. An answer changes only the letters of its
/// part: a token that goes out of it keeps the others. Whoever gives parts of a text with tokens of
/// several lines needs it, as `blk_ts_parse_publish` does. Without it a token that touches the part
/// is forgotten whole.
pub const BLK_GIVEN_KEEPS_LINES: u32 = 1;
/// Tokens that go over the colours of a document. Each one follows the text, and the views of the
/// document share them.
#[repr(C)]
pub struct blk_given {
    _inside: [u8; 0],
    _alone: Alone,
}
extern "C" {
    /// **Allocates**, once, 25 bytes for each token that there may be, and 16 KiB. The document lives
    /// longer. `flags` are BLK_GIVEN_... BLK_LIMIT_REACHED if too many objects follow the document.
    pub fn blk_given_create(allocator: *const blk_allocator, document: *mut blk_document, count_max: u32, flags: u32, given: *mut *mut blk_given) -> blk_result;
}
extern "C" {
    /// The views that use them leave them first.
    pub fn blk_given_destroy(given: *mut blk_given);
}
extern "C" {
    /// Puts an answer in the place of what there was. An answer that comes late goes through the edits
    /// that it missed. BLK_INVALID if there were more than 256 of them, or if the tokens are not in
    /// order: then nothing changes, and the app asks again. `*left_out` is how many did not fit.
    pub fn blk_given_set(given: *mut blk_given, answer: *const blk_given_answer, left_out: *mut u32) -> blk_result;
}
extern "C" {
    /// Forgets all of them.
    pub fn blk_given_clear(given: *mut blk_given);
}
/// The number of the app for a type of a language server and its modifiers, one in each bit, or
/// BLK_PIECE_NO_TYPE if it paints nothing for them. Then it is as if that token had not come.
pub type blk_server_value = Option<unsafe extern "C" fn(context: *mut c_void, r#type: u32, modifiers: u32) -> u32>;
/// `SemanticTokens` of the LSP: five numbers for each token.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_server_tokens {
    /// sizeof(blk_server_tokens)
    pub size: u32,
    /// BLK_ENCODING_..., what the server counts its columns in.
    pub encoding: u32,
    pub numbers: *const u32,
    /// Of numbers.
    pub count: u32,
    pub reserved: u32,
    pub value_of: blk_server_value,
    pub context: *mut c_void,
}
sized!(blk_server_tokens);
extern "C" {
    /// Writes the tokens that a server means, for `blk_given_set`. `text` is the one that it was asked
    /// about, so an app takes a snapshot when it asks. `tokens` has room for `count / 5` of them.
    /// `*wrong` is how many made no sense, and are left out: before the one that came before, over it,
    /// or where there are no letters. Any thread.
    pub fn blk_server_tokens_read(text: *const blk_text, said: *const blk_server_tokens, tokens: *mut blk_given_token, tokens_count: *mut u32, wrong: *mut u32) -> blk_result;
}
/// `SemanticTokensEdit` of the LSP: some numbers instead of others.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_server_edit {
    /// In the numbers of the answer before.
    pub start: u32,
    pub removed: u32,
    pub numbers: *const u32,
    pub count: u32,
    pub reserved: u32,
}
plain!(blk_server_edit);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_server_change {
    /// sizeof(blk_server_change)
    pub size: u32,
    pub count: u32,
    /// Of the answer before. The app keeps them.
    pub numbers: *const u32,
    /// In order.
    pub edits: *const blk_server_edit,
    pub edits_count: u32,
    pub reserved: u32,
}
sized!(blk_server_change);
extern "C" {
    /// Writes the numbers of the new answer in another place. BLK_INVALID if the edits are not of the
    /// answer before, and BLK_LIMIT_REACHED if there are more than `max`: then the app asks for all of
    /// them again. Any thread.
    pub fn blk_server_tokens_change(change: *const blk_server_change, numbers: *mut u32, max: u32, count: *mut u32) -> blk_result;
}
/// How something that marks the text is painted. `look` is a number of the app, which knows what
/// colour or picture it is.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_decoration {
    pub look: u32,
    /// The number of a view, or zero for all of them.
    pub owner: u32,
    /// `zIndex`: the higher ones are painted over the others.
    pub order: i32,
    /// BLK_PAINT_...
    pub paint: u32,
    /// BLK_DECORATION_...
    pub flags: u32,
    /// Of a glyph, less than 8, or of the ruler.
    pub lane: u32,
}
plain!(blk_decoration);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_decoration_options {
    /// sizeof(blk_decoration_options)
    pub size: u32,
    /// BLK_MARK_...
    pub marks: u32,
    /// Places of the text.
    pub start: u64,
    pub end: u64,
    pub decoration: blk_decoration,
}
sized!(blk_decoration_options);
/// What marks a document: errors, results of a search, breakpoints. Each one follows the text. The
/// views of the document share it.
#[repr(C)]
pub struct blk_decorations {
    _inside: [u8; 0],
    _alone: Alone,
}
extern "C" {
    /// **Allocates**, once, 56 bytes for each one that there may be. The document lives longer.
    /// BLK_LIMIT_REACHED if too many objects follow it: `BLK_FOLLOWERS_MAX`.
    pub fn blk_decorations_create(allocator: *const blk_allocator, document: *mut blk_document, count_max: u32, decorations: *mut *mut blk_decorations) -> blk_result;
}
extern "C" {
    /// The views that use them leave them first.
    pub fn blk_decorations_destroy(decorations: *mut blk_decorations);
}
extern "C" {
    /// BLK_LIMIT_REACHED if there are already `count_max`.
    pub fn blk_decorations_add(decorations: *mut blk_decorations, options: *const blk_decoration_options, added: *mut blk_mark) -> blk_result;
}
extern "C" {
    /// Another place, or another look. BLK_NOTHING_TO_DO if it was removed.
    pub fn blk_decorations_change(decorations: *mut blk_decorations, decoration: blk_mark, options: *const blk_decoration_options) -> blk_result;
}
extern "C" {
    pub fn blk_decorations_remove(decorations: *mut blk_decorations, decoration: blk_mark) -> blk_result;
}
extern "C" {
    /// Removes the ones of an owner.
    pub fn blk_decorations_clear(decorations: *mut blk_decorations, owner: u32);
}
extern "C" {
    /// Where one is now. BLK_NOTHING_TO_DO if it was removed.
    pub fn blk_decorations_get(decorations: *const blk_decorations, decoration: blk_mark, options: *mut blk_decoration_options) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_decoration_found {
    pub mark: blk_mark,
    pub start: u64,
    pub end: u64,
    pub decoration: blk_decoration,
}
plain!(blk_decoration_found);
extern "C" {
    /// The ones that touch a range, also with an end, by where they start: copies as many as fit, and
    /// answers how many there are.
    pub fn blk_decorations_find(decorations: *const blk_decorations, start: u64, end: u64, found: *mut blk_decoration_found, found_max: u32) -> u32;
}
/// What an editor shows: its rows with wrapping, hidden lines, hints and zones, and which of them
/// are on the screen. After each command of the editor, the view moves until what Monaco would show
/// is seen. Pixels are of the app, and what is wider or narrower than one is in units, a part of a
/// pixel that the app chooses.
///
/// While lines above the screen were not measured, the number of a row and heights are a guess. What
/// stays on the screen is the text, so nothing moves when they are measured.
#[repr(C)]
pub struct blk_view {
    _inside: [u8; 0],
    _alone: Alone,
}
/// `wordWrap`, and its overrides.
pub const BLK_WRAP_OFF: u32 = 0;
/// At the width of the view, without its bar and two pixels more.
pub const BLK_WRAP_ON: u32 = 1;
/// At `wrap_column`.
pub const BLK_WRAP_COLUMN: u32 = 2;
/// At the first of the two.
pub const BLK_WRAP_BOUNDED: u32 = 3;
/// Only of an override: as the one before it.
pub const BLK_WRAP_INHERIT: u32 = 4;
/// `wrappingIndent`: how far the rows after the first one start.
pub const BLK_WRAP_INDENT_NONE: u32 = 0;
/// As the line.
pub const BLK_WRAP_INDENT_SAME: u32 = 1;
/// One tab more.
pub const BLK_WRAP_INDENT_ONE: u32 = 2;
/// Two tabs more.
pub const BLK_WRAP_INDENT_DEEP: u32 = 3;
/// `renderWhitespace`.
pub const BLK_WHITESPACE_NONE: u32 = 0;
/// All, but for a single space between two words.
pub const BLK_WHITESPACE_BOUNDARY: u32 = 1;
pub const BLK_WHITESPACE_SELECTED: u32 = 2;
pub const BLK_WHITESPACE_TRAILING: u32 = 3;
pub const BLK_WHITESPACE_ALL: u32 = 4;
/// The app gives the width of each letter (`blk_view_widths_set`). Without it all of them are
/// `narrow`, `wide` or `control`, as with `wrappingStrategy: simple`.
pub const BLK_VIEW_MEASURES_LETTERS: u32 = 1;
/// `wordBreak: keepAll`: Han and Kana are not cut.
pub const BLK_VIEW_KEEPS_WORDS: u32 = 2;
/// `wrapOnEscapedLineFeeds`.
pub const BLK_VIEW_CUTS_ESCAPED: u32 = 4;
/// `wordWrapIndicator`: the last column is for it.
pub const BLK_VIEW_WRAP_INDICATOR: u32 = 8;
/// `scrollBeyondLastLine`.
pub const BLK_VIEW_PAST_LAST_LINE: u32 = 16;
/// `cursorSurroundingLinesStyle: all`.
pub const BLK_VIEW_ROWS_AROUND_ALWAYS: u32 = 32;
/// `renderControlCharacters`.
pub const BLK_VIEW_SHOWS_CONTROL: u32 = 64;
/// `renderValidationDecorations` off.
pub const BLK_VIEW_HIDES_PROBLEMS: u32 = 128;
/// Decorations with BLK_DECORATION_IS_FONT.
pub const BLK_VIEW_HIDES_FONTS: u32 = 256;
/// A screen reader reads a text that is almost all long lines: they wrap, unless an override says
/// something.
pub const BLK_VIEW_IS_FOR_LONG_LINES: u32 = 512;
/// The letters of `break_before` and `break_after` stay as they are in the view, and the two are
/// NULL. Not when it is made.
pub const BLK_VIEW_KEEPS_BREAKS: u32 = 1024;
/// To which side the lines go that no decoration speaks of (`BLK_DECORATION_FROM_RIGHT`).
/// As in Monaco.
pub const BLK_DIRECTION_FROM_LEFT: u32 = 0;
pub const BLK_DIRECTION_FROM_RIGHT: u32 = 1;
/// The one of the first letter of the line that has one.
pub const BLK_DIRECTION_BY_TEXT: u32 = 2;
/// `blk_view_settings_usual` gives the ones of Monaco, and the app fills `size` first, as with any
/// answer. The app gives the size of the screen, and the ones of a row and of the letters, which
/// cannot be zero.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_view_settings {
    /// sizeof(blk_view_settings)
    pub size: u32,
    /// BLK_VIEW_...
    pub flags: u32,
    /// Pixels of the text: `contentWidth`. All of the pixels, up to 65,535.
    pub width: u32,
    /// Of the screen. Zero until the app knows it.
    pub height: u32,
    /// `lineHeight`. Not zero.
    pub row_height: u32,
    /// In a pixel, up to 1,024.
    pub units: u32,
    /// Units of a letter of ASCII, the width of a column. Not zero.
    pub narrow: u32,
    /// Units of a letter of East Asia: `fullwidthCharacterWidth`.
    pub wide: u32,
    /// Units of a control character that is shown.
    pub control: u32,
    /// BLK_WRAP_...
    pub wrap: u32,
    /// `wordWrapOverride1`.
    pub wrap_override_first: u32,
    /// `wordWrapOverride2`, which goes over the other one.
    pub wrap_override_last: u32,
    /// `wordWrapColumn`: 80.
    pub wrap_column: u32,
    /// BLK_WRAP_INDENT_...
    pub wrap_indent: u32,
    /// `padding.top`, in pixels.
    pub space_top: u32,
    pub space_bottom: u32,
    /// Pixels of the vertical bar over the text.
    pub bar_width: u32,
    /// And of the horizontal one.
    pub bar_height: u32,
    /// `scrollBeyondLastColumn`: 4.
    pub columns_after: u32,
    /// `cursorSurroundingLines`. Monaco takes `stickyScroll.maxLineCount`, 5, if it is more.
    pub rows_around: u32,
    /// Pixels seen on the left of what is revealed: 30, as in Monaco.
    pub reveal_left: u32,
    /// `revealHorizontalRightPadding`: 15.
    pub reveal_right: u32,
    /// BLK_WHITESPACE_...
    pub whitespace: u32,
    /// `stopRenderingLineAfter`, in bytes. Zero is the most there may be.
    pub row_bytes_max: u32,
    /// That a call of `blk_view_frame` may colour before it is late: 1,000. An app that asks for
    /// several frames for one screen, or that has little time for each, gives less.
    pub colour_lines: u32,
    /// Of the decorations that it paints, with the ones of zero. Zero is all.
    pub owner: u32,
    /// `wordWrapBreakBeforeCharacters` and `wordWrapBreakAfterCharacters`. NULL for the ones of
    /// Monaco. They are copied.
    pub break_before: blk_piece,
    pub break_after: blk_piece,
    /// BLK_DIRECTION_FROM_LEFT or another. It needs `bidi_bytes_max`.
    pub direction: u32,
    pub reserved: u32,
}
sized!(blk_view_settings);
extern "C" {
    pub fn blk_view_settings_usual(settings: *mut blk_view_settings) -> blk_result;
}
/// Each limit is reserved when the view is made. Zero is the usual one.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_view_options {
    /// sizeof(blk_view_options)
    pub size: u32,
    /// Parts of the text whose lines wrap in another way: 73,728, which is enough for any text. At
    /// least six, four more for each zone, and one more for each 65,535 bytes that the document may
    /// ever have: less is BLK_INVALID. Each range that is folded needs two more, besides the two
    /// that are kept for each zone: the usual number hides some 35,000 of them.
    pub spans_max: u32,
    /// 1,024.
    pub zones_max: u32,
    /// Ranges of rows with their own height: 1,024.
    pub tall_max: u32,
    /// 16,384.
    pub hints_max: u32,
    /// Of all of the hints together: 1 MiB.
    pub hint_bytes_max: u32,
    /// Whose width the app gives: 16,384.
    pub letters_max: u32,
    /// On the screen: 512.
    pub rows_max: u32,
    /// Of all the rows on the screen: 512 KiB.
    pub text_bytes_max: u32,
    /// The most that `row_bytes_max` of the settings may be: 10,000.
    pub row_bytes_max: u32,
    /// Of all the rows on the screen: 32,768.
    pub pieces_max: u32,
    /// Of one row: 10,000, one for each byte.
    pub tokens_max: u32,
    /// Parts of them in rows on the screen: 16,384.
    pub decorations_max: u32,
    /// The same: 10,000.
    pub selections_max: u32,
    /// Of the pairs of brackets that `blk_view_guides` looks at: 4,096.
    pub guides_max: u32,
    pub reserved: u32,
    pub allocator: blk_allocator,
    /// It has one view at most.
    pub editor: *mut blk_editor,
    /// Only read while it is made. It may not be NULL: only the app knows how large a letter is.
    pub settings: *const blk_view_settings,
    /// Zero, the usual one, is for an app without text from right to left: all of it goes to the
    /// right. With more, the letters of a row are ordered as Unicode says, in lines of up to so many
    /// bytes. A longer one is ordered row by row. It is not less than `row_bytes_max`, and each byte
    /// takes 35 of memory: 10,000 is a good one.
    pub bidi_bytes_max: u32,
    pub reserved_more: u32,
}
sized!(blk_view_options);
/// How many objects follow the changes of one document at most. After them, creating or opening one
/// is BLK_LIMIT_REACHED. These are one each: a view, decorations, given tokens, the colours, the
/// brackets, the indentation, the folds, and one more if the folds have a view; the sticky lines,
/// the proposals, the suggestions, the next edit, and what asks for a formatter. A box of find that
/// is open is three, and echoes that are open are two. An editor is none. So sixteen editors with a
/// view each leave room for sixteen more, and there are 32 decorations at most.
pub const BLK_FOLLOWERS_MAX: u32 = 32;
extern "C" {
    /// **Allocates**, once. BLK_BUSY if the editor has a view, and BLK_LIMIT_REACHED if too many objects
    /// follow its document: `BLK_FOLLOWERS_MAX`.
    pub fn blk_view_create(options: *const blk_view_options, view: *mut *mut blk_view) -> blk_result;
}
extern "C" {
    /// Before its editor.
    pub fn blk_view_destroy(view: *mut blk_view);
}
extern "C" {
    /// The editor that it was made with. The other two are as the ones of an editor.
    pub fn blk_view_editor(view: *const blk_view) -> *mut blk_editor;
}
extern "C" {
    pub fn blk_view_use_start(view: *mut blk_view);
}
extern "C" {
    pub fn blk_view_use_end(view: *mut blk_view);
}
extern "C" {
    /// Another size, another font or another option. The text that was on the screen stays there.
    pub fn blk_view_settings_set(view: *mut blk_view, settings: *const blk_view_settings) -> blk_result;
}
extern "C" {
    /// The ones that it has now, as they were given, to change one of them. If its break letters are of
    /// the app, they have BLK_VIEW_KEEPS_BREAKS: the view knows the letters and not their text.
    pub fn blk_view_settings_get(view: *const blk_view, settings: *mut blk_view_settings) -> blk_result;
}
extern "C" {
    /// The decorations of its document that it paints, or NULL for none.
    pub fn blk_view_decorations_set(view: *mut blk_view, decorations: *mut blk_decorations) -> blk_result;
}
extern "C" {
    /// The tokens of its document that go over its colours, or NULL for none. The ones of a layer go
    /// over the ones of the layers before, and each piece of a row says what every layer gave.
    pub fn blk_view_given_set(view: *mut blk_view, layer: u32, given: *const blk_given) -> blk_result;
}
/// `matchBrackets`.
pub const BLK_BRACKETS_SHOW_NEVER: u32 = 0;
/// The pair of the bracket beside a cursor.
pub const BLK_BRACKETS_SHOW_NEAR: u32 = 1;
/// Without one, also the pair around it.
pub const BLK_BRACKETS_SHOW_ALWAYS: u32 = 2;
/// How the brackets of the editor are painted.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_bracket_looks {
    /// sizeof(blk_bracket_looks)
    pub size: u32,
    /// BLK_BRACKETS_SHOW_..., only while the editor has the focus.
    pub shows: u32,
    /// Of both brackets of those pairs. If it paints the ruler, only the ones beside a cursor do.
    pub r#match: blk_decoration,
    /// `bracketPairColorization`: the letters of a pair have the look `look_first` plus how many
    /// pairs are around it, and after `looks_count` it starts again. Zero looks for none.
    pub look_first: u32,
    pub looks_count: u32,
    /// Of one without its pair, if there are looks.
    pub look_unexpected: u32,
    /// As the one of a decoration.
    pub order: i32,
    /// `independentColorPoolPerBracketType`.
    pub is_by_kind: u32,
}
sized!(blk_bracket_looks);
extern "C" {
    /// The looks of the brackets of `blk_editor_brackets_set`, or NULL for none.
    pub fn blk_view_brackets_set(view: *mut blk_view, looks: *const blk_bracket_looks) -> blk_result;
}
extern "C" {
    /// The ones that it has now. All zero for none.
    pub fn blk_view_brackets_get(view: *const blk_view, looks: *mut blk_bracket_looks) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_view_info {
    /// sizeof(blk_view_info)
    pub size: u32,
    /// Of all the text.
    pub rows_count: u32,
    /// Pixels of all of it: `scrollHeight`.
    pub height: u64,
    /// Where the screen starts.
    pub scroll_top: u64,
    /// `scrollWidth`.
    pub width: u32,
    /// Pixels to the left of the screen.
    pub scroll_left: u32,
    /// `viewportColumn`.
    pub columns_seen: u32,
    /// `wrappingColumn`, or zero if lines never wrap.
    pub wrap_column: u32,
    /// `isViewportWrapping`.
    pub is_wrapping_at_width: u32,
    /// The rows of a page. The editor has it if its own is zero.
    pub page_size: u32,
    /// The `min_width` of the widest zone.
    pub zones_width: u32,
    /// Whole rows of the usual height that fit in the screen.
    pub rows_seen: u32,
}
sized!(blk_view_info);
extern "C" {
    /// BLK_NEEDS_WIDTHS if some letter has no width.
    pub fn blk_view_info_get(view: *mut blk_view, info: *mut blk_view_info) -> blk_result;
}
/// The guides of a view: `editor.guides`.
/// `indentation`, with `blk_editor_indents_set`.
pub const BLK_GUIDES_INDENTS: u32 = 1;
/// `bracketPairs`, with `blk_editor_brackets_set`.
pub const BLK_GUIDES_PAIRS: u32 = 2;
/// The same, only the pair around the cursor: `active`.
pub const BLK_GUIDES_PAIR_ACTIVE: u32 = 4;
/// `bracketPairsHorizontal`, of the ones that are painted.
pub const BLK_GUIDES_ACROSS: u32 = 8;
/// The same, only of the pair around the cursor.
pub const BLK_GUIDES_ACROSS_ACTIVE: u32 = 16;
/// `highlightActiveBracketPair`.
pub const BLK_GUIDES_LIGHT_PAIR: u32 = 32;
/// `highlightActiveIndentation`.
pub const BLK_GUIDES_LIGHT_INDENT: u32 = 64;
/// Also where there are guides of pairs: `always`.
pub const BLK_GUIDES_LIGHT_BOTH: u32 = 128;
/// `independentColorPoolPerBracketType`.
pub const BLK_GUIDES_BY_KIND: u32 = 256;
pub const BLK_GUIDE_INDENT: u32 = 0;
/// Down, at `x`.
pub const BLK_GUIDE_PAIR: u32 = 1;
/// Across, at the top of the row.
pub const BLK_GUIDE_TOP: u32 = 2;
/// Across, at its bottom.
pub const BLK_GUIDE_BOTTOM: u32 = 3;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_guide {
    pub row: u32,
    /// BLK_GUIDE_...
    pub kind: u32,
    /// From zero, for its colour. The one of a pair is the one of its brackets.
    pub level: u32,
    pub is_active: u32,
    /// Units from the left of the text, also in a line from right to left.
    pub x: u64,
    /// Of one across. The others have the width of a column.
    pub width: u64,
}
plain!(blk_guide);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_guides {
    /// sizeof(blk_guides)
    pub size: u32,
    /// BLK_GUIDES_INDENTS and the ones after it.
    pub flags: u32,
    /// The ones of the last frame, or other ones. Past the end, the last one.
    pub row_first: u32,
    /// Up to `rows_max` of the view.
    pub rows_count: u32,
    /// Where they go: by row, and from the start of its line on.
    pub guides: *mut blk_guide,
    pub guides_max: u32,
    /// What it answers.
    pub guides_count: u32,
    /// Some did not fit.
    pub has_more: u32,
    /// Some lines around were not read yet, and there may be others.
    pub is_guess: u32,
}
sized!(blk_guides);
extern "C" {
    /// BLK_NEEDS_WIDTHS as `blk_view_frame`.
    pub fn blk_view_guides(view: *mut blk_view, guides: *mut blk_guides) -> blk_result;
}
extern "C" {
    /// Measures some of the lines that nobody saw, when the app has nothing to do. 1 when all of them
    /// are measured, and heights are not a guess any more. It does nothing while a width is missing.
    pub fn blk_view_step(view: *mut blk_view) -> u32;
}
/// A letter as a person sees it, in a kind of font.
pub const BLK_FONT_NORMAL: u32 = 0;
pub const BLK_FONT_BOLD: u32 = 1;
pub const BLK_FONT_ITALIC: u32 = 2;
pub const BLK_FONT_BOLD_ITALIC: u32 = 3;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_letter_width {
    /// Only the first bytes of a longer one.
    pub text: [u8; 32],
    pub text_bytes: u32,
    /// BLK_FONT_...
    pub font: u32,
    /// Units.
    pub width: u32,
    pub reserved: u32,
}
plain!(blk_letter_width);
extern "C" {
    /// The letters whose width something needed after BLK_NEEDS_WIDTHS: copies as many as fit, and
    /// answers how many there are. Nobody asks for more than `letters_max`: a letter without room is as
    /// wide as without BLK_VIEW_MEASURES_LETTERS, and nobody asks for it later either. A frame that has
    /// one says it in `widths_left_out`, and then the app forgets the ones that are not on the screen
    /// any more, with `blk_view_widths_clear`, and asks for the frame again. Only once for each frame:
    /// if some are left out again, the lines of the screen have more than `letters_max`.
    pub fn blk_view_widths_missing(view: *const blk_view, letters: *mut blk_letter_width, letters_max: u32) -> u32;
}
extern "C" {
    /// The width of some letters, also of ones that nobody asked for. BLK_UNSUPPORTED without
    /// BLK_VIEW_MEASURES_LETTERS, BLK_INVALID if one is not a letter, or is a tab or another control
    /// character, and BLK_LIMIT_REACHED if there is no room for all of them. Then none changes.
    pub fn blk_view_widths_set(view: *mut blk_view, letters: *const blk_letter_width, letters_count: u32) -> blk_result;
}
extern "C" {
    /// Forgets all of them: another font. After a frame with `widths_left_out` it is the same font: what
    /// that frame had to show, as the cursor after a command, is shown again with the right widths, and
    /// the screen stays as far to the right as it was.
    pub fn blk_view_widths_clear(view: *mut blk_view);
}
extern "C" {
    /// Moves the screen. Past the end is the end, but what was asked is kept: if more text comes, the
    /// screen goes after it for that long, and with UINT64_MAX for always. To stay where it is, an app
    /// that adds a turn of the wheel asks for no more than `height` of the view less the one of the
    /// screen. BLK_NEEDS_WIDTHS if some width is missing.
    pub fn blk_view_scroll_set(view: *mut blk_view, top: u64, left: u64) -> blk_result;
}
extern "C" {
    /// After a frame: a row that the app painted is so wide, in pixels, because it has letters with a
    /// look of their own (BLK_FRAME_ROW_MOVES_LETTERS). The view knows the others.
    pub fn blk_view_widest_add(view: *mut blk_view, width: u32);
}
/// Where something is left. The ones that say OUTSIDE do nothing if it is already seen.
pub const BLK_REVEAL_NEAREST: u32 = 0;
pub const BLK_REVEAL_CENTER: u32 = 1;
pub const BLK_REVEAL_CENTER_OUTSIDE: u32 = 2;
pub const BLK_REVEAL_TOP: u32 = 3;
pub const BLK_REVEAL_BOTTOM: u32 = 4;
pub const BLK_REVEAL_NEAR_TOP: u32 = 5;
pub const BLK_REVEAL_NEAR_TOP_OUTSIDE: u32 = 6;
/// Without rows around it.
pub const BLK_REVEAL_IS_MINIMAL: u32 = 1;
/// The person is looking at it already.
pub const BLK_REVEAL_IS_MOUSE: u32 = 2;
/// Nothing moves sideways.
pub const BLK_REVEAL_IS_VERTICAL: u32 = 4;
extern "C" {
    /// Moves the screen until a part of the text is seen. BLK_NEEDS_WIDTHS if the place is not known
    /// yet: the frame that has them shows it.
    pub fn blk_view_reveal(view: *mut blk_view, start: u64, end: u64, kind: u32, flags: u32) -> blk_result;
}
extern "C" {
    /// Hides or shows lines, as `setHiddenAreas` with a source of its own: a line is seen when neither
    /// the app nor a fold hides it. BLK_INVALID if none would be seen, and BLK_LIMIT_REACHED if there
    /// would be too many ranges.
    pub fn blk_view_lines_hide(view: *mut blk_view, line: u32, lines: u32) -> blk_result;
}
extern "C" {
    pub fn blk_view_lines_show(view: *mut blk_view, line: u32, lines: u32) -> blk_result;
}
/// On which side of a hint the cursor may stop: `InjectedTextCursorStops`.
pub const BLK_STOPS_BOTH: u32 = 0;
pub const BLK_STOPS_RIGHT: u32 = 1;
pub const BLK_STOPS_LEFT: u32 = 2;
pub const BLK_STOPS_NONE: u32 = 3;
/// Text that is seen in a line and is not in the document: an inlay hint, a ghost text.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_hint {
    /// sizeof(blk_hint)
    pub size: u32,
    /// BLK_MARK_...
    pub marks: u32,
    /// Places of the text.
    pub start: u64,
    pub end: u64,
    /// It goes at the end of the range, and not at its start.
    pub is_after: u32,
    /// BLK_STOPS_...
    pub stops: u32,
    /// Of the app: how it is painted.
    pub look: u32,
    /// Units, or zero if it is as wide as its letters. Without letters, not zero.
    pub width: u32,
    /// Of one line, up to 65,535 bytes. It is copied.
    pub text: blk_piece,
}
sized!(blk_hint);
extern "C" {
    pub fn blk_view_hint_add(view: *mut blk_view, hint: *const blk_hint, added: *mut blk_mark) -> blk_result;
}
extern "C" {
    /// BLK_NOTHING_TO_DO if it was removed, also in the ones below.
    pub fn blk_view_hint_remove(view: *mut blk_view, hint: blk_mark) -> blk_result;
}
/// A height in rows is in parts of this: one row and a half is `BLK_ROW_PARTS * 3 / 2`.
pub const BLK_ROW_PARTS: u32 = 65536;
/// `height` is in parts of a row, and not in pixels.
pub const BLK_ZONE_IN_ROWS: u32 = 1;
/// Before the first row, and `place` says nothing.
pub const BLK_ZONE_IS_FIRST: u32 = 2;
/// It is seen where lines are hidden too.
pub const BLK_ZONE_IN_HIDDEN: u32 = 4;
/// Where two rows meet at its place, it goes after the first one.
pub const BLK_ZONE_AT_LEFT: u32 = 8;
/// Room between two rows, which the app fills with what it wants: `IViewZone`.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_zone {
    /// sizeof(blk_zone)
    pub size: u32,
    /// BLK_ZONE_...
    pub flags: u32,
    /// It goes after the row that has this place of the text.
    pub place: u64,
    pub height: u32,
    /// Pixels.
    pub min_width: u32,
    /// After one row, the smaller ones go first. Or else, the ones added before.
    pub ordinal: i32,
    /// Of the app.
    pub look: u32,
}
sized!(blk_zone);
extern "C" {
    pub fn blk_view_zone_add(view: *mut blk_view, zone: *const blk_zone, added: *mut blk_mark) -> blk_result;
}
extern "C" {
    /// Another height, as the one that it had: in pixels or in parts of a row. This one and the next one
    /// are BLK_NOTHING_TO_DO if there is no such zone by now.
    pub fn blk_view_zone_change(view: *mut blk_view, zone: blk_mark, height: u32) -> blk_result;
}
extern "C" {
    pub fn blk_view_zone_remove(view: *mut blk_view, zone: blk_mark) -> blk_result;
}
extern "C" {
    /// The rows of a range have this height, in parts of a row: `lineHeight` of a decoration. If a row
    /// has several, the highest one.
    pub fn blk_view_tall_add(view: *mut blk_view, start: u64, end: u64, height: u32, added: *mut blk_mark) -> blk_result;
}
extern "C" {
    /// BLK_NOTHING_TO_DO if it is not there by now.
    pub fn blk_view_tall_remove(view: *mut blk_view, tall: blk_mark) -> blk_result;
}
/// What is under a pixel.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_view_hit {
    /// sizeof(blk_view_hit)
    pub size: u32,
    /// For the commands of the mouse, with `place`.
    pub aside: u32,
    /// The closest one of the row. Under the last row, or out of the screen under it or at its
    /// right, the end of the row. Over the first one, or out of the screen over it or at its left,
    /// the start: as Monaco.
    pub place: u64,
    /// The visible column, for column selection.
    pub visible: u32,
    pub row: u32,
    pub line: u32,
    /// It is after the last letter of the row.
    pub is_past_row: u32,
    /// Below the last row.
    pub is_past_end: u32,
    /// `zone` is there, and `place` is of the row after it.
    pub is_in_zone: u32,
    pub zone: blk_mark,
}
sized!(blk_view_hit);
extern "C" {
    /// Pixels from the top left corner of the screen, which may be outside of it. BLK_NEEDS_WIDTHS as
    /// `blk_view_frame`.
    pub fn blk_view_hit_get(view: *mut blk_view, x: i32, y: i32, hit: *mut blk_view_hit) -> blk_result;
}
/// Where a place of the text is, in pixels from the start of everything. `aside` is zero for the
/// usual side of a cut, or the one of a cursor or of a hit.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_view_box {
    /// sizeof(blk_view_box)
    pub size: u32,
    pub left: u32,
    pub top: u64,
    pub height: u32,
    pub row: u32,
    /// BLK_BOX_...
    pub flags: u32,
    pub reserved: u32,
}
sized!(blk_view_box);
/// The letter after the place, or the last one at the end of its row, goes from right to left. So it
/// starts at its right side. Where letters of both kinds meet there are two places on the screen,
/// and the box is the one at the left, as in Monaco.
pub const BLK_BOX_IS_FROM_RIGHT: u32 = 1;
/// Its line does, whatever the letter: the left arrow goes on.
pub const BLK_BOX_LINE_FROM_RIGHT: u32 = 2;
extern "C" {
    /// BLK_NEEDS_WIDTHS as `blk_view_frame`.
    pub fn blk_view_box_get(view: *mut blk_view, place: u64, aside: u32, r#box: *mut blk_view_box) -> blk_result;
}
/// What a screen reader has around the main cursor, as `SimplePagedScreenReaderStrategy` of Monaco:
/// the page of rows where its selection starts and the one where it ends. The app reads the text
/// from the document, and speaks to the system. What each command added or removed is in
/// `blk_document_changes`, and a snapshot from before it still has what is not there any more.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_reader_page {
    /// sizeof(blk_reader_page)
    pub size: u32,
    /// In the page, before the row where the selection starts.
    pub rows_before: u32,
    /// Of the text of the page.
    pub start: u64,
    pub end: u64,
    /// The main one. It is inside.
    pub selection: blk_selection,
    /// The pages in the middle of a long selection, which Monaco changes for three dots. Two equal
    /// places if there is nothing to skip.
    pub skipped_start: u64,
    pub skipped_end: u64,
    /// 1 when the selection ends in an empty last line. A reader is there only if the app gives it
    /// one line break more, after the text.
    pub is_last_line_empty: u32,
    pub reserved: u32,
}
sized!(blk_reader_page);
extern "C" {
    /// `rows` is `accessibilityPageSize`, which is 10 in Monaco. BLK_INVALID if it is zero, and
    /// BLK_NEEDS_WIDTHS as `blk_view_frame`.
    pub fn blk_view_reader_page(view: *mut blk_view, rows: u32, page: *mut blk_reader_page) -> blk_result;
}
/// Bytes of a row. In a frame, none of them is after the `bytes` of its row: what is after the cut
/// of one with BLK_FRAME_ROW_IS_CUT is not there, and its decorations and its selections go on.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_row_range {
    pub start: u32,
    pub end: u32,
}
plain!(blk_row_range);
/// Of its line.
pub const BLK_FRAME_ROW_IS_LAST: u32 = 1;
/// It has more letters, which are not here.
pub const BLK_FRAME_ROW_IS_CUT: u32 = 2;
/// It has no colours yet.
pub const BLK_FRAME_ROW_IS_LATE: u32 = 4;
/// It has letters with BLK_DECORATION_MOVES_LETTERS, so where they are is what the app paints.
pub const BLK_FRAME_ROW_MOVES_LETTERS: u32 = 8;
/// The empty line after the last line break, whose number `renderFinalNewline` may hide.
pub const BLK_FRAME_ROW_IS_FINAL: u32 = 16;
/// It has letters from right to left. `blk_view_runs` says where they are, and its `start_width` and
/// its `width` are its left and its right side on the screen.
pub const BLK_FRAME_ROW_IS_ORDERED: u32 = 32;
/// Its line goes from right to left, against the right side of the screen. It is ordered too.
pub const BLK_FRAME_ROW_FROM_RIGHT: u32 = 64;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_frame_row {
    /// Another number only if what is painted in the row changed.
    pub stamp: u64,
    /// Pixels from the start of everything, as `scroll_top`.
    pub top: u64,
    pub height: u32,
    pub row: u32,
    pub line: u32,
    /// The number of its line is only in the first one.
    pub row_in_line: u32,
    /// Units of the blanks before it, if it is not the first one of its line.
    pub start_width: u64,
    /// The visible width of its line before it, in units, for the tabs.
    pub width_before: u64,
    /// Units from the start of the text to its end, with the blanks before.
    pub width: u64,
    /// Where its letters start in `text` of the frame.
    pub text: u32,
    pub bytes: u32,
    /// The first one, in `pieces` of the frame.
    pub pieces: u32,
    pub pieces_count: u32,
    /// The same, the ones that are painted first at the start.
    pub decorations: u32,
    pub decorations_count: u32,
    /// BLK_FRAME_ROW_...
    pub flags: u32,
    pub reserved: u32,
}
plain!(blk_frame_row);
/// Blanks that are shown.
pub const BLK_PIECE_BLANKS: u32 = 1;
/// A control character that is shown.
pub const BLK_PIECE_CONTROL: u32 = 2;
/// It has no letters, and its looks say what goes before a place, after it, or in the room there.
pub const BLK_PIECE_BEFORE: u32 = 4;
pub const BLK_PIECE_AFTER: u32 = 8;
pub const BLK_PIECE_WIDTH: u32 = 16;
pub const BLK_PIECE_NO_TYPE: u32 = 4294967295;
/// Some letters of a row that are painted in one way.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_row_piece {
    pub range: blk_row_range,
    /// The type of its colour (`blk_document_colours_type`), or BLK_PIECE_NO_TYPE.
    pub token: u32,
    /// BLK_PIECE_...
    pub flags: u32,
    /// The first one, in `looks` of the frame.
    pub looks: u32,
    pub looks_count: u32,
    /// What each layer of given tokens says of it, or BLK_PIECE_NO_TYPE (`blk_view_given_set`).
    pub given: [u32; BLK_GIVEN_LAYERS as usize],
}
plain!(blk_row_piece);
/// It starts in this row, and not in one before.
pub const BLK_ROW_STARTS: u32 = 1;
pub const BLK_ROW_ENDS: u32 = 2;
/// Its flags say that it is not painted over a comment or a string, and it is over one.
pub const BLK_ROW_IS_HIDDEN: u32 = 4;
/// The part of a decoration that is in a row.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_row_decoration {
    pub range: blk_row_range,
    pub decoration: blk_decoration,
    /// BLK_ROW_...
    pub row_flags: u32,
}
plain!(blk_row_decoration);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_frame_zone {
    pub zone: blk_mark,
    pub look: u32,
    pub height: u32,
    /// As the one of a row.
    pub top: u64,
}
plain!(blk_frame_zone);
/// The part of a selection that is in a row.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_frame_selection {
    /// As `blk_editor_selections` gives them: the main one is zero.
    pub selection: u32,
    /// Of `rows` of the frame.
    pub row: u32,
    pub range: blk_row_range,
    /// BLK_ROW_STARTS and BLK_ROW_ENDS. Without the second one it goes on.
    pub row_flags: u32,
}
plain!(blk_frame_selection);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_frame_cursor {
    pub selection: u32,
    /// Of `rows` of the frame.
    pub row: u32,
    /// A byte of the row.
    pub at: u32,
}
plain!(blk_frame_cursor);
/// What is on the screen. All of it is valid until the next frame, whatever happens to the text.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_frame {
    /// sizeof(blk_frame)
    pub size: u32,
    /// Things that did not fit. Letters are lost only in a row that is cut. One without room for its
    /// width (`letters_max`) counts too, and its row may be wider or narrower than it says. So does
    /// a row whose line has no colours because the lexer had no room for the state after it.
    pub left_out: u32,
    /// Pixels.
    pub scroll_top: u64,
    pub scroll_left: u32,
    /// Some colours or brackets are not the right ones yet: the next frames go on. It is only of the
    /// lines on the screen. The pair of a bracket may be in others, whose colours changed too: it is
    /// right in the frame after `blk_document_colours_run` answers 1.
    pub is_late: u32,
    pub rows_count: u32,
    pub text_bytes: u32,
    pub pieces_count: u32,
    pub looks_count: u32,
    pub decorations_count: u32,
    pub zones_count: u32,
    pub selections_count: u32,
    pub cursors_count: u32,
    pub rows: *const blk_frame_row,
    /// The letters of the rows, with their hints.
    pub text: *const u8,
    pub pieces: *const blk_row_piece,
    pub looks: *const u32,
    pub decorations: *const blk_row_decoration,
    pub zones: *const blk_frame_zone,
    pub selections: *const blk_frame_selection,
    pub cursors: *const blk_frame_cursor,
    /// Of `left_out`, the letters without room for their width: `blk_view_widths_missing` says what
    /// to do. A letter counts each time that it is there.
    pub widths_left_out: u32,
    pub reserved: u32,
}
sized!(blk_frame);
extern "C" {
    /// Makes the next frame. A row that did not change is not made again, and keeps its stamp.
    /// BLK_NEEDS_WIDTHS if some letter has no width: the last frame is still valid then, and the app
    /// gives the ones that are missing and asks again.
    pub fn blk_view_frame(view: *mut blk_view, frame: *mut blk_frame) -> blk_result;
}
/// A letter of a row as a person sees it, with all that is joined to it. A hint that has a width of
/// its own is only one, maybe without bytes.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_row_letter {
    pub range: blk_row_range,
    /// Units, as the `width` of a row.
    pub left: u64,
    pub right: u64,
}
plain!(blk_row_letter);
extern "C" {
    /// Where the letters of a row are, for an app that paints them with a font: it splits no text, and
    /// needs no table of Unicode. `row` is the one of a `blk_frame_row`, and the text is the one of now,
    /// so it goes with the frame that was just made. Copies as many as fit from the one number `first`
    /// on, and `*count` is how many the row has up to `row_bytes_max`. It reads all of the row, so an
    /// app asks again only for a row with another stamp. BLK_INVALID if there is no such row.
    /// BLK_NEEDS_WIDTHS as `blk_view_frame`, for the letters that the frame left out.
    pub fn blk_view_letters(view: *mut blk_view, row: u32, first: u32, letters: *mut blk_row_letter, letters_max: u32, count: *mut u32) -> blk_result;
}
/// Letters of a row that are together in the text and on the screen, and go to one side.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_row_run {
    pub range: blk_row_range,
    /// Units, as the `width` of a row.
    pub left: u64,
    pub right: u64,
    /// Of Unicode (UAX #9). They go from right to left if it is odd.
    pub level: u32,
    pub reserved: u32,
}
plain!(blk_row_run);
extern "C" {
    /// The runs of a row, from the left of the screen, for an app that shapes the letters: a font joins
    /// letters inside of a run, and never two runs. `row`, `first`, `*count` and what it answers are as
    /// in `blk_view_letters`. A row that is not BLK_FRAME_ROW_IS_ORDERED is one run, and an app does not
    /// need to ask.
    pub fn blk_view_runs(view: *mut blk_view, row: u32, first: u32, runs: *mut blk_row_run, runs_max: u32, count: *mut u32) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_row_box {
    /// Units, as the `width` of a row.
    pub left: u64,
    pub right: u64,
}
plain!(blk_row_box);
extern "C" {
    /// Where some letters of a row are, as the ones of a selection or of a decoration: several boxes if
    /// it goes to both sides, from the left, and two that touch are one. Letters without width, as the
    /// marks of direction, have none. The bytes are the ones of a `blk_row_range`, and what is after the
    /// end of the row counts as its end. The rest is as in `blk_view_runs`.
    pub fn blk_view_boxes(view: *mut blk_view, row: u32, range: blk_row_range, boxes: *mut blk_row_box, boxes_max: u32, count: *mut u32) -> blk_result;
}
/// Pixels of a ruler.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_ruler_part {
    pub from: u32,
    pub to: u32,
}
plain!(blk_ruler_part);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_ruler_mark {
    pub part: blk_ruler_part,
    pub look: u32,
    pub order: i32,
    pub lane: u32,
}
plain!(blk_ruler_mark);
extern "C" {
    /// All the text in the pixels next to the scroll bar, with a mark where the decorations with
    /// BLK_PAINT_RULER are, the ones that are painted first at the start. A mark has `height_min` pixels
    /// at least, which is not zero. Copies as many as fit, and answers how many there are. It changes
    /// with the decorations and with the height of everything. With thousands of marks it takes longer
    /// than a frame, so an app may ask for it some time after an edit, and not before each frame. While
    /// a frame `is_late` the marks of the brackets beside a cursor may be the ones of before: the app
    /// asks for it again after one that is not.
    pub fn blk_view_ruler(view: *mut blk_view, height: u32, height_min: u32, marks: *mut blk_ruler_mark, marks_max: u32) -> u32;
}
extern "C" {
    /// How many glyphs are side by side in the margin of some line, one at least, and in `always` a bit
    /// for each lane that every line has.
    pub fn blk_view_lanes(view: *const blk_view, always: *mut u32) -> u32;
}
extern "C" {
    /// A bit for each lane of a line. Zero is the one in the center.
    pub fn blk_view_lanes_at(view: *const blk_view, line: u32, always: u32) -> u32;
}
/// The box of find over an editor: what it searches, the matches, and the commands of its buttons.
/// One box is enough for all the editors of an app, because it goes from one to another.
///
/// Nothing looks at all the text in one call. What a command starts goes on in `blk_finding_step`,
/// which the app calls in each frame until there is nothing left. While a search goes on, the old
/// matches are still there.
#[repr(C)]
pub struct blk_finding {
    _inside: [u8; 0],
    _alone: Alone,
}
/// How each part is painted. One with no `paint` is not, and a glyph in the margin is not for them.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_finding_looks {
    pub r#match: blk_decoration,
    /// The one that the editor selected.
    pub current: blk_decoration,
    /// Its lines, usually with BLK_DECORATION_WHOLE_LINE.
    pub current_line: blk_decoration,
    /// Each part where it searches, if it is not all the text.
    pub scope: blk_decoration,
}
plain!(blk_finding_looks);
/// Zero is the usual limit.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_finding_options {
    /// sizeof(blk_finding_options)
    pub size: u32,
    /// Of what is searched, and of what is written instead: 16 KiB.
    pub text_bytes_max: u32,
    pub allocator: blk_allocator,
    /// That it shows of each part where it searches: 19,999.
    pub matches_max: u32,
    /// Of all the parts together, and not less than the one above.
    pub shown_max: u32,
    /// Parts where it searches: 64.
    pub scopes_max: u32,
    /// Of one step that replaces all, not above the editor's: 16,384.
    pub edits_max: u32,
    /// That one step writes, or one match: 1 MiB.
    pub written_bytes_max: u32,
    /// Of selecting all, with the one of before: 10,000.
    pub selections_max: u32,
    pub looks: blk_finding_looks,
}
sized!(blk_finding_options);
extern "C" {
    /// **Allocates**, once. It is closed.
    pub fn blk_finding_create(options: *const blk_finding_options, finding: *mut *mut blk_finding) -> blk_result;
}
extern "C" {
    /// It is closed first if it is open. The views that show it leave it before.
    pub fn blk_finding_destroy(finding: *mut blk_finding);
}
extern "C" {
    /// Goes over an editor, which lives until the box is closed. It searches nothing yet.
    /// BLK_NOTHING_TO_DO if it is already open, BLK_INVALID if `edits_max` is more than the one of the
    /// editor, and BLK_LIMIT_REACHED if too many objects follow the document. While it is closed, the
    /// ones below that look for something, go or replace are BLK_INVALID.
    pub fn blk_finding_open(finding: *mut blk_finding, editor: *mut blk_editor) -> blk_result;
}
extern "C" {
    /// Forgets the matches and the parts where it searches. What was replaced already stays.
    pub fn blk_finding_close(finding: *mut blk_finding);
}
/// The text is a pattern of JavaScript, with the flags `gmu`.
pub const BLK_FINDING_REGEX: u32 = 1;
pub const BLK_FINDING_WHOLE_WORD: u32 = 2;
pub const BLK_FINDING_MATCHING_CASE: u32 = 4;
/// `preserveCase`: what is written has the case of the match.
pub const BLK_FINDING_KEEPING_CASE: u32 = 8;
/// After the last match comes the first one.
pub const BLK_FINDING_LOOPING: u32 = 16;
/// If it searches again, the cursor goes to the first match.
pub const BLK_FINDING_MOVING: u32 = 32;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_finding_asked {
    /// sizeof(blk_finding_asked)
    pub size: u32,
    /// BLK_FINDING_...
    pub flags: u32,
    /// With `\n` in each line break.
    pub text: blk_piece,
    /// With any line breaks: the document keeps `\n` for each of them.
    pub replacement: blk_piece,
}
sized!(blk_finding_asked);
extern "C" {
    /// What is written in the box now. It searches again only if that may find something else.
    /// BLK_LIMIT_REACHED if a text is too long, and BLK_BUSY while all is replaced.
    pub fn blk_finding_change(finding: *mut blk_finding, asked: *const blk_finding_asked) -> blk_result;
}
extern "C" {
    /// Searches only in these parts, or in all the text with none. `flags` is BLK_FINDING_MOVING or
    /// zero, as below. A part of several lines takes them whole, without the last one if it ends where
    /// that one starts. BLK_LIMIT_REACHED with more than `scopes_max`, BLK_BUSY while all is replaced,
    /// and BLK_INVALID for a part that is not of the text, or before `blk_finding_open`. Nothing changes
    /// then.
    pub fn blk_finding_scopes_set(finding: *mut blk_finding, scopes: *const blk_range, count: u32, flags: u32) -> blk_result;
}
/// An empty selection does not count, and a line break alone does not take its line. So does the
/// button of Monaco, and not `autoFindInSelection`.
pub const BLK_FINDING_TRIMMED: u32 = 64;
extern "C" {
    /// Searches only in the selections. BLK_NOTHING_TO_DO if they are empty.
    pub fn blk_finding_scopes_take(finding: *mut blk_finding, flags: u32) -> blk_result;
}
/// Also a selection of several lines.
pub const BLK_SEED_MULTIPLE: u32 = 1;
/// Nothing for a cursor alone. Or else, the word where it is.
pub const BLK_SEED_ONLY_TAKEN: u32 = 2;
/// For a box with BLK_FINDING_REGEX: a pattern of that same text.
pub const BLK_SEED_REGEX: u32 = 4;
extern "C" {
    /// Copies what a box takes from the first selection when it opens, and says how long it is.
    /// BLK_NOTHING_TO_DO if there is nothing, and BLK_LIMIT_REACHED if it does not fit.
    pub fn blk_editor_seed(editor: *mut blk_editor, flags: u32, text: *mut u8, text_max: u32, text_bytes: *mut u32) -> blk_result;
}
/// Again, some time after an edit. Monaco waits 100 ms.
pub const BLK_FINDING_SEARCH: u32 = 0;
pub const BLK_FINDING_NEXT: u32 = 1;
pub const BLK_FINDING_PREVIOUS: u32 = 2;
/// To a match by its number, from zero.
pub const BLK_FINDING_GO: u32 = 3;
pub const BLK_FINDING_REPLACE: u32 = 4;
/// Nobody else edits the document until it ends.
pub const BLK_FINDING_REPLACE_ALL: u32 = 5;
pub const BLK_FINDING_SELECT_ALL: u32 = 6;
extern "C" {
    /// Starts a command, and `index` is only of BLK_FINDING_GO. BLK_BUSY if there is something else to
    /// finish, and BLK_NOTHING_TO_DO if the editor is read only. It uses the matches of the last search:
    /// after an edit the app searches first, or replacing all may do nothing because there were none.
    /// Replacing all takes a snapshot until it ends: BLK_LIMIT_REACHED if the document has 16 already.
    pub fn blk_finding_do(finding: *mut blk_finding, command: u32, index: u32) -> blk_result;
}
extern "C" {
    /// The app calls it after a command of the editor that was not of the box: the next search while
    /// somebody writes in it starts from the cursor. BLK_BUSY while all is replaced.
    pub fn blk_finding_moved(finding: *mut blk_finding) -> blk_result;
}
extern "C" {
    /// Goes on for `work` steps, more or less, and answers 1 when there is nothing left. A step takes
    /// some 10 to 50 nanoseconds, whatever is searched: it is one of a pattern, or 256 bytes of a text,
    /// and each match takes a few of them. So 10,000 are less than half a millisecond. Two things may be
    /// longer, and the call ends after them: writing up to `edits_max` matches, when all are replaced,
    /// and selecting up to `selections_max`.
    pub fn blk_finding_step(finding: *mut blk_finding, work: u32) -> u32;
}
/// There are more matches than the ones that it shows.
pub const BLK_FINDING_IS_CUT: u32 = 1;
/// From where the cursor is, once `blk_finding_moved` says that it moved. Without
/// BLK_FINDING_LOOPING only if there is a match in that direction, or if it is cut: then it always
/// goes around the text.
pub const BLK_FINDING_CAN_GO_NEXT: u32 = 2;
pub const BLK_FINDING_CAN_GO_BACK: u32 = 4;
pub const BLK_FINDING_HAS_SCOPES: u32 = 8;
/// There are steps left.
pub const BLK_FINDING_IS_BUSY: u32 = 16;
pub const BLK_PATTERN_GOOD: u32 = 0;
/// JavaScript does not take it either.
pub const BLK_PATTERN_WRONG: u32 = 1;
/// JavaScript takes it, and this does not.
pub const BLK_PATTERN_UNKNOWN: u32 = 2;
/// It has no room.
pub const BLK_PATTERN_TOO_LARGE: u32 = 3;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_finding_state {
    /// sizeof(blk_finding_state)
    pub size: u32,
    /// BLK_FINDING_IS_CUT and the ones after it.
    pub flags: u32,
    /// Matches.
    pub count: u32,
    /// The number of the one where the last search or command left the cursor, from
    /// one, or of the last one before it. Zero is none.
    pub at: u32,
    /// BLK_PATTERN_...
    pub pattern: u32,
    /// Lines that may have more matches: the pattern takes too long there, or needs too much room.
    pub lines_left: u32,
    /// Matches that did not fit when all were selected.
    pub left_out: u32,
    /// How the last command ended. BLK_BUSY if somebody edited before it did, or changed what ends a
    /// word, or made the editor read only before all was replaced: then nothing was.
    /// BLK_LIMIT_REACHED if something had no room: replacing all is all or nothing, so the text is
    /// as it was, and `missing_bytes` says how much to reserve, or zero if that does not help: the
    /// texts do not fit in the box, or its edits in `undo_steps_max` of the document.
    /// BLK_SNAPSHOT_HOLDS_MEMORY only for a snapshot of the app.
    pub result: blk_result,
    pub missing_bytes: u64,
    /// Of the document, as `blk_answer`.
    pub undo_forgotten: u32,
    /// Zero.
    pub reserved: u32,
}
sized!(blk_finding_state);
extern "C" {
    /// BLK_NOTHING_TO_DO while it is closed.
    pub fn blk_finding_get(finding: *const blk_finding, state: *mut blk_finding_state) -> blk_result;
}
extern "C" {
    /// Where a match is now, by its number from zero. BLK_NOTHING_TO_DO if there is no such match.
    pub fn blk_finding_match(finding: *const blk_finding, index: u32, r#match: *mut blk_range) -> blk_result;
}
extern "C" {
    /// The box whose matches a view paints, or NULL for none. They are in its frames and in its ruler as
    /// decorations, while the box is open over the editor of the view.
    pub fn blk_view_finding_set(view: *mut blk_view, finding: *mut blk_finding);
}
/// How each line of a document starts: how deep it is, and whether it has anything else. Folds and
/// guides need nothing else of the text. One is enough for all the editors of a document that have
/// the same `tab_size`. It has the one of the last editor that took it or changed its settings, for
/// all of them, so an editor with another size needs its own.
#[repr(C)]
pub struct blk_document_indents {
    _inside: [u8; 0],
    _alone: Alone,
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_document_indents_options {
    /// sizeof(blk_document_indents_options)
    pub size: u32,
    /// The ones after them have no folds. Zero is one for each 16 bytes of
    /// the longest text that the document may have, and 1,024 more.
    pub lines_max: u32,
    /// A longer line is not looked at for `#region`. Zero is 16 KiB, and
    /// less than that is BLK_INVALID.
    pub line_bytes_max: u32,
    /// Of `languages`, or BLK_LANGUAGE_UNKNOWN.
    pub language: u32,
    pub allocator: blk_allocator,
    /// It lives longer.
    pub document: *mut blk_document,
    /// The same. For its regions, and whether blank lines belong to
    /// what is above them. Or NULL.
    pub languages: *const blk_languages,
    pub reserved: u64,
}
sized!(blk_document_indents_options);
extern "C" {
    /// **Allocates**, once, 4.2 bytes for each line, and 100 KiB. It reads nothing yet.
    pub fn blk_document_indents_create(options: *const blk_document_indents_options, indents: *mut *mut blk_document_indents) -> blk_result;
}
extern "C" {
    /// After the editors that use it.
    pub fn blk_document_indents_destroy(indents: *mut blk_document_indents);
}
extern "C" {
    /// Reads up to so many lines more, and at least 1,024. One if there are none left. An edit reads
    /// what it touches, so later there is nearly always nothing to do.
    pub fn blk_document_indents_run(indents: *mut blk_document_indents, lines: u32) -> u32;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_document_indents_info {
    /// sizeof(blk_document_indents_info)
    pub size: u32,
    /// How these lines start, the first ones, is known.
    pub lines_known: u32,
    /// The ones after these have no room.
    pub lines_max: u32,
    /// 1 if the lines after the known ones have none. `blk_document_reserve`
    /// makes room for them.
    pub is_full: u32,
}
sized!(blk_document_indents_info);
extern "C" {
    pub fn blk_document_indents_info_get(indents: *const blk_document_indents, info: *mut blk_document_indents_info) -> blk_result;
}
extern "C" {
    /// Another language of the same ones.
    pub fn blk_document_indents_language_set(indents: *mut blk_document_indents, language: u32) -> blk_result;
}
extern "C" {
    /// The folds and the guides of an editor use them. NULL for none, which is not possible while the
    /// editor has folds: others, or none, are BLK_BUSY then. The tab of the editor is theirs too, and of
    /// the other editors that use them.
    pub fn blk_editor_indents_set(editor: *mut blk_editor, indents: *mut blk_document_indents) -> blk_result;
}
/// What can be folded in an editor, and what is folded: `FoldingController`. If the editor has a
/// view, it hides the lines, and the selections go out of them.
#[repr(C)]
pub struct blk_folds {
    _inside: [u8; 0],
    _alone: Alone,
}
/// Without `folding`: there are none.
pub const BLK_FOLDS_OFF: u32 = 1;
/// The app gives them, as a server does. `foldingStrategy`.
pub const BLK_FOLDS_HAS_RANGES: u32 = 2;
/// `foldingImportsByDefault`.
pub const BLK_FOLDS_FOLDS_IMPORTS: u32 = 4;
/// `unfoldOnClickAfterEndOfLine`.
pub const BLK_FOLDS_OPENS_AFTER_END: u32 = 8;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_folds_options {
    /// sizeof(blk_folds_options)
    pub size: u32,
    /// BLK_FOLDS_OFF and the ones after it.
    pub flags: u32,
    /// `foldingMaximumRegions`. Zero is 5,000.
    pub limit: u32,
    /// What `limit` may be later. Zero is the same. Up to 65,000. To hide all
    /// of them, `spans_max` of the view is twice this and what it was.
    pub limit_max: u32,
    /// Besides them, the ones made by hand or that nobody finds now. Zero is
    /// 500, and with `limit_max` they are up to 65,534.
    pub kept_max: u32,
    pub reserved: u32,
    pub allocator: blk_allocator,
    /// It lives longer, and it has `blk_editor_indents_set`.
    pub editor: *mut blk_editor,
}
sized!(blk_folds_options);
extern "C" {
    /// **Allocates**, once. BLK_BUSY if the editor has them, BLK_INVALID if it has no indentation.
    pub fn blk_folds_create(options: *const blk_folds_options, folds: *mut *mut blk_folds) -> blk_result;
}
extern "C" {
    /// Everything that was folded opens. Before the editor, and before or after its view.
    pub fn blk_folds_destroy(folds: *mut blk_folds);
}
extern "C" {
    /// With another limit, or when they are turned off or on, all of them are forgotten, as in Monaco.
    /// BLK_BUSY while a command of the editor is open, and BLK_INVALID above `limit_max`.
    pub fn blk_folds_settings_set(folds: *mut blk_folds, flags: u32, limit: u32) -> blk_result;
}
extern "C" {
    /// The flags that they have now. `limit` may be NULL.
    pub fn blk_folds_settings_get(folds: *const blk_folds, limit: *mut u32) -> u32;
}
/// Until the text changes.
pub const BLK_FOLDS_DONE: u32 = 0;
/// There are more steps.
pub const BLK_FOLDS_MORE: u32 = 1;
/// `blk_folds_give`, for the text as it is now.
pub const BLK_FOLDS_NEEDS_RANGES: u32 = 2;
extern "C" {
    /// A part of the work after an edit, less than a millisecond, but for the last one with thousands of
    /// cursors, which looks at each one of them. Until then, the folds move with the text. BLK_BUSY
    /// while a command of the editor is open.
    pub fn blk_folds_step(folds: *mut blk_folds, state: *mut u32) -> blk_result;
}
/// Nobody knows what it is.
pub const BLK_FOLD_PLAIN: u32 = 0;
pub const BLK_FOLD_COMMENT: u32 = 1;
pub const BLK_FOLD_IMPORTS: u32 = 2;
pub const BLK_FOLD_REGION: u32 = 3;
/// From here to 255, of the app.
pub const BLK_FOLD_OWN: u32 = 4;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_fold_given {
    pub start_line: u32,
    /// The last one. Without more lines than the first one, it is left out.
    pub end_line: u32,
    /// The core writes here.
    pub reserved: u32,
    /// BLK_FOLD_PLAIN, or one of the ones after it.
    pub kind: u32,
}
plain!(blk_fold_given);
extern "C" {
    /// The ranges for one version of the document, which are put in order where they are. With NULL the
    /// app has none, and then the indentation says them. BLK_NOTHING_TO_DO if the document has another
    /// version now, and the next step asks again, or if folding is off. BLK_INVALID if they were made
    /// without BLK_FOLDS_HAS_RANGES.
    pub fn blk_folds_give(folds: *mut blk_folds, document_version: u64, ranges: *mut blk_fold_given, count: u32) -> blk_result;
}
extern "C" {
    /// The app has other ranges for the same text: the next step asks for them.
    pub fn blk_folds_forget_given(folds: *mut blk_folds);
}
pub const BLK_FOLDS_ALL_LEVELS: u32 = u32::MAX;
/// The commands of `folding.ts`. `levels` is only of the ones that say it, and zero is the usual.
/// With `levels`, that many inside. Without them, the closest
/// one that is open.
pub const BLK_FOLDS_DO_FOLD: u32 = 0;
/// `levels`: 1.
pub const BLK_FOLDS_DO_UNFOLD: u32 = 1;
/// `levels` of the ones around: 1.
pub const BLK_FOLDS_DO_FOLD_UP: u32 = 2;
/// The same.
pub const BLK_FOLDS_DO_UNFOLD_UP: u32 = 3;
/// `levels`: 1.
pub const BLK_FOLDS_DO_TOGGLE: u32 = 4;
/// The ones of one level, `levels`: 1. Not around the lines.
pub const BLK_FOLDS_DO_FOLD_LEVEL: u32 = 5;
pub const BLK_FOLDS_DO_FOLD_ALL: u32 = 6;
pub const BLK_FOLDS_DO_UNFOLD_ALL: u32 = 7;
/// `foldAllExcept`.
pub const BLK_FOLDS_DO_FOLD_REST: u32 = 8;
/// `unfoldAllExcept`.
pub const BLK_FOLDS_DO_UNFOLD_REST: u32 = 9;
pub const BLK_FOLDS_DO_FOLD_COMMENTS: u32 = 10;
pub const BLK_FOLDS_DO_FOLD_REGIONS: u32 = 11;
pub const BLK_FOLDS_DO_UNFOLD_REGIONS: u32 = 12;
pub const BLK_FOLDS_DO_TOGGLE_IMPORTS: u32 = 13;
/// From what is selected: `createFoldingRangeFromSelection`.
pub const BLK_FOLDS_DO_MAKE: u32 = 14;
/// `removeManualFoldingRanges`. After it there are steps left.
pub const BLK_FOLDS_DO_REMOVE_MADE: u32 = 15;
/// The cursor goes where another one starts, and what hides that line opens.
pub const BLK_FOLDS_DO_GO_PARENT: u32 = 16;
pub const BLK_FOLDS_DO_GO_PREVIOUS: u32 = 17;
pub const BLK_FOLDS_DO_GO_NEXT: u32 = 18;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_folds_command {
    /// sizeof(blk_folds_command)
    pub size: u32,
    /// BLK_FOLDS_DO_...
    pub kind: u32,
    /// Or BLK_FOLDS_ALL_LEVELS, for the recursive ones.
    pub levels: u32,
    /// Zero for the lines where the selections start.
    pub lines_count: u32,
    /// In order, and all of them in the text.
    pub lines: *const u32,
}
sized!(blk_folds_command);
extern "C" {
    /// BLK_BUSY if there are steps left, or while a command of the editor is open: the app ends them
    /// and asks again. BLK_NOTHING_TO_DO if everything was already so. BLK_LIMIT_REACHED if some range
    /// made by hand had no room. After it, the main selection is seen.
    pub fn blk_folds_do(folds: *mut blk_folds, command: *const blk_folds_command) -> blk_result;
}
/// A click with the mouse, on the arrow of a line or after its text.
pub const BLK_FOLDS_PRESS_ICON: u32 = 0;
/// After the last letter, and just there.
pub const BLK_FOLDS_PRESS_END: u32 = 1;
/// Further away, where there is nothing.
pub const BLK_FOLDS_PRESS_AFTER: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_folds_press {
    /// sizeof(blk_folds_press)
    pub size: u32,
    pub line: u32,
    /// BLK_FOLDS_PRESS_...
    pub r#where: u32,
    /// With Alt: the ones that are not around it nor inside of it.
    pub is_around: u32,
    /// With Shift, or with the middle button.
    pub is_recursive: u32,
}
sized!(blk_folds_press);
extern "C" {
    /// It answers as `blk_folds_do`.
    pub fn blk_folds_press_do(folds: *mut blk_folds, press: *const blk_folds_press) -> blk_result;
}
extern "C" {
    /// Opens what hides the place where some selection starts. Monaco does it 200 ms after the cursors
    /// moved. BLK_NOTHING_TO_DO if nothing hides it. BLK_BUSY as `blk_folds_do`: after an edit there are
    /// steps left, so the app ends them and asks again.
    pub fn blk_folds_reveal(folds: *mut blk_folds) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_folds_info {
    /// sizeof(blk_folds_info)
    pub size: u32,
    /// Ranges that there are.
    pub count: u32,
    /// How many there would be without a limit.
    pub found: u32,
    /// Of the ones that were kept: they had no room.
    pub left_out: u32,
    /// Ranges that the view could not hide or show.
    pub hidden_left_out: u32,
    /// There are steps left.
    pub is_stale: u32,
    /// BLK_FOLDS_FOLDS_IMPORTS did it already. It does it once.
    pub has_folded_imports: u32,
    pub reserved: u32,
    /// It goes up when something that is shown changes, but for an edit.
    pub version: u64,
}
sized!(blk_folds_info);
extern "C" {
    pub fn blk_folds_info_get(folds: *const blk_folds, info: *mut blk_folds_info) -> blk_result;
}
/// From the indentation, or from the app.
pub const BLK_FOLD_FOUND: u32 = 0;
/// By hand.
pub const BLK_FOLD_MADE: u32 = 1;
/// It was folded, and nobody finds it now.
pub const BLK_FOLD_RECOVERED: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_fold {
    /// It is always seen.
    pub start_line: u32,
    /// The last one that it hides.
    pub end_line: u32,
    /// BLK_FOLD_PLAIN, or one of the ones after it.
    pub kind: u32,
    /// BLK_FOLD_FOUND, or one of the ones after it.
    pub source: u32,
    pub is_collapsed: u32,
}
plain!(blk_fold);
extern "C" {
    /// They are in order of their first line, and no two have the same one. Each one hides some line.
    /// Only while `is_stale` they are as an edit left them: one may have a single line, which hides
    /// nothing, start where another one does, or be after one that starts later. And after thousands of
    /// edits that join or move lines without a step, only the ones that a step keeps are there: what is
    /// folded, and what a person made.
    pub fn blk_folds_get(folds: *const blk_folds, at: u32, fold: *mut blk_fold) -> blk_result;
}
extern "C" {
    /// The number of the first one that starts at a line or after it, or how many there are, to go over
    /// the ones of some lines. It is zero if an edit left them out of order.
    pub fn blk_folds_from(folds: *const blk_folds, line: u32) -> u32;
}
extern "C" {
    /// The one that starts in a line and hides some other, as for the arrow of a row on the screen and
    /// for a click on it, at any moment. BLK_NOTHING_TO_DO if there is none, and `*fold` stays.
    pub fn blk_folds_at_line(folds: *const blk_folds, line: u32, fold: *mut blk_fold) -> blk_result;
}
/// One that is folded or was made by hand, to keep it from one session to the next.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_fold_saved {
    pub start_line: u32,
    pub end_line: u32,
    /// Of its second line and its last one, or 0 if nobody knows it.
    pub checksum: i32,
    pub source: u32,
    pub is_collapsed: u32,
}
plain!(blk_fold_saved);
extern "C" {
    /// It answers how many there are, and writes as many as fit.
    pub fn blk_folds_save(folds: *const blk_folds, saved: *mut blk_fold_saved, saved_max: u32) -> u32;
}
extern "C" {
    /// Puts them back in order, if their lines are still the same ones. No cursor moves.
    /// `has_folded_imports` is what the information said when they were saved. BLK_LIMIT_REACHED if some
    /// had no room, and BLK_BUSY, and nothing changes, while a command of the editor is open.
    /// BLK_NOTHING_TO_DO if there is none to put back, as with a count of zero.
    pub fn blk_folds_restore(folds: *mut blk_folds, saved: *const blk_fold_saved, count: u32, has_folded_imports: u32) -> blk_result;
}
/// A range as a language server gives it: lines, and units of UTF-16 of each one.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_unit_range {
    pub line: u32,
    pub start: u32,
    pub line_end: u32,
    pub end: u32,
}
plain!(blk_unit_range);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_unit_edit {
    pub range: blk_unit_range,
    pub text: blk_piece,
}
plain!(blk_unit_edit);
/// What was accepted before, to select it again (`suggestMemory`). One is enough for all the editors
/// of an app, which may save it.
#[repr(C)]
pub struct blk_picks {
    _inside: [u8; 0],
    _alone: Alone,
}
/// `suggestSelection`.
pub const BLK_PICKS_FIRST: u32 = 0;
/// `recentlyUsed`.
pub const BLK_PICKS_RECENT: u32 = 1;
pub const BLK_PICKS_RECENT_BY_PREFIX: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_picks_options {
    /// sizeof(blk_picks_options)
    pub size: u32,
    /// Zero is 300. Up to 65,535. One more takes the oldest third away.
    pub picks_max: u32,
    /// Of all of them. Zero is 16 KiB.
    pub text_bytes_max: u32,
    /// BLK_PICKS_...
    pub selection: u32,
    pub allocator: blk_allocator,
    pub reserved: u64,
}
sized!(blk_picks_options);
extern "C" {
    /// **Allocates**, once. The proposals that use them go first.
    pub fn blk_picks_create(options: *const blk_picks_options, picks: *mut *mut blk_picks) -> blk_result;
}
extern "C" {
    pub fn blk_picks_destroy(picks: *mut blk_picks);
}
extern "C" {
    /// Another way to select forgets all of them, as each way remembers another thing. The same one
    /// changes nothing.
    pub fn blk_picks_selection_set(picks: *mut blk_picks, selection: u32) -> blk_result;
}
extern "C" {
    pub fn blk_picks_selection_get(picks: *const blk_picks) -> u32;
}
/// One, as it is saved.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_pick {
    pub key: blk_piece,
    pub insert: blk_piece,
    pub kind: u32,
    pub reserved: u32,
}
plain!(blk_pick);
extern "C" {
    pub fn blk_picks_count(picks: *const blk_picks) -> u32;
}
extern "C" {
    /// From the oldest one. The texts are valid until the next change.
    pub fn blk_picks_get(picks: *const blk_picks, at: u32, pick: *mut blk_pick) -> blk_result;
}
extern "C" {
    /// Puts back one that was saved, in the same order. One that says nothing is left out. BLK_INVALID,
    /// and nothing changes, with the texts that `blk_picks_get` gave of the same ones: the app copies
    /// them before. The ones of another `blk_picks` are fine.
    pub fn blk_picks_restore(picks: *mut blk_picks, pick: *const blk_pick) -> blk_result;
}
/// The proposals of an editor: when they are asked, which ones match and in what order, which one is
/// selected, and what accepting one does. All of it as Monaco.
///
/// The core asks nobody and has no clock. After anything that the editor does, the app reads
/// `blk_completion_state`: if there is a request, it asks its sources, which may take their time,
/// and gives the answer. If `is_quick`, it calls `blk_completion_tick` after its delay.
#[repr(C)]
pub struct blk_completion {
    _inside: [u8; 0],
    _alone: Alone,
}
pub const BLK_COMPLETION_NONE: u32 = u32::MAX;
pub const BLK_COMPLETION_SOURCES_MAX: u32 = 63;
/// The source of the options of a snippet: the core.
pub const BLK_COMPLETION_CHOICES: u32 = u32::MAX;
pub const BLK_COMPLETION_BLOCKS_MAX: u32 = 64;
/// `suggest.showDeprecated`.
pub const BLK_COMPLETION_DEPRECATED: u32 = 1;
/// `suggestOnTriggerCharacters`.
pub const BLK_COMPLETION_LETTERS: u32 = 2;
/// `acceptSuggestionOnCommitCharacter`.
pub const BLK_COMPLETION_COMMITS: u32 = 4;
/// `suggest.insertMode` is `replace`.
pub const BLK_COMPLETION_REPLACE: u32 = 8;
/// `suggest.filterGraceful`.
pub const BLK_COMPLETION_GRACEFUL: u32 = 16;
/// Without `suggest.matchOnWordStartOnly`.
pub const BLK_COMPLETION_WEAK: u32 = 32;
/// `suggest.reopenOnDelete`.
pub const BLK_COMPLETION_REOPEN: u32 = 64;
/// `suggest.snippetsPreventQuickSuggestions`.
pub const BLK_COMPLETION_QUIET_IN_SNIPPETS: u32 = 128;
/// `suggest.localityBonus`. It needs `near_max`.
pub const BLK_COMPLETION_LOCALITY: u32 = 256;
/// `quickSuggestions`.
pub const BLK_QUICK_OFF: u32 = 0;
pub const BLK_QUICK_ON: u32 = 1;
/// Only as ghost text, which is of the app.
pub const BLK_QUICK_INLINE: u32 = 2;
/// `offWhenInlineCompletions`.
pub const BLK_QUICK_WITHOUT_GHOST: u32 = 3;
/// `snippetSuggestions`.
pub const BLK_SNIPPETS_INLINE: u32 = 0;
pub const BLK_SNIPPETS_TOP: u32 = 1;
pub const BLK_SNIPPETS_BOTTOM: u32 = 2;
pub const BLK_SNIPPETS_NONE: u32 = 3;
/// `suggest.selectionMode`.
pub const BLK_FOCUS_ALWAYS: u32 = 0;
pub const BLK_FOCUS_NEVER: u32 = 1;
/// `whenTriggerCharacter`.
pub const BLK_FOCUS_LETTER: u32 = 2;
/// `whenQuickSuggestion`.
pub const BLK_FOCUS_QUICK: u32 = 3;
/// `acceptSuggestionOnEnter`.
pub const BLK_ENTER_OFF: u32 = 0;
pub const BLK_ENTER_ON: u32 = 1;
/// Only if the text would change.
pub const BLK_ENTER_SMART: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_completion_settings {
    /// sizeof(blk_completion_settings)
    pub size: u32,
    /// BLK_COMPLETION_DEPRECATED and the ones after it.
    pub flags: u32,
    /// BLK_QUICK_...
    pub quick_plain: u32,
    pub quick_comments: u32,
    pub quick_strings: u32,
    /// BLK_SNIPPETS_...
    pub snippets: u32,
    /// BLK_FOCUS_...
    pub focus: u32,
    /// BLK_ENTER_...
    pub enter: u32,
    /// A bit for each kind: `suggest.showMethods` and the others.
    pub hidden_kinds: u32,
    pub reserved: u32,
}
sized!(blk_completion_settings);
extern "C" {
    /// The ones of Monaco. The app fills `size` first, as with any answer.
    pub fn blk_completion_settings_usual(settings: *mut blk_completion_settings) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_completion_options {
    /// sizeof(blk_completion_options)
    pub size: u32,
    /// Proposals of all the lists. Zero is 10,000.
    pub items_max: u32,
    /// Of their texts. Zero is 64 for each one.
    pub text_bytes_max: u32,
    /// How many may have a distance. Zero is none.
    pub near_max: u32,
    /// Of the text that one inserts. Zero is 64 KiB.
    pub insert_bytes_max: u32,
    /// The other edits of one. Zero is 256.
    pub edits_max: u32,
    /// Of what is typed over, for `TM_SELECTED_TEXT`. Zero is 64 KiB.
    pub typed_bytes_max: u32,
    /// Letters that open the proposals. Zero is 256.
    pub letters_max: u32,
    pub allocator: blk_allocator,
    /// It lives longer.
    pub editor: *mut blk_editor,
    /// They live longer. It may not be NULL.
    pub picks: *mut blk_picks,
    /// Only read while they are made. NULL is the ones of `blk_completion_settings_usual`.
    pub settings: *const blk_completion_settings,
}
sized!(blk_completion_options);
extern "C" {
    /// **Allocates**, once: 1.9 MiB with the usual limits. From then on it knows what
    /// `blk_editor_do`, `blk_editor_select` and `blk_editor_snippet` do, and also a find and an echo.
    /// BLK_BUSY if the editor has other ones.
    pub fn blk_completion_create(options: *const blk_completion_options, completion: *mut *mut blk_completion) -> blk_result;
}
extern "C" {
    pub fn blk_completion_destroy(completion: *mut blk_completion);
}
extern "C" {
    /// Closes what is open.
    pub fn blk_completion_settings_set(completion: *mut blk_completion, settings: *const blk_completion_settings) -> blk_result;
}
extern "C" {
    /// The ones that they have now, to change one of them. It closes nothing.
    pub fn blk_completion_settings_get(completion: *const blk_completion, settings: *mut blk_completion_settings) -> blk_result;
}
extern "C" {
    /// The sources of the app are the numbers from 0 to `count - 1`, and these are the letters that open
    /// each one: `triggerCharacters`. BLK_LIMIT_REACHED, and nothing changes, if there are too many.
    pub fn blk_completion_sources_set(completion: *mut blk_completion, letters: *const blk_piece, count: u32) -> blk_result;
}
extern "C" {
    /// Whether there is ghost text that wants no proposals.
    pub fn blk_completion_ghost_set(completion: *mut blk_completion, has_ghost: u32);
}
extern "C" {
    /// The text or the cursors changed, and it was not a call of this editor. Any other call does it
    /// first if the text is another one, but for `blk_completion_state_get`, which only says that
    /// nothing is seen.
    pub fn blk_completion_follow(completion: *mut blk_completion);
}
extern "C" {
    /// After the delay, if `is_quick`. With BLK_NEEDS_TOKENS, `*line_needed` has no colours yet: the app
    /// calls it again when it has them. BLK_NOTHING_TO_DO if nothing is asked, as in the middle of a
    /// word, without the focus (`blk_editor_focus_set`), or before `blk_completion_sources_set`.
    /// BLK_BUSY while a sequence is open.
    pub fn blk_completion_tick(completion: *mut blk_completion, line_needed: *mut u32) -> blk_result;
}
extern "C" {
    /// `editor.action.triggerSuggest`. If `is_best`, `insertBestCompletion`: nobody sees them, and then
    /// the `task` of the state says what to do. BLK_BUSY while a sequence is open.
    pub fn blk_completion_ask(completion: *mut blk_completion, is_best: u32) -> blk_result;
}
extern "C" {
    /// As Escape, or when the editor loses the focus.
    pub fn blk_completion_cancel(completion: *mut blk_completion);
}
pub const BLK_COMPLETION_HIDDEN: u32 = 0;
/// "No suggestions."
pub const BLK_COMPLETION_EMPTY: u32 = 1;
pub const BLK_COMPLETION_OPEN: u32 = 2;
/// Nothing matches any more, but they stay as they were.
pub const BLK_COMPLETION_FROZEN: u32 = 3;
/// `CompletionTriggerKind`.
pub const BLK_COMPLETION_INVOKED: u32 = 0;
pub const BLK_COMPLETION_LETTER: u32 = 1;
pub const BLK_COMPLETION_INCOMPLETE: u32 = 2;
/// Accept `best`, with BLK_ACCEPT_BEST.
pub const BLK_COMPLETION_ACCEPT: u32 = 1;
/// There is none: do what the key does without proposals.
pub const BLK_COMPLETION_FALL_BACK: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_completion_state {
    /// sizeof(blk_completion_state)
    pub size: u32,
    /// BLK_COMPLETION_HIDDEN, or one of the ones after it.
    pub seen: u32,
    /// Of the ones that are seen.
    pub count: u32,
    /// Or BLK_COMPLETION_NONE.
    pub selected: u32,
    /// It waits for `blk_completion_tick`.
    pub is_quick: u32,
    /// Enter accepts the one that is selected.
    pub is_enter: u32,
    /// For the app to do after the last call, or zero. The next one takes it away.
    pub task: u32,
    pub best: u32,
    /// Of the last answer: they had no room.
    pub left_out: u32,
    /// `blk_completion_other` has one.
    pub others_are_ready: u32,
    /// What the app is asked. All zero if it is nothing.
    /// It only goes up. Another one, or none, takes its place at any time.
    pub request: u32,
    /// BLK_COMPLETION_INVOKED, or one of the ones after it.
    pub cause: u32,
    /// With BLK_COMPLETION_LETTER: a code point.
    pub letter: u32,
    pub line: u32,
    /// Of UTF-16, in the line.
    pub unit: u32,
    pub reserved: u32,
    /// A bit for each one that is asked.
    pub sources: u64,
}
sized!(blk_completion_state);
extern "C" {
    pub fn blk_completion_state_get(completion: *const blk_completion, state: *mut blk_completion_state) -> blk_result;
}
/// `CompletionItemKind` of Monaco, in its order. The numbers of LSP are others.
pub const BLK_PROPOSAL_METHOD: u32 = 0;
pub const BLK_PROPOSAL_FUNCTION: u32 = 1;
pub const BLK_PROPOSAL_CONSTRUCTOR: u32 = 2;
pub const BLK_PROPOSAL_FIELD: u32 = 3;
pub const BLK_PROPOSAL_VARIABLE: u32 = 4;
pub const BLK_PROPOSAL_CLASS: u32 = 5;
pub const BLK_PROPOSAL_STRUCT: u32 = 6;
pub const BLK_PROPOSAL_INTERFACE: u32 = 7;
pub const BLK_PROPOSAL_MODULE: u32 = 8;
pub const BLK_PROPOSAL_PROPERTY: u32 = 9;
pub const BLK_PROPOSAL_EVENT: u32 = 10;
pub const BLK_PROPOSAL_OPERATOR: u32 = 11;
pub const BLK_PROPOSAL_UNIT: u32 = 12;
pub const BLK_PROPOSAL_VALUE: u32 = 13;
pub const BLK_PROPOSAL_CONSTANT: u32 = 14;
pub const BLK_PROPOSAL_ENUM: u32 = 15;
pub const BLK_PROPOSAL_ENUM_MEMBER: u32 = 16;
pub const BLK_PROPOSAL_KEYWORD: u32 = 17;
pub const BLK_PROPOSAL_TEXT: u32 = 18;
pub const BLK_PROPOSAL_COLOR: u32 = 19;
pub const BLK_PROPOSAL_FILE: u32 = 20;
pub const BLK_PROPOSAL_REFERENCE: u32 = 21;
pub const BLK_PROPOSAL_CUSTOM_COLOR: u32 = 22;
pub const BLK_PROPOSAL_FOLDER: u32 = 23;
pub const BLK_PROPOSAL_TYPE_PARAMETER: u32 = 24;
pub const BLK_PROPOSAL_USER: u32 = 25;
pub const BLK_PROPOSAL_ISSUE: u32 = 26;
pub const BLK_PROPOSAL_TOOL: u32 = 27;
pub const BLK_PROPOSAL_SNIPPET: u32 = 28;
pub const BLK_PROPOSAL_KINDS: u32 = 29;
/// It has ranges. Without them, the word of the cursor.
pub const BLK_PROPOSAL_RANGE: u32 = 1;
/// `insert` is a snippet.
pub const BLK_PROPOSAL_TEMPLATE: u32 = 2;
/// Its lines are not indented as the one of the cursor.
pub const BLK_PROPOSAL_KEEPS_BLANKS: u32 = 4;
pub const BLK_PROPOSAL_PRESELECTED: u32 = 8;
pub const BLK_PROPOSAL_IS_DEPRECATED: u32 = 16;
/// It has other edits, that the app gives when it is accepted.
pub const BLK_PROPOSAL_EDITS: u32 = 32;
/// The core copies the texts. The detail, the documentation, the letters that accept it and its
/// command stay in the app, with `id`.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_proposal {
    pub label: blk_piece,
    /// `filterText`. Without a text, the label.
    pub filter: blk_piece,
    /// `sortText`. The same.
    pub sort: blk_piece,
    /// `insertText`.
    pub insert: blk_piece,
    /// Both start at the same place of the line that was asked. One that does not is left out.
    pub range_insert: blk_unit_range,
    pub range_replace: blk_unit_range,
    /// BLK_PROPOSAL_METHOD, or one of the ones after it.
    pub kind: u32,
    /// Of the app.
    pub id: u32,
    /// BLK_PROPOSAL_RANGE, or one of the ones after it.
    pub flags: u32,
    pub reserved: u32,
}
plain!(blk_proposal);
/// The proposals of one source.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_completion_list {
    pub source: u32,
    /// It has more, and it is asked again when something is typed.
    pub is_incomplete: u32,
    pub proposals: *const blk_proposal,
    pub count: u32,
    pub reserved: u32,
}
plain!(blk_completion_list);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_completion_answer {
    /// sizeof(blk_completion_answer)
    pub size: u32,
    /// The number of the state.
    pub request: u32,
    pub lists: *const blk_completion_list,
    /// For BLK_COMPLETION_LOCALITY: the pairs of brackets around the
    /// place, from the smallest one (`blk_document_brackets_pair`).
    pub blocks: *const blk_range,
    pub lists_count: u32,
    /// Up to BLK_COMPLETION_BLOCKS_MAX.
    pub blocks_count: u32,
    pub reserved: u64,
}
sized!(blk_completion_answer);
extern "C" {
    /// What the sources that were asked said, once each. BLK_NOTHING_TO_DO if nobody waits for it any
    /// more. If something in it is wrong it is BLK_INVALID, and the request still waits. So it is with a
    /// label that `blk_completion_get` gave of the same object. BLK_BUSY while a sequence is open, and
    /// after it the app gives it again: it may still be waited for. BLK_LIMIT_REACHED with more blocks
    /// than BLK_COMPLETION_BLOCKS_MAX.
    pub fn blk_completion_answer_give(completion: *mut blk_completion, answer: *const blk_completion_answer) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_completion_item {
    /// Valid until something changes.
    pub label: blk_piece,
    pub id: u32,
    /// Or BLK_COMPLETION_CHOICES.
    pub source: u32,
    pub kind: u32,
    pub reserved: u32,
}
plain!(blk_completion_item);
extern "C" {
    /// One of the ones that are seen, in their order.
    pub fn blk_completion_get(completion: *mut blk_completion, at: u32, item: *mut blk_completion_item) -> blk_result;
}
extern "C" {
    /// The letters of its label that match what is written, as bytes of the label. How many there are,
    /// up to 128, also if they do not fit.
    pub fn blk_completion_letters(completion: *mut blk_completion, at: u32, places: *mut u32, places_max: u32) -> u32;
}
pub const BLK_COMPLETION_NEXT: u32 = 0;
pub const BLK_COMPLETION_PREVIOUS: u32 = 1;
pub const BLK_COMPLETION_FIRST: u32 = 2;
pub const BLK_COMPLETION_LAST: u32 = 3;
extern "C" {
    /// BLK_NOTHING_TO_DO if none is seen.
    pub fn blk_completion_select(completion: *mut blk_completion, go: u32) -> blk_result;
}
extern "C" {
    pub fn blk_completion_select_at(completion: *mut blk_completion, at: u32) -> blk_result;
}
extern "C" {
    /// `atEndOfWord`: whether Tab may complete.
    pub fn blk_completion_is_word_end(completion: *mut blk_completion) -> u32;
}
extern "C" {
    /// Before a text is typed, only for an app with letters that accept: `commits` are the ones of the
    /// proposal that is selected. If `*accepts` is 1, the app accepts it first, with BLK_ACCEPT_COMMIT,
    /// and then it types the text. BLK_BUSY while a sequence is open.
    pub fn blk_completion_will_type(completion: *mut blk_completion, text: blk_piece, commits: blk_piece, accepts: *mut u32) -> blk_result;
}
/// The mode that is not the one of BLK_COMPLETION_REPLACE.
pub const BLK_ACCEPT_OTHER_MODE: u32 = 1;
/// `blk_completion_other` may put another one in its place.
pub const BLK_ACCEPT_WITH_OTHERS: u32 = 2;
/// As `blk_completion_will_type` said.
pub const BLK_ACCEPT_COMMIT: u32 = 4;
/// The `best` of the state.
pub const BLK_ACCEPT_BEST: u32 = 8;
/// In place of the last one, as `blk_completion_other` said.
pub const BLK_ACCEPT_INSTEAD: u32 = 16;
/// Its command asks for proposals again.
pub const BLK_ACCEPT_ASKS: u32 = 32;
/// Its other edits come later: `blk_completion_late_edits`. With some `edits`, those are all.
pub const BLK_ACCEPT_LATE: u32 = 64;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_completion_accept {
    /// sizeof(blk_completion_accept)
    pub size: u32,
    /// Of the ones that are seen.
    pub at: u32,
    pub flags: u32,
    pub edits_count: u32,
    /// `additionalTextEdits`, of the text that was asked. Or none.
    pub edits: *const blk_unit_edit,
    /// For its variables: only what the app knows is read. Or NULL.
    pub values: *const blk_snippet,
}
sized!(blk_completion_accept);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_completion_accepted {
    /// sizeof(blk_completion_accepted)
    pub size: u32,
    pub id: u32,
    pub source: u32,
    /// These four, as `blk_editor_answer`.
    pub line_needed: u32,
    pub missing_bytes: u64,
    pub undo_forgotten: u32,
    pub is_almost_full: u32,
}
sized!(blk_completion_accepted);
extern "C" {
    /// Accepts one. BLK_NOTHING_TO_DO if the editor is read-only, and nothing changes. Also with
    /// BLK_ACCEPT_INSTEAD, if another person deleted something that the last one had replaced: that one
    /// stays then.
    ///
    /// If it is refused, the text and the list are as they were, and after giving what is missing it can
    /// be accepted again. Only if it is BLK_ACCEPT_INSTEAD and has other edits, the one that was there
    /// may be gone. If its other edits had room and its text did not, they went in and out again: a
    /// cursor of another editor that was in what they replace may be beside it. BLK_INVALID also when
    /// two cursors would write over the same letters, as two of them in one word. BLK_LIMIT_REACHED also
    /// with more edits than the `edits_max` of the proposals, and BLK_BUSY while a sequence is open.
    /// `accepted` may be NULL.
    pub fn blk_completion_accept_one(completion: *mut blk_completion, accept: *const blk_completion_accept, accepted: *mut blk_completion_accepted) -> blk_result;
}
extern "C" {
    /// What accepting one would write at the main cursor, without its other edits, to show it before.
    /// The variables of a snippet have only their text by default. `flags` is zero or
    /// BLK_ACCEPT_OTHER_MODE. The text goes to `text`, and `edit` says the rest. BLK_LIMIT_REACHED if it
    /// does not fit, and `edit->text_bytes` is what it needs, or zero if it is the editor who has no
    /// room. BLK_BUSY while a sequence is open.
    pub fn blk_completion_preview(completion: *mut blk_completion, at: u32, flags: u32, text: *mut u8, text_bytes_max: u64, edit: *mut blk_edit) -> blk_result;
}
extern "C" {
    /// Which one takes the place of the last one that was accepted with BLK_ACCEPT_WITH_OTHERS.
    /// BLK_NOTHING_TO_DO if there is none, or if the text is another one since then, by anybody: what
    /// somebody else wrote is never taken out with it.
    pub fn blk_completion_other(completion: *mut blk_completion, is_next: u32, at: *mut u32) -> blk_result;
}
extern "C" {
    /// The other edits of the last one, that came late. BLK_NOTHING_TO_DO if something changed before
    /// them or in what one of them replaces, or if undo took out the one that they are of: then none
    /// goes in, and they are of no use. If they are refused, they can be given again: BLK_BUSY while a
    /// sequence is open, and BLK_LIMIT_REACHED as above. Before the proposal is accepted they are not
    /// late: they go in `edits` with it. `accepted` may be NULL.
    pub fn blk_completion_late_edits(completion: *mut blk_completion, edits: *const blk_unit_edit, edits_count: u32, accepted: *mut blk_completion_accepted) -> blk_result;
}
extern "C" {
    /// The text on the screen, and another screen above and below, without hidden lines. Each range has
    /// `lines_more` lines more at each end, and the ones that share a line are one. Monaco has 30 of
    /// them for hints. Copies as many as fit, and `*count` is how many there are. BLK_NEEDS_WIDTHS as
    /// `blk_view_frame`.
    pub fn blk_view_near(view: *mut blk_view, lines_more: u32, ranges: *mut blk_range, ranges_max: u32, count: *mut u32) -> blk_result;
}
/// What the hint of a place goes with: the part of its word before it, and then it goes after that
/// range, or the rest of the word. Without a word, of its token. The marks of Monaco are
/// BLK_MARK_END_AFTER, and BLK_MARK_COLLAPSES if the range is not empty.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_hint_place {
    /// sizeof(blk_hint_place)
    pub size: u32,
    pub is_after: u32,
    pub start: u64,
    pub end: u64,
}
sized!(blk_hint_place);
extern "C" {
    /// BLK_BUSY while a sequence is open.
    pub fn blk_editor_hint_place(editor: *mut blk_editor, place: u64, found: *mut blk_hint_place) -> blk_result;
}
pub const BLK_HINT_ROOM_ANY: u32 = u32::MAX;
pub const BLK_HINT_LABEL_HIDDEN: u32 = 0;
pub const BLK_HINT_LABEL_WHOLE: u32 = 1;
/// After `shown_bytes` goes one letter: `…`.
pub const BLK_HINT_LABEL_CUT: u32 = 2;
/// A part of the text of a hint. The parts of a hint go together, in order, and the hints by where
/// they are.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_hint_label {
    /// Up to 65,535 bytes.
    pub text: blk_piece,
    pub line: u32,
    /// A number of the app: larger for each hint of a line.
    pub hint: u32,
    /// Units of UTF-16 that all of the hint takes, or BLK_HINT_ROOM_ANY.
    pub room: u32,
    /// What it answers.
    /// BLK_HINT_LABEL_...
    pub shown: u32,
    pub shown_bytes: u32,
    /// With the letter of a cut one.
    pub shown_units: u32,
    /// Thin spaces after it, U+200A, until it takes its room.
    pub pad: u32,
    /// Zero.
    pub reserved: u32,
}
plain!(blk_hint_label);
extern "C" {
    /// Says how much of each one is seen. `units_max` is `editor.inlayHints.maximumLength`, of the hints
    /// of one line together: 43 in Monaco, and zero is all of them. Any thread.
    pub fn blk_hint_labels_fit(labels: *mut blk_hint_label, count: u32, units_max: u32) -> blk_result;
}
extern "C" {
    /// While a person writes, the hints before the cursor take as much room as the ones that they
    /// replace, so the cursor does not jump. `now` has only the ones of its line that end before it, and
    /// `had` the units that each one of before was shown with. Monaco does it for 800 ms, and then asks
    /// `blk_hint_labels_fit` again without a room. Any thread.
    pub fn blk_hint_labels_keep(now: *mut blk_hint_label, now_count: u32, had: *const u32, had_count: u32) -> blk_result;
}
/// When the formatter of a language is asked, and whether its answer is still good: `formatOnType`,
/// `formatOnPaste` and the command to format of Monaco. One for each editor.
///
/// The core asks nobody. After anything that the editor does, the app reads `blk_formatting_state`.
/// If there is a request, it asks its server, makes the edits smaller with `blk_smaller_run`, and
/// gives them to `blk_formatting_answer`. The request is dropped when the answer would be of
/// another text: after a letter, when something changes up to its line, and otherwise with any
/// change and when the cursor moves. After a letter the text below its line may change, but an
/// answer that goes as far as what changed there comes late too, and none of its edits goes in.
#[repr(C)]
pub struct blk_formatting {
    _inside: [u8; 0],
    _alone: Alone,
}
/// `formatOnType`
pub const BLK_FORMATTING_ON_TYPE: u32 = 1;
/// `formatOnPaste`
pub const BLK_FORMATTING_ON_PASTE: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_formatting_options {
    /// sizeof(blk_formatting_options)
    pub size: u32,
    pub flags: u32,
    pub allocator: blk_allocator,
    /// It lives longer.
    pub editor: *mut blk_editor,
}
sized!(blk_formatting_options);
extern "C" {
    /// **Allocates**, once, less than 1 KiB. BLK_BUSY if the editor has one already.
    pub fn blk_formatting_create(options: *const blk_formatting_options, formatting: *mut *mut blk_formatting) -> blk_result;
}
extern "C" {
    pub fn blk_formatting_destroy(formatting: *mut blk_formatting);
}
extern "C" {
    pub fn blk_formatting_flags_get(formatting: *const blk_formatting) -> u32;
}
extern "C" {
    /// These two drop what was asked.
    pub fn blk_formatting_flags_set(formatting: *mut blk_formatting, flags: u32) -> blk_result;
}
extern "C" {
    /// `autoFormatTriggerCharacters`: the letters after which the server wants to format. More than 64
    /// are BLK_LIMIT_REACHED, and nothing changes.
    pub fn blk_formatting_letters_set(formatting: *mut blk_formatting, letters: blk_piece) -> blk_result;
}
extern "C" {
    /// By hand, or before saving. A NULL range is all of the text. BLK_BUSY while a sequence is open.
    pub fn blk_formatting_ask(formatting: *mut blk_formatting, range: *const blk_range) -> blk_result;
}
extern "C" {
    pub fn blk_formatting_cancel(formatting: *mut blk_formatting);
}
/// `textDocument/onTypeFormatting`, at `start`.
pub const BLK_FORMATTING_TYPED: u32 = 1;
pub const BLK_FORMATTING_PASTED: u32 = 2;
pub const BLK_FORMATTING_ASKED: u32 = 3;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_formatting_state {
    /// sizeof(blk_formatting_state)
    pub size: u32,
    /// Zero if nobody is asked.
    pub request: u32,
    pub cause: u32,
    /// The code point that was typed, or zero.
    pub letter: u32,
    /// What to format.
    pub start: u64,
    pub end: u64,
}
sized!(blk_formatting_state);
extern "C" {
    pub fn blk_formatting_state_get(formatting: *mut blk_formatting, state: *mut blk_formatting_state) -> blk_result;
}
extern "C" {
    /// Applies the answer to a request, in a group of undo of its own, and the cursors stay where they
    /// were. Monaco has BLK_EDIT_MOVES_ANCHORS in every edit, but not in one that changes all of the
    /// text. BLK_NOTHING_TO_DO if it came late: the text is as it was. With any other result that is not
    /// BLK_OK the text is as it was too, and the same answer can be given again: after BLK_BUSY, once
    /// the sequence that is open ends, and after BLK_LIMIT_REACHED, once `missing_bytes` are reserved.
    /// `answer` may be NULL.
    pub fn blk_formatting_answer(formatting: *mut blk_formatting, request: u32, edits: *const blk_edit, count: u32, answer: *mut blk_editor_answer) -> blk_result;
}
/// When the signatures of a function are asked, seen and closed while its arguments are written, as
/// `parameterHints` of Monaco. The app has their texts and paints them: here is only how many there
/// are and which one is seen.
///
/// The core asks nobody and has no clock. After anything that the editor does, the app reads
/// `blk_signatures_state`. If there is a request, it asks its source and gives the answer. While
/// `is_waiting`, it calls `blk_signatures_tick` after a delay, which is 120 ms in Monaco and starts
/// again each time that `turn` changes.
#[repr(C)]
pub struct blk_signatures {
    _inside: [u8; 0],
    _alone: Alone,
}
/// `parameterHints.enabled`: a letter asks for them.
pub const BLK_SIGNATURES_AUTOMATIC: u32 = 1;
/// `parameterHints.cycle`. Monaco has both.
pub const BLK_SIGNATURES_CYCLE: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_signatures_options {
    /// sizeof(blk_signatures_options)
    pub size: u32,
    pub flags: u32,
    pub allocator: blk_allocator,
    /// It lives longer.
    pub editor: *mut blk_editor,
}
sized!(blk_signatures_options);
extern "C" {
    /// **Allocates**, once: less than 1 KiB. From then on they know what the editor does. BLK_BUSY if it
    /// has them already.
    pub fn blk_signatures_create(options: *const blk_signatures_options, signatures: *mut *mut blk_signatures) -> blk_result;
}
extern "C" {
    pub fn blk_signatures_destroy(signatures: *mut blk_signatures);
}
extern "C" {
    /// Without BLK_SIGNATURES_AUTOMATIC they are closed.
    pub fn blk_signatures_flags_set(signatures: *mut blk_signatures, flags: u32) -> blk_result;
}
extern "C" {
    pub fn blk_signatures_flags_get(signatures: *const blk_signatures) -> u32;
}
extern "C" {
    /// The letters that open them, and the ones that only ask again: `triggerCharacters` and
    /// `retriggerCharacters`. They are closed. BLK_LIMIT_REACHED, and nothing changes, if there are more
    /// than 64 of them.
    pub fn blk_signatures_letters_set(signatures: *mut blk_signatures, letters: blk_piece, again: blk_piece) -> blk_result;
}
extern "C" {
    /// The text or the cursors changed, and it was not a call of this editor.
    pub fn blk_signatures_follow(signatures: *mut blk_signatures);
}
extern "C" {
    pub fn blk_signatures_tick(signatures: *mut blk_signatures);
}
extern "C" {
    /// `editor.action.triggerParameterHints`.
    pub fn blk_signatures_ask(signatures: *mut blk_signatures);
}
extern "C" {
    /// As Escape, or when the editor loses the focus.
    pub fn blk_signatures_cancel(signatures: *mut blk_signatures);
}
/// `SignatureHelpTriggerKind`, as in LSP.
pub const BLK_SIGNATURES_INVOKED: u32 = 1;
pub const BLK_SIGNATURES_LETTER: u32 = 2;
/// The text or the cursor.
pub const BLK_SIGNATURES_CHANGE: u32 = 3;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_signatures_state {
    /// sizeof(blk_signatures_state)
    pub size: u32,
    /// The request that the ones that are seen answered. Zero if there are none.
    pub seen: u32,
    /// Of them.
    pub count: u32,
    pub active: u32,
    /// For `blk_signatures_tick`.
    pub is_waiting: u32,
    pub turn: u32,
    /// What the app is asked. All zero if it is nothing. The source is told which ones are seen.
    /// It only goes up. Another one, or none, takes its place at any time.
    pub request: u32,
    /// BLK_SIGNATURES_INVOKED, or one of the ones after it.
    pub cause: u32,
    /// With BLK_SIGNATURES_LETTER: a code point.
    pub letter: u32,
    /// `isRetrigger`.
    pub is_again: u32,
    pub line: u32,
    /// Of UTF-16, in the line.
    pub unit: u32,
}
sized!(blk_signatures_state);
extern "C" {
    /// BLK_BUSY while a sequence is open: what was asked is of the place before it, and at its end it is
    /// asked again.
    pub fn blk_signatures_state_get(signatures: *mut blk_signatures, state: *mut blk_signatures_state) -> blk_result;
}
extern "C" {
    /// How many there are, and which one is the best: the first one if `active` is none of them, as LSP
    /// says. None, or an error of the source, closes them.
    /// BLK_NOTHING_TO_DO if nobody waits for it any more, and then the app forgets those texts. BLK_BUSY
    /// while a sequence is open, and they are of no use after it.
    pub fn blk_signatures_answer(signatures: *mut blk_signatures, request: u32, count: u32, active: u32) -> blk_result;
}
extern "C" {
    /// `showNextParameterHint` and `showPrevParameterHint`.
    pub fn blk_signatures_select(signatures: *mut blk_signatures, is_next: u32);
}
/// Text that a source suggests, seen inside of the text before it is accepted: `inlineSuggest` of
/// Monaco. The app asks its sources and paints. Here is which one is seen, which letters are painted
/// and where, and what accepting it writes.
///
/// The app asks when the text or the cursor changes, after a delay, and gives all the answers
/// together. The ones that there are follow each edit of the document, whoever makes it.
#[repr(C)]
pub struct blk_suggestions {
    _inside: [u8; 0],
    _alone: Alone,
}
/// `mode`: only at the end of what it replaces.
pub const BLK_SUGGESTIONS_PREFIX: u32 = 0;
pub const BLK_SUGGESTIONS_SUBWORD: u32 = 1;
/// The one of Monaco: not before the cursor.
pub const BLK_SUGGESTIONS_SUBWORD_SMART: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_suggestions_options {
    /// sizeof(blk_suggestions_options)
    pub size: u32,
    pub mode: u32,
    pub allocator: blk_allocator,
    /// It lives longer.
    pub editor: *mut blk_editor,
    /// 64.
    pub count_max: u32,
    /// Of all of them: 256 KiB.
    pub text_bytes_max: u32,
    /// Of one of them: 256.
    pub parts_max: u32,
    /// Of `others`, when one is accepted: 64.
    pub edits_max: u32,
    /// Of the text of `blk_suggestions_behind`: 16 KiB.
    pub proposal_bytes_max: u32,
    /// Zero.
    pub reserved: u32,
}
sized!(blk_suggestions_options);
extern "C" {
    /// **Allocates**, once. A zero in a limit is the number that its comment says. BLK_LIMIT_REACHED if
    /// one is too large, or if too many objects follow the document.
    pub fn blk_suggestions_create(options: *const blk_suggestions_options, suggestions: *mut *mut blk_suggestions) -> blk_result;
}
extern "C" {
    pub fn blk_suggestions_destroy(suggestions: *mut blk_suggestions);
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_suggestion {
    /// What it replaces, of the text as it is now.
    pub start: u64,
    pub end: u64,
    /// Copied. Its line breaks are only `\n`.
    pub text: blk_piece,
    /// Never the one of another list. Not UINT32_MAX.
    pub id: u32,
    /// Zero.
    pub reserved: u32,
}
plain!(blk_suggestion);
/// The one that is seen stays first if it is still good. Monaco does it after undo, redo or a part
/// that was accepted, when the person asks, and with a source that is stable.
pub const BLK_SUGGESTIONS_KEEP: u32 = 1;
extern "C" {
    /// A new list, in the place of the one that there was. None clears it. BLK_INVALID, and nothing
    /// changes, if a place or a text is wrong, or if a text is one that these suggestions paint.
    /// BLK_LIMIT_REACHED if some of the last ones did not fit.
    pub fn blk_suggestions_set(suggestions: *mut blk_suggestions, list: *const blk_suggestion, count: u32, flags: u32) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_ghost_part {
    /// Of the document.
    pub place: u64,
    /// Until the next call about these suggestions or their document.
    pub text: blk_piece,
    /// With `blk_suggestions_behind`: more than its proposal would write.
    pub is_further: u32,
    pub reserved: u32,
}
plain!(blk_ghost_part);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_suggestions_state {
    /// sizeof(blk_suggestions_state)
    pub size: u32,
    /// The ones that can be seen now. Zero if there are none.
    pub count: u32,
    /// Of the one that is seen, among those.
    pub index: u32,
    /// UINT32_MAX without one.
    pub id: u32,
    /// Zero if it cannot be painted so. A proposal that is seen alone
    /// (`blk_suggestions_behind`) has parts, and no `count` and no `id`.
    pub parts_count: u32,
    pub reserved: u32,
    /// Until the next call about these suggestions or their document.
    pub parts: *const blk_ghost_part,
}
sized!(blk_suggestions_state);
extern "C" {
    /// What is seen at one of the cursors of the editor. The first one is the main one, and the other
    /// ones have what `blk_suggestions_accept` would write there.
    pub fn blk_suggestions_state_get(suggestions: *mut blk_suggestions, cursor: u32, state: *mut blk_suggestions_state) -> blk_result;
}
extern "C" {
    /// The next one or the one before, around the ends.
    pub fn blk_suggestions_select(suggestions: *mut blk_suggestions, is_next: u32);
}
extern "C" {
    /// While a list of proposals is open, only a suggestion that goes on from what the proposal that is
    /// selected would write is seen, and that is what is accepted (`suggestWidgetInlineCompletions`).
    /// `blk_completion_preview` says what it would write. With `is_preview`, the proposal is seen also
    /// alone (`suggest.preview`), and accepting it is of its list. `mode` is `suggest.previewMode`.
    ///
    /// The app says it again after each change of the text or of the list, and NULL when it closes.
    /// After a change nothing is seen until then. BLK_LIMIT_REACHED if its text does not fit, and then
    /// nothing is seen either. BLK_INVALID, and nothing changes, if it is the text of a proposal that
    /// these suggestions paint.
    pub fn blk_suggestions_behind(suggestions: *mut blk_suggestions, proposal: *const blk_edit, mode: u32, is_preview: u32) -> blk_result;
}
pub const BLK_SUGGESTIONS_ALL: u32 = 0;
/// The next word of it.
pub const BLK_SUGGESTIONS_WORD: u32 = 1;
pub const BLK_SUGGESTIONS_LINE: u32 = 2;
extern "C" {
    /// Writes it, or a part of it, at every cursor where it is painted, and the other cursors go away.
    /// All of it clears the list. In one group of undo. BLK_NOTHING_TO_DO if none is painted.
    ///
    /// `others` are its `additionalTextEdits`, such as an import, in the text as it is now. They are
    /// written only if nothing of it is left, with any line breaks. BLK_INVALID, and nothing changes, if
    /// one of them overlaps. BLK_BUSY while a sequence is open.
    pub fn blk_suggestions_accept(suggestions: *mut blk_suggestions, part: u32, others: *const blk_edit, others_count: u32, answer: *mut blk_editor_answer) -> blk_result;
}
/// An edit that a source suggests anywhere in the text, that may take out what is there: the inline
/// edits of Monaco. It is cut in the pieces that really change, which follow what is typed. Doing a
/// part of one by hand leaves the rest of it. Any other change that touches a piece drops them all,
/// and so do 20 commands without any of it. The app asks its sources, and paints.
#[repr(C)]
pub struct blk_next_edit {
    _inside: [u8; 0],
    _alone: Alone,
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_next_edit_options {
    /// sizeof(blk_next_edit_options)
    pub size: u32,
    /// Zero.
    pub reserved: u32,
    pub allocator: blk_allocator,
    /// It lives longer.
    pub editor: *mut blk_editor,
    /// 256.
    pub pieces_max: u32,
    /// Of what it takes out, and of what it writes: 64 KiB.
    pub text_bytes_max: u32,
    /// The same: 2,048.
    pub lines_max: u32,
    /// Zero.
    pub reserved_more: u32,
    /// Of one answer of `blk_next_edit_show`. Zero is for an app that never asks for them, and then
    /// it takes no memory. 1,024 are enough for a screen.
    pub boxes_max: u32,
    /// Of the lines that change, as they would be: 64 KiB. Only with `boxes_max`.
    pub lines_bytes_max: u32,
}
sized!(blk_next_edit_options);
extern "C" {
    /// **Allocates**, three times. A zero in a limit is the number that its comment says.
    /// BLK_LIMIT_REACHED if too many objects follow the document.
    pub fn blk_next_edit_create(options: *const blk_next_edit_options, next_edit: *mut *mut blk_next_edit) -> blk_result;
}
extern "C" {
    pub fn blk_next_edit_destroy(next_edit: *mut blk_next_edit);
}
extern "C" {
    /// In the place of the one that there was. NULL only clears it. BLK_NOTHING_TO_DO if it changes
    /// nothing, and BLK_LIMIT_REACHED if it does not fit. In both cases there is none.
    ///
    /// It compares what goes out with what comes in, all of it in this call, and who types waits for
    /// it: 4 ms for 20 lines where every one changes in part, measured in one computer of 2026. It
    /// stops after 4 million steps, which are 20 to 45 ms there, and then what it did not compare is
    /// one piece. To see each change of a larger edit, it is better cut in several.
    pub fn blk_next_edit_set(next_edit: *mut blk_next_edit, edit: *const blk_suggestion) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_next_edit_state {
    /// sizeof(blk_next_edit_state)
    pub size: u32,
    /// Zero without an edit.
    pub pieces_count: u32,
    /// In order. Until the next call about it or about its document.
    pub pieces: *const blk_edit,
    /// The main cursor is in its lines, or in the line before or after them.
    pub is_near: u32,
    /// The last command did a part of it.
    pub is_typed: u32,
}
sized!(blk_next_edit_state);
extern "C" {
    pub fn blk_next_edit_state_get(next_edit: *mut blk_next_edit, state: *mut blk_next_edit_state) -> blk_result;
}
extern "C" {
    /// Writes all the pieces, in one group of undo, and leaves one cursor after the last one.
    /// BLK_NOTHING_TO_DO if there is none, or if it is only a place to go to. BLK_BUSY while a sequence
    /// is open.
    pub fn blk_next_edit_accept(next_edit: *mut blk_next_edit, answer: *mut blk_editor_answer) -> blk_result;
}
/// It changes nothing: `edit.start` is a place to go to, and its text and its end do not count.
pub const BLK_OFFER_PLACE: u32 = 1;
/// What it does is told at `label`, with a text of the app, until the person goes there. Then it is
/// as any other edit: Tab goes to it before it is accepted, if some of it is not on the screen. With
/// the cursor beside the label, Tab accepts it from there, as the person has read what it does.
pub const BLK_OFFER_LABEL: u32 = 2;
/// It is another name for something: it is shown word by word.
pub const BLK_OFFER_RENAME: u32 = 4;
/// The person asked for it, so what is on the screen needs one Tab.
pub const BLK_OFFER_ASKED: u32 = 8;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_offer {
    /// sizeof(blk_offer)
    pub size: u32,
    /// BLK_OFFER_...
    pub flags: u32,
    pub edit: blk_suggestion,
    pub label: u64,
}
sized!(blk_offer);
extern "C" {
    /// As `blk_next_edit_set`, with what else its source knows. With the `id` of the one that there is,
    /// it is the same one again: it goes on as it was, and its source is not told that it ended. While
    /// some letter on the screen has no width, nobody knows if it is seen, and Tab goes there first: the
    /// app gives them and offers it again. BLK_INVALID with BLK_OFFER_PLACE and BLK_OFFER_LABEL at
    /// once.
    pub fn blk_next_edit_offer(next_edit: *mut blk_next_edit, offer: *const blk_offer) -> blk_result;
}
/// In which way it is shown, with the rules of Monaco.
/// There is none.
pub const BLK_WAY_HIDDEN: u32 = 0;
/// Its letters go in the row, as ghost text.
pub const BLK_WAY_INSERTION: u32 = 1;
/// The same, with more rows.
pub const BLK_WAY_ROWS: u32 = 2;
/// What goes out has a mark.
pub const BLK_WAY_DELETION: u32 = 3;
/// Each new word is under the old one, or over it if it would not be on the screen.
pub const BLK_WAY_WORDS: u32 = 4;
/// The new lines are under the old ones.
pub const BLK_WAY_LINES: u32 = 5;
/// They are at the right of the old ones.
pub const BLK_WAY_BESIDE: u32 = 6;
/// Only that there is one. The first Tab shows it.
pub const BLK_WAY_MARK: u32 = 7;
pub const BLK_WAY_PLACE: u32 = 8;
pub const BLK_WAY_LABEL: u32 = 9;
/// Around what goes out.
pub const BLK_BOX_OLD: u32 = 0;
/// The letters that go out.
pub const BLK_BOX_OLD_LETTERS: u32 = 1;
/// Around what comes in. What is under it is not seen.
pub const BLK_BOX_NEW: u32 = 2;
/// Behind the letters that come in.
pub const BLK_BOX_NEW_LETTERS: u32 = 3;
/// Letters of `text` of the answer. None of them is a tab.
pub const BLK_BOX_TEXT: u32 = 4;
/// Letters of the document. One may be a tab only as a blank.
pub const BLK_BOX_TEXT_OLD: u32 = 5;
/// Letters of a row that are painted in another place: only the back.
pub const BLK_BOX_COVER: u32 = 6;
/// From a word to the new one.
pub const BLK_BOX_ARROW: u32 = 7;
/// Something small under the place.
pub const BLK_BOX_MARK: u32 = 8;
/// Where to go, or where the label starts. It has no width.
pub const BLK_BOX_PLACE: u32 = 9;
/// Around the small window for what is out of the screen.
pub const BLK_BOX_FAR: u32 = 10;
/// Only of a view with `bidi_bytes_max`: as the ones without it, but from right to left. A box of
/// letters goes to one side, and the first ones of a `_FROM_RIGHT` are at its right.
pub const BLK_BOX_TEXT_FROM_RIGHT: u32 = 11;
pub const BLK_BOX_TEXT_OLD_FROM_RIGHT: u32 = 12;
pub const BLK_BOX_ARROW_FROM_RIGHT: u32 = 13;
/// A part of what is painted, in the order in which it is. As in `blk_view_box`, the pixels are from
/// the start of everything.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_next_edit_box {
    pub top: u64,
    pub left: u32,
    pub width: u32,
    pub height: u32,
    /// BLK_BOX_...
    pub kind: u32,
    /// Where its letters start, in `text` or in the document.
    pub text: u32,
    /// Zero without letters.
    pub text_bytes: u32,
    pub colours_first: u32,
    pub colours_count: u32,
}
plain!(blk_next_edit_box);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_next_edit_colour {
    /// In `text`: up to here. It may be out of the box.
    pub end: u32,
    /// As in `blk_token`.
    pub r#type: u32,
}
plain!(blk_next_edit_colour);
/// How the app wants them. Zero is as Monaco does if nobody says anything.
/// No row moves to leave room: `allowCodeShifting` "horizontal".
pub const BLK_SHOW_KEEPS_ROWS: u32 = 1;
/// Nor does the rest of a row: "never".
pub const BLK_SHOW_KEEPS_LETTERS: u32 = 2;
/// `renderSideBySide` "never".
pub const BLK_SHOW_NOT_BESIDE: u32 = 4;
/// `showCollapsed`: a mark, until the person goes there.
pub const BLK_SHOW_MARKS: u32 = 8;
/// Without `showLongDistanceHint`.
pub const BLK_SHOW_NOT_FAR: u32 = 16;
pub const BLK_SIDE_SEEN: u32 = 0;
/// It is out of the screen, or in a fold.
pub const BLK_SIDE_ABOVE: u32 = 1;
pub const BLK_SIDE_BELOW: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_next_edit_shown {
    /// sizeof(blk_next_edit_shown)
    pub size: u32,
    /// BLK_WAY_...
    pub way: u32,
    /// The room that it asks for. The app makes it, with a zone after `room_line` or a hint at
    /// `room_place`, and takes it out when the answer has no room.
    pub room_place: u64,
    /// Until the next call about it or about its document.
    pub boxes: *const blk_next_edit_box,
    pub text: *const u8,
    pub colours: *const blk_next_edit_colour,
    pub boxes_count: u32,
    /// The boxes that did not fit.
    pub left_out: u32,
    /// UINT32_MAX without a zone, or before the first line.
    pub room_line: u32,
    /// Zero without a zone.
    pub room_height: u32,
    /// Zero without a hint.
    pub room_width: u32,
    /// The first one that changes, for the margin.
    pub line: u32,
    /// BLK_SIDE_...
    pub side: u32,
    /// It was never shown before: only one answer says it.
    pub is_first: u32,
}
sized!(blk_next_edit_shown);
extern "C" {
    /// What to paint over the view of the editor. The app asks after each frame, as with what else is
    /// over the text. BLK_NEEDS_WIDTHS as `blk_view_frame`, and BLK_UNSUPPORTED without a view or
    /// without `boxes_max`. Its letters have no colours until the lines above it do, which below the
    /// screen takes some `blk_document_colours_run`.
    pub fn blk_next_edit_show(next_edit: *mut blk_next_edit, flags: u32, shown: *mut blk_next_edit_shown) -> blk_result;
}
/// It is of the editor, such as an indentation.
pub const BLK_KEY_NONE: u32 = 0;
/// `blk_next_edit_jump`.
pub const BLK_KEY_JUMP: u32 = 1;
/// `blk_next_edit_accept`.
pub const BLK_KEY_ACCEPT: u32 = 2;
extern "C" {
    /// What Tab does now, as it was shown last. Nothing changes, however many times an app asks. An edit
    /// that is all in a fold needs BLK_KEY_JUMP first, also beside the line of the cursor.
    pub fn blk_next_edit_key(next_edit: *mut blk_next_edit) -> u32;
}
extern "C" {
    /// The cursor goes there and the screen shows it. Then Tab accepts it, until `blk_next_edit_show`
    /// finds the cursor somewhere else.
    /// A place to go to ends here, accepted. If it is in a fold, `blk_folds_reveal` opens it, as after
    /// any other move. BLK_NOTHING_TO_DO if there is none, and BLK_BUSY while a sequence is open.
    pub fn blk_next_edit_jump(next_edit: *mut blk_next_edit) -> blk_result;
}
extern "C" {
    /// Escape. BLK_NOTHING_TO_DO if there is none.
    pub fn blk_next_edit_reject(next_edit: *mut blk_next_edit) -> blk_result;
}
/// Another one came, or the text changed there.
pub const BLK_END_IGNORED: u32 = 0;
pub const BLK_END_ACCEPTED: u32 = 1;
/// Only one that was shown.
pub const BLK_END_REJECTED: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_next_edit_end {
    /// sizeof(blk_next_edit_end)
    pub size: u32,
    pub id: u32,
    /// BLK_END_...
    pub ending: u32,
    /// The first one in which it was shown, or BLK_WAY_HIDDEN if it never was.
    pub way: u32,
    /// The person wrote something else there.
    pub is_typed_over: u32,
    /// The `id` of the one that took its place, or UINT32_MAX.
    pub next: u32,
    /// How many ends there were before it that nobody asked for in time.
    pub lost: u32,
    pub reserved: u32,
}
sized!(blk_next_edit_end);
extern "C" {
    /// How the oldest one ended that the app was not told of, for its source: each one ends once. Up to
    /// 8 of them wait. BLK_NOTHING_TO_DO if there is none.
    pub fn blk_next_edit_end_get(next_edit: *mut blk_next_edit, end: *mut blk_next_edit_end) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_rename_guess {
    /// sizeof(blk_rename_guess)
    pub size: u32,
    pub names_count: u32,
    /// Of the old name, to ask a server for the rename.
    pub place: u64,
    /// The texts and the edits live until the next call about this object.
    pub name_old: blk_piece,
    pub name_new: blk_piece,
    /// The places of the edit where the name changes.
    pub names: *const blk_edit,
    /// What else it does.
    pub others: *const blk_edit,
    pub others_count: u32,
    pub reserved: u32,
}
sized!(blk_rename_guess);
extern "C" {
    /// Whether an edit is really another name for something, as `renameSymbolProcessor` of Monaco. It
    /// needs the colours of its lines. BLK_NOTHING_TO_DO if it is not, and BLK_BUSY while a sequence is
    /// open.
    pub fn blk_next_edit_rename(next_edit: *mut blk_next_edit, edit: *const blk_suggestion, guess: *mut blk_rename_guess) -> blk_result;
}
/// Marks the places of a text that are the same as what is selected, or as the word at the cursor.
/// An app has one object for each of both. The ones of the word may come from a language server.
///
/// As with `blk_finding`, nothing looks at all the text in one call: `blk_echoes_step` goes on. A
/// file of any size may have them.
#[repr(C)]
pub struct blk_echoes {
    _inside: [u8; 0],
    _alone: Alone,
}
/// `DocumentHighlightKind`.
pub const BLK_ECHO_TEXT: u32 = 0;
pub const BLK_ECHO_READ: u32 = 1;
pub const BLK_ECHO_WRITE: u32 = 2;
pub const BLK_ECHO_KINDS: u32 = 3;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_echoes_options {
    /// sizeof(blk_echoes_options)
    pub size: u32,
    /// Of what is searched. Zero is 16 KiB.
    pub text_bytes_max: u32,
    /// Zero is 999: the first ones, as in Monaco.
    pub matches_max: u32,
    /// Zero.
    pub reserved: u32,
    pub allocator: blk_allocator,
    /// Of each kind. One with no `paint` is not painted.
    pub looks: [blk_decoration; BLK_ECHO_KINDS as usize],
}
sized!(blk_echoes_options);
extern "C" {
    /// **Allocates**, once. They are closed.
    pub fn blk_echoes_create(options: *const blk_echoes_options, echoes: *mut *mut blk_echoes) -> blk_result;
}
extern "C" {
    /// They are closed first if they are open. The views that show them leave them before.
    pub fn blk_echoes_destroy(echoes: *mut blk_echoes);
}
extern "C" {
    /// Goes over an editor, which lives until they are closed. There are no marks yet.
    /// BLK_NOTHING_TO_DO if they are already open, and BLK_LIMIT_REACHED if too many objects follow the
    /// document. While they are closed, the ones below that mark something or go are BLK_INVALID.
    pub fn blk_echoes_open(echoes: *mut blk_echoes, editor: *mut blk_editor) -> blk_result;
}
extern "C" {
    pub fn blk_echoes_close(echoes: *mut blk_echoes);
}
/// `selectionHighlightMultiline`.
pub const BLK_ECHOES_SEVERAL_LINES: u32 = 1;
extern "C" {
    /// Marks what is equal to the selection. The app calls it after each command, also one of the box of
    /// find. `units_max` is `selectionHighlightMaxLength`, or zero for any. After an edit the old marks
    /// stay until the new ones are ready; and if the selection is of another text, they go at once.
    /// BLK_LIMIT_REACHED if that text is too long: then there are none.
    pub fn blk_echoes_of_selection(echoes: *mut blk_echoes, flags: u32, units_max: u32) -> blk_result;
}
extern "C" {
    /// Marks the word at the cursor, whole and with its case. While the cursor is on one of the marks
    /// they stay. The app calls it some time after a person moves the cursor, and `blk_echoes_clear`
    /// after an edit or if something else moves it: so does Monaco.
    pub fn blk_echoes_of_word(echoes: *mut blk_echoes) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_echo {
    pub range: blk_range,
    /// BLK_ECHO_...
    pub kind: u32,
    pub reserved: u32,
}
plain!(blk_echo);
extern "C" {
    /// Marks these, which come from a language server, for the text as it is now. BLK_INVALID, and
    /// nothing changes, if a place is not one of the text, or if they are not in order, both by their
    /// starts and by their ends. They may be one over another. BLK_LIMIT_REACHED, and nothing changes
    /// either, with more than `matches_max`.
    pub fn blk_echoes_give(echoes: *mut blk_echoes, given: *const blk_echo, count: u32) -> blk_result;
}
extern "C" {
    pub fn blk_echoes_clear(echoes: *mut blk_echoes);
}
extern "C" {
    /// Goes on for `work` steps, as `blk_finding_step`. 1 when there is nothing left.
    pub fn blk_echoes_step(echoes: *mut blk_echoes, work: u32) -> u32;
}
extern "C" {
    /// The marks that touch a range, by where they start: copies as many as fit, and answers how many
    /// there are. The ones that are selected are not marked.
    pub fn blk_echoes_find(echoes: *mut blk_echoes, start: u64, end: u64, found: *mut blk_echo, found_max: u32) -> u32;
}
extern "C" {
    /// `editor.action.wordHighlight.next` and `prev`: the cursor goes to another mark, and after the
    /// last one comes the first one. BLK_NOTHING_TO_DO if there are none.
    pub fn blk_echoes_go(echoes: *mut blk_echoes, is_back: u32) -> blk_result;
}
extern "C" {
    /// The marks that a view paints, or NULL for none. `place` is 0 or 1, as the ones of the selection
    /// and the ones of the word are two objects; the ones of 1 are over the others. They are in its
    /// frames and in its ruler as decorations, while they are open over the editor of the view.
    pub fn blk_view_echoes_set(view: *mut blk_view, place: u32, echoes: *mut blk_echoes) -> blk_result;
}
/// What changed from one text to another: lines, the parts of them, and lines that went to another
/// place. The same answer as the diff editor of Monaco (`diffAlgorithm: advanced`).
///
/// It is made once, for texts up to some size, and compares any number of pairs, one after another.
/// It works in steps, and another thread may do it: nobody else touches the object meanwhile, and
/// the texts are the ones of two snapshots.
#[repr(C)]
pub struct blk_diff {
    _inside: [u8; 0],
    _alone: Alone,
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_diff_options {
    /// sizeof(blk_diff_options)
    pub size: u32,
    /// Of each text, up to 2^28.
    pub lines_max: u32,
    /// Of each text. A longer one has an answer that may say less.
    pub text_bytes_max: u64,
    pub allocator: blk_allocator,
}
sized!(blk_diff_options);
extern "C" {
    /// **Allocates**, once: 1.5 MiB for 1,000 lines of 40 bytes, and 23 MiB for 100,000.
    pub fn blk_diff_create(options: *const blk_diff_options, diff: *mut *mut blk_diff) -> blk_result;
}
extern "C" {
    pub fn blk_diff_destroy(diff: *mut blk_diff);
}
/// `ignoreTrimWhitespace`: the ones at the ends of the lines.
pub const BLK_DIFF_IGNORES_BLANKS: u32 = 1;
/// `extendToSubwords`: `foo` in `fooBar` changes whole.
pub const BLK_DIFF_WORD_PARTS: u32 = 2;
/// `experimental.showMoves`.
pub const BLK_DIFF_MOVES: u32 = 4;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_diff_question {
    /// sizeof(blk_diff_question)
    pub size: u32,
    /// BLK_DIFF_...
    pub flags: u32,
    pub original: *const blk_text,
    pub modified: *const blk_text,
    /// When to stop looking for a better answer, as Monaco does after `maxComputationTime`: here it
    /// is a number of comparisons, and the same texts always have the same answer. Zero for never.
    /// A good number is 500,000,000, which is like the 5 seconds of its diff editor.
    pub steps_max: u64,
}
sized!(blk_diff_question);
extern "C" {
    /// Starts with two texts, which stay as they are until the end, and forgets the answer before.
    /// BLK_LIMIT_REACHED if one has more lines than `lines_max`.
    pub fn blk_diff_open(diff: *mut blk_diff, question: *const blk_diff_question) -> blk_result;
}
extern "C" {
    /// Looks at more or less so many letters or lines. 1 if there is an answer, and 0 if it needs more.
    pub fn blk_diff_run(diff: *mut blk_diff, work: u32) -> u32;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_diff_info {
    /// sizeof(blk_diff_info)
    pub size: u32,
    pub changes_count: u32,
    pub moves_count: u32,
    /// The steps ended: some changes are larger than they should.
    pub is_late: u32,
    /// Some changes may be larger than they should, for want of memory.
    pub is_coarse: u32,
    /// There may be more moves: the steps ended, or there was no room.
    pub lacks_moves: u32,
}
sized!(blk_diff_info);
extern "C" {
    /// The answer. With its changes the first text is the second one, whatever these numbers say.
    /// BLK_BUSY until `blk_diff_run` says 1, and BLK_INVALID if there are no texts.
    pub fn blk_diff_info_get(diff: *const blk_diff, info: *mut blk_diff_info) -> blk_result;
}
/// If `start` and `end` are the same, the change goes before that line.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_diff_lines {
    pub original: blk_line_range,
    pub modified: blk_line_range,
}
plain!(blk_diff_lines);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_diff_change {
    pub lines: blk_diff_lines,
    /// In the list of `blk_diff_parts`.
    pub parts_first: u32,
    pub parts_count: u32,
}
plain!(blk_diff_change);
/// Bytes of each text.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_diff_part {
    pub original: blk_range,
    pub modified: blk_range,
}
plain!(blk_diff_part);
/// Lines that went to another place, and what changed in them on the way.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_diff_move {
    pub lines: blk_diff_lines,
    /// In the list of `blk_diff_changes`, after the ones of the texts.
    pub changes_first: u32,
    pub changes_count: u32,
}
plain!(blk_diff_move);
extern "C" {
    /// Copy as many as fit, from one of them on, and say how many. The changes are in the order of the
    /// text, `changes_count` of them, and after them come the ones that are inside of a move.
    pub fn blk_diff_changes(diff: *const blk_diff, first: u32, changes: *mut blk_diff_change, changes_max: u32) -> u32;
}
extern "C" {
    pub fn blk_diff_parts(diff: *const blk_diff, first: u32, parts: *mut blk_diff_part, parts_max: u32) -> u32;
}
extern "C" {
    pub fn blk_diff_moves(diff: *const blk_diff, first: u32, moves: *mut blk_diff_move, moves_max: u32) -> u32;
}
/// Makes the edits of a formatter as small as they can be, as `computeMoreMinimalEdits` of Monaco.
/// Many answer with the whole text again: with that, marks and cursors go to its end and undo keeps
/// all of it. What is left here goes to `blk_document_edit`, in one command.
///
/// The text of the document does not change here. One object is for one thread at a time.
#[repr(C)]
pub struct blk_smaller {
    _inside: [u8; 0],
    _alone: Alone,
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_smaller_options {
    /// sizeof(blk_smaller_options)
    pub size: u32,
    /// Of what goes out and of what comes in, in one edit: 100,000. A larger edit stays as it is,
    /// unless it changes nothing.
    pub letters_max: u32,
    pub allocator: blk_allocator,
    /// Given, and left: 16,384.
    pub edits_max: u32,
    /// Of all that the ones that are left write: 1 MiB.
    pub text_bytes_max: u32,
    /// How much of a comparison is remembered: 1,447, with 8 bytes for each one of its square. With
    /// less, two texts that share little may get another answer than in Monaco, as short.
    pub rounds_max: u32,
    /// Zero.
    pub reserved: u32,
}
sized!(blk_smaller_options);
extern "C" {
    /// **Allocates**, once. A zero in a limit is the number that its comment says: 23 MiB with all.
    /// BLK_LIMIT_REACHED if one is too large.
    pub fn blk_smaller_create(options: *const blk_smaller_options, smaller: *mut *mut blk_smaller) -> blk_result;
}
extern "C" {
    pub fn blk_smaller_destroy(smaller: *mut blk_smaller);
}
/// Where there is a choice, a change goes where a person would say.
pub const BLK_SMALLER_PRETTY: u32 = 1;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_smaller_question {
    /// sizeof(blk_smaller_question)
    pub size: u32,
    pub flags: u32,
    /// In any order, with the places of the text as it is now, and without two over the same text.
    /// Monaco formats with BLK_EDIT_MOVES_ANCHORS in all of them, which the smaller ones keep.
    pub edits: *const blk_edit,
    pub count: u32,
    /// Zero.
    pub reserved: u32,
    /// How many letters it may look at in each edit. The call does not go in parts, and a million
    /// take some 2 to 6 ms: with 50,000,000 a whole file is a third of a second at most. Zero is not
    /// a usual number but no limit, and then a file of 50 KB that was in one line may take seconds.
    pub steps_max: u64,
}
sized!(blk_smaller_question);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_smaller_answer {
    /// sizeof(blk_smaller_answer)
    pub size: u32,
    /// Zero if nothing changes.
    pub count: u32,
    /// In order. They last until the next run, and as long as the texts that the app gave.
    pub edits: *const blk_edit,
    /// 1 if some edit stayed as it was, for want of memory or of steps.
    pub is_coarse: u32,
    pub reserved: u32,
}
sized!(blk_smaller_answer);
extern "C" {
    /// BLK_INVALID if a document would not take the edits, or if a text is not UTF-8. A `\r\n` that is
    /// cut between two edits that touch is one break. BLK_LIMIT_REACHED if they are more than
    /// `edits_max`, also when half of a break that is cut has to be one more.
    pub fn blk_smaller_run(smaller: *mut blk_smaller, document: *const blk_document, question: *const blk_smaller_question, answer: *mut blk_smaller_answer) -> blk_result;
}
/// A symbol of a text, as the server of its language gives them. The list has each one before the
/// ones inside of it, and the app keeps their names. These functions **do not allocate**, and only
/// look at the lists that they are given.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_symbol {
    /// Of all of it, and not of its name.
    pub start: u64,
    pub end: u64,
    /// Zero for the ones that are in no other.
    pub depth: u32,
    /// What `blk_symbols_mark` writes.
    /// UINT32_MAX for the ones that are in no other.
    pub parent: u32,
    /// The problems that are in it and not in one inside of it.
    pub marks: u32,
    /// The worst one in it or inside of it. Zero if there are none.
    pub severity: u32,
}
plain!(blk_symbol);
extern "C" {
    /// Where the cursor is, as Monaco says it: the first symbol of depth zero with the place inside, or
    /// at an end; then the first one inside of that one, and so on until none has it. UINT32_MAX in
    /// `found` if there is none. So where one ends and the next one starts it is in the one that ends,
    /// even if the next one has a deeper one there.
    pub fn blk_symbols_at(symbols: *const blk_symbol, count: u32, place: u64, found: *mut u32) -> blk_result;
}
/// A problem of the text, to say which symbols have some.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_outline_mark {
    pub start: u64,
    pub end: u64,
    /// Written: up to where this one and the ones before it go.
    pub reach: u64,
    /// The larger, the worse. Not zero.
    pub severity: u32,
    /// Written: the one that it stays in, or UINT32_MAX.
    pub symbol: u32,
}
plain!(blk_outline_mark);
extern "C" {
    /// Says which problems each symbol has. The problems are in order, by where they start and then by
    /// where they end; BLK_INVALID if they are not, or if a symbol is more than one deeper than the one
    /// before.
    pub fn blk_symbols_mark(symbols: *mut blk_symbol, count: u32, marks: *mut blk_outline_mark, marks_count: u32) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_problem {
    /// An empty one is easier to find with the range of its word: blk_editor_word.
    pub start: u64,
    pub end: u64,
    /// The app numbers its files, in the order to go through them.
    pub file: u32,
    /// The larger, the worse.
    pub severity: u32,
    /// Of the app.
    pub id: u32,
    /// Zero.
    pub reserved: u32,
}
plain!(blk_problem);
pub const BLK_PROBLEMS_BY_PLACE: u32 = 0;
/// The worst first, in each file.
pub const BLK_PROBLEMS_BY_SEVERITY: u32 = 1;
extern "C" {
    /// Puts them in the order to go through them. BLK_INVALID if one ends before it starts.
    pub fn blk_problems_sort(problems: *mut blk_problem, count: u32, order: u32) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_problems_question {
    /// Of the cursor.
    pub place: u64,
    /// Of the cursor.
    pub file: u32,
    /// The one that is shown, or UINT32_MAX.
    pub current: u32,
    /// 1 for the next one, and 0 for the one before.
    pub is_next: u32,
    /// Zero.
    pub reserved: u32,
}
plain!(blk_problems_question);
extern "C" {
    /// The next problem or the one before, going around. If none is shown, it is the first one of the
    /// file, in the order of the list, that has the cursor or starts after it; to go back, the one
    /// before that one if it does not have the cursor. So by place the one under the cursor goes first,
    /// and by severity, as in Monaco, a worse one after the cursor goes before it.
    /// BLK_NOTHING_TO_DO if there are none. From the one that is shown it reads only that one and the
    /// one that it answers, so a step takes the same in a list of any size.
    pub fn blk_problems_next(problems: *const blk_problem, count: u32, question: *const blk_problems_question, next: *mut u32) -> blk_result;
}
/// A place that a language server gives, for a definition or for the references of a symbol. Its
/// file may not be open, so it has lines and UTF-16 units, as the server says them.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_reference {
    /// Its address. The app writes the same one for the same file.
    pub file: blk_piece,
    pub line: u32,
    pub unit: u32,
    pub line_end: u32,
    pub unit_end: u32,
    /// Of the app: its place in the answer. The first one to go to is usually the 0.
    pub id: u32,
    /// Zero.
    pub reserved: u32,
}
plain!(blk_reference);
extern "C" {
    /// Puts them in the order to go through them, by file and place, and takes out the ones that are
    /// there twice. `left` is how many there are then. These functions **do not allocate**.
    pub fn blk_references_sort(references: *mut blk_reference, count: u32, left: *mut u32) -> blk_result;
}
extern "C" {
    /// The nearest to a place, which only needs its file, its line and its unit: the address that starts
    /// with more of the letters of the one of the place goes first, and then the lines decide. As in
    /// Monaco, one that only goes on after that address, as `main.cpp` for `main.c`, is as near as the
    /// same file. BLK_NOTHING_TO_DO if there are none.
    pub fn blk_references_nearest(references: *const blk_reference, count: u32, place: *const blk_reference, nearest: *mut u32) -> blk_result;
}
extern "C" {
    /// The next one or the one before, going around. It reads only these two, so a step takes the same
    /// in a list of any size.
    pub fn blk_references_next(references: *const blk_reference, count: u32, current: u32, is_next: u32, next: *mut u32) -> blk_result;
}
/// The server says which problems it solves.
pub const BLK_ACTION_SOLVES: u32 = 1;
/// The best one for its problem.
pub const BLK_ACTION_PREFERRED: u32 = 2;
/// To show it with the reason why it cannot be used.
pub const BLK_ACTION_DISABLED: u32 = 4;
pub const BLK_ACTION_OF_AI: u32 = 8;
/// All of them.
pub const BLK_ACTION_FLAGS: u32 = 15;
/// An action that a language server offers for a place. The app keeps its name and what it does.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_action {
    /// As the server says it, such as `refactor.extract`. It may be empty.
    pub kind: blk_piece,
    /// Of the app: its place in the answers of all the servers.
    pub id: u32,
    /// BLK_ACTION_*
    pub flags: u32,
}
plain!(blk_action);
/// Also the ones of the whole file, of the kind `source`.
pub const BLK_ACTIONS_OF_SOURCE: u32 = 1;
/// Only those.
pub const BLK_ACTIONS_PREFERRED: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_actions_filter {
    /// sizeof(blk_actions_filter)
    pub size: u32,
    /// BLK_ACTIONS_*
    pub flags: u32,
    /// Only what is of this kind. A NULL text is no kind in particular.
    pub include: blk_piece,
    /// The kinds that are left out, unless `include` is a part of them.
    pub excludes: *const blk_piece,
    pub excludes_count: u32,
    /// Zero.
    pub reserved: u32,
}
sized!(blk_actions_filter);
/// What there is after the filter. It says which lamp to show.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_actions_info {
    pub count: u32,
    /// The ones that are not disabled.
    pub good: u32,
    /// A `quickfix` that is preferred.
    pub has_fix: u32,
    pub has_ai: u32,
    /// Also when there are none.
    pub is_all_ai: u32,
    pub reserved: u32,
}
plain!(blk_actions_info);
extern "C" {
    /// Leaves the actions that the filter lets pass, in the order to show them, as Monaco:
    /// - The ones with BLK_ACTION_OF_AI go after all the others, also if they solve a problem.
    /// - Then the ones that solve a problem go first.
    /// - Then the preferred ones go first.
    /// - What is the same in all of that goes by `id`. The disabled ones are among the others.
    pub fn blk_actions_choose(actions: *mut blk_action, count: u32, filter: *const blk_actions_filter, info: *mut blk_actions_info) -> blk_result;
}
extern "C" {
    /// Writes 1 in `may` if a server that offers a kind may give something that the filter lets pass,
    /// and 0 if there is no need to ask it.
    pub fn blk_actions_may_give(filter: *const blk_actions_filter, kind: *const blk_piece, may: *mut u32) -> blk_result;
}
extern "C" {
    /// Writes 1 in `is_on_code` if the main selection has something, or touches a letter that is not a
    /// blank. An app that shows a lamp only there (`lightbulb.enabled: onCode`) asks no server
    /// otherwise.
    pub fn blk_actions_on_code(editor: *mut blk_editor, is_on_code: *mut u32) -> blk_result;
}
/// The headings of a text, to write them over a small picture of it, as Monaco does in its minimap.
/// They are its regions, as `// #region Tests`, and its marks, as `// MARK: Tests`.
///
/// It reads the text in steps and never changes it, so another thread may do it over a snapshot.
#[repr(C)]
pub struct blk_headings {
    _inside: [u8; 0],
    _alone: Alone,
}
/// `showRegionSectionHeaders`.
pub const BLK_HEADINGS_REGIONS: u32 = 1;
/// `showMarkSectionHeaders`.
pub const BLK_HEADINGS_MARKS: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_headings_options {
    /// sizeof(blk_headings_options)
    pub size: u32,
    /// BLK_HEADINGS_..., at least one.
    pub flags: u32,
    pub allocator: blk_allocator,
    /// `markSectionHeaderRegex`: a pattern of JavaScript with a group `label`, and a group
    /// `separator` if some of the marks have a line above. Without it, the one of Monaco.
    pub pattern: blk_piece,
}
sized!(blk_headings_options);
extern "C" {
    /// **Allocates**, once. BLK_INVALID if JavaScript would not take the pattern, or if it takes an
    /// empty text; BLK_UNSUPPORTED if only this does not take it; and BLK_LIMIT_REACHED if it is too
    /// long. They are not over any text.
    pub fn blk_headings_create(options: *const blk_headings_options, headings: *mut *mut blk_headings) -> blk_result;
}
extern "C" {
    pub fn blk_headings_destroy(headings: *mut blk_headings);
}
extern "C" {
    /// Starts with a text, which stays as it is until the last one. The language says what a region is,
    /// and what the end of a comment is, which is not in the name of a mark. Without a language, there
    /// are no regions.
    pub fn blk_headings_open(headings: *mut blk_headings, text: *const blk_text, languages: *const blk_languages, language: u32) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_heading {
    /// All of it.
    pub range: blk_range,
    /// Its name, which is empty if it is only a line. With a pattern of the app it may be outside of
    /// `range`.
    pub label: blk_range,
    pub has_line: u32,
    /// Then it is a heading only if it is in a comment: its colour says so.
    pub is_mark: u32,
}
plain!(blk_heading);
extern "C" {
    /// The next one: all the regions, and then all the marks. BLK_BUSY if it looked at more or less
    /// `work` bytes and there is more text, and BLK_NOTHING_TO_DO after the last one. BLK_INVALID before
    /// `blk_headings_open`.
    pub fn blk_headings_next(headings: *mut blk_headings, work: u32, heading: *mut blk_heading) -> blk_result;
}
/// Reads a text and finds what an editor marks in it. It allocates nothing and keeps no text, so
/// another thread may do it over a snapshot. Nothing of this goes from one line to the next one:
/// after an edit, only the lines that changed are read again.
/// `https://...`: `LinkComputer`.
pub const BLK_SCAN_ADDRESSES: u32 = 0;
/// Colours, as `#ff8800` or `hsl(30, 100%, 50%)`.
pub const BLK_SCAN_TINTS: u32 = 1;
/// Letters that are not what they seem: `unicodeHighlight`.
pub const BLK_SCAN_LOOKALIKES: u32 = 2;
/// It is not of ASCII: `nonBasicASCII`.
pub const BLK_LOOKALIKE_FOREIGN: u32 = 1;
/// It is not seen: `invisibleCharacters`.
pub const BLK_LOOKALIKE_INVISIBLE: u32 = 2;
/// It looks like one of ASCII: `ambiguousCharacters`.
pub const BLK_LOOKALIKE_AMBIGUOUS: u32 = 4;
pub const BLK_LOOKALIKE_ALLOWED_MAX: u32 = 256;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_lookalike_options {
    /// sizeof(blk_lookalike_options)
    pub size: u32,
    /// BLK_LOOKALIKE_..., what is looked for.
    pub kinds: u32,
    /// `allowedLocales`: what `blk_lookalike_language` says of each one, joined.
    pub languages: u32,
    pub allowed_count: u32,
    /// `allowedCharacters`, in order and once each.
    pub allowed: *const u32,
}
sized!(blk_lookalike_options);
extern "C" {
    /// The bit of a language, as `es` or `pt-BR`. Zero if nothing is known of it.
    pub fn blk_lookalike_language(name: *const c_char, name_bytes: u64) -> u32;
}
extern "C" {
    /// In which other languages an ambiguous letter would be a usual one: their bits.
    pub fn blk_lookalike_usual_in(options: *const blk_lookalike_options, letter: u32) -> u32;
}
extern "C" {
    /// The name of a language by its bit, or NULL.
    pub fn blk_lookalike_language_name(language: u32) -> *const c_char;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_tint {
    pub red: u8,
    pub green: u8,
    pub blue: u8,
    pub reserved: u8,
    /// In thousandths: 1,000 is a whole colour.
    pub alpha: u32,
}
plain!(blk_tint);
/// Where a scan is. The app keeps it, and only reads or writes it with these calls.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_scan {
    /// sizeof(blk_scan)
    pub size: u32,
    /// BLK_SCAN_...
    pub what: u32,
    pub inside: [u32; 8],
}
sized!(blk_scan);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_scan_found {
    pub range: blk_range,
    /// Of BLK_SCAN_TINTS.
    pub tint: blk_tint,
    /// Of BLK_SCAN_LOOKALIKES: BLK_LOOKALIKE_...
    pub lookalike: u32,
    /// The letter of ASCII, if it is an ambiguous one.
    pub looks_like: u32,
}
plain!(blk_scan_found);
extern "C" {
    /// From the start of a line. `options` is only for BLK_SCAN_LOOKALIKES, and lives as long as the
    /// scan does.
    pub fn blk_scan_open(text: *const blk_text, what: u32, line: u32, scan: *mut blk_scan) -> blk_result;
}
extern "C" {
    /// Finds the next one before a place, which is where a line starts or the end of the text.
    /// BLK_NOTHING_TO_DO if there are no more. It reads up to `*bytes` bytes, which goes down with what
    /// it read: BLK_BUSY if they were not enough, and the next call goes on. BLK_INVALID, and nothing is
    /// read, if the scan is not of this text or if the text changed since then: the app opens another
    /// one. A snapshot is the same text as its document when it was taken.
    pub fn blk_scan_next(text: *const blk_text, scan: *mut blk_scan, options: *const blk_lookalike_options, to: u64, bytes: *mut u64, found: *mut blk_scan_found) -> blk_result;
}
/// `rgb(255, 136, 0)`, or `rgba` if it is not whole.
pub const BLK_TINT_RGB: u32 = 0;
pub const BLK_TINT_HSL: u32 = 1;
pub const BLK_TINT_HEX: u32 = 2;
pub const BLK_TINT_TEXT_MAX: u32 = 32;
extern "C" {
    /// Writes a colour in one of the forms, without a zero at the end. `*text_bytes` is how many it has.
    pub fn blk_tint_write(tint: *const blk_tint, form: u32, text: *mut u8, text_bytes: *mut u32) -> blk_result;
}
/// Remembers how the selections of an editor grew, so that they shrink by the same steps:
/// `SmartSelectController`. One is enough for all the editors of an app.
#[repr(C)]
pub struct blk_growing {
    _inside: [u8; 0],
    _alone: Alone,
}
/// `selectLeadingAndTrailingWhitespace` of `smartSelect`.
pub const BLK_GROW_LINES: u32 = 1;
/// `selectSubwords`.
pub const BLK_GROW_SUBWORDS: u32 = 2;
extern "C" {
    /// **Allocates**, once. `cursors_max` is the most that any of the editors has.
    pub fn blk_growing_create(allocator: *const blk_allocator, cursors_max: u32, growing: *mut *mut blk_growing) -> blk_result;
}
extern "C" {
    pub fn blk_growing_destroy(growing: *mut blk_growing);
}
extern "C" {
    /// The one that BLK_DO_GROW and BLK_DO_SHRINK of an editor use, or NULL for none. It starts again
    /// from the selections that there are. They look at the brackets of `blk_editor_brackets_set` too.
    /// NULL before it is destroyed. BLK_INVALID if it is for fewer cursors than the editor may have.
    pub fn blk_editor_growing_set(editor: *mut blk_editor, growing: *mut blk_growing, flags: u32) -> blk_result;
}
extern "C" {
    /// Its BLK_GROW_... flags.
    pub fn blk_editor_growing_get(editor: *const blk_editor) -> u32;
}
/// The lines that stay at the top of a view while what they start is under them: `stickyScroll`.
/// They are the first lines of the folds of its editor, so without `blk_folds` there are none.
///
/// What a command shows may be under them. As Monaco does, the app sets `rows_around` of the view
/// to at least `lines_max`.
#[repr(C)]
pub struct blk_sticky {
    _inside: [u8; 0],
    _alone: Alone,
}
pub const BLK_STICKY_MAX: u32 = 20;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_sticky_options {
    /// sizeof(blk_sticky_options)
    pub size: u32,
    /// `maxLineCount`: zero is 5. They take a quarter of the
    /// screen at most.
    pub lines_max: u32,
    pub allocator: blk_allocator,
    /// It lives longer.
    pub view: *mut blk_view,
}
sized!(blk_sticky_options);
extern "C" {
    /// **Allocates**, once. BLK_LIMIT_REACHED if too many objects follow the document.
    pub fn blk_sticky_create(options: *const blk_sticky_options, sticky: *mut *mut blk_sticky) -> blk_result;
}
extern "C" {
    pub fn blk_sticky_destroy(sticky: *mut blk_sticky);
}
extern "C" {
    /// These lines, for the last frame of the view: one row for each one, from the outside in, with no
    /// selections. They go over the ones of the view, and each one over the ones after it: the last one
    /// goes up while what it starts ends. `end_lines` may be NULL, or have room for BLK_STICKY_MAX: the
    /// last line of what each one starts. What it gives is valid until the next one, and
    /// BLK_NEEDS_WIDTHS is as in `blk_view_frame`. The rows go with the `scroll_top` of this same frame.
    /// If it is not the one of the last frame of the view, the lines above were measured now, and the
    /// view needs another frame. Each one has the height that its row has in the view, which
    /// `blk_view_tall_add` may have changed, and none goes above the start of everything.
    pub fn blk_sticky_frame(sticky: *mut blk_sticky, frame: *mut blk_frame, end_lines: *mut u32) -> blk_result;
}
/// A regular expression of JavaScript that an app runs over a text by itself, for what is not find:
/// a search of its own, or what a line has. It is of one thread at a time.
#[repr(C)]
pub struct blk_pattern {
    _inside: [u8; 0],
    _alone: Alone,
}
/// `i`
pub const BLK_PATTERN_IGNORES_CASE: u32 = 1;
/// `u`
pub const BLK_PATTERN_UNICODE: u32 = 2;
/// `m`
pub const BLK_PATTERN_LINES: u32 = 4;
/// `s`
pub const BLK_PATTERN_DOT_ALL: u32 = 8;
/// As Vim reads a text: a class, a dot and the ones like them take a letter with its marks, as `e`
/// and U+0301, and do not start in the middle of one. A letter of the pattern is only itself, and no
/// match ends before a mark.
pub const BLK_PATTERN_WHOLE_LETTERS: u32 = 32;
/// `\<` and `\>` are where a word starts and where it ends, by `blk_pattern_words_set`.
pub const BLK_PATTERN_WORDS: u32 = 64;
/// As Vim looks behind: `(?<=a)` and `(?<!a)` do not go farther than the line before. `(?<3=a)` and
/// `(?<3!a)`, its `\@3<=` and `\@3<!`, look only some 3 bytes back: a letter that starts there is
/// looked at whole. In the line before they start again from its end.
pub const BLK_PATTERN_LOOK_LIMITS: u32 = 128;
/// With the whole match, which is the first one.
pub const BLK_PATTERN_GROUPS_MAX: u32 = 24;
extern "C" {
    /// **Allocates**, once, 1.6 MiB. It has no pattern yet.
    pub fn blk_pattern_create(allocator: *const blk_allocator, pattern: *mut *mut blk_pattern) -> blk_result;
}
extern "C" {
    pub fn blk_pattern_destroy(pattern: *mut blk_pattern);
}
/// Of which kind of word a letter is: a number of the app, or zero if it is of no word.
pub type blk_letter_kind = Option<unsafe extern "C" fn(context: *mut c_void, letter: u32) -> u32>;
extern "C" {
    /// What BLK_PATTERN_WORDS asks: a word ends where the kind of its letters changes, so `変数` and
    /// `foo` may be two words with nothing between them. Both live as long as the pattern, or until the
    /// next ones. If the pattern of now asks for them, it has to be set again. NULL takes them away.
    pub fn blk_pattern_words_set(pattern: *mut blk_pattern, kind: blk_letter_kind, context: *mut c_void);
}
extern "C" {
    /// Compiles one in the place of the last one. BLK_INVALID if JavaScript would not take it either,
    /// BLK_UNSUPPORTED if only this does not. BLK_INVALID too if it asks for words and there are no
    /// kinds. BLK_LIMIT_REACHED if it is too long, if it has more groups than fit, or if something is
    /// repeated a number of times larger than 65,534 for one letter, as in `.{2000,}`, or than 1,000 for
    /// anything else.
    pub fn blk_pattern_set(pattern: *mut blk_pattern, source: *const u8, source_bytes: u64, flags: u32) -> blk_result;
}
extern "C" {
    /// The first match that starts at a byte or after it. What is before can be looked at. A group that
    /// took no part is from UINT64_MAX. BLK_NOTHING_TO_DO if there is none, and BLK_LIMIT_REACHED if it
    /// would take too long to know.
    pub fn blk_pattern_find(pattern: *mut blk_pattern, text: *const blk_text, from: u64, groups: *mut blk_range, groups_count: *mut u32) -> blk_result;
}
/// A text in the place of what a document has up to a byte.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_pattern_before {
    pub text: blk_piece,
    /// The byte of the document that goes after it.
    pub start: u64,
}
plain!(blk_pattern_before);
extern "C" {
    /// The same in another text: the one of `before`, and then what `text` has from its `start` on. It
    /// is for who replaces one match after another and does not write yet: it is what there will be
    /// there, so a `^` or a look behind see that, and not what goes away. `from` and the groups are
    /// places of that text, counted from its first byte. BLK_INVALID also if `before` is not UTF-8,
    /// and BLK_LIMIT_REACHED also if all of it has 4 GiB or more. NULL is nothing, and a start of 0.
    pub fn blk_pattern_find_after(pattern: *mut blk_pattern, text: *const blk_text, before: *const blk_pattern_before, from: u64, groups: *mut blk_range, groups_count: *mut u32) -> blk_result;
}
extern "C" {
    /// How many columns a letter takes where they are counted: 2 for the ones of East Asia and most
    /// emoji, as `editor.column` of Monaco does, and 1 for any other.
    pub fn blk_letter_columns(point: u32) -> u32;
}

/// The size of each struct and the place of each field, for the tests.
#[doc(hidden)]
pub const LAYOUT: &[Layout] = &[
    ("blk_allocator", size_of::<blk_allocator>(), &[
        ("context", offset_of!(blk_allocator, context)),
        ("allocate", offset_of!(blk_allocator, allocate)),
        ("release", offset_of!(blk_allocator, release)),
    ]),
    ("blk_document_options", size_of::<blk_document_options>(), &[
        ("size", offset_of!(blk_document_options, size)),
        ("flags", offset_of!(blk_document_options, flags)),
        ("allocator", offset_of!(blk_document_options, allocator)),
        ("text", offset_of!(blk_document_options, text)),
        ("text_bytes", offset_of!(blk_document_options, text_bytes)),
        ("text_bytes_max", offset_of!(blk_document_options, text_bytes_max)),
        ("undo_steps_max", offset_of!(blk_document_options, undo_steps_max)),
        ("edits_max", offset_of!(blk_document_options, edits_max)),
        ("anchors_max", offset_of!(blk_document_options, anchors_max)),
        ("reserved", offset_of!(blk_document_options, reserved)),
    ]),
    ("blk_document_info", size_of::<blk_document_info>(), &[
        ("size", offset_of!(blk_document_info, size)),
        ("newline", offset_of!(blk_document_info, newline)),
        ("version", offset_of!(blk_document_info, version)),
        ("content", offset_of!(blk_document_info, content)),
        ("has_mark", offset_of!(blk_document_info, has_mark)),
        ("newline_mixed", offset_of!(blk_document_info, newline_mixed)),
        ("can_undo", offset_of!(blk_document_info, can_undo)),
        ("can_redo", offset_of!(blk_document_info, can_redo)),
        ("reserved_bytes", offset_of!(blk_document_info, reserved_bytes)),
    ]),
    ("blk_edit", size_of::<blk_edit>(), &[
        ("start", offset_of!(blk_edit, start)),
        ("end", offset_of!(blk_edit, end)),
        ("text", offset_of!(blk_edit, text)),
        ("text_bytes", offset_of!(blk_edit, text_bytes)),
        ("flags", offset_of!(blk_edit, flags)),
        ("reserved", offset_of!(blk_edit, reserved)),
    ]),
    ("blk_command", size_of::<blk_command>(), &[
        ("size", offset_of!(blk_command, size)),
        ("flags", offset_of!(blk_command, flags)),
        ("edits", offset_of!(blk_command, edits)),
        ("count", offset_of!(blk_command, count)),
        ("tag", offset_of!(blk_command, tag)),
    ]),
    ("blk_answer", size_of::<blk_answer>(), &[
        ("size", offset_of!(blk_answer, size)),
        ("undo_forgotten", offset_of!(blk_answer, undo_forgotten)),
        ("missing_bytes", offset_of!(blk_answer, missing_bytes)),
        ("tag", offset_of!(blk_answer, tag)),
        ("is_almost_full", offset_of!(blk_answer, is_almost_full)),
    ]),
    ("blk_place", size_of::<blk_place>(), &[
        ("byte", offset_of!(blk_place, byte)),
        ("line", offset_of!(blk_place, line)),
        ("point", offset_of!(blk_place, point)),
        ("unit", offset_of!(blk_place, unit)),
    ]),
    ("blk_change", size_of::<blk_change>(), &[
        ("start", offset_of!(blk_change, start)),
        ("end_old", offset_of!(blk_change, end_old)),
        ("end_new", offset_of!(blk_change, end_new)),
    ]),
    ("blk_anchor", size_of::<blk_anchor>(), &[
        ("index", offset_of!(blk_anchor, index)),
        ("age", offset_of!(blk_anchor, age)),
    ]),
    ("blk_position", size_of::<blk_position>(), &[
        ("line", offset_of!(blk_position, line)),
        ("column", offset_of!(blk_position, column)),
    ]),
    ("blk_save", size_of::<blk_save>(), &[
        ("size", offset_of!(blk_save, size)),
        ("newline", offset_of!(blk_save, newline)),
        ("flags", offset_of!(blk_save, flags)),
        ("stage", offset_of!(blk_save, stage)),
        ("byte", offset_of!(blk_save, byte)),
    ]),
    ("blk_search_options", size_of::<blk_search_options>(), &[
        ("size", offset_of!(blk_search_options, size)),
        ("flags", offset_of!(blk_search_options, flags)),
        ("pattern", offset_of!(blk_search_options, pattern)),
        ("pattern_bytes", offset_of!(blk_search_options, pattern_bytes)),
        ("separators", offset_of!(blk_search_options, separators)),
        ("separators_bytes", offset_of!(blk_search_options, separators_bytes)),
        ("start", offset_of!(blk_search_options, start)),
        ("end", offset_of!(blk_search_options, end)),
    ]),
    ("blk_search", size_of::<blk_search>(), &[
        ("inside", offset_of!(blk_search, inside)),
    ]),
    ("blk_match", size_of::<blk_match>(), &[
        ("start", offset_of!(blk_match, start)),
        ("end", offset_of!(blk_match, end)),
    ]),
    ("blk_grammar", size_of::<blk_grammar>(), &[
        ("size", offset_of!(blk_grammar, size)),
        ("numbers_count", offset_of!(blk_grammar, numbers_count)),
        ("numbers", offset_of!(blk_grammar, numbers)),
        ("text", offset_of!(blk_grammar, text)),
        ("text_bytes", offset_of!(blk_grammar, text_bytes)),
    ]),
    ("blk_token", size_of::<blk_token>(), &[
        ("start", offset_of!(blk_token, start)),
        ("type", offset_of!(blk_token, r#type)),
        ("language", offset_of!(blk_token, language)),
    ]),
    ("blk_line_colours", size_of::<blk_line_colours>(), &[
        ("size", offset_of!(blk_line_colours, size)),
        ("state", offset_of!(blk_line_colours, state)),
        ("text_bytes", offset_of!(blk_line_colours, text_bytes)),
        ("text", offset_of!(blk_line_colours, text)),
        ("tokens", offset_of!(blk_line_colours, tokens)),
        ("tokens_max", offset_of!(blk_line_colours, tokens_max)),
        ("tokens_count", offset_of!(blk_line_colours, tokens_count)),
        ("outcome", offset_of!(blk_line_colours, outcome)),
        ("is_cut", offset_of!(blk_line_colours, is_cut)),
    ]),
    ("blk_author", size_of::<blk_author>(), &[
        ("size", offset_of!(blk_author, size)),
        ("reserved", offset_of!(blk_author, reserved)),
        ("context", offset_of!(blk_author, context)),
        ("fits", offset_of!(blk_author, fits)),
        ("change", offset_of!(blk_author, change)),
        ("undo", offset_of!(blk_author, undo)),
    ]),
    ("blk_selection", size_of::<blk_selection>(), &[
        ("anchor", offset_of!(blk_selection, anchor)),
        ("cursor", offset_of!(blk_selection, cursor)),
    ]),
    ("blk_editor_settings", size_of::<blk_editor_settings>(), &[
        ("size", offset_of!(blk_editor_settings, size)),
        ("flags", offset_of!(blk_editor_settings, flags)),
        ("tab_size", offset_of!(blk_editor_settings, tab_size)),
        ("indent_size", offset_of!(blk_editor_settings, indent_size)),
        ("cursors_limit", offset_of!(blk_editor_settings, cursors_limit)),
        ("page_size", offset_of!(blk_editor_settings, page_size)),
        ("auto_indent", offset_of!(blk_editor_settings, auto_indent)),
        ("close_brackets", offset_of!(blk_editor_settings, close_brackets)),
        ("close_quotes", offset_of!(blk_editor_settings, close_quotes)),
        ("close_comments", offset_of!(blk_editor_settings, close_comments)),
        ("overtype_closed", offset_of!(blk_editor_settings, overtype_closed)),
        ("delete_closed", offset_of!(blk_editor_settings, delete_closed)),
        ("surround", offset_of!(blk_editor_settings, surround)),
        ("multi_paste", offset_of!(blk_editor_settings, multi_paste)),
        ("match_mode", offset_of!(blk_editor_settings, match_mode)),
        ("reserved", offset_of!(blk_editor_settings, reserved)),
        ("word_separators_bytes", offset_of!(blk_editor_settings, word_separators_bytes)),
        ("word_separators", offset_of!(blk_editor_settings, word_separators)),
        ("compare", offset_of!(blk_editor_settings, compare)),
        ("compare_context", offset_of!(blk_editor_settings, compare_context)),
    ]),
    ("blk_editor_options", size_of::<blk_editor_options>(), &[
        ("size", offset_of!(blk_editor_options, size)),
        ("cursors_max", offset_of!(blk_editor_options, cursors_max)),
        ("allocator", offset_of!(blk_editor_options, allocator)),
        ("document", offset_of!(blk_editor_options, document)),
        ("edits_max", offset_of!(blk_editor_options, edits_max)),
        ("text_bytes_max", offset_of!(blk_editor_options, text_bytes_max)),
        ("undo_groups_max", offset_of!(blk_editor_options, undo_groups_max)),
        ("undo_selections_max", offset_of!(blk_editor_options, undo_selections_max)),
        ("line_bytes_max", offset_of!(blk_editor_options, line_bytes_max)),
        ("closed_max", offset_of!(blk_editor_options, closed_max)),
        ("compose_bytes_max", offset_of!(blk_editor_options, compose_bytes_max)),
        ("sort_lines_max", offset_of!(blk_editor_options, sort_lines_max)),
        ("cursor_undo_selections_max", offset_of!(blk_editor_options, cursor_undo_selections_max)),
        ("find_bytes_max", offset_of!(blk_editor_options, find_bytes_max)),
        ("snippet_markers_max", offset_of!(blk_editor_options, snippet_markers_max)),
        ("snippet_bytes_max", offset_of!(blk_editor_options, snippet_bytes_max)),
        ("snippet_edits_max", offset_of!(blk_editor_options, snippet_edits_max)),
        ("linked_ranges_max", offset_of!(blk_editor_options, linked_ranges_max)),
        ("settings", offset_of!(blk_editor_options, settings)),
    ]),
    ("blk_find", size_of::<blk_find>(), &[
        ("size", offset_of!(blk_find, size)),
        ("fields", offset_of!(blk_find, fields)),
        ("text_bytes", offset_of!(blk_find, text_bytes)),
        ("text", offset_of!(blk_find, text)),
        ("is_revealed", offset_of!(blk_find, is_revealed)),
        ("is_regex", offset_of!(blk_find, is_regex)),
        ("is_whole_word", offset_of!(blk_find, is_whole_word)),
        ("is_matching_case", offset_of!(blk_find, is_matching_case)),
    ]),
    ("blk_range", size_of::<blk_range>(), &[
        ("start", offset_of!(blk_range, start)),
        ("end", offset_of!(blk_range, end)),
    ]),
    ("blk_line_range", size_of::<blk_line_range>(), &[
        ("start", offset_of!(blk_line_range, start)),
        ("end", offset_of!(blk_line_range, end)),
    ]),
    ("blk_block_indent", size_of::<blk_block_indent>(), &[
        ("inside", offset_of!(blk_block_indent, inside)),
        ("after", offset_of!(blk_block_indent, after)),
    ]),
    ("blk_copied", size_of::<blk_copied>(), &[
        ("start", offset_of!(blk_copied, start)),
        ("end", offset_of!(blk_copied, end)),
        ("is_line", offset_of!(blk_copied, is_line)),
        ("reserved", offset_of!(blk_copied, reserved)),
    ]),
    ("blk_editor_answer", size_of::<blk_editor_answer>(), &[
        ("size", offset_of!(blk_editor_answer, size)),
        ("cursors_left_out", offset_of!(blk_editor_answer, cursors_left_out)),
        ("missing_bytes", offset_of!(blk_editor_answer, missing_bytes)),
        ("undo_forgotten", offset_of!(blk_editor_answer, undo_forgotten)),
        ("is_almost_full", offset_of!(blk_editor_answer, is_almost_full)),
        ("line_needed", offset_of!(blk_editor_answer, line_needed)),
        ("is_open", offset_of!(blk_editor_answer, is_open)),
        ("is_showing_find_options", offset_of!(blk_editor_answer, is_showing_find_options)),
        ("text_done", offset_of!(blk_editor_answer, text_done)),
        ("transforms_left_out", offset_of!(blk_editor_answer, transforms_left_out)),
        ("reserved", offset_of!(blk_editor_answer, reserved)),
        ("is_edited", offset_of!(blk_editor_answer, is_edited)),
        ("limit_full", offset_of!(blk_editor_answer, limit_full)),
    ]),
    ("blk_piece", size_of::<blk_piece>(), &[
        ("text", offset_of!(blk_piece, text)),
        ("text_bytes", offset_of!(blk_piece, text_bytes)),
    ]),
    ("blk_editor_command", size_of::<blk_editor_command>(), &[
        ("size", offset_of!(blk_editor_command, size)),
        ("kind", offset_of!(blk_editor_command, kind)),
        ("flags", offset_of!(blk_editor_command, flags)),
        ("count", offset_of!(blk_editor_command, count)),
        ("place", offset_of!(blk_editor_command, place)),
        ("from", offset_of!(blk_editor_command, from)),
        ("text_bytes", offset_of!(blk_editor_command, text_bytes)),
        ("visible", offset_of!(blk_editor_command, visible)),
        ("way", offset_of!(blk_editor_command, way)),
        ("texts_count", offset_of!(blk_editor_command, texts_count)),
        ("units_before", offset_of!(blk_editor_command, units_before)),
        ("units_after", offset_of!(blk_editor_command, units_after)),
        ("units_moved", offset_of!(blk_editor_command, units_moved)),
        ("aside", offset_of!(blk_editor_command, aside)),
        ("reserved", offset_of!(blk_editor_command, reserved)),
        ("text", offset_of!(blk_editor_command, text)),
        ("texts", offset_of!(blk_editor_command, texts)),
    ]),
    ("blk_snippet_edit", size_of::<blk_snippet_edit>(), &[
        ("start", offset_of!(blk_snippet_edit, start)),
        ("end", offset_of!(blk_snippet_edit, end)),
        ("text", offset_of!(blk_snippet_edit, text)),
        ("blanks", offset_of!(blk_snippet_edit, blanks)),
        ("reserved", offset_of!(blk_snippet_edit, reserved)),
    ]),
    ("blk_snippet", size_of::<blk_snippet>(), &[
        ("size", offset_of!(blk_snippet, size)),
        ("flags", offset_of!(blk_snippet, flags)),
        ("text", offset_of!(blk_snippet, text)),
        ("edits", offset_of!(blk_snippet, edits)),
        ("edits_count", offset_of!(blk_snippet, edits_count)),
        ("units_before", offset_of!(blk_snippet, units_before)),
        ("units_after", offset_of!(blk_snippet, units_after)),
        ("offset_minutes", offset_of!(blk_snippet, offset_minutes)),
        ("time_ms", offset_of!(blk_snippet, time_ms)),
        ("random_first", offset_of!(blk_snippet, random_first)),
        ("random_second", offset_of!(blk_snippet, random_second)),
        ("path", offset_of!(blk_snippet, path)),
        ("relative_path", offset_of!(blk_snippet, relative_path)),
        ("workspace_name", offset_of!(blk_snippet, workspace_name)),
        ("workspace_folder", offset_of!(blk_snippet, workspace_folder)),
        ("clipboard", offset_of!(blk_snippet, clipboard)),
        ("timezone", offset_of!(blk_snippet, timezone)),
    ]),
    ("blk_snippet_state", size_of::<blk_snippet_state>(), &[
        ("size", offset_of!(blk_snippet_state, size)),
        ("is_open", offset_of!(blk_snippet_state, is_open)),
        ("has_previous", offset_of!(blk_snippet_state, has_previous)),
        ("has_next", offset_of!(blk_snippet_state, has_next)),
        ("options_count", offset_of!(blk_snippet_state, options_count)),
        ("reserved", offset_of!(blk_snippet_state, reserved)),
        ("choice_start", offset_of!(blk_snippet_state, choice_start)),
        ("choice_end", offset_of!(blk_snippet_state, choice_end)),
    ]),
    ("blk_document_colours_options", size_of::<blk_document_colours_options>(), &[
        ("size", offset_of!(blk_document_colours_options, size)),
        ("lines_max", offset_of!(blk_document_colours_options, lines_max)),
        ("command_lines", offset_of!(blk_document_colours_options, command_lines)),
        ("language", offset_of!(blk_document_colours_options, language)),
        ("allocator", offset_of!(blk_document_colours_options, allocator)),
        ("languages", offset_of!(blk_document_colours_options, languages)),
        ("document", offset_of!(blk_document_colours_options, document)),
    ]),
    ("blk_document_colours_info", size_of::<blk_document_colours_info>(), &[
        ("size", offset_of!(blk_document_colours_info, size)),
        ("lines_known", offset_of!(blk_document_colours_info, lines_known)),
        ("lines_max", offset_of!(blk_document_colours_info, lines_max)),
        ("is_full", offset_of!(blk_document_colours_info, is_full)),
    ]),
    ("blk_document_brackets_options", size_of::<blk_document_brackets_options>(), &[
        ("size", offset_of!(blk_document_brackets_options, size)),
        ("brackets_max", offset_of!(blk_document_brackets_options, brackets_max)),
        ("allocator", offset_of!(blk_document_brackets_options, allocator)),
        ("colours", offset_of!(blk_document_brackets_options, colours)),
        ("languages", offset_of!(blk_document_brackets_options, languages)),
        ("document", offset_of!(blk_document_brackets_options, document)),
        ("language", offset_of!(blk_document_brackets_options, language)),
        ("reserved", offset_of!(blk_document_brackets_options, reserved)),
    ]),
    ("blk_document_brackets_info", size_of::<blk_document_brackets_info>(), &[
        ("size", offset_of!(blk_document_brackets_info, size)),
        ("lines_known", offset_of!(blk_document_brackets_info, lines_known)),
        ("version", offset_of!(blk_document_brackets_info, version)),
        ("is_full", offset_of!(blk_document_brackets_info, is_full)),
        ("reserved", offset_of!(blk_document_brackets_info, reserved)),
    ]),
    ("blk_bracket_pair", size_of::<blk_bracket_pair>(), &[
        ("open", offset_of!(blk_bracket_pair, open)),
        ("close", offset_of!(blk_bracket_pair, close)),
        ("end", offset_of!(blk_bracket_pair, end)),
        ("level", offset_of!(blk_bracket_pair, level)),
        ("level_same", offset_of!(blk_bracket_pair, level_same)),
        ("is_closed", offset_of!(blk_bracket_pair, is_closed)),
        ("reserved", offset_of!(blk_bracket_pair, reserved)),
    ]),
    ("blk_code_token", size_of::<blk_code_token>(), &[
        ("start", offset_of!(blk_code_token, start)),
        ("language", offset_of!(blk_code_token, language)),
        ("kind", offset_of!(blk_code_token, kind)),
        ("type", offset_of!(blk_code_token, r#type)),
        ("has_brackets", offset_of!(blk_code_token, has_brackets)),
    ]),
    ("blk_code_inserted", size_of::<blk_code_inserted>(), &[
        ("line", offset_of!(blk_code_inserted, line)),
        ("column", offset_of!(blk_code_inserted, column)),
        ("letter", offset_of!(blk_code_inserted, letter)),
        ("kind", offset_of!(blk_code_inserted, kind)),
    ]),
    ("blk_code_tokens", size_of::<blk_code_tokens>(), &[
        ("size", offset_of!(blk_code_tokens, size)),
        ("lines_count", offset_of!(blk_code_tokens, lines_count)),
        ("version", offset_of!(blk_code_tokens, version)),
        ("tokens", offset_of!(blk_code_tokens, tokens)),
        ("line_first", offset_of!(blk_code_tokens, line_first)),
        ("inserted", offset_of!(blk_code_tokens, inserted)),
        ("tokens_count", offset_of!(blk_code_tokens, tokens_count)),
        ("inserted_count", offset_of!(blk_code_tokens, inserted_count)),
    ]),
    ("blk_code_need", size_of::<blk_code_need>(), &[
        ("size", offset_of!(blk_code_need, size)),
        ("line", offset_of!(blk_code_need, line)),
        ("column", offset_of!(blk_code_need, column)),
        ("letter", offset_of!(blk_code_need, letter)),
    ]),
    ("blk_mark", size_of::<blk_mark>(), &[
        ("index", offset_of!(blk_mark, index)),
        ("age", offset_of!(blk_mark, age)),
    ]),
    ("blk_given_token", size_of::<blk_given_token>(), &[
        ("start", offset_of!(blk_given_token, start)),
        ("end", offset_of!(blk_given_token, end)),
        ("value", offset_of!(blk_given_token, value)),
    ]),
    ("blk_given_answer", size_of::<blk_given_answer>(), &[
        ("size", offset_of!(blk_given_answer, size)),
        ("count", offset_of!(blk_given_answer, count)),
        ("version", offset_of!(blk_given_answer, version)),
        ("start", offset_of!(blk_given_answer, start)),
        ("end", offset_of!(blk_given_answer, end)),
        ("tokens", offset_of!(blk_given_answer, tokens)),
    ]),
    ("blk_server_tokens", size_of::<blk_server_tokens>(), &[
        ("size", offset_of!(blk_server_tokens, size)),
        ("encoding", offset_of!(blk_server_tokens, encoding)),
        ("numbers", offset_of!(blk_server_tokens, numbers)),
        ("count", offset_of!(blk_server_tokens, count)),
        ("reserved", offset_of!(blk_server_tokens, reserved)),
        ("value_of", offset_of!(blk_server_tokens, value_of)),
        ("context", offset_of!(blk_server_tokens, context)),
    ]),
    ("blk_server_edit", size_of::<blk_server_edit>(), &[
        ("start", offset_of!(blk_server_edit, start)),
        ("removed", offset_of!(blk_server_edit, removed)),
        ("numbers", offset_of!(blk_server_edit, numbers)),
        ("count", offset_of!(blk_server_edit, count)),
        ("reserved", offset_of!(blk_server_edit, reserved)),
    ]),
    ("blk_server_change", size_of::<blk_server_change>(), &[
        ("size", offset_of!(blk_server_change, size)),
        ("count", offset_of!(blk_server_change, count)),
        ("numbers", offset_of!(blk_server_change, numbers)),
        ("edits", offset_of!(blk_server_change, edits)),
        ("edits_count", offset_of!(blk_server_change, edits_count)),
        ("reserved", offset_of!(blk_server_change, reserved)),
    ]),
    ("blk_decoration", size_of::<blk_decoration>(), &[
        ("look", offset_of!(blk_decoration, look)),
        ("owner", offset_of!(blk_decoration, owner)),
        ("order", offset_of!(blk_decoration, order)),
        ("paint", offset_of!(blk_decoration, paint)),
        ("flags", offset_of!(blk_decoration, flags)),
        ("lane", offset_of!(blk_decoration, lane)),
    ]),
    ("blk_decoration_options", size_of::<blk_decoration_options>(), &[
        ("size", offset_of!(blk_decoration_options, size)),
        ("marks", offset_of!(blk_decoration_options, marks)),
        ("start", offset_of!(blk_decoration_options, start)),
        ("end", offset_of!(blk_decoration_options, end)),
        ("decoration", offset_of!(blk_decoration_options, decoration)),
    ]),
    ("blk_decoration_found", size_of::<blk_decoration_found>(), &[
        ("mark", offset_of!(blk_decoration_found, mark)),
        ("start", offset_of!(blk_decoration_found, start)),
        ("end", offset_of!(blk_decoration_found, end)),
        ("decoration", offset_of!(blk_decoration_found, decoration)),
    ]),
    ("blk_view_settings", size_of::<blk_view_settings>(), &[
        ("size", offset_of!(blk_view_settings, size)),
        ("flags", offset_of!(blk_view_settings, flags)),
        ("width", offset_of!(blk_view_settings, width)),
        ("height", offset_of!(blk_view_settings, height)),
        ("row_height", offset_of!(blk_view_settings, row_height)),
        ("units", offset_of!(blk_view_settings, units)),
        ("narrow", offset_of!(blk_view_settings, narrow)),
        ("wide", offset_of!(blk_view_settings, wide)),
        ("control", offset_of!(blk_view_settings, control)),
        ("wrap", offset_of!(blk_view_settings, wrap)),
        ("wrap_override_first", offset_of!(blk_view_settings, wrap_override_first)),
        ("wrap_override_last", offset_of!(blk_view_settings, wrap_override_last)),
        ("wrap_column", offset_of!(blk_view_settings, wrap_column)),
        ("wrap_indent", offset_of!(blk_view_settings, wrap_indent)),
        ("space_top", offset_of!(blk_view_settings, space_top)),
        ("space_bottom", offset_of!(blk_view_settings, space_bottom)),
        ("bar_width", offset_of!(blk_view_settings, bar_width)),
        ("bar_height", offset_of!(blk_view_settings, bar_height)),
        ("columns_after", offset_of!(blk_view_settings, columns_after)),
        ("rows_around", offset_of!(blk_view_settings, rows_around)),
        ("reveal_left", offset_of!(blk_view_settings, reveal_left)),
        ("reveal_right", offset_of!(blk_view_settings, reveal_right)),
        ("whitespace", offset_of!(blk_view_settings, whitespace)),
        ("row_bytes_max", offset_of!(blk_view_settings, row_bytes_max)),
        ("colour_lines", offset_of!(blk_view_settings, colour_lines)),
        ("owner", offset_of!(blk_view_settings, owner)),
        ("break_before", offset_of!(blk_view_settings, break_before)),
        ("break_after", offset_of!(blk_view_settings, break_after)),
        ("direction", offset_of!(blk_view_settings, direction)),
        ("reserved", offset_of!(blk_view_settings, reserved)),
    ]),
    ("blk_view_options", size_of::<blk_view_options>(), &[
        ("size", offset_of!(blk_view_options, size)),
        ("spans_max", offset_of!(blk_view_options, spans_max)),
        ("zones_max", offset_of!(blk_view_options, zones_max)),
        ("tall_max", offset_of!(blk_view_options, tall_max)),
        ("hints_max", offset_of!(blk_view_options, hints_max)),
        ("hint_bytes_max", offset_of!(blk_view_options, hint_bytes_max)),
        ("letters_max", offset_of!(blk_view_options, letters_max)),
        ("rows_max", offset_of!(blk_view_options, rows_max)),
        ("text_bytes_max", offset_of!(blk_view_options, text_bytes_max)),
        ("row_bytes_max", offset_of!(blk_view_options, row_bytes_max)),
        ("pieces_max", offset_of!(blk_view_options, pieces_max)),
        ("tokens_max", offset_of!(blk_view_options, tokens_max)),
        ("decorations_max", offset_of!(blk_view_options, decorations_max)),
        ("selections_max", offset_of!(blk_view_options, selections_max)),
        ("guides_max", offset_of!(blk_view_options, guides_max)),
        ("reserved", offset_of!(blk_view_options, reserved)),
        ("allocator", offset_of!(blk_view_options, allocator)),
        ("editor", offset_of!(blk_view_options, editor)),
        ("settings", offset_of!(blk_view_options, settings)),
        ("bidi_bytes_max", offset_of!(blk_view_options, bidi_bytes_max)),
        ("reserved_more", offset_of!(blk_view_options, reserved_more)),
    ]),
    ("blk_bracket_looks", size_of::<blk_bracket_looks>(), &[
        ("size", offset_of!(blk_bracket_looks, size)),
        ("shows", offset_of!(blk_bracket_looks, shows)),
        ("match", offset_of!(blk_bracket_looks, r#match)),
        ("look_first", offset_of!(blk_bracket_looks, look_first)),
        ("looks_count", offset_of!(blk_bracket_looks, looks_count)),
        ("look_unexpected", offset_of!(blk_bracket_looks, look_unexpected)),
        ("order", offset_of!(blk_bracket_looks, order)),
        ("is_by_kind", offset_of!(blk_bracket_looks, is_by_kind)),
    ]),
    ("blk_view_info", size_of::<blk_view_info>(), &[
        ("size", offset_of!(blk_view_info, size)),
        ("rows_count", offset_of!(blk_view_info, rows_count)),
        ("height", offset_of!(blk_view_info, height)),
        ("scroll_top", offset_of!(blk_view_info, scroll_top)),
        ("width", offset_of!(blk_view_info, width)),
        ("scroll_left", offset_of!(blk_view_info, scroll_left)),
        ("columns_seen", offset_of!(blk_view_info, columns_seen)),
        ("wrap_column", offset_of!(blk_view_info, wrap_column)),
        ("is_wrapping_at_width", offset_of!(blk_view_info, is_wrapping_at_width)),
        ("page_size", offset_of!(blk_view_info, page_size)),
        ("zones_width", offset_of!(blk_view_info, zones_width)),
        ("rows_seen", offset_of!(blk_view_info, rows_seen)),
    ]),
    ("blk_guide", size_of::<blk_guide>(), &[
        ("row", offset_of!(blk_guide, row)),
        ("kind", offset_of!(blk_guide, kind)),
        ("level", offset_of!(blk_guide, level)),
        ("is_active", offset_of!(blk_guide, is_active)),
        ("x", offset_of!(blk_guide, x)),
        ("width", offset_of!(blk_guide, width)),
    ]),
    ("blk_guides", size_of::<blk_guides>(), &[
        ("size", offset_of!(blk_guides, size)),
        ("flags", offset_of!(blk_guides, flags)),
        ("row_first", offset_of!(blk_guides, row_first)),
        ("rows_count", offset_of!(blk_guides, rows_count)),
        ("guides", offset_of!(blk_guides, guides)),
        ("guides_max", offset_of!(blk_guides, guides_max)),
        ("guides_count", offset_of!(blk_guides, guides_count)),
        ("has_more", offset_of!(blk_guides, has_more)),
        ("is_guess", offset_of!(blk_guides, is_guess)),
    ]),
    ("blk_letter_width", size_of::<blk_letter_width>(), &[
        ("text", offset_of!(blk_letter_width, text)),
        ("text_bytes", offset_of!(blk_letter_width, text_bytes)),
        ("font", offset_of!(blk_letter_width, font)),
        ("width", offset_of!(blk_letter_width, width)),
        ("reserved", offset_of!(blk_letter_width, reserved)),
    ]),
    ("blk_hint", size_of::<blk_hint>(), &[
        ("size", offset_of!(blk_hint, size)),
        ("marks", offset_of!(blk_hint, marks)),
        ("start", offset_of!(blk_hint, start)),
        ("end", offset_of!(blk_hint, end)),
        ("is_after", offset_of!(blk_hint, is_after)),
        ("stops", offset_of!(blk_hint, stops)),
        ("look", offset_of!(blk_hint, look)),
        ("width", offset_of!(blk_hint, width)),
        ("text", offset_of!(blk_hint, text)),
    ]),
    ("blk_zone", size_of::<blk_zone>(), &[
        ("size", offset_of!(blk_zone, size)),
        ("flags", offset_of!(blk_zone, flags)),
        ("place", offset_of!(blk_zone, place)),
        ("height", offset_of!(blk_zone, height)),
        ("min_width", offset_of!(blk_zone, min_width)),
        ("ordinal", offset_of!(blk_zone, ordinal)),
        ("look", offset_of!(blk_zone, look)),
    ]),
    ("blk_view_hit", size_of::<blk_view_hit>(), &[
        ("size", offset_of!(blk_view_hit, size)),
        ("aside", offset_of!(blk_view_hit, aside)),
        ("place", offset_of!(blk_view_hit, place)),
        ("visible", offset_of!(blk_view_hit, visible)),
        ("row", offset_of!(blk_view_hit, row)),
        ("line", offset_of!(blk_view_hit, line)),
        ("is_past_row", offset_of!(blk_view_hit, is_past_row)),
        ("is_past_end", offset_of!(blk_view_hit, is_past_end)),
        ("is_in_zone", offset_of!(blk_view_hit, is_in_zone)),
        ("zone", offset_of!(blk_view_hit, zone)),
    ]),
    ("blk_view_box", size_of::<blk_view_box>(), &[
        ("size", offset_of!(blk_view_box, size)),
        ("left", offset_of!(blk_view_box, left)),
        ("top", offset_of!(blk_view_box, top)),
        ("height", offset_of!(blk_view_box, height)),
        ("row", offset_of!(blk_view_box, row)),
        ("flags", offset_of!(blk_view_box, flags)),
        ("reserved", offset_of!(blk_view_box, reserved)),
    ]),
    ("blk_reader_page", size_of::<blk_reader_page>(), &[
        ("size", offset_of!(blk_reader_page, size)),
        ("rows_before", offset_of!(blk_reader_page, rows_before)),
        ("start", offset_of!(blk_reader_page, start)),
        ("end", offset_of!(blk_reader_page, end)),
        ("selection", offset_of!(blk_reader_page, selection)),
        ("skipped_start", offset_of!(blk_reader_page, skipped_start)),
        ("skipped_end", offset_of!(blk_reader_page, skipped_end)),
        ("is_last_line_empty", offset_of!(blk_reader_page, is_last_line_empty)),
        ("reserved", offset_of!(blk_reader_page, reserved)),
    ]),
    ("blk_row_range", size_of::<blk_row_range>(), &[
        ("start", offset_of!(blk_row_range, start)),
        ("end", offset_of!(blk_row_range, end)),
    ]),
    ("blk_frame_row", size_of::<blk_frame_row>(), &[
        ("stamp", offset_of!(blk_frame_row, stamp)),
        ("top", offset_of!(blk_frame_row, top)),
        ("height", offset_of!(blk_frame_row, height)),
        ("row", offset_of!(blk_frame_row, row)),
        ("line", offset_of!(blk_frame_row, line)),
        ("row_in_line", offset_of!(blk_frame_row, row_in_line)),
        ("start_width", offset_of!(blk_frame_row, start_width)),
        ("width_before", offset_of!(blk_frame_row, width_before)),
        ("width", offset_of!(blk_frame_row, width)),
        ("text", offset_of!(blk_frame_row, text)),
        ("bytes", offset_of!(blk_frame_row, bytes)),
        ("pieces", offset_of!(blk_frame_row, pieces)),
        ("pieces_count", offset_of!(blk_frame_row, pieces_count)),
        ("decorations", offset_of!(blk_frame_row, decorations)),
        ("decorations_count", offset_of!(blk_frame_row, decorations_count)),
        ("flags", offset_of!(blk_frame_row, flags)),
        ("reserved", offset_of!(blk_frame_row, reserved)),
    ]),
    ("blk_row_piece", size_of::<blk_row_piece>(), &[
        ("range", offset_of!(blk_row_piece, range)),
        ("token", offset_of!(blk_row_piece, token)),
        ("flags", offset_of!(blk_row_piece, flags)),
        ("looks", offset_of!(blk_row_piece, looks)),
        ("looks_count", offset_of!(blk_row_piece, looks_count)),
        ("given", offset_of!(blk_row_piece, given)),
    ]),
    ("blk_row_decoration", size_of::<blk_row_decoration>(), &[
        ("range", offset_of!(blk_row_decoration, range)),
        ("decoration", offset_of!(blk_row_decoration, decoration)),
        ("row_flags", offset_of!(blk_row_decoration, row_flags)),
    ]),
    ("blk_frame_zone", size_of::<blk_frame_zone>(), &[
        ("zone", offset_of!(blk_frame_zone, zone)),
        ("look", offset_of!(blk_frame_zone, look)),
        ("height", offset_of!(blk_frame_zone, height)),
        ("top", offset_of!(blk_frame_zone, top)),
    ]),
    ("blk_frame_selection", size_of::<blk_frame_selection>(), &[
        ("selection", offset_of!(blk_frame_selection, selection)),
        ("row", offset_of!(blk_frame_selection, row)),
        ("range", offset_of!(blk_frame_selection, range)),
        ("row_flags", offset_of!(blk_frame_selection, row_flags)),
    ]),
    ("blk_frame_cursor", size_of::<blk_frame_cursor>(), &[
        ("selection", offset_of!(blk_frame_cursor, selection)),
        ("row", offset_of!(blk_frame_cursor, row)),
        ("at", offset_of!(blk_frame_cursor, at)),
    ]),
    ("blk_frame", size_of::<blk_frame>(), &[
        ("size", offset_of!(blk_frame, size)),
        ("left_out", offset_of!(blk_frame, left_out)),
        ("scroll_top", offset_of!(blk_frame, scroll_top)),
        ("scroll_left", offset_of!(blk_frame, scroll_left)),
        ("is_late", offset_of!(blk_frame, is_late)),
        ("rows_count", offset_of!(blk_frame, rows_count)),
        ("text_bytes", offset_of!(blk_frame, text_bytes)),
        ("pieces_count", offset_of!(blk_frame, pieces_count)),
        ("looks_count", offset_of!(blk_frame, looks_count)),
        ("decorations_count", offset_of!(blk_frame, decorations_count)),
        ("zones_count", offset_of!(blk_frame, zones_count)),
        ("selections_count", offset_of!(blk_frame, selections_count)),
        ("cursors_count", offset_of!(blk_frame, cursors_count)),
        ("rows", offset_of!(blk_frame, rows)),
        ("text", offset_of!(blk_frame, text)),
        ("pieces", offset_of!(blk_frame, pieces)),
        ("looks", offset_of!(blk_frame, looks)),
        ("decorations", offset_of!(blk_frame, decorations)),
        ("zones", offset_of!(blk_frame, zones)),
        ("selections", offset_of!(blk_frame, selections)),
        ("cursors", offset_of!(blk_frame, cursors)),
        ("widths_left_out", offset_of!(blk_frame, widths_left_out)),
        ("reserved", offset_of!(blk_frame, reserved)),
    ]),
    ("blk_row_letter", size_of::<blk_row_letter>(), &[
        ("range", offset_of!(blk_row_letter, range)),
        ("left", offset_of!(blk_row_letter, left)),
        ("right", offset_of!(blk_row_letter, right)),
    ]),
    ("blk_row_run", size_of::<blk_row_run>(), &[
        ("range", offset_of!(blk_row_run, range)),
        ("left", offset_of!(blk_row_run, left)),
        ("right", offset_of!(blk_row_run, right)),
        ("level", offset_of!(blk_row_run, level)),
        ("reserved", offset_of!(blk_row_run, reserved)),
    ]),
    ("blk_row_box", size_of::<blk_row_box>(), &[
        ("left", offset_of!(blk_row_box, left)),
        ("right", offset_of!(blk_row_box, right)),
    ]),
    ("blk_ruler_part", size_of::<blk_ruler_part>(), &[
        ("from", offset_of!(blk_ruler_part, from)),
        ("to", offset_of!(blk_ruler_part, to)),
    ]),
    ("blk_ruler_mark", size_of::<blk_ruler_mark>(), &[
        ("part", offset_of!(blk_ruler_mark, part)),
        ("look", offset_of!(blk_ruler_mark, look)),
        ("order", offset_of!(blk_ruler_mark, order)),
        ("lane", offset_of!(blk_ruler_mark, lane)),
    ]),
    ("blk_finding_looks", size_of::<blk_finding_looks>(), &[
        ("match", offset_of!(blk_finding_looks, r#match)),
        ("current", offset_of!(blk_finding_looks, current)),
        ("current_line", offset_of!(blk_finding_looks, current_line)),
        ("scope", offset_of!(blk_finding_looks, scope)),
    ]),
    ("blk_finding_options", size_of::<blk_finding_options>(), &[
        ("size", offset_of!(blk_finding_options, size)),
        ("text_bytes_max", offset_of!(blk_finding_options, text_bytes_max)),
        ("allocator", offset_of!(blk_finding_options, allocator)),
        ("matches_max", offset_of!(blk_finding_options, matches_max)),
        ("shown_max", offset_of!(blk_finding_options, shown_max)),
        ("scopes_max", offset_of!(blk_finding_options, scopes_max)),
        ("edits_max", offset_of!(blk_finding_options, edits_max)),
        ("written_bytes_max", offset_of!(blk_finding_options, written_bytes_max)),
        ("selections_max", offset_of!(blk_finding_options, selections_max)),
        ("looks", offset_of!(blk_finding_options, looks)),
    ]),
    ("blk_finding_asked", size_of::<blk_finding_asked>(), &[
        ("size", offset_of!(blk_finding_asked, size)),
        ("flags", offset_of!(blk_finding_asked, flags)),
        ("text", offset_of!(blk_finding_asked, text)),
        ("replacement", offset_of!(blk_finding_asked, replacement)),
    ]),
    ("blk_finding_state", size_of::<blk_finding_state>(), &[
        ("size", offset_of!(blk_finding_state, size)),
        ("flags", offset_of!(blk_finding_state, flags)),
        ("count", offset_of!(blk_finding_state, count)),
        ("at", offset_of!(blk_finding_state, at)),
        ("pattern", offset_of!(blk_finding_state, pattern)),
        ("lines_left", offset_of!(blk_finding_state, lines_left)),
        ("left_out", offset_of!(blk_finding_state, left_out)),
        ("result", offset_of!(blk_finding_state, result)),
        ("missing_bytes", offset_of!(blk_finding_state, missing_bytes)),
        ("undo_forgotten", offset_of!(blk_finding_state, undo_forgotten)),
        ("reserved", offset_of!(blk_finding_state, reserved)),
    ]),
    ("blk_document_indents_options", size_of::<blk_document_indents_options>(), &[
        ("size", offset_of!(blk_document_indents_options, size)),
        ("lines_max", offset_of!(blk_document_indents_options, lines_max)),
        ("line_bytes_max", offset_of!(blk_document_indents_options, line_bytes_max)),
        ("language", offset_of!(blk_document_indents_options, language)),
        ("allocator", offset_of!(blk_document_indents_options, allocator)),
        ("document", offset_of!(blk_document_indents_options, document)),
        ("languages", offset_of!(blk_document_indents_options, languages)),
        ("reserved", offset_of!(blk_document_indents_options, reserved)),
    ]),
    ("blk_document_indents_info", size_of::<blk_document_indents_info>(), &[
        ("size", offset_of!(blk_document_indents_info, size)),
        ("lines_known", offset_of!(blk_document_indents_info, lines_known)),
        ("lines_max", offset_of!(blk_document_indents_info, lines_max)),
        ("is_full", offset_of!(blk_document_indents_info, is_full)),
    ]),
    ("blk_folds_options", size_of::<blk_folds_options>(), &[
        ("size", offset_of!(blk_folds_options, size)),
        ("flags", offset_of!(blk_folds_options, flags)),
        ("limit", offset_of!(blk_folds_options, limit)),
        ("limit_max", offset_of!(blk_folds_options, limit_max)),
        ("kept_max", offset_of!(blk_folds_options, kept_max)),
        ("reserved", offset_of!(blk_folds_options, reserved)),
        ("allocator", offset_of!(blk_folds_options, allocator)),
        ("editor", offset_of!(blk_folds_options, editor)),
    ]),
    ("blk_fold_given", size_of::<blk_fold_given>(), &[
        ("start_line", offset_of!(blk_fold_given, start_line)),
        ("end_line", offset_of!(blk_fold_given, end_line)),
        ("reserved", offset_of!(blk_fold_given, reserved)),
        ("kind", offset_of!(blk_fold_given, kind)),
    ]),
    ("blk_folds_command", size_of::<blk_folds_command>(), &[
        ("size", offset_of!(blk_folds_command, size)),
        ("kind", offset_of!(blk_folds_command, kind)),
        ("levels", offset_of!(blk_folds_command, levels)),
        ("lines_count", offset_of!(blk_folds_command, lines_count)),
        ("lines", offset_of!(blk_folds_command, lines)),
    ]),
    ("blk_folds_press", size_of::<blk_folds_press>(), &[
        ("size", offset_of!(blk_folds_press, size)),
        ("line", offset_of!(blk_folds_press, line)),
        ("where", offset_of!(blk_folds_press, r#where)),
        ("is_around", offset_of!(blk_folds_press, is_around)),
        ("is_recursive", offset_of!(blk_folds_press, is_recursive)),
    ]),
    ("blk_folds_info", size_of::<blk_folds_info>(), &[
        ("size", offset_of!(blk_folds_info, size)),
        ("count", offset_of!(blk_folds_info, count)),
        ("found", offset_of!(blk_folds_info, found)),
        ("left_out", offset_of!(blk_folds_info, left_out)),
        ("hidden_left_out", offset_of!(blk_folds_info, hidden_left_out)),
        ("is_stale", offset_of!(blk_folds_info, is_stale)),
        ("has_folded_imports", offset_of!(blk_folds_info, has_folded_imports)),
        ("reserved", offset_of!(blk_folds_info, reserved)),
        ("version", offset_of!(blk_folds_info, version)),
    ]),
    ("blk_fold", size_of::<blk_fold>(), &[
        ("start_line", offset_of!(blk_fold, start_line)),
        ("end_line", offset_of!(blk_fold, end_line)),
        ("kind", offset_of!(blk_fold, kind)),
        ("source", offset_of!(blk_fold, source)),
        ("is_collapsed", offset_of!(blk_fold, is_collapsed)),
    ]),
    ("blk_fold_saved", size_of::<blk_fold_saved>(), &[
        ("start_line", offset_of!(blk_fold_saved, start_line)),
        ("end_line", offset_of!(blk_fold_saved, end_line)),
        ("checksum", offset_of!(blk_fold_saved, checksum)),
        ("source", offset_of!(blk_fold_saved, source)),
        ("is_collapsed", offset_of!(blk_fold_saved, is_collapsed)),
    ]),
    ("blk_unit_range", size_of::<blk_unit_range>(), &[
        ("line", offset_of!(blk_unit_range, line)),
        ("start", offset_of!(blk_unit_range, start)),
        ("line_end", offset_of!(blk_unit_range, line_end)),
        ("end", offset_of!(blk_unit_range, end)),
    ]),
    ("blk_unit_edit", size_of::<blk_unit_edit>(), &[
        ("range", offset_of!(blk_unit_edit, range)),
        ("text", offset_of!(blk_unit_edit, text)),
    ]),
    ("blk_picks_options", size_of::<blk_picks_options>(), &[
        ("size", offset_of!(blk_picks_options, size)),
        ("picks_max", offset_of!(blk_picks_options, picks_max)),
        ("text_bytes_max", offset_of!(blk_picks_options, text_bytes_max)),
        ("selection", offset_of!(blk_picks_options, selection)),
        ("allocator", offset_of!(blk_picks_options, allocator)),
        ("reserved", offset_of!(blk_picks_options, reserved)),
    ]),
    ("blk_pick", size_of::<blk_pick>(), &[
        ("key", offset_of!(blk_pick, key)),
        ("insert", offset_of!(blk_pick, insert)),
        ("kind", offset_of!(blk_pick, kind)),
        ("reserved", offset_of!(blk_pick, reserved)),
    ]),
    ("blk_completion_settings", size_of::<blk_completion_settings>(), &[
        ("size", offset_of!(blk_completion_settings, size)),
        ("flags", offset_of!(blk_completion_settings, flags)),
        ("quick_plain", offset_of!(blk_completion_settings, quick_plain)),
        ("quick_comments", offset_of!(blk_completion_settings, quick_comments)),
        ("quick_strings", offset_of!(blk_completion_settings, quick_strings)),
        ("snippets", offset_of!(blk_completion_settings, snippets)),
        ("focus", offset_of!(blk_completion_settings, focus)),
        ("enter", offset_of!(blk_completion_settings, enter)),
        ("hidden_kinds", offset_of!(blk_completion_settings, hidden_kinds)),
        ("reserved", offset_of!(blk_completion_settings, reserved)),
    ]),
    ("blk_completion_options", size_of::<blk_completion_options>(), &[
        ("size", offset_of!(blk_completion_options, size)),
        ("items_max", offset_of!(blk_completion_options, items_max)),
        ("text_bytes_max", offset_of!(blk_completion_options, text_bytes_max)),
        ("near_max", offset_of!(blk_completion_options, near_max)),
        ("insert_bytes_max", offset_of!(blk_completion_options, insert_bytes_max)),
        ("edits_max", offset_of!(blk_completion_options, edits_max)),
        ("typed_bytes_max", offset_of!(blk_completion_options, typed_bytes_max)),
        ("letters_max", offset_of!(blk_completion_options, letters_max)),
        ("allocator", offset_of!(blk_completion_options, allocator)),
        ("editor", offset_of!(blk_completion_options, editor)),
        ("picks", offset_of!(blk_completion_options, picks)),
        ("settings", offset_of!(blk_completion_options, settings)),
    ]),
    ("blk_completion_state", size_of::<blk_completion_state>(), &[
        ("size", offset_of!(blk_completion_state, size)),
        ("seen", offset_of!(blk_completion_state, seen)),
        ("count", offset_of!(blk_completion_state, count)),
        ("selected", offset_of!(blk_completion_state, selected)),
        ("is_quick", offset_of!(blk_completion_state, is_quick)),
        ("is_enter", offset_of!(blk_completion_state, is_enter)),
        ("task", offset_of!(blk_completion_state, task)),
        ("best", offset_of!(blk_completion_state, best)),
        ("left_out", offset_of!(blk_completion_state, left_out)),
        ("others_are_ready", offset_of!(blk_completion_state, others_are_ready)),
        ("request", offset_of!(blk_completion_state, request)),
        ("cause", offset_of!(blk_completion_state, cause)),
        ("letter", offset_of!(blk_completion_state, letter)),
        ("line", offset_of!(blk_completion_state, line)),
        ("unit", offset_of!(blk_completion_state, unit)),
        ("reserved", offset_of!(blk_completion_state, reserved)),
        ("sources", offset_of!(blk_completion_state, sources)),
    ]),
    ("blk_proposal", size_of::<blk_proposal>(), &[
        ("label", offset_of!(blk_proposal, label)),
        ("filter", offset_of!(blk_proposal, filter)),
        ("sort", offset_of!(blk_proposal, sort)),
        ("insert", offset_of!(blk_proposal, insert)),
        ("range_insert", offset_of!(blk_proposal, range_insert)),
        ("range_replace", offset_of!(blk_proposal, range_replace)),
        ("kind", offset_of!(blk_proposal, kind)),
        ("id", offset_of!(blk_proposal, id)),
        ("flags", offset_of!(blk_proposal, flags)),
        ("reserved", offset_of!(blk_proposal, reserved)),
    ]),
    ("blk_completion_list", size_of::<blk_completion_list>(), &[
        ("source", offset_of!(blk_completion_list, source)),
        ("is_incomplete", offset_of!(blk_completion_list, is_incomplete)),
        ("proposals", offset_of!(blk_completion_list, proposals)),
        ("count", offset_of!(blk_completion_list, count)),
        ("reserved", offset_of!(blk_completion_list, reserved)),
    ]),
    ("blk_completion_answer", size_of::<blk_completion_answer>(), &[
        ("size", offset_of!(blk_completion_answer, size)),
        ("request", offset_of!(blk_completion_answer, request)),
        ("lists", offset_of!(blk_completion_answer, lists)),
        ("blocks", offset_of!(blk_completion_answer, blocks)),
        ("lists_count", offset_of!(blk_completion_answer, lists_count)),
        ("blocks_count", offset_of!(blk_completion_answer, blocks_count)),
        ("reserved", offset_of!(blk_completion_answer, reserved)),
    ]),
    ("blk_completion_item", size_of::<blk_completion_item>(), &[
        ("label", offset_of!(blk_completion_item, label)),
        ("id", offset_of!(blk_completion_item, id)),
        ("source", offset_of!(blk_completion_item, source)),
        ("kind", offset_of!(blk_completion_item, kind)),
        ("reserved", offset_of!(blk_completion_item, reserved)),
    ]),
    ("blk_completion_accept", size_of::<blk_completion_accept>(), &[
        ("size", offset_of!(blk_completion_accept, size)),
        ("at", offset_of!(blk_completion_accept, at)),
        ("flags", offset_of!(blk_completion_accept, flags)),
        ("edits_count", offset_of!(blk_completion_accept, edits_count)),
        ("edits", offset_of!(blk_completion_accept, edits)),
        ("values", offset_of!(blk_completion_accept, values)),
    ]),
    ("blk_completion_accepted", size_of::<blk_completion_accepted>(), &[
        ("size", offset_of!(blk_completion_accepted, size)),
        ("id", offset_of!(blk_completion_accepted, id)),
        ("source", offset_of!(blk_completion_accepted, source)),
        ("line_needed", offset_of!(blk_completion_accepted, line_needed)),
        ("missing_bytes", offset_of!(blk_completion_accepted, missing_bytes)),
        ("undo_forgotten", offset_of!(blk_completion_accepted, undo_forgotten)),
        ("is_almost_full", offset_of!(blk_completion_accepted, is_almost_full)),
    ]),
    ("blk_hint_place", size_of::<blk_hint_place>(), &[
        ("size", offset_of!(blk_hint_place, size)),
        ("is_after", offset_of!(blk_hint_place, is_after)),
        ("start", offset_of!(blk_hint_place, start)),
        ("end", offset_of!(blk_hint_place, end)),
    ]),
    ("blk_hint_label", size_of::<blk_hint_label>(), &[
        ("text", offset_of!(blk_hint_label, text)),
        ("line", offset_of!(blk_hint_label, line)),
        ("hint", offset_of!(blk_hint_label, hint)),
        ("room", offset_of!(blk_hint_label, room)),
        ("shown", offset_of!(blk_hint_label, shown)),
        ("shown_bytes", offset_of!(blk_hint_label, shown_bytes)),
        ("shown_units", offset_of!(blk_hint_label, shown_units)),
        ("pad", offset_of!(blk_hint_label, pad)),
        ("reserved", offset_of!(blk_hint_label, reserved)),
    ]),
    ("blk_formatting_options", size_of::<blk_formatting_options>(), &[
        ("size", offset_of!(blk_formatting_options, size)),
        ("flags", offset_of!(blk_formatting_options, flags)),
        ("allocator", offset_of!(blk_formatting_options, allocator)),
        ("editor", offset_of!(blk_formatting_options, editor)),
    ]),
    ("blk_formatting_state", size_of::<blk_formatting_state>(), &[
        ("size", offset_of!(blk_formatting_state, size)),
        ("request", offset_of!(blk_formatting_state, request)),
        ("cause", offset_of!(blk_formatting_state, cause)),
        ("letter", offset_of!(blk_formatting_state, letter)),
        ("start", offset_of!(blk_formatting_state, start)),
        ("end", offset_of!(blk_formatting_state, end)),
    ]),
    ("blk_signatures_options", size_of::<blk_signatures_options>(), &[
        ("size", offset_of!(blk_signatures_options, size)),
        ("flags", offset_of!(blk_signatures_options, flags)),
        ("allocator", offset_of!(blk_signatures_options, allocator)),
        ("editor", offset_of!(blk_signatures_options, editor)),
    ]),
    ("blk_signatures_state", size_of::<blk_signatures_state>(), &[
        ("size", offset_of!(blk_signatures_state, size)),
        ("seen", offset_of!(blk_signatures_state, seen)),
        ("count", offset_of!(blk_signatures_state, count)),
        ("active", offset_of!(blk_signatures_state, active)),
        ("is_waiting", offset_of!(blk_signatures_state, is_waiting)),
        ("turn", offset_of!(blk_signatures_state, turn)),
        ("request", offset_of!(blk_signatures_state, request)),
        ("cause", offset_of!(blk_signatures_state, cause)),
        ("letter", offset_of!(blk_signatures_state, letter)),
        ("is_again", offset_of!(blk_signatures_state, is_again)),
        ("line", offset_of!(blk_signatures_state, line)),
        ("unit", offset_of!(blk_signatures_state, unit)),
    ]),
    ("blk_suggestions_options", size_of::<blk_suggestions_options>(), &[
        ("size", offset_of!(blk_suggestions_options, size)),
        ("mode", offset_of!(blk_suggestions_options, mode)),
        ("allocator", offset_of!(blk_suggestions_options, allocator)),
        ("editor", offset_of!(blk_suggestions_options, editor)),
        ("count_max", offset_of!(blk_suggestions_options, count_max)),
        ("text_bytes_max", offset_of!(blk_suggestions_options, text_bytes_max)),
        ("parts_max", offset_of!(blk_suggestions_options, parts_max)),
        ("edits_max", offset_of!(blk_suggestions_options, edits_max)),
        ("proposal_bytes_max", offset_of!(blk_suggestions_options, proposal_bytes_max)),
        ("reserved", offset_of!(blk_suggestions_options, reserved)),
    ]),
    ("blk_suggestion", size_of::<blk_suggestion>(), &[
        ("start", offset_of!(blk_suggestion, start)),
        ("end", offset_of!(blk_suggestion, end)),
        ("text", offset_of!(blk_suggestion, text)),
        ("id", offset_of!(blk_suggestion, id)),
        ("reserved", offset_of!(blk_suggestion, reserved)),
    ]),
    ("blk_ghost_part", size_of::<blk_ghost_part>(), &[
        ("place", offset_of!(blk_ghost_part, place)),
        ("text", offset_of!(blk_ghost_part, text)),
        ("is_further", offset_of!(blk_ghost_part, is_further)),
        ("reserved", offset_of!(blk_ghost_part, reserved)),
    ]),
    ("blk_suggestions_state", size_of::<blk_suggestions_state>(), &[
        ("size", offset_of!(blk_suggestions_state, size)),
        ("count", offset_of!(blk_suggestions_state, count)),
        ("index", offset_of!(blk_suggestions_state, index)),
        ("id", offset_of!(blk_suggestions_state, id)),
        ("parts_count", offset_of!(blk_suggestions_state, parts_count)),
        ("reserved", offset_of!(blk_suggestions_state, reserved)),
        ("parts", offset_of!(blk_suggestions_state, parts)),
    ]),
    ("blk_next_edit_options", size_of::<blk_next_edit_options>(), &[
        ("size", offset_of!(blk_next_edit_options, size)),
        ("reserved", offset_of!(blk_next_edit_options, reserved)),
        ("allocator", offset_of!(blk_next_edit_options, allocator)),
        ("editor", offset_of!(blk_next_edit_options, editor)),
        ("pieces_max", offset_of!(blk_next_edit_options, pieces_max)),
        ("text_bytes_max", offset_of!(blk_next_edit_options, text_bytes_max)),
        ("lines_max", offset_of!(blk_next_edit_options, lines_max)),
        ("reserved_more", offset_of!(blk_next_edit_options, reserved_more)),
        ("boxes_max", offset_of!(blk_next_edit_options, boxes_max)),
        ("lines_bytes_max", offset_of!(blk_next_edit_options, lines_bytes_max)),
    ]),
    ("blk_next_edit_state", size_of::<blk_next_edit_state>(), &[
        ("size", offset_of!(blk_next_edit_state, size)),
        ("pieces_count", offset_of!(blk_next_edit_state, pieces_count)),
        ("pieces", offset_of!(blk_next_edit_state, pieces)),
        ("is_near", offset_of!(blk_next_edit_state, is_near)),
        ("is_typed", offset_of!(blk_next_edit_state, is_typed)),
    ]),
    ("blk_offer", size_of::<blk_offer>(), &[
        ("size", offset_of!(blk_offer, size)),
        ("flags", offset_of!(blk_offer, flags)),
        ("edit", offset_of!(blk_offer, edit)),
        ("label", offset_of!(blk_offer, label)),
    ]),
    ("blk_next_edit_box", size_of::<blk_next_edit_box>(), &[
        ("top", offset_of!(blk_next_edit_box, top)),
        ("left", offset_of!(blk_next_edit_box, left)),
        ("width", offset_of!(blk_next_edit_box, width)),
        ("height", offset_of!(blk_next_edit_box, height)),
        ("kind", offset_of!(blk_next_edit_box, kind)),
        ("text", offset_of!(blk_next_edit_box, text)),
        ("text_bytes", offset_of!(blk_next_edit_box, text_bytes)),
        ("colours_first", offset_of!(blk_next_edit_box, colours_first)),
        ("colours_count", offset_of!(blk_next_edit_box, colours_count)),
    ]),
    ("blk_next_edit_colour", size_of::<blk_next_edit_colour>(), &[
        ("end", offset_of!(blk_next_edit_colour, end)),
        ("type", offset_of!(blk_next_edit_colour, r#type)),
    ]),
    ("blk_next_edit_shown", size_of::<blk_next_edit_shown>(), &[
        ("size", offset_of!(blk_next_edit_shown, size)),
        ("way", offset_of!(blk_next_edit_shown, way)),
        ("room_place", offset_of!(blk_next_edit_shown, room_place)),
        ("boxes", offset_of!(blk_next_edit_shown, boxes)),
        ("text", offset_of!(blk_next_edit_shown, text)),
        ("colours", offset_of!(blk_next_edit_shown, colours)),
        ("boxes_count", offset_of!(blk_next_edit_shown, boxes_count)),
        ("left_out", offset_of!(blk_next_edit_shown, left_out)),
        ("room_line", offset_of!(blk_next_edit_shown, room_line)),
        ("room_height", offset_of!(blk_next_edit_shown, room_height)),
        ("room_width", offset_of!(blk_next_edit_shown, room_width)),
        ("line", offset_of!(blk_next_edit_shown, line)),
        ("side", offset_of!(blk_next_edit_shown, side)),
        ("is_first", offset_of!(blk_next_edit_shown, is_first)),
    ]),
    ("blk_next_edit_end", size_of::<blk_next_edit_end>(), &[
        ("size", offset_of!(blk_next_edit_end, size)),
        ("id", offset_of!(blk_next_edit_end, id)),
        ("ending", offset_of!(blk_next_edit_end, ending)),
        ("way", offset_of!(blk_next_edit_end, way)),
        ("is_typed_over", offset_of!(blk_next_edit_end, is_typed_over)),
        ("next", offset_of!(blk_next_edit_end, next)),
        ("lost", offset_of!(blk_next_edit_end, lost)),
        ("reserved", offset_of!(blk_next_edit_end, reserved)),
    ]),
    ("blk_rename_guess", size_of::<blk_rename_guess>(), &[
        ("size", offset_of!(blk_rename_guess, size)),
        ("names_count", offset_of!(blk_rename_guess, names_count)),
        ("place", offset_of!(blk_rename_guess, place)),
        ("name_old", offset_of!(blk_rename_guess, name_old)),
        ("name_new", offset_of!(blk_rename_guess, name_new)),
        ("names", offset_of!(blk_rename_guess, names)),
        ("others", offset_of!(blk_rename_guess, others)),
        ("others_count", offset_of!(blk_rename_guess, others_count)),
        ("reserved", offset_of!(blk_rename_guess, reserved)),
    ]),
    ("blk_echoes_options", size_of::<blk_echoes_options>(), &[
        ("size", offset_of!(blk_echoes_options, size)),
        ("text_bytes_max", offset_of!(blk_echoes_options, text_bytes_max)),
        ("matches_max", offset_of!(blk_echoes_options, matches_max)),
        ("reserved", offset_of!(blk_echoes_options, reserved)),
        ("allocator", offset_of!(blk_echoes_options, allocator)),
        ("looks", offset_of!(blk_echoes_options, looks)),
    ]),
    ("blk_echo", size_of::<blk_echo>(), &[
        ("range", offset_of!(blk_echo, range)),
        ("kind", offset_of!(blk_echo, kind)),
        ("reserved", offset_of!(blk_echo, reserved)),
    ]),
    ("blk_diff_options", size_of::<blk_diff_options>(), &[
        ("size", offset_of!(blk_diff_options, size)),
        ("lines_max", offset_of!(blk_diff_options, lines_max)),
        ("text_bytes_max", offset_of!(blk_diff_options, text_bytes_max)),
        ("allocator", offset_of!(blk_diff_options, allocator)),
    ]),
    ("blk_diff_question", size_of::<blk_diff_question>(), &[
        ("size", offset_of!(blk_diff_question, size)),
        ("flags", offset_of!(blk_diff_question, flags)),
        ("original", offset_of!(blk_diff_question, original)),
        ("modified", offset_of!(blk_diff_question, modified)),
        ("steps_max", offset_of!(blk_diff_question, steps_max)),
    ]),
    ("blk_diff_info", size_of::<blk_diff_info>(), &[
        ("size", offset_of!(blk_diff_info, size)),
        ("changes_count", offset_of!(blk_diff_info, changes_count)),
        ("moves_count", offset_of!(blk_diff_info, moves_count)),
        ("is_late", offset_of!(blk_diff_info, is_late)),
        ("is_coarse", offset_of!(blk_diff_info, is_coarse)),
        ("lacks_moves", offset_of!(blk_diff_info, lacks_moves)),
    ]),
    ("blk_diff_lines", size_of::<blk_diff_lines>(), &[
        ("original", offset_of!(blk_diff_lines, original)),
        ("modified", offset_of!(blk_diff_lines, modified)),
    ]),
    ("blk_diff_change", size_of::<blk_diff_change>(), &[
        ("lines", offset_of!(blk_diff_change, lines)),
        ("parts_first", offset_of!(blk_diff_change, parts_first)),
        ("parts_count", offset_of!(blk_diff_change, parts_count)),
    ]),
    ("blk_diff_part", size_of::<blk_diff_part>(), &[
        ("original", offset_of!(blk_diff_part, original)),
        ("modified", offset_of!(blk_diff_part, modified)),
    ]),
    ("blk_diff_move", size_of::<blk_diff_move>(), &[
        ("lines", offset_of!(blk_diff_move, lines)),
        ("changes_first", offset_of!(blk_diff_move, changes_first)),
        ("changes_count", offset_of!(blk_diff_move, changes_count)),
    ]),
    ("blk_smaller_options", size_of::<blk_smaller_options>(), &[
        ("size", offset_of!(blk_smaller_options, size)),
        ("letters_max", offset_of!(blk_smaller_options, letters_max)),
        ("allocator", offset_of!(blk_smaller_options, allocator)),
        ("edits_max", offset_of!(blk_smaller_options, edits_max)),
        ("text_bytes_max", offset_of!(blk_smaller_options, text_bytes_max)),
        ("rounds_max", offset_of!(blk_smaller_options, rounds_max)),
        ("reserved", offset_of!(blk_smaller_options, reserved)),
    ]),
    ("blk_smaller_question", size_of::<blk_smaller_question>(), &[
        ("size", offset_of!(blk_smaller_question, size)),
        ("flags", offset_of!(blk_smaller_question, flags)),
        ("edits", offset_of!(blk_smaller_question, edits)),
        ("count", offset_of!(blk_smaller_question, count)),
        ("reserved", offset_of!(blk_smaller_question, reserved)),
        ("steps_max", offset_of!(blk_smaller_question, steps_max)),
    ]),
    ("blk_smaller_answer", size_of::<blk_smaller_answer>(), &[
        ("size", offset_of!(blk_smaller_answer, size)),
        ("count", offset_of!(blk_smaller_answer, count)),
        ("edits", offset_of!(blk_smaller_answer, edits)),
        ("is_coarse", offset_of!(blk_smaller_answer, is_coarse)),
        ("reserved", offset_of!(blk_smaller_answer, reserved)),
    ]),
    ("blk_symbol", size_of::<blk_symbol>(), &[
        ("start", offset_of!(blk_symbol, start)),
        ("end", offset_of!(blk_symbol, end)),
        ("depth", offset_of!(blk_symbol, depth)),
        ("parent", offset_of!(blk_symbol, parent)),
        ("marks", offset_of!(blk_symbol, marks)),
        ("severity", offset_of!(blk_symbol, severity)),
    ]),
    ("blk_outline_mark", size_of::<blk_outline_mark>(), &[
        ("start", offset_of!(blk_outline_mark, start)),
        ("end", offset_of!(blk_outline_mark, end)),
        ("reach", offset_of!(blk_outline_mark, reach)),
        ("severity", offset_of!(blk_outline_mark, severity)),
        ("symbol", offset_of!(blk_outline_mark, symbol)),
    ]),
    ("blk_problem", size_of::<blk_problem>(), &[
        ("start", offset_of!(blk_problem, start)),
        ("end", offset_of!(blk_problem, end)),
        ("file", offset_of!(blk_problem, file)),
        ("severity", offset_of!(blk_problem, severity)),
        ("id", offset_of!(blk_problem, id)),
        ("reserved", offset_of!(blk_problem, reserved)),
    ]),
    ("blk_problems_question", size_of::<blk_problems_question>(), &[
        ("place", offset_of!(blk_problems_question, place)),
        ("file", offset_of!(blk_problems_question, file)),
        ("current", offset_of!(blk_problems_question, current)),
        ("is_next", offset_of!(blk_problems_question, is_next)),
        ("reserved", offset_of!(blk_problems_question, reserved)),
    ]),
    ("blk_reference", size_of::<blk_reference>(), &[
        ("file", offset_of!(blk_reference, file)),
        ("line", offset_of!(blk_reference, line)),
        ("unit", offset_of!(blk_reference, unit)),
        ("line_end", offset_of!(blk_reference, line_end)),
        ("unit_end", offset_of!(blk_reference, unit_end)),
        ("id", offset_of!(blk_reference, id)),
        ("reserved", offset_of!(blk_reference, reserved)),
    ]),
    ("blk_action", size_of::<blk_action>(), &[
        ("kind", offset_of!(blk_action, kind)),
        ("id", offset_of!(blk_action, id)),
        ("flags", offset_of!(blk_action, flags)),
    ]),
    ("blk_actions_filter", size_of::<blk_actions_filter>(), &[
        ("size", offset_of!(blk_actions_filter, size)),
        ("flags", offset_of!(blk_actions_filter, flags)),
        ("include", offset_of!(blk_actions_filter, include)),
        ("excludes", offset_of!(blk_actions_filter, excludes)),
        ("excludes_count", offset_of!(blk_actions_filter, excludes_count)),
        ("reserved", offset_of!(blk_actions_filter, reserved)),
    ]),
    ("blk_actions_info", size_of::<blk_actions_info>(), &[
        ("count", offset_of!(blk_actions_info, count)),
        ("good", offset_of!(blk_actions_info, good)),
        ("has_fix", offset_of!(blk_actions_info, has_fix)),
        ("has_ai", offset_of!(blk_actions_info, has_ai)),
        ("is_all_ai", offset_of!(blk_actions_info, is_all_ai)),
        ("reserved", offset_of!(blk_actions_info, reserved)),
    ]),
    ("blk_headings_options", size_of::<blk_headings_options>(), &[
        ("size", offset_of!(blk_headings_options, size)),
        ("flags", offset_of!(blk_headings_options, flags)),
        ("allocator", offset_of!(blk_headings_options, allocator)),
        ("pattern", offset_of!(blk_headings_options, pattern)),
    ]),
    ("blk_heading", size_of::<blk_heading>(), &[
        ("range", offset_of!(blk_heading, range)),
        ("label", offset_of!(blk_heading, label)),
        ("has_line", offset_of!(blk_heading, has_line)),
        ("is_mark", offset_of!(blk_heading, is_mark)),
    ]),
    ("blk_lookalike_options", size_of::<blk_lookalike_options>(), &[
        ("size", offset_of!(blk_lookalike_options, size)),
        ("kinds", offset_of!(blk_lookalike_options, kinds)),
        ("languages", offset_of!(blk_lookalike_options, languages)),
        ("allowed_count", offset_of!(blk_lookalike_options, allowed_count)),
        ("allowed", offset_of!(blk_lookalike_options, allowed)),
    ]),
    ("blk_tint", size_of::<blk_tint>(), &[
        ("red", offset_of!(blk_tint, red)),
        ("green", offset_of!(blk_tint, green)),
        ("blue", offset_of!(blk_tint, blue)),
        ("reserved", offset_of!(blk_tint, reserved)),
        ("alpha", offset_of!(blk_tint, alpha)),
    ]),
    ("blk_scan", size_of::<blk_scan>(), &[
        ("size", offset_of!(blk_scan, size)),
        ("what", offset_of!(blk_scan, what)),
        ("inside", offset_of!(blk_scan, inside)),
    ]),
    ("blk_scan_found", size_of::<blk_scan_found>(), &[
        ("range", offset_of!(blk_scan_found, range)),
        ("tint", offset_of!(blk_scan_found, tint)),
        ("lookalike", offset_of!(blk_scan_found, lookalike)),
        ("looks_like", offset_of!(blk_scan_found, looks_like)),
    ]),
    ("blk_sticky_options", size_of::<blk_sticky_options>(), &[
        ("size", offset_of!(blk_sticky_options, size)),
        ("lines_max", offset_of!(blk_sticky_options, lines_max)),
        ("allocator", offset_of!(blk_sticky_options, allocator)),
        ("view", offset_of!(blk_sticky_options, view)),
    ]),
    ("blk_pattern_before", size_of::<blk_pattern_before>(), &[
        ("text", offset_of!(blk_pattern_before, text)),
        ("start", offset_of!(blk_pattern_before, start)),
    ]),
];

/// Each number of the header, for the tests.
#[doc(hidden)]
pub const NUMBERS: &[(&str, i64)] = &[
    ("BLK_VERSION_MAJOR", BLK_VERSION_MAJOR as i64),
    ("BLK_VERSION_MINOR", BLK_VERSION_MINOR as i64),
    ("BLK_VERSION_PATCH", BLK_VERSION_PATCH as i64),
    ("BLK_VERSION", BLK_VERSION as i64),
    ("BLK_OK", BLK_OK as i64),
    ("BLK_LIMIT_REACHED", BLK_LIMIT_REACHED as i64),
    ("BLK_INVALID", BLK_INVALID as i64),
    ("BLK_SNAPSHOT_HOLDS_MEMORY", BLK_SNAPSHOT_HOLDS_MEMORY as i64),
    ("BLK_NOTHING_TO_DO", BLK_NOTHING_TO_DO as i64),
    ("BLK_OUT_OF_MEMORY", BLK_OUT_OF_MEMORY as i64),
    ("BLK_BUSY", BLK_BUSY as i64),
    ("BLK_NEEDS_TOKENS", BLK_NEEDS_TOKENS as i64),
    ("BLK_UNSUPPORTED", BLK_UNSUPPORTED as i64),
    ("BLK_NEEDS_WIDTHS", BLK_NEEDS_WIDTHS as i64),
    ("BLK_DOCUMENT_REPLACES_INVALID", BLK_DOCUMENT_REPLACES_INVALID as i64),
    ("BLK_NEWLINE_LF", BLK_NEWLINE_LF as i64),
    ("BLK_NEWLINE_CRLF", BLK_NEWLINE_CRLF as i64),
    ("BLK_EDIT_MOVES_ANCHORS", BLK_EDIT_MOVES_ANCHORS as i64),
    ("BLK_COMMAND_CONTINUES", BLK_COMMAND_CONTINUES as i64),
    ("BLK_COMMAND_FORGETS", BLK_COMMAND_FORGETS as i64),
    ("BLK_SIDE_BEFORE", BLK_SIDE_BEFORE as i64),
    ("BLK_SIDE_AFTER", BLK_SIDE_AFTER as i64),
    ("BLK_ENCODING_UTF8", BLK_ENCODING_UTF8 as i64),
    ("BLK_ENCODING_UTF16", BLK_ENCODING_UTF16 as i64),
    ("BLK_ENCODING_UTF32", BLK_ENCODING_UTF32 as i64),
    ("BLK_SAVE_MARK", BLK_SAVE_MARK as i64),
    ("BLK_SEARCH_IGNORES_CASE", BLK_SEARCH_IGNORES_CASE as i64),
    ("BLK_SEARCH_APART", BLK_SEARCH_APART as i64),
    ("BLK_SEARCH_END", BLK_SEARCH_END as i64),
    ("BLK_SEARCH_FOUND", BLK_SEARCH_FOUND as i64),
    ("BLK_SEARCH_MORE", BLK_SEARCH_MORE as i64),
    ("BLK_LANGUAGE_UNKNOWN", BLK_LANGUAGE_UNKNOWN as i64),
    ("BLK_COLOURS_GOOD", BLK_COLOURS_GOOD as i64),
    ("BLK_COLOURS_TOO_LONG", BLK_COLOURS_TOO_LONG as i64),
    ("BLK_COLOURS_WRONG", BLK_COLOURS_WRONG as i64),
    ("BLK_COLOURS_SLOW", BLK_COLOURS_SLOW as i64),
    ("BLK_DOCUMENT_REFUSES_UNDO", BLK_DOCUMENT_REFUSES_UNDO as i64),
    ("BLK_COMMAND_OF_OTHERS", BLK_COMMAND_OF_OTHERS as i64),
    ("BLK_AUTHOR_REDO", BLK_AUTHOR_REDO as i64),
    ("BLK_AUTHOR_IS_LAST", BLK_AUTHOR_IS_LAST as i64),
    ("BLK_AUTHOR_ONLY_ROOM", BLK_AUTHOR_ONLY_ROOM as i64),
    ("BLK_SETTING_TABS", BLK_SETTING_TABS as i64),
    ("BLK_SETTING_STICKY_TAB_STOPS", BLK_SETTING_STICKY_TAB_STOPS as i64),
    ("BLK_SETTING_KEEPS_OVERLAPS", BLK_SETTING_KEEPS_OVERLAPS as i64),
    ("BLK_SETTING_IGNORES_TAB_STOPS", BLK_SETTING_IGNORES_TAB_STOPS as i64),
    ("BLK_SETTING_OVERTYPE", BLK_SETTING_OVERTYPE as i64),
    ("BLK_SETTING_KEEPS_AUTO_SPACES", BLK_SETTING_KEEPS_AUTO_SPACES as i64),
    ("BLK_SETTING_PASTE_INSERTS", BLK_SETTING_PASTE_INSERTS as i64),
    ("BLK_SETTING_EMPTY_CUTS_NOTHING", BLK_SETTING_EMPTY_CUTS_NOTHING as i64),
    ("BLK_SETTING_COMMENT_NO_SPACE", BLK_SETTING_COMMENT_NO_SPACE as i64),
    ("BLK_SETTING_COMMENT_BLANKS", BLK_SETTING_COMMENT_BLANKS as i64),
    ("BLK_SETTING_READ_ONLY", BLK_SETTING_READ_ONLY as i64),
    ("BLK_SETTING_PASTE_INDENTS", BLK_SETTING_PASTE_INDENTS as i64),
    ("BLK_SETTING_PASTE_STRINGS_KEPT", BLK_SETTING_PASTE_STRINGS_KEPT as i64),
    ("BLK_SETTING_TRIMS_ON_DELETE", BLK_SETTING_TRIMS_ON_DELETE as i64),
    ("BLK_INDENT_FULL", BLK_INDENT_FULL as i64),
    ("BLK_INDENT_ADVANCED", BLK_INDENT_ADVANCED as i64),
    ("BLK_INDENT_BRACKETS", BLK_INDENT_BRACKETS as i64),
    ("BLK_INDENT_KEEP", BLK_INDENT_KEEP as i64),
    ("BLK_INDENT_NONE", BLK_INDENT_NONE as i64),
    ("BLK_CLOSE_BY_LANGUAGE", BLK_CLOSE_BY_LANGUAGE as i64),
    ("BLK_CLOSE_ALWAYS", BLK_CLOSE_ALWAYS as i64),
    ("BLK_CLOSE_BEFORE_WHITESPACE", BLK_CLOSE_BEFORE_WHITESPACE as i64),
    ("BLK_CLOSE_NEVER", BLK_CLOSE_NEVER as i64),
    ("BLK_CLOSED_AUTO", BLK_CLOSED_AUTO as i64),
    ("BLK_CLOSED_ALWAYS", BLK_CLOSED_ALWAYS as i64),
    ("BLK_CLOSED_NEVER", BLK_CLOSED_NEVER as i64),
    ("BLK_SURROUND_BY_LANGUAGE", BLK_SURROUND_BY_LANGUAGE as i64),
    ("BLK_SURROUND_QUOTES", BLK_SURROUND_QUOTES as i64),
    ("BLK_SURROUND_BRACKETS", BLK_SURROUND_BRACKETS as i64),
    ("BLK_SURROUND_NEVER", BLK_SURROUND_NEVER as i64),
    ("BLK_PASTE_SPREAD", BLK_PASTE_SPREAD as i64),
    ("BLK_PASTE_FULL", BLK_PASTE_FULL as i64),
    ("BLK_MATCH_FIND", BLK_MATCH_FIND as i64),
    ("BLK_MATCH_CASE", BLK_MATCH_CASE as i64),
    ("BLK_MATCH_ANY_CASE", BLK_MATCH_ANY_CASE as i64),
    ("BLK_FIND_TEXT", BLK_FIND_TEXT as i64),
    ("BLK_FIND_REVEALED", BLK_FIND_REVEALED as i64),
    ("BLK_FIND_REGEX", BLK_FIND_REGEX as i64),
    ("BLK_FIND_WHOLE_WORD", BLK_FIND_WHOLE_WORD as i64),
    ("BLK_FIND_MATCHING_CASE", BLK_FIND_MATCHING_CASE as i64),
    ("BLK_FULL_NONE", BLK_FULL_NONE as i64),
    ("BLK_FULL_FIXED", BLK_FULL_FIXED as i64),
    ("BLK_FULL_TEXT", BLK_FULL_TEXT as i64),
    ("BLK_FULL_UNDO_STEPS", BLK_FULL_UNDO_STEPS as i64),
    ("BLK_FULL_ANCHORS", BLK_FULL_ANCHORS as i64),
    ("BLK_FULL_EDITS", BLK_FULL_EDITS as i64),
    ("BLK_FULL_EDITS_TEXT", BLK_FULL_EDITS_TEXT as i64),
    ("BLK_FULL_LINE", BLK_FULL_LINE as i64),
    ("BLK_FULL_SORT_LINES", BLK_FULL_SORT_LINES as i64),
    ("BLK_FULL_FIND", BLK_FULL_FIND as i64),
    ("BLK_FULL_SNIPPET_MARKERS", BLK_FULL_SNIPPET_MARKERS as i64),
    ("BLK_FULL_SNIPPET_BYTES", BLK_FULL_SNIPPET_BYTES as i64),
    ("BLK_FULL_SNIPPET_EDITS", BLK_FULL_SNIPPET_EDITS as i64),
    ("BLK_FULL_OTHER_EDITS", BLK_FULL_OTHER_EDITS as i64),
    ("BLK_FULL_AUTHOR", BLK_FULL_AUTHOR as i64),
    ("BLK_DO_MOVE_TO", BLK_DO_MOVE_TO as i64),
    ("BLK_DO_LAST_MOVE_TO", BLK_DO_LAST_MOVE_TO as i64),
    ("BLK_DO_LEFT", BLK_DO_LEFT as i64),
    ("BLK_DO_RIGHT", BLK_DO_RIGHT as i64),
    ("BLK_DO_LEFT_HALF", BLK_DO_LEFT_HALF as i64),
    ("BLK_DO_RIGHT_HALF", BLK_DO_RIGHT_HALF as i64),
    ("BLK_DO_UP", BLK_DO_UP as i64),
    ("BLK_DO_DOWN", BLK_DO_DOWN as i64),
    ("BLK_DO_BLANK_BEFORE", BLK_DO_BLANK_BEFORE as i64),
    ("BLK_DO_BLANK_AFTER", BLK_DO_BLANK_AFTER as i64),
    ("BLK_DO_ROW_START", BLK_DO_ROW_START as i64),
    ("BLK_DO_ROW_FIRST_TEXT", BLK_DO_ROW_FIRST_TEXT as i64),
    ("BLK_DO_ROW_CENTER", BLK_DO_ROW_CENTER as i64),
    ("BLK_DO_ROW_END", BLK_DO_ROW_END as i64),
    ("BLK_DO_ROW_LAST_TEXT", BLK_DO_ROW_LAST_TEXT as i64),
    ("BLK_DO_HOME", BLK_DO_HOME as i64),
    ("BLK_DO_END", BLK_DO_END as i64),
    ("BLK_DO_LINE_START", BLK_DO_LINE_START as i64),
    ("BLK_DO_LINE_END", BLK_DO_LINE_END as i64),
    ("BLK_DO_TOP", BLK_DO_TOP as i64),
    ("BLK_DO_BOTTOM", BLK_DO_BOTTOM as i64),
    ("BLK_DO_SELECT_ALL", BLK_DO_SELECT_ALL as i64),
    ("BLK_DO_LINE_SELECT", BLK_DO_LINE_SELECT as i64),
    ("BLK_DO_LAST_LINE_SELECT", BLK_DO_LAST_LINE_SELECT as i64),
    ("BLK_DO_EXPAND_LINE", BLK_DO_EXPAND_LINE as i64),
    ("BLK_DO_COLUMN_SELECT", BLK_DO_COLUMN_SELECT as i64),
    ("BLK_DO_COLUMN_LEFT", BLK_DO_COLUMN_LEFT as i64),
    ("BLK_DO_COLUMN_RIGHT", BLK_DO_COLUMN_RIGHT as i64),
    ("BLK_DO_COLUMN_UP", BLK_DO_COLUMN_UP as i64),
    ("BLK_DO_COLUMN_DOWN", BLK_DO_COLUMN_DOWN as i64),
    ("BLK_DO_ADD_UP", BLK_DO_ADD_UP as i64),
    ("BLK_DO_ADD_DOWN", BLK_DO_ADD_DOWN as i64),
    ("BLK_DO_CREATE_CURSOR", BLK_DO_CREATE_CURSOR as i64),
    ("BLK_DO_WORD_LEFT", BLK_DO_WORD_LEFT as i64),
    ("BLK_DO_WORD_RIGHT", BLK_DO_WORD_RIGHT as i64),
    ("BLK_DO_WORD_SELECT", BLK_DO_WORD_SELECT as i64),
    ("BLK_DO_LAST_WORD_SELECT", BLK_DO_LAST_WORD_SELECT as i64),
    ("BLK_DO_CANCEL", BLK_DO_CANCEL as i64),
    ("BLK_DO_ONE_CURSOR", BLK_DO_ONE_CURSOR as i64),
    ("BLK_DO_TYPE", BLK_DO_TYPE as i64),
    ("BLK_DO_DELETE_LEFT", BLK_DO_DELETE_LEFT as i64),
    ("BLK_DO_DELETE_RIGHT", BLK_DO_DELETE_RIGHT as i64),
    ("BLK_DO_PASTE", BLK_DO_PASTE as i64),
    ("BLK_DO_CUT", BLK_DO_CUT as i64),
    ("BLK_DO_TAB", BLK_DO_TAB as i64),
    ("BLK_DO_OUTDENT", BLK_DO_OUTDENT as i64),
    ("BLK_DO_INDENT", BLK_DO_INDENT as i64),
    ("BLK_DO_COMPOSE_START", BLK_DO_COMPOSE_START as i64),
    ("BLK_DO_COMPOSE", BLK_DO_COMPOSE as i64),
    ("BLK_DO_COMPOSE_END", BLK_DO_COMPOSE_END as i64),
    ("BLK_DO_WORD_DELETE_LEFT", BLK_DO_WORD_DELETE_LEFT as i64),
    ("BLK_DO_WORD_DELETE_RIGHT", BLK_DO_WORD_DELETE_RIGHT as i64),
    ("BLK_DO_DELETE_WORD", BLK_DO_DELETE_WORD as i64),
    ("BLK_DO_COPY_LINES", BLK_DO_COPY_LINES as i64),
    ("BLK_DO_DUPLICATE", BLK_DO_DUPLICATE as i64),
    ("BLK_DO_MOVE_LINES", BLK_DO_MOVE_LINES as i64),
    ("BLK_DO_SORT_LINES", BLK_DO_SORT_LINES as i64),
    ("BLK_DO_DELETE_DUPLICATES", BLK_DO_DELETE_DUPLICATES as i64),
    ("BLK_DO_REVERSE_LINES", BLK_DO_REVERSE_LINES as i64),
    ("BLK_DO_DELETE_LINES", BLK_DO_DELETE_LINES as i64),
    ("BLK_DO_LINE_BEFORE", BLK_DO_LINE_BEFORE as i64),
    ("BLK_DO_LINE_AFTER", BLK_DO_LINE_AFTER as i64),
    ("BLK_DO_DELETE_ALL_LEFT", BLK_DO_DELETE_ALL_LEFT as i64),
    ("BLK_DO_DELETE_ALL_RIGHT", BLK_DO_DELETE_ALL_RIGHT as i64),
    ("BLK_DO_JOIN_LINES", BLK_DO_JOIN_LINES as i64),
    ("BLK_DO_TRANSPOSE", BLK_DO_TRANSPOSE as i64),
    ("BLK_DO_CARET_LEFT", BLK_DO_CARET_LEFT as i64),
    ("BLK_DO_CARET_RIGHT", BLK_DO_CARET_RIGHT as i64),
    ("BLK_DO_TRANSPOSE_LETTERS", BLK_DO_TRANSPOSE_LETTERS as i64),
    ("BLK_DO_CASE", BLK_DO_CASE as i64),
    ("BLK_DO_LINE_COMMENT", BLK_DO_LINE_COMMENT as i64),
    ("BLK_DO_BLOCK_COMMENT", BLK_DO_BLOCK_COMMENT as i64),
    ("BLK_DO_TRIM_WHITESPACE", BLK_DO_TRIM_WHITESPACE as i64),
    ("BLK_DO_CURSOR_UNDO", BLK_DO_CURSOR_UNDO as i64),
    ("BLK_DO_CURSOR_REDO", BLK_DO_CURSOR_REDO as i64),
    ("BLK_DO_UNDO", BLK_DO_UNDO as i64),
    ("BLK_DO_REDO", BLK_DO_REDO as i64),
    ("BLK_DO_INDENTATION_TO_SPACES", BLK_DO_INDENTATION_TO_SPACES as i64),
    ("BLK_DO_INDENTATION_TO_TABS", BLK_DO_INDENTATION_TO_TABS as i64),
    ("BLK_DO_REINDENT", BLK_DO_REINDENT as i64),
    ("BLK_DO_REINDENT_SELECTED", BLK_DO_REINDENT_SELECTED as i64),
    ("BLK_DO_SEQUENCE_CONTINUE", BLK_DO_SEQUENCE_CONTINUE as i64),
    ("BLK_DO_SEQUENCE_CANCEL", BLK_DO_SEQUENCE_CANCEL as i64),
    ("BLK_DO_ADD_NEXT_MATCH", BLK_DO_ADD_NEXT_MATCH as i64),
    ("BLK_DO_ADD_PREVIOUS_MATCH", BLK_DO_ADD_PREVIOUS_MATCH as i64),
    ("BLK_DO_MOVE_NEXT_MATCH", BLK_DO_MOVE_NEXT_MATCH as i64),
    ("BLK_DO_MOVE_PREVIOUS_MATCH", BLK_DO_MOVE_PREVIOUS_MATCH as i64),
    ("BLK_DO_SELECT_MATCHES", BLK_DO_SELECT_MATCHES as i64),
    ("BLK_DO_SNIPPET_NEXT", BLK_DO_SNIPPET_NEXT as i64),
    ("BLK_DO_SNIPPET_PREVIOUS", BLK_DO_SNIPPET_PREVIOUS as i64),
    ("BLK_DO_SNIPPET_FINISH", BLK_DO_SNIPPET_FINISH as i64),
    ("BLK_DO_SNIPPET_LEAVE", BLK_DO_SNIPPET_LEAVE as i64),
    ("BLK_DO_MARK_SET", BLK_DO_MARK_SET as i64),
    ("BLK_DO_MARK_GO", BLK_DO_MARK_GO as i64),
    ("BLK_DO_MARK_SELECT", BLK_DO_MARK_SELECT as i64),
    ("BLK_DO_MARK_CANCEL", BLK_DO_MARK_CANCEL as i64),
    ("BLK_DO_DROP_NOTHING", BLK_DO_DROP_NOTHING as i64),
    ("BLK_DO_DROP", BLK_DO_DROP as i64),
    ("BLK_DO_VALUE_PREVIOUS", BLK_DO_VALUE_PREVIOUS as i64),
    ("BLK_DO_VALUE_NEXT", BLK_DO_VALUE_NEXT as i64),
    ("BLK_DO_FINAL_BREAK", BLK_DO_FINAL_BREAK as i64),
    ("BLK_DO_UNUSUAL_BREAKS", BLK_DO_UNUSUAL_BREAKS as i64),
    ("BLK_DO_BRACKET_JUMP", BLK_DO_BRACKET_JUMP as i64),
    ("BLK_DO_BRACKET_SELECT", BLK_DO_BRACKET_SELECT as i64),
    ("BLK_DO_BRACKET_SELECT_INSIDE", BLK_DO_BRACKET_SELECT_INSIDE as i64),
    ("BLK_DO_BRACKET_REMOVE", BLK_DO_BRACKET_REMOVE as i64),
    ("BLK_DO_GROW", BLK_DO_GROW as i64),
    ("BLK_DO_SHRINK", BLK_DO_SHRINK as i64),
    ("BLK_DO_ADD_LINE_ENDS", BLK_DO_ADD_LINE_ENDS as i64),
    ("BLK_DO_ADD_TO_BOTTOM", BLK_DO_ADD_TO_BOTTOM as i64),
    ("BLK_DO_ADD_TO_TOP", BLK_DO_ADD_TO_TOP as i64),
    ("BLK_DO_NEXT_CURSOR", BLK_DO_NEXT_CURSOR as i64),
    ("BLK_DO_PREVIOUS_CURSOR", BLK_DO_PREVIOUS_CURSOR as i64),
    ("BLK_DO_LINE_BREAK", BLK_DO_LINE_BREAK as i64),
    ("BLK_HOW_SELECTING", BLK_HOW_SELECTING as i64),
    ("BLK_HOW_STICKY", BLK_HOW_STICKY as i64),
    ("BLK_HOW_PAGED", BLK_HOW_PAGED as i64),
    ("BLK_HOW_WHOLE_LINE", BLK_HOW_WHOLE_LINE as i64),
    ("BLK_HOW_CONTINUING", BLK_HOW_CONTINUING as i64),
    ("BLK_HOW_KEYBOARD", BLK_HOW_KEYBOARD as i64),
    ("BLK_HOW_WHOLE_LINE_TEXT", BLK_HOW_WHOLE_LINE_TEXT as i64),
    ("BLK_HOW_BLOCK", BLK_HOW_BLOCK as i64),
    ("BLK_HOW_SPACING", BLK_HOW_SPACING as i64),
    ("BLK_HOW_WORD_ONLY", BLK_HOW_WORD_ONLY as i64),
    ("BLK_HOW_DOWN", BLK_HOW_DOWN as i64),
    ("BLK_HOW_AUTO_SAVE", BLK_HOW_AUTO_SAVE as i64),
    ("BLK_HOW_WITHOUT_TOKENS", BLK_HOW_WITHOUT_TOKENS as i64),
    ("BLK_HOW_COPYING", BLK_HOW_COPYING as i64),
    ("BLK_HOW_KEEPING_STRINGS", BLK_HOW_KEEPING_STRINGS as i64),
    ("BLK_WORD_START", BLK_WORD_START as i64),
    ("BLK_WORD_START_FAST", BLK_WORD_START_FAST as i64),
    ("BLK_WORD_END", BLK_WORD_END as i64),
    ("BLK_WORD_ACCESSIBLE", BLK_WORD_ACCESSIBLE as i64),
    ("BLK_WORD_PART", BLK_WORD_PART as i64),
    ("BLK_CASE_UPPER", BLK_CASE_UPPER as i64),
    ("BLK_CASE_LOWER", BLK_CASE_LOWER as i64),
    ("BLK_CASE_TITLE", BLK_CASE_TITLE as i64),
    ("BLK_CASE_SNAKE", BLK_CASE_SNAKE as i64),
    ("BLK_CASE_CAMEL", BLK_CASE_CAMEL as i64),
    ("BLK_CASE_PASCAL", BLK_CASE_PASCAL as i64),
    ("BLK_CASE_KEBAB", BLK_CASE_KEBAB as i64),
    ("BLK_COMMENT_TOGGLE", BLK_COMMENT_TOGGLE as i64),
    ("BLK_COMMENT_ADD", BLK_COMMENT_ADD as i64),
    ("BLK_COMMENT_REMOVE", BLK_COMMENT_REMOVE as i64),
    ("BLK_PAIR_DOES_NOTHING", BLK_PAIR_DOES_NOTHING as i64),
    ("BLK_PAIR_CLOSES", BLK_PAIR_CLOSES as i64),
    ("BLK_PAIR_GOES_OVER", BLK_PAIR_GOES_OVER as i64),
    ("BLK_NEXT_END", BLK_NEXT_END as i64),
    ("BLK_NEXT_WIDTHS", BLK_NEXT_WIDTHS as i64),
    ("BLK_NEXT_COLOURS", BLK_NEXT_COLOURS as i64),
    ("BLK_NEXT_ROOM", BLK_NEXT_ROOM as i64),
    ("BLK_SNIPPET_KEEPING_BLANKS", BLK_SNIPPET_KEEPING_BLANKS as i64),
    ("BLK_SNIPPET_JOINED_TO_LAST", BLK_SNIPPET_JOINED_TO_LAST as i64),
    ("BLK_SNIPPET_JOINED_TO_NEXT", BLK_SNIPPET_JOINED_TO_NEXT as i64),
    ("BLK_SNIPPET_HAS_TIME", BLK_SNIPPET_HAS_TIME as i64),
    ("BLK_SNIPPET_HAS_RANDOM", BLK_SNIPPET_HAS_RANDOM as i64),
    ("BLK_SNIPPET_WINDOWS_PATHS", BLK_SNIPPET_WINDOWS_PATHS as i64),
    ("BLK_SNIPPET_WITHOUT_TOKENS", BLK_SNIPPET_WITHOUT_TOKENS as i64),
    ("BLK_BLANKS_USUAL", BLK_BLANKS_USUAL as i64),
    ("BLK_BLANKS_ADJUSTED", BLK_BLANKS_ADJUSTED as i64),
    ("BLK_BLANKS_KEPT", BLK_BLANKS_KEPT as i64),
    ("BLK_BRACKET_BESIDE", BLK_BRACKET_BESIDE as i64),
    ("BLK_BRACKET_ENCLOSING", BLK_BRACKET_ENCLOSING as i64),
    ("BLK_BRACKET_AROUND", BLK_BRACKET_AROUND as i64),
    ("BLK_CODE_PLAIN", BLK_CODE_PLAIN as i64),
    ("BLK_CODE_COMMENT", BLK_CODE_COMMENT as i64),
    ("BLK_CODE_STRING", BLK_CODE_STRING as i64),
    ("BLK_CODE_REGEX", BLK_CODE_REGEX as i64),
    ("BLK_LANGUAGE_OF_TEXT", BLK_LANGUAGE_OF_TEXT as i64),
    ("BLK_MARK_START_AFTER", BLK_MARK_START_AFTER as i64),
    ("BLK_MARK_END_AFTER", BLK_MARK_END_AFTER as i64),
    ("BLK_MARK_COLLAPSES", BLK_MARK_COLLAPSES as i64),
    ("BLK_PAINT_TEXT", BLK_PAINT_TEXT as i64),
    ("BLK_PAINT_BACK", BLK_PAINT_BACK as i64),
    ("BLK_PAINT_BLOCK", BLK_PAINT_BLOCK as i64),
    ("BLK_PAINT_BEFORE", BLK_PAINT_BEFORE as i64),
    ("BLK_PAINT_AFTER", BLK_PAINT_AFTER as i64),
    ("BLK_PAINT_GLYPH", BLK_PAINT_GLYPH as i64),
    ("BLK_PAINT_LINES", BLK_PAINT_LINES as i64),
    ("BLK_PAINT_FIRST_LINE", BLK_PAINT_FIRST_LINE as i64),
    ("BLK_PAINT_MARGIN", BLK_PAINT_MARGIN as i64),
    ("BLK_PAINT_NUMBER", BLK_PAINT_NUMBER as i64),
    ("BLK_PAINT_RULER", BLK_PAINT_RULER as i64),
    ("BLK_PAINT_MINIMAP", BLK_PAINT_MINIMAP as i64),
    ("BLK_DECORATION_WHOLE_LINE", BLK_DECORATION_WHOLE_LINE as i64),
    ("BLK_DECORATION_SHOW_EMPTY", BLK_DECORATION_SHOW_EMPTY as i64),
    ("BLK_DECORATION_MOVES_LETTERS", BLK_DECORATION_MOVES_LETTERS as i64),
    ("BLK_DECORATION_HIDE_IN_COMMENT", BLK_DECORATION_HIDE_IN_COMMENT as i64),
    ("BLK_DECORATION_HIDE_IN_STRING", BLK_DECORATION_HIDE_IN_STRING as i64),
    ("BLK_DECORATION_IS_PROBLEM", BLK_DECORATION_IS_PROBLEM as i64),
    ("BLK_DECORATION_IS_FONT", BLK_DECORATION_IS_FONT as i64),
    ("BLK_DECORATION_KEEPS_LANE", BLK_DECORATION_KEEPS_LANE as i64),
    ("BLK_DECORATION_FROM_LEFT", BLK_DECORATION_FROM_LEFT as i64),
    ("BLK_DECORATION_FROM_RIGHT", BLK_DECORATION_FROM_RIGHT as i64),
    ("BLK_GIVEN_LAYERS", BLK_GIVEN_LAYERS as i64),
    ("BLK_GIVEN_KEEPS_LINES", BLK_GIVEN_KEEPS_LINES as i64),
    ("BLK_WRAP_OFF", BLK_WRAP_OFF as i64),
    ("BLK_WRAP_ON", BLK_WRAP_ON as i64),
    ("BLK_WRAP_COLUMN", BLK_WRAP_COLUMN as i64),
    ("BLK_WRAP_BOUNDED", BLK_WRAP_BOUNDED as i64),
    ("BLK_WRAP_INHERIT", BLK_WRAP_INHERIT as i64),
    ("BLK_WRAP_INDENT_NONE", BLK_WRAP_INDENT_NONE as i64),
    ("BLK_WRAP_INDENT_SAME", BLK_WRAP_INDENT_SAME as i64),
    ("BLK_WRAP_INDENT_ONE", BLK_WRAP_INDENT_ONE as i64),
    ("BLK_WRAP_INDENT_DEEP", BLK_WRAP_INDENT_DEEP as i64),
    ("BLK_WHITESPACE_NONE", BLK_WHITESPACE_NONE as i64),
    ("BLK_WHITESPACE_BOUNDARY", BLK_WHITESPACE_BOUNDARY as i64),
    ("BLK_WHITESPACE_SELECTED", BLK_WHITESPACE_SELECTED as i64),
    ("BLK_WHITESPACE_TRAILING", BLK_WHITESPACE_TRAILING as i64),
    ("BLK_WHITESPACE_ALL", BLK_WHITESPACE_ALL as i64),
    ("BLK_VIEW_MEASURES_LETTERS", BLK_VIEW_MEASURES_LETTERS as i64),
    ("BLK_VIEW_KEEPS_WORDS", BLK_VIEW_KEEPS_WORDS as i64),
    ("BLK_VIEW_CUTS_ESCAPED", BLK_VIEW_CUTS_ESCAPED as i64),
    ("BLK_VIEW_WRAP_INDICATOR", BLK_VIEW_WRAP_INDICATOR as i64),
    ("BLK_VIEW_PAST_LAST_LINE", BLK_VIEW_PAST_LAST_LINE as i64),
    ("BLK_VIEW_ROWS_AROUND_ALWAYS", BLK_VIEW_ROWS_AROUND_ALWAYS as i64),
    ("BLK_VIEW_SHOWS_CONTROL", BLK_VIEW_SHOWS_CONTROL as i64),
    ("BLK_VIEW_HIDES_PROBLEMS", BLK_VIEW_HIDES_PROBLEMS as i64),
    ("BLK_VIEW_HIDES_FONTS", BLK_VIEW_HIDES_FONTS as i64),
    ("BLK_VIEW_IS_FOR_LONG_LINES", BLK_VIEW_IS_FOR_LONG_LINES as i64),
    ("BLK_VIEW_KEEPS_BREAKS", BLK_VIEW_KEEPS_BREAKS as i64),
    ("BLK_DIRECTION_FROM_LEFT", BLK_DIRECTION_FROM_LEFT as i64),
    ("BLK_DIRECTION_FROM_RIGHT", BLK_DIRECTION_FROM_RIGHT as i64),
    ("BLK_DIRECTION_BY_TEXT", BLK_DIRECTION_BY_TEXT as i64),
    ("BLK_FOLLOWERS_MAX", BLK_FOLLOWERS_MAX as i64),
    ("BLK_BRACKETS_SHOW_NEVER", BLK_BRACKETS_SHOW_NEVER as i64),
    ("BLK_BRACKETS_SHOW_NEAR", BLK_BRACKETS_SHOW_NEAR as i64),
    ("BLK_BRACKETS_SHOW_ALWAYS", BLK_BRACKETS_SHOW_ALWAYS as i64),
    ("BLK_GUIDES_INDENTS", BLK_GUIDES_INDENTS as i64),
    ("BLK_GUIDES_PAIRS", BLK_GUIDES_PAIRS as i64),
    ("BLK_GUIDES_PAIR_ACTIVE", BLK_GUIDES_PAIR_ACTIVE as i64),
    ("BLK_GUIDES_ACROSS", BLK_GUIDES_ACROSS as i64),
    ("BLK_GUIDES_ACROSS_ACTIVE", BLK_GUIDES_ACROSS_ACTIVE as i64),
    ("BLK_GUIDES_LIGHT_PAIR", BLK_GUIDES_LIGHT_PAIR as i64),
    ("BLK_GUIDES_LIGHT_INDENT", BLK_GUIDES_LIGHT_INDENT as i64),
    ("BLK_GUIDES_LIGHT_BOTH", BLK_GUIDES_LIGHT_BOTH as i64),
    ("BLK_GUIDES_BY_KIND", BLK_GUIDES_BY_KIND as i64),
    ("BLK_GUIDE_INDENT", BLK_GUIDE_INDENT as i64),
    ("BLK_GUIDE_PAIR", BLK_GUIDE_PAIR as i64),
    ("BLK_GUIDE_TOP", BLK_GUIDE_TOP as i64),
    ("BLK_GUIDE_BOTTOM", BLK_GUIDE_BOTTOM as i64),
    ("BLK_FONT_NORMAL", BLK_FONT_NORMAL as i64),
    ("BLK_FONT_BOLD", BLK_FONT_BOLD as i64),
    ("BLK_FONT_ITALIC", BLK_FONT_ITALIC as i64),
    ("BLK_FONT_BOLD_ITALIC", BLK_FONT_BOLD_ITALIC as i64),
    ("BLK_REVEAL_NEAREST", BLK_REVEAL_NEAREST as i64),
    ("BLK_REVEAL_CENTER", BLK_REVEAL_CENTER as i64),
    ("BLK_REVEAL_CENTER_OUTSIDE", BLK_REVEAL_CENTER_OUTSIDE as i64),
    ("BLK_REVEAL_TOP", BLK_REVEAL_TOP as i64),
    ("BLK_REVEAL_BOTTOM", BLK_REVEAL_BOTTOM as i64),
    ("BLK_REVEAL_NEAR_TOP", BLK_REVEAL_NEAR_TOP as i64),
    ("BLK_REVEAL_NEAR_TOP_OUTSIDE", BLK_REVEAL_NEAR_TOP_OUTSIDE as i64),
    ("BLK_REVEAL_IS_MINIMAL", BLK_REVEAL_IS_MINIMAL as i64),
    ("BLK_REVEAL_IS_MOUSE", BLK_REVEAL_IS_MOUSE as i64),
    ("BLK_REVEAL_IS_VERTICAL", BLK_REVEAL_IS_VERTICAL as i64),
    ("BLK_STOPS_BOTH", BLK_STOPS_BOTH as i64),
    ("BLK_STOPS_RIGHT", BLK_STOPS_RIGHT as i64),
    ("BLK_STOPS_LEFT", BLK_STOPS_LEFT as i64),
    ("BLK_STOPS_NONE", BLK_STOPS_NONE as i64),
    ("BLK_ROW_PARTS", BLK_ROW_PARTS as i64),
    ("BLK_ZONE_IN_ROWS", BLK_ZONE_IN_ROWS as i64),
    ("BLK_ZONE_IS_FIRST", BLK_ZONE_IS_FIRST as i64),
    ("BLK_ZONE_IN_HIDDEN", BLK_ZONE_IN_HIDDEN as i64),
    ("BLK_ZONE_AT_LEFT", BLK_ZONE_AT_LEFT as i64),
    ("BLK_BOX_IS_FROM_RIGHT", BLK_BOX_IS_FROM_RIGHT as i64),
    ("BLK_BOX_LINE_FROM_RIGHT", BLK_BOX_LINE_FROM_RIGHT as i64),
    ("BLK_FRAME_ROW_IS_LAST", BLK_FRAME_ROW_IS_LAST as i64),
    ("BLK_FRAME_ROW_IS_CUT", BLK_FRAME_ROW_IS_CUT as i64),
    ("BLK_FRAME_ROW_IS_LATE", BLK_FRAME_ROW_IS_LATE as i64),
    ("BLK_FRAME_ROW_MOVES_LETTERS", BLK_FRAME_ROW_MOVES_LETTERS as i64),
    ("BLK_FRAME_ROW_IS_FINAL", BLK_FRAME_ROW_IS_FINAL as i64),
    ("BLK_FRAME_ROW_IS_ORDERED", BLK_FRAME_ROW_IS_ORDERED as i64),
    ("BLK_FRAME_ROW_FROM_RIGHT", BLK_FRAME_ROW_FROM_RIGHT as i64),
    ("BLK_PIECE_BLANKS", BLK_PIECE_BLANKS as i64),
    ("BLK_PIECE_CONTROL", BLK_PIECE_CONTROL as i64),
    ("BLK_PIECE_BEFORE", BLK_PIECE_BEFORE as i64),
    ("BLK_PIECE_AFTER", BLK_PIECE_AFTER as i64),
    ("BLK_PIECE_WIDTH", BLK_PIECE_WIDTH as i64),
    ("BLK_PIECE_NO_TYPE", BLK_PIECE_NO_TYPE as i64),
    ("BLK_ROW_STARTS", BLK_ROW_STARTS as i64),
    ("BLK_ROW_ENDS", BLK_ROW_ENDS as i64),
    ("BLK_ROW_IS_HIDDEN", BLK_ROW_IS_HIDDEN as i64),
    ("BLK_FINDING_REGEX", BLK_FINDING_REGEX as i64),
    ("BLK_FINDING_WHOLE_WORD", BLK_FINDING_WHOLE_WORD as i64),
    ("BLK_FINDING_MATCHING_CASE", BLK_FINDING_MATCHING_CASE as i64),
    ("BLK_FINDING_KEEPING_CASE", BLK_FINDING_KEEPING_CASE as i64),
    ("BLK_FINDING_LOOPING", BLK_FINDING_LOOPING as i64),
    ("BLK_FINDING_MOVING", BLK_FINDING_MOVING as i64),
    ("BLK_FINDING_TRIMMED", BLK_FINDING_TRIMMED as i64),
    ("BLK_SEED_MULTIPLE", BLK_SEED_MULTIPLE as i64),
    ("BLK_SEED_ONLY_TAKEN", BLK_SEED_ONLY_TAKEN as i64),
    ("BLK_SEED_REGEX", BLK_SEED_REGEX as i64),
    ("BLK_FINDING_SEARCH", BLK_FINDING_SEARCH as i64),
    ("BLK_FINDING_NEXT", BLK_FINDING_NEXT as i64),
    ("BLK_FINDING_PREVIOUS", BLK_FINDING_PREVIOUS as i64),
    ("BLK_FINDING_GO", BLK_FINDING_GO as i64),
    ("BLK_FINDING_REPLACE", BLK_FINDING_REPLACE as i64),
    ("BLK_FINDING_REPLACE_ALL", BLK_FINDING_REPLACE_ALL as i64),
    ("BLK_FINDING_SELECT_ALL", BLK_FINDING_SELECT_ALL as i64),
    ("BLK_FINDING_IS_CUT", BLK_FINDING_IS_CUT as i64),
    ("BLK_FINDING_CAN_GO_NEXT", BLK_FINDING_CAN_GO_NEXT as i64),
    ("BLK_FINDING_CAN_GO_BACK", BLK_FINDING_CAN_GO_BACK as i64),
    ("BLK_FINDING_HAS_SCOPES", BLK_FINDING_HAS_SCOPES as i64),
    ("BLK_FINDING_IS_BUSY", BLK_FINDING_IS_BUSY as i64),
    ("BLK_PATTERN_GOOD", BLK_PATTERN_GOOD as i64),
    ("BLK_PATTERN_WRONG", BLK_PATTERN_WRONG as i64),
    ("BLK_PATTERN_UNKNOWN", BLK_PATTERN_UNKNOWN as i64),
    ("BLK_PATTERN_TOO_LARGE", BLK_PATTERN_TOO_LARGE as i64),
    ("BLK_FOLDS_OFF", BLK_FOLDS_OFF as i64),
    ("BLK_FOLDS_HAS_RANGES", BLK_FOLDS_HAS_RANGES as i64),
    ("BLK_FOLDS_FOLDS_IMPORTS", BLK_FOLDS_FOLDS_IMPORTS as i64),
    ("BLK_FOLDS_OPENS_AFTER_END", BLK_FOLDS_OPENS_AFTER_END as i64),
    ("BLK_FOLDS_DONE", BLK_FOLDS_DONE as i64),
    ("BLK_FOLDS_MORE", BLK_FOLDS_MORE as i64),
    ("BLK_FOLDS_NEEDS_RANGES", BLK_FOLDS_NEEDS_RANGES as i64),
    ("BLK_FOLD_PLAIN", BLK_FOLD_PLAIN as i64),
    ("BLK_FOLD_COMMENT", BLK_FOLD_COMMENT as i64),
    ("BLK_FOLD_IMPORTS", BLK_FOLD_IMPORTS as i64),
    ("BLK_FOLD_REGION", BLK_FOLD_REGION as i64),
    ("BLK_FOLD_OWN", BLK_FOLD_OWN as i64),
    ("BLK_FOLDS_ALL_LEVELS", BLK_FOLDS_ALL_LEVELS as i64),
    ("BLK_FOLDS_DO_FOLD", BLK_FOLDS_DO_FOLD as i64),
    ("BLK_FOLDS_DO_UNFOLD", BLK_FOLDS_DO_UNFOLD as i64),
    ("BLK_FOLDS_DO_FOLD_UP", BLK_FOLDS_DO_FOLD_UP as i64),
    ("BLK_FOLDS_DO_UNFOLD_UP", BLK_FOLDS_DO_UNFOLD_UP as i64),
    ("BLK_FOLDS_DO_TOGGLE", BLK_FOLDS_DO_TOGGLE as i64),
    ("BLK_FOLDS_DO_FOLD_LEVEL", BLK_FOLDS_DO_FOLD_LEVEL as i64),
    ("BLK_FOLDS_DO_FOLD_ALL", BLK_FOLDS_DO_FOLD_ALL as i64),
    ("BLK_FOLDS_DO_UNFOLD_ALL", BLK_FOLDS_DO_UNFOLD_ALL as i64),
    ("BLK_FOLDS_DO_FOLD_REST", BLK_FOLDS_DO_FOLD_REST as i64),
    ("BLK_FOLDS_DO_UNFOLD_REST", BLK_FOLDS_DO_UNFOLD_REST as i64),
    ("BLK_FOLDS_DO_FOLD_COMMENTS", BLK_FOLDS_DO_FOLD_COMMENTS as i64),
    ("BLK_FOLDS_DO_FOLD_REGIONS", BLK_FOLDS_DO_FOLD_REGIONS as i64),
    ("BLK_FOLDS_DO_UNFOLD_REGIONS", BLK_FOLDS_DO_UNFOLD_REGIONS as i64),
    ("BLK_FOLDS_DO_TOGGLE_IMPORTS", BLK_FOLDS_DO_TOGGLE_IMPORTS as i64),
    ("BLK_FOLDS_DO_MAKE", BLK_FOLDS_DO_MAKE as i64),
    ("BLK_FOLDS_DO_REMOVE_MADE", BLK_FOLDS_DO_REMOVE_MADE as i64),
    ("BLK_FOLDS_DO_GO_PARENT", BLK_FOLDS_DO_GO_PARENT as i64),
    ("BLK_FOLDS_DO_GO_PREVIOUS", BLK_FOLDS_DO_GO_PREVIOUS as i64),
    ("BLK_FOLDS_DO_GO_NEXT", BLK_FOLDS_DO_GO_NEXT as i64),
    ("BLK_FOLDS_PRESS_ICON", BLK_FOLDS_PRESS_ICON as i64),
    ("BLK_FOLDS_PRESS_END", BLK_FOLDS_PRESS_END as i64),
    ("BLK_FOLDS_PRESS_AFTER", BLK_FOLDS_PRESS_AFTER as i64),
    ("BLK_FOLD_FOUND", BLK_FOLD_FOUND as i64),
    ("BLK_FOLD_MADE", BLK_FOLD_MADE as i64),
    ("BLK_FOLD_RECOVERED", BLK_FOLD_RECOVERED as i64),
    ("BLK_PICKS_FIRST", BLK_PICKS_FIRST as i64),
    ("BLK_PICKS_RECENT", BLK_PICKS_RECENT as i64),
    ("BLK_PICKS_RECENT_BY_PREFIX", BLK_PICKS_RECENT_BY_PREFIX as i64),
    ("BLK_COMPLETION_NONE", BLK_COMPLETION_NONE as i64),
    ("BLK_COMPLETION_SOURCES_MAX", BLK_COMPLETION_SOURCES_MAX as i64),
    ("BLK_COMPLETION_CHOICES", BLK_COMPLETION_CHOICES as i64),
    ("BLK_COMPLETION_BLOCKS_MAX", BLK_COMPLETION_BLOCKS_MAX as i64),
    ("BLK_COMPLETION_DEPRECATED", BLK_COMPLETION_DEPRECATED as i64),
    ("BLK_COMPLETION_LETTERS", BLK_COMPLETION_LETTERS as i64),
    ("BLK_COMPLETION_COMMITS", BLK_COMPLETION_COMMITS as i64),
    ("BLK_COMPLETION_REPLACE", BLK_COMPLETION_REPLACE as i64),
    ("BLK_COMPLETION_GRACEFUL", BLK_COMPLETION_GRACEFUL as i64),
    ("BLK_COMPLETION_WEAK", BLK_COMPLETION_WEAK as i64),
    ("BLK_COMPLETION_REOPEN", BLK_COMPLETION_REOPEN as i64),
    ("BLK_COMPLETION_QUIET_IN_SNIPPETS", BLK_COMPLETION_QUIET_IN_SNIPPETS as i64),
    ("BLK_COMPLETION_LOCALITY", BLK_COMPLETION_LOCALITY as i64),
    ("BLK_QUICK_OFF", BLK_QUICK_OFF as i64),
    ("BLK_QUICK_ON", BLK_QUICK_ON as i64),
    ("BLK_QUICK_INLINE", BLK_QUICK_INLINE as i64),
    ("BLK_QUICK_WITHOUT_GHOST", BLK_QUICK_WITHOUT_GHOST as i64),
    ("BLK_SNIPPETS_INLINE", BLK_SNIPPETS_INLINE as i64),
    ("BLK_SNIPPETS_TOP", BLK_SNIPPETS_TOP as i64),
    ("BLK_SNIPPETS_BOTTOM", BLK_SNIPPETS_BOTTOM as i64),
    ("BLK_SNIPPETS_NONE", BLK_SNIPPETS_NONE as i64),
    ("BLK_FOCUS_ALWAYS", BLK_FOCUS_ALWAYS as i64),
    ("BLK_FOCUS_NEVER", BLK_FOCUS_NEVER as i64),
    ("BLK_FOCUS_LETTER", BLK_FOCUS_LETTER as i64),
    ("BLK_FOCUS_QUICK", BLK_FOCUS_QUICK as i64),
    ("BLK_ENTER_OFF", BLK_ENTER_OFF as i64),
    ("BLK_ENTER_ON", BLK_ENTER_ON as i64),
    ("BLK_ENTER_SMART", BLK_ENTER_SMART as i64),
    ("BLK_COMPLETION_HIDDEN", BLK_COMPLETION_HIDDEN as i64),
    ("BLK_COMPLETION_EMPTY", BLK_COMPLETION_EMPTY as i64),
    ("BLK_COMPLETION_OPEN", BLK_COMPLETION_OPEN as i64),
    ("BLK_COMPLETION_FROZEN", BLK_COMPLETION_FROZEN as i64),
    ("BLK_COMPLETION_INVOKED", BLK_COMPLETION_INVOKED as i64),
    ("BLK_COMPLETION_LETTER", BLK_COMPLETION_LETTER as i64),
    ("BLK_COMPLETION_INCOMPLETE", BLK_COMPLETION_INCOMPLETE as i64),
    ("BLK_COMPLETION_ACCEPT", BLK_COMPLETION_ACCEPT as i64),
    ("BLK_COMPLETION_FALL_BACK", BLK_COMPLETION_FALL_BACK as i64),
    ("BLK_PROPOSAL_METHOD", BLK_PROPOSAL_METHOD as i64),
    ("BLK_PROPOSAL_FUNCTION", BLK_PROPOSAL_FUNCTION as i64),
    ("BLK_PROPOSAL_CONSTRUCTOR", BLK_PROPOSAL_CONSTRUCTOR as i64),
    ("BLK_PROPOSAL_FIELD", BLK_PROPOSAL_FIELD as i64),
    ("BLK_PROPOSAL_VARIABLE", BLK_PROPOSAL_VARIABLE as i64),
    ("BLK_PROPOSAL_CLASS", BLK_PROPOSAL_CLASS as i64),
    ("BLK_PROPOSAL_STRUCT", BLK_PROPOSAL_STRUCT as i64),
    ("BLK_PROPOSAL_INTERFACE", BLK_PROPOSAL_INTERFACE as i64),
    ("BLK_PROPOSAL_MODULE", BLK_PROPOSAL_MODULE as i64),
    ("BLK_PROPOSAL_PROPERTY", BLK_PROPOSAL_PROPERTY as i64),
    ("BLK_PROPOSAL_EVENT", BLK_PROPOSAL_EVENT as i64),
    ("BLK_PROPOSAL_OPERATOR", BLK_PROPOSAL_OPERATOR as i64),
    ("BLK_PROPOSAL_UNIT", BLK_PROPOSAL_UNIT as i64),
    ("BLK_PROPOSAL_VALUE", BLK_PROPOSAL_VALUE as i64),
    ("BLK_PROPOSAL_CONSTANT", BLK_PROPOSAL_CONSTANT as i64),
    ("BLK_PROPOSAL_ENUM", BLK_PROPOSAL_ENUM as i64),
    ("BLK_PROPOSAL_ENUM_MEMBER", BLK_PROPOSAL_ENUM_MEMBER as i64),
    ("BLK_PROPOSAL_KEYWORD", BLK_PROPOSAL_KEYWORD as i64),
    ("BLK_PROPOSAL_TEXT", BLK_PROPOSAL_TEXT as i64),
    ("BLK_PROPOSAL_COLOR", BLK_PROPOSAL_COLOR as i64),
    ("BLK_PROPOSAL_FILE", BLK_PROPOSAL_FILE as i64),
    ("BLK_PROPOSAL_REFERENCE", BLK_PROPOSAL_REFERENCE as i64),
    ("BLK_PROPOSAL_CUSTOM_COLOR", BLK_PROPOSAL_CUSTOM_COLOR as i64),
    ("BLK_PROPOSAL_FOLDER", BLK_PROPOSAL_FOLDER as i64),
    ("BLK_PROPOSAL_TYPE_PARAMETER", BLK_PROPOSAL_TYPE_PARAMETER as i64),
    ("BLK_PROPOSAL_USER", BLK_PROPOSAL_USER as i64),
    ("BLK_PROPOSAL_ISSUE", BLK_PROPOSAL_ISSUE as i64),
    ("BLK_PROPOSAL_TOOL", BLK_PROPOSAL_TOOL as i64),
    ("BLK_PROPOSAL_SNIPPET", BLK_PROPOSAL_SNIPPET as i64),
    ("BLK_PROPOSAL_KINDS", BLK_PROPOSAL_KINDS as i64),
    ("BLK_PROPOSAL_RANGE", BLK_PROPOSAL_RANGE as i64),
    ("BLK_PROPOSAL_TEMPLATE", BLK_PROPOSAL_TEMPLATE as i64),
    ("BLK_PROPOSAL_KEEPS_BLANKS", BLK_PROPOSAL_KEEPS_BLANKS as i64),
    ("BLK_PROPOSAL_PRESELECTED", BLK_PROPOSAL_PRESELECTED as i64),
    ("BLK_PROPOSAL_IS_DEPRECATED", BLK_PROPOSAL_IS_DEPRECATED as i64),
    ("BLK_PROPOSAL_EDITS", BLK_PROPOSAL_EDITS as i64),
    ("BLK_COMPLETION_NEXT", BLK_COMPLETION_NEXT as i64),
    ("BLK_COMPLETION_PREVIOUS", BLK_COMPLETION_PREVIOUS as i64),
    ("BLK_COMPLETION_FIRST", BLK_COMPLETION_FIRST as i64),
    ("BLK_COMPLETION_LAST", BLK_COMPLETION_LAST as i64),
    ("BLK_ACCEPT_OTHER_MODE", BLK_ACCEPT_OTHER_MODE as i64),
    ("BLK_ACCEPT_WITH_OTHERS", BLK_ACCEPT_WITH_OTHERS as i64),
    ("BLK_ACCEPT_COMMIT", BLK_ACCEPT_COMMIT as i64),
    ("BLK_ACCEPT_BEST", BLK_ACCEPT_BEST as i64),
    ("BLK_ACCEPT_INSTEAD", BLK_ACCEPT_INSTEAD as i64),
    ("BLK_ACCEPT_ASKS", BLK_ACCEPT_ASKS as i64),
    ("BLK_ACCEPT_LATE", BLK_ACCEPT_LATE as i64),
    ("BLK_HINT_ROOM_ANY", BLK_HINT_ROOM_ANY as i64),
    ("BLK_HINT_LABEL_HIDDEN", BLK_HINT_LABEL_HIDDEN as i64),
    ("BLK_HINT_LABEL_WHOLE", BLK_HINT_LABEL_WHOLE as i64),
    ("BLK_HINT_LABEL_CUT", BLK_HINT_LABEL_CUT as i64),
    ("BLK_FORMATTING_ON_TYPE", BLK_FORMATTING_ON_TYPE as i64),
    ("BLK_FORMATTING_ON_PASTE", BLK_FORMATTING_ON_PASTE as i64),
    ("BLK_FORMATTING_TYPED", BLK_FORMATTING_TYPED as i64),
    ("BLK_FORMATTING_PASTED", BLK_FORMATTING_PASTED as i64),
    ("BLK_FORMATTING_ASKED", BLK_FORMATTING_ASKED as i64),
    ("BLK_SIGNATURES_AUTOMATIC", BLK_SIGNATURES_AUTOMATIC as i64),
    ("BLK_SIGNATURES_CYCLE", BLK_SIGNATURES_CYCLE as i64),
    ("BLK_SIGNATURES_INVOKED", BLK_SIGNATURES_INVOKED as i64),
    ("BLK_SIGNATURES_LETTER", BLK_SIGNATURES_LETTER as i64),
    ("BLK_SIGNATURES_CHANGE", BLK_SIGNATURES_CHANGE as i64),
    ("BLK_SUGGESTIONS_PREFIX", BLK_SUGGESTIONS_PREFIX as i64),
    ("BLK_SUGGESTIONS_SUBWORD", BLK_SUGGESTIONS_SUBWORD as i64),
    ("BLK_SUGGESTIONS_SUBWORD_SMART", BLK_SUGGESTIONS_SUBWORD_SMART as i64),
    ("BLK_SUGGESTIONS_KEEP", BLK_SUGGESTIONS_KEEP as i64),
    ("BLK_SUGGESTIONS_ALL", BLK_SUGGESTIONS_ALL as i64),
    ("BLK_SUGGESTIONS_WORD", BLK_SUGGESTIONS_WORD as i64),
    ("BLK_SUGGESTIONS_LINE", BLK_SUGGESTIONS_LINE as i64),
    ("BLK_OFFER_PLACE", BLK_OFFER_PLACE as i64),
    ("BLK_OFFER_LABEL", BLK_OFFER_LABEL as i64),
    ("BLK_OFFER_RENAME", BLK_OFFER_RENAME as i64),
    ("BLK_OFFER_ASKED", BLK_OFFER_ASKED as i64),
    ("BLK_WAY_HIDDEN", BLK_WAY_HIDDEN as i64),
    ("BLK_WAY_INSERTION", BLK_WAY_INSERTION as i64),
    ("BLK_WAY_ROWS", BLK_WAY_ROWS as i64),
    ("BLK_WAY_DELETION", BLK_WAY_DELETION as i64),
    ("BLK_WAY_WORDS", BLK_WAY_WORDS as i64),
    ("BLK_WAY_LINES", BLK_WAY_LINES as i64),
    ("BLK_WAY_BESIDE", BLK_WAY_BESIDE as i64),
    ("BLK_WAY_MARK", BLK_WAY_MARK as i64),
    ("BLK_WAY_PLACE", BLK_WAY_PLACE as i64),
    ("BLK_WAY_LABEL", BLK_WAY_LABEL as i64),
    ("BLK_BOX_OLD", BLK_BOX_OLD as i64),
    ("BLK_BOX_OLD_LETTERS", BLK_BOX_OLD_LETTERS as i64),
    ("BLK_BOX_NEW", BLK_BOX_NEW as i64),
    ("BLK_BOX_NEW_LETTERS", BLK_BOX_NEW_LETTERS as i64),
    ("BLK_BOX_TEXT", BLK_BOX_TEXT as i64),
    ("BLK_BOX_TEXT_OLD", BLK_BOX_TEXT_OLD as i64),
    ("BLK_BOX_COVER", BLK_BOX_COVER as i64),
    ("BLK_BOX_ARROW", BLK_BOX_ARROW as i64),
    ("BLK_BOX_MARK", BLK_BOX_MARK as i64),
    ("BLK_BOX_PLACE", BLK_BOX_PLACE as i64),
    ("BLK_BOX_FAR", BLK_BOX_FAR as i64),
    ("BLK_BOX_TEXT_FROM_RIGHT", BLK_BOX_TEXT_FROM_RIGHT as i64),
    ("BLK_BOX_TEXT_OLD_FROM_RIGHT", BLK_BOX_TEXT_OLD_FROM_RIGHT as i64),
    ("BLK_BOX_ARROW_FROM_RIGHT", BLK_BOX_ARROW_FROM_RIGHT as i64),
    ("BLK_SHOW_KEEPS_ROWS", BLK_SHOW_KEEPS_ROWS as i64),
    ("BLK_SHOW_KEEPS_LETTERS", BLK_SHOW_KEEPS_LETTERS as i64),
    ("BLK_SHOW_NOT_BESIDE", BLK_SHOW_NOT_BESIDE as i64),
    ("BLK_SHOW_MARKS", BLK_SHOW_MARKS as i64),
    ("BLK_SHOW_NOT_FAR", BLK_SHOW_NOT_FAR as i64),
    ("BLK_SIDE_SEEN", BLK_SIDE_SEEN as i64),
    ("BLK_SIDE_ABOVE", BLK_SIDE_ABOVE as i64),
    ("BLK_SIDE_BELOW", BLK_SIDE_BELOW as i64),
    ("BLK_KEY_NONE", BLK_KEY_NONE as i64),
    ("BLK_KEY_JUMP", BLK_KEY_JUMP as i64),
    ("BLK_KEY_ACCEPT", BLK_KEY_ACCEPT as i64),
    ("BLK_END_IGNORED", BLK_END_IGNORED as i64),
    ("BLK_END_ACCEPTED", BLK_END_ACCEPTED as i64),
    ("BLK_END_REJECTED", BLK_END_REJECTED as i64),
    ("BLK_ECHO_TEXT", BLK_ECHO_TEXT as i64),
    ("BLK_ECHO_READ", BLK_ECHO_READ as i64),
    ("BLK_ECHO_WRITE", BLK_ECHO_WRITE as i64),
    ("BLK_ECHO_KINDS", BLK_ECHO_KINDS as i64),
    ("BLK_ECHOES_SEVERAL_LINES", BLK_ECHOES_SEVERAL_LINES as i64),
    ("BLK_DIFF_IGNORES_BLANKS", BLK_DIFF_IGNORES_BLANKS as i64),
    ("BLK_DIFF_WORD_PARTS", BLK_DIFF_WORD_PARTS as i64),
    ("BLK_DIFF_MOVES", BLK_DIFF_MOVES as i64),
    ("BLK_SMALLER_PRETTY", BLK_SMALLER_PRETTY as i64),
    ("BLK_PROBLEMS_BY_PLACE", BLK_PROBLEMS_BY_PLACE as i64),
    ("BLK_PROBLEMS_BY_SEVERITY", BLK_PROBLEMS_BY_SEVERITY as i64),
    ("BLK_ACTION_SOLVES", BLK_ACTION_SOLVES as i64),
    ("BLK_ACTION_PREFERRED", BLK_ACTION_PREFERRED as i64),
    ("BLK_ACTION_DISABLED", BLK_ACTION_DISABLED as i64),
    ("BLK_ACTION_OF_AI", BLK_ACTION_OF_AI as i64),
    ("BLK_ACTION_FLAGS", BLK_ACTION_FLAGS as i64),
    ("BLK_ACTIONS_OF_SOURCE", BLK_ACTIONS_OF_SOURCE as i64),
    ("BLK_ACTIONS_PREFERRED", BLK_ACTIONS_PREFERRED as i64),
    ("BLK_HEADINGS_REGIONS", BLK_HEADINGS_REGIONS as i64),
    ("BLK_HEADINGS_MARKS", BLK_HEADINGS_MARKS as i64),
    ("BLK_SCAN_ADDRESSES", BLK_SCAN_ADDRESSES as i64),
    ("BLK_SCAN_TINTS", BLK_SCAN_TINTS as i64),
    ("BLK_SCAN_LOOKALIKES", BLK_SCAN_LOOKALIKES as i64),
    ("BLK_LOOKALIKE_FOREIGN", BLK_LOOKALIKE_FOREIGN as i64),
    ("BLK_LOOKALIKE_INVISIBLE", BLK_LOOKALIKE_INVISIBLE as i64),
    ("BLK_LOOKALIKE_AMBIGUOUS", BLK_LOOKALIKE_AMBIGUOUS as i64),
    ("BLK_LOOKALIKE_ALLOWED_MAX", BLK_LOOKALIKE_ALLOWED_MAX as i64),
    ("BLK_TINT_RGB", BLK_TINT_RGB as i64),
    ("BLK_TINT_HSL", BLK_TINT_HSL as i64),
    ("BLK_TINT_HEX", BLK_TINT_HEX as i64),
    ("BLK_TINT_TEXT_MAX", BLK_TINT_TEXT_MAX as i64),
    ("BLK_GROW_LINES", BLK_GROW_LINES as i64),
    ("BLK_GROW_SUBWORDS", BLK_GROW_SUBWORDS as i64),
    ("BLK_STICKY_MAX", BLK_STICKY_MAX as i64),
    ("BLK_PATTERN_IGNORES_CASE", BLK_PATTERN_IGNORES_CASE as i64),
    ("BLK_PATTERN_UNICODE", BLK_PATTERN_UNICODE as i64),
    ("BLK_PATTERN_LINES", BLK_PATTERN_LINES as i64),
    ("BLK_PATTERN_DOT_ALL", BLK_PATTERN_DOT_ALL as i64),
    ("BLK_PATTERN_WHOLE_LETTERS", BLK_PATTERN_WHOLE_LETTERS as i64),
    ("BLK_PATTERN_WORDS", BLK_PATTERN_WORDS as i64),
    ("BLK_PATTERN_LOOK_LIMITS", BLK_PATTERN_LOOK_LIMITS as i64),
    ("BLK_PATTERN_GROUPS_MAX", BLK_PATTERN_GROUPS_MAX as i64),
];
