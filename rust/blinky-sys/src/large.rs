// Written by `tools/rust` from `include/blinky_large.h`. Do not edit it.
use crate::prelude::*;

#[repr(C)]
pub struct blk_large {
    _inside: [u8; 0],
    _alone: Alone,
}
/// What has to be read is not there yet. The app calls again when it is, and keeps what it has read
/// until that function ends: some of them look at two or three pages.
pub const BLK_LARGE_WAITS: blk_result = -100;
/// The file is not the one that it was: it is shorter, or a page has other bytes. The app looks at
/// the file again and says how it is.
pub const BLK_LARGE_CHANGED: blk_result = -101;
/// Something that is not UTF-8 is in that page of 64 KiB, or of more in a file of more than 16 GiB.
/// It can be read and not edited, because in the document it is U+FFFD, and saving would write that.
pub const BLK_LARGE_NOT_UTF8: blk_result = -102;
/// Nobody has counted the lines up to there.
pub const BLK_LARGE_NOT_COUNTED: blk_result = -103;
/// Copies `bytes` of the file from `byte` on, and says how many there were. With less than what was
/// asked the file is taken as shorter, so it does not stop in the middle. Any negative result goes
/// out as it is, BLK_LARGE_WAITS too. Bytes of the file count from its start, with its mark.
pub type blk_large_read = Option<unsafe extern "C" fn(context: *mut c_void, byte: u64, buffer: *mut u8, bytes: u64, read_bytes: *mut u64) -> blk_result>;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_large_options {
    /// sizeof(blk_large_options)
    pub size: u32,
    /// Of text around the screen, 256 KiB at least. Zero is 1 MiB, and more with files of more than
    /// 64 GiB: up to 4 MiB with 256 GiB. A smaller one takes more memory for the pages of such a
    /// file.
    pub window_bytes: u32,
    pub allocator: blk_allocator,
    pub read: blk_large_read,
    pub read_context: *mut c_void,
    pub file_bytes: u64,
    /// How long the file may be later, with what is written in it. Zero is 1 GiB more than now. It
    /// takes 24 bytes for each 64 KiB, and for each page once there are 262,144: 6 MiB for 16 GiB,
    /// and 24 MiB for 1 TiB.
    pub file_bytes_max: u64,
    /// How much text of what was edited may be away from the window. An edit takes all of its page,
    /// until the file is saved. As much as the window at least: 1 MiB if `window_bytes` is zero, and
    /// more in a file whose window is larger. Zero is 16 MiB, which are 256 pages of 64 KiB, and 64
    /// pages at least in a file whose pages are longer.
    pub edited_bytes_max: u64,
    /// The text that undo may put back, and the one that redo may. 64 KiB at least. Zero is 8 MiB.
    /// Each edit takes 24 bytes too, and there is room for one of them for each 64 bytes of this.
    pub undo_bytes_max: u64,
    /// Of the document, as in `blk_document_options`.
    pub anchors_max: u32,
    /// Zero.
    pub reserved: u32,
}
sized!(blk_large_options);
extern "C" {
    /// **Allocates**, twice: this object and its document. It reads nothing, and the document is empty
    /// until `blk_large_show`.
    pub fn blk_large_create(options: *const blk_large_options, large: *mut *mut blk_large) -> blk_result;
}
extern "C" {
    /// BLK_BUSY, and nothing happens, while something that was made for its document is alive. If the
    /// document was edited and `blk_large_edited` was not called, that is written down as with any other
    /// function of these. It does not read.
    pub fn blk_large_destroy(large: *mut blk_large) -> blk_result;
}
extern "C" {
    /// It lives as long as `large`, and the app does not destroy it.
    pub fn blk_large_document(large: *mut blk_large) -> *mut blk_document;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_large_info {
    /// sizeof(blk_large_info)
    pub size: u32,
    /// BLK_NEWLINE_...: what most lines of its start have.
    pub newline: u32,
    /// Of the whole file, as it would be saved now.
    pub bytes: u64,
    /// The lines of what was counted, and of how many bytes. All of it when both `bytes` are equal,
    /// and then the file has `lines`. Until then an app may guess the rest with these two.
    pub lines: u64,
    pub counted_bytes: u64,
    /// Which bytes the document has. If they are not the ends of the file, its first line and its
    /// last one may be cut. Both are far from the screen, unless a line is as long as the window.
    pub window_start: u64,
    pub window_end: u64,
    /// All the memory that it asked for, with its document.
    pub reserved_bytes: u64,
    /// It goes up with each change of the file, with undo too.
    pub edits: u64,
    /// Of `edited_bytes_max`.
    pub edited_bytes_left: u64,
    /// The file starts with a byte order mark.
    pub has_mark: u8,
    /// The document has something that is not UTF-8, which is U+FFFD there.
    pub has_invalid: u8,
    pub can_undo: u8,
    pub can_redo: u8,
    /// A part that the document has ends its lines in more than one way. An edit in that part leaves
    /// all of its lines with one, and so the file changes in lines that nobody touched.
    pub newline_mixed: u8,
    pub reserved: [u8; 3],
}
sized!(blk_large_info);
extern "C" {
    pub fn blk_large_info_get(large: *const blk_large, info: *mut blk_large_info) -> blk_result;
}
extern "C" {
    /// **Reads**. The window goes to a byte, if it is not there, and `*place` is where it is in the
    /// document. The cursors that were in the text that leaves are left at an end of the document, so
    /// an app that wants them back keeps `blk_large_place` of them. A byte inside of a letter is the
    /// letter. BLK_INVALID after the end.
    pub fn blk_large_show(large: *mut blk_large, byte: u64, place: *mut u64) -> blk_result;
}
extern "C" {
    /// The same for the start of a line, from zero. BLK_LARGE_NOT_COUNTED if there is some page before
    /// it that nobody has counted, and BLK_INVALID if there is no such line.
    pub fn blk_large_show_line(large: *mut blk_large, line: u64, place: *mut u64) -> blk_result;
}
extern "C" {
    /// **Reads**. The app says which part of the document is on the screen, before each frame. If there
    /// is too little text around it, some enters at that side and as much leaves at the other one. What
    /// is on the screen does not change, but its places do, and `*start` and `*end` are the new ones.
    /// The view follows them by itself, unless `*start` was the start of the document: then the app
    /// scrolls to the new one. BLK_NOTHING_TO_DO if the window is good as it is. After BLK_OK there may
    /// be more to do, which can wait for the next frame.
    pub fn blk_large_slide(large: *mut blk_large, start: *mut u64, end: *mut u64) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_large_place_info {
    /// sizeof(blk_large_place_info)
    pub size: u32,
    /// Whether all the lines before it were counted.
    pub is_line_known: u32,
    pub byte: u64,
    /// Of the file, from zero. If it is not known, only from the start of the document.
    pub line: u64,
}
sized!(blk_large_place_info);
extern "C" {
    /// Where a place of the document is in the file. It only **reads** in a page with lines that end in
    /// more than one way, or with something that is not UTF-8.
    pub fn blk_large_place(large: *mut blk_large, place: u64, info: *mut blk_large_place_info) -> blk_result;
}
/// It is undone together with the one before it, as BLK_COMMAND_CONTINUES.
pub const BLK_LARGE_CONTINUES: u32 = 1;
extern "C" {
    /// The app calls it after each command that may have changed the document. BLK_NOTHING_TO_DO if it
    /// did not. What is typed letter by letter is one step of undo for each word.
    ///
    /// Two answers say that it cannot be, and then the document is again as it was before the command:
    /// BLK_LARGE_NOT_UTF8, and BLK_LIMIT_REACHED if there is no room for more edited text, or if what
    /// was edited, from its first page to its last one, would be more than twice the window. Any other
    /// one is from putting it back, as BLK_SNAPSHOT_HOLDS_MEMORY. After a paste in all of a long window
    /// there may be no memory for both texts: then the document is empty for a moment, and it **reads**
    /// again the pages that it had. The next call of any function does only that, and once the document
    /// is as it was it answers one of those two.
    ///
    /// BLK_SNAPSHOT_HOLDS_MEMORY, here or from the document itself, is about snapshots of the app. It
    /// lets them go and calls this function, also if nothing was edited, and then it edits again.
    ///
    /// In a window that is nearly full, what is far from the edit may leave the document to make room.
    /// If that is before the edit, the places after it are others, and the cursors follow them, as
    /// after `blk_large_slide`.
    ///
    /// The lines of a page that is edited are all saved with the same ending: the one that they had, or
    /// the one of the file if there were several. If undo has no room for the command, it forgets it
    /// all, and `can_undo` says it.
    pub fn blk_large_edited(large: *mut blk_large, flags: u32) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_large_undone {
    /// sizeof(blk_large_undone)
    pub size: u32,
    /// The step is not over: the app calls again, now or after a frame.
    pub is_more: u32,
    /// What came back, in the document.
    pub start: u64,
    /// The app puts its cursor here, and selects nothing: what is typed next would take the place of
    /// what came back.
    pub end: u64,
}
sized!(blk_large_undone);
extern "C" {
    /// **Reads**. Undo, or redo, of the whole file: the window goes to where it was. An app calls it in
    /// the place of the ones of its editor and of the document. BLK_NOTHING_TO_DO if there is nothing.
    /// After BLK_LARGE_WAITS, or BLK_LIMIT_REACHED if there is no room for more edited text, a step may
    /// be half done, and the next call goes on with it.
    pub fn blk_large_undo(large: *mut blk_large, is_redo: u32, undone: *mut blk_large_undone) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_large_erased {
    /// sizeof(blk_large_erased)
    pub size: u32,
    /// There is a step of undo.
    pub has_changed: u32,
    /// Bytes of the file: the app says them, and here is what is left.
    pub start: u64,
    pub end: u64,
    pub reserved: u64,
}
sized!(blk_large_erased);
extern "C" {
    /// **Reads**. Deletes from a byte to another one, for a selection that is longer than the window.
    /// The app writes both and zeros in the rest, and gives the same struct again until it is
    /// BLK_NOTHING_TO_DO: then both are where the text was, and `blk_large_show` goes there. All of it
    /// is one step of undo. To write something in its place, it edits after that with
    /// BLK_LARGE_CONTINUES.
    ///
    /// Pages that go away whole are not read, so 10 GB take some milliseconds, and nothing of them stays
    /// in memory. Undo brings them back until the file is saved. BLK_LARGE_NOT_UTF8, before anything is
    /// done, if one of the ends is in the middle of such a page. After BLK_LIMIT_REACHED, what was done
    /// stays and may be undone, and after saving the app may go on with the same struct. If undo was
    /// what had no room, the rest is another step.
    pub fn blk_large_erase(large: *mut blk_large, erased: *mut blk_large_erased) -> blk_result;
}
extern "C" {
    /// **Reads**. Copies the bytes of the file from any one on, as they would be saved now: to save it,
    /// or to copy a part of it that is not in the document. `*copied` is zero only at the end. It may be
    /// less than `bytes` before that, and the app goes on from there. The mark, if `has_mark` says that
    /// there is one, is not copied. Each call reads whole pages, so a buffer of 1 MiB or more is good.
    pub fn blk_large_copy(large: *mut blk_large, byte: u64, buffer: *mut u8, bytes: u64, copied: *mut u64) -> blk_result;
}
extern "C" {
    /// The app wrote all that `blk_large_copy` gives to **another** file, after the mark if there is
    /// one, and from now on its function reads that one. `edits` is the one of `blk_large_info` before
    /// the first copy. The app looks at it again **before** the function reads the new file: if it is
    /// another number, somebody edited meanwhile, what was written has parts of two moments, and the app
    /// writes it again, without letting anybody edit.
    ///
    /// Here that is BLK_LARGE_CHANGED and nothing happens, so the function has to read the old file
    /// until all is written again. If it reads the new one, what is seen and what is saved next is
    /// wrong, and BLK_LARGE_IS_REPLACED does not help: it is for a file that somebody else wrote.
    ///
    /// Nothing is edited any more, so all of its room is free. Undo goes on, but for whole pages that
    /// were deleted: their text was only in the old file.
    pub fn blk_large_saved(large: *mut blk_large, edits: u64) -> blk_result;
}
/// The bytes that were there may be others.
pub const BLK_LARGE_IS_REPLACED: u32 = 1;
extern "C" {
    /// **Reads**. How the file is now, when the app sees that it changed or after BLK_LARGE_CHANGED.
    ///
    /// - It has more bytes, as a log: they are at the end. What is on the screen stays where it was.
    /// - It has less, or with BLK_LARGE_IS_REPLACED: all is forgotten but the pages that were edited,
    ///   which go where they were. The lines are counted again, undo is empty and so is the document:
    ///   the app calls `blk_large_show`.
    ///
    /// What other threads are counting is of no use after this and after saving, so when there is
    /// nothing more to ask, the app asks once more from zero. BLK_LIMIT_REACHED if it is longer than
    /// `file_bytes_max`, and BLK_NOTHING_TO_DO if it has as many bytes as before and was not replaced.
    pub fn blk_large_file_set(large: *mut blk_large, file_bytes: u64, flags: u32) -> blk_result;
}
/// What an editor finds is only in the window. This one goes over the whole file, some pages in each
/// call, and it does not move the window: it has a small document of its own.
#[repr(C)]
pub struct blk_large_find {
    _inside: [u8; 0],
    _alone: Alone,
}
extern "C" {
    /// **Allocates**, twice: 8 MiB, and more with pages of more than 64 KiB: 51 MiB in a file of 1 TiB.
    pub fn blk_large_find_create(large: *mut blk_large, find: *mut *mut blk_large_find) -> blk_result;
}
extern "C" {
    /// The large file is BLK_BUSY for its own `destroy` until then.
    pub fn blk_large_find_destroy(find: *mut blk_large_find) -> blk_result;
}
pub const BLK_LARGE_FIND_IGNORES_CASE: u32 = 1;
/// The last one that starts before `from`.
pub const BLK_LARGE_FIND_BACK: u32 = 2;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_large_find_options {
    /// sizeof(blk_large_find_options)
    pub size: u32,
    pub flags: u32,
    /// A literal text with `\n` in each line break, of 4 KiB at most.
    pub pattern: *const u8,
    pub pattern_bytes: u64,
    /// Only whole words, as in `blk_search_options`. NULL for any.
    pub separators: *const u8,
    pub separators_bytes: u64,
    /// A byte of the file. `blk_large_replace` does not look at it.
    pub from: u64,
    /// How many of them one call looks at. Zero is 16.
    pub pages: u32,
    pub reserved: u32,
}
sized!(blk_large_find_options);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_large_found {
    /// sizeof(blk_large_found)
    pub size: u32,
    /// Of the match, in a document. Zero if there is none in those pages.
    pub text_bytes: u32,
    /// Bytes of the file. `blk_large_show` goes there.
    pub start: u64,
    pub end: u64,
    /// The `from` of the next question, for this match or without it.
    pub next: u64,
    pub reserved: u64,
}
sized!(blk_large_found);
extern "C" {
    /// **Reads**. The first match from `from` on, or the last one that starts before it.
    /// BLK_NOTHING_TO_DO if there is none up to the end of the file, or to its start: who wants to go
    /// around asks again from the other end. After BLK_LARGE_WAITS `found` says up to where it got.
    /// BLK_LIMIT_REACHED if what it looks for, or the letters that separate words, are too long.
    pub fn blk_large_find_next(find: *mut blk_large_find, options: *const blk_large_find_options, found: *mut blk_large_found) -> blk_result;
}
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_large_replaced {
    /// sizeof(blk_large_replaced)
    pub size: u32,
    /// There is a step of undo.
    pub has_changed: u32,
    /// Up to which byte it is done.
    pub next: u64,
    pub count: u64,
    /// The ones in a page that has something that is not UTF-8.
    pub skipped: u64,
    pub reserved: u64,
}
sized!(blk_large_replaced);
extern "C" {
    /// **Reads**. Replaces all the matches, some pages in each call: the app starts with zeros and gives
    /// the same struct again until it is BLK_NOTHING_TO_DO. All of it is one step of undo. The window
    /// goes to what is replaced, so an app keeps the byte of its screen and shows it at the end.
    ///
    /// It may stop before: BLK_LIMIT_REACHED if there is no room for more edited text, or for its undo.
    /// What is done stays, `replaced` says how much, and after saving the app may go on with the same
    /// struct. If undo was what had no room, what comes then is another step of it. When `next` and
    /// `count` are the same after that, one match with its new text is more than half of
    /// `undo_bytes_max`, and no step can have it. If the file is edited in the middle, `next` is of no
    /// use. It always goes forward: BLK_INVALID with BLK_LARGE_FIND_BACK.
    pub fn blk_large_replace(find: *mut blk_large_find, options: *const blk_large_find_options, text: *const u8, text_bytes: u64, replaced: *mut blk_large_replaced) -> blk_result;
}
/// Nobody knows how many lines a file has until all of it is read. With 10 GB that is as long as the
/// disk takes, and some four seconds of work. An app asks for pages, reads them and counts them in
/// as many threads as it wants, and gives back what they answer.
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_large_page {
    /// sizeof(blk_large_page)
    pub size: u32,
    /// These three are only for `blk_large_count`.
    pub flags: u32,
    pub number: u32,
    pub age: u32,
    pub from: u64,
    pub to: u64,
    /// What to read: bytes of the file.
    pub read_from: u64,
    pub read_to: u64,
    /// For the `after` of the next question.
    pub next: u64,
}
sized!(blk_large_page);
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct blk_large_counts {
    /// sizeof(blk_large_counts)
    pub size: u32,
    pub lines: u32,
    /// These are only for `blk_large_counted`.
    pub sum: u32,
    pub flags: u32,
    pub number: u32,
    pub age: u32,
    pub from: u64,
    pub to: u64,
}
sized!(blk_large_counts);
extern "C" {
    /// The first page from `after` on that nobody has counted: zero, and then `next` of the last one.
    /// BLK_NOTHING_TO_DO if there is none. No page has more than 3 MiB.
    pub fn blk_large_ask(large: *const blk_large, after: u64, page: *mut blk_large_page) -> blk_result;
}
extern "C" {
    /// **From any thread**. `bytes` are the ones from `read_from` to `read_to`.
    pub fn blk_large_count(page: *const blk_large_page, bytes: *const u8, counts: *mut blk_large_counts) -> blk_result;
}
extern "C" {
    /// BLK_NOTHING_TO_DO if it is of no use any more, as that page was counted or edited since then.
    pub fn blk_large_counted(large: *mut blk_large, counts: *const blk_large_counts) -> blk_result;
}
extern "C" {
    /// **Reads**. The three together for the next `pages`, for an app with one thread: 64 KiB take 25 us
    /// when they are in memory. BLK_NOTHING_TO_DO when all of them are counted.
    pub fn blk_large_count_run(large: *mut blk_large, pages: u32) -> blk_result;
}

/// The size of each struct and the place of each field, for the tests.
#[doc(hidden)]
pub const LAYOUT: &[Layout] = &[
    ("blk_large_options", size_of::<blk_large_options>(), &[
        ("size", offset_of!(blk_large_options, size)),
        ("window_bytes", offset_of!(blk_large_options, window_bytes)),
        ("allocator", offset_of!(blk_large_options, allocator)),
        ("read", offset_of!(blk_large_options, read)),
        ("read_context", offset_of!(blk_large_options, read_context)),
        ("file_bytes", offset_of!(blk_large_options, file_bytes)),
        ("file_bytes_max", offset_of!(blk_large_options, file_bytes_max)),
        ("edited_bytes_max", offset_of!(blk_large_options, edited_bytes_max)),
        ("undo_bytes_max", offset_of!(blk_large_options, undo_bytes_max)),
        ("anchors_max", offset_of!(blk_large_options, anchors_max)),
        ("reserved", offset_of!(blk_large_options, reserved)),
    ]),
    ("blk_large_info", size_of::<blk_large_info>(), &[
        ("size", offset_of!(blk_large_info, size)),
        ("newline", offset_of!(blk_large_info, newline)),
        ("bytes", offset_of!(blk_large_info, bytes)),
        ("lines", offset_of!(blk_large_info, lines)),
        ("counted_bytes", offset_of!(blk_large_info, counted_bytes)),
        ("window_start", offset_of!(blk_large_info, window_start)),
        ("window_end", offset_of!(blk_large_info, window_end)),
        ("reserved_bytes", offset_of!(blk_large_info, reserved_bytes)),
        ("edits", offset_of!(blk_large_info, edits)),
        ("edited_bytes_left", offset_of!(blk_large_info, edited_bytes_left)),
        ("has_mark", offset_of!(blk_large_info, has_mark)),
        ("has_invalid", offset_of!(blk_large_info, has_invalid)),
        ("can_undo", offset_of!(blk_large_info, can_undo)),
        ("can_redo", offset_of!(blk_large_info, can_redo)),
        ("newline_mixed", offset_of!(blk_large_info, newline_mixed)),
        ("reserved", offset_of!(blk_large_info, reserved)),
    ]),
    ("blk_large_place_info", size_of::<blk_large_place_info>(), &[
        ("size", offset_of!(blk_large_place_info, size)),
        ("is_line_known", offset_of!(blk_large_place_info, is_line_known)),
        ("byte", offset_of!(blk_large_place_info, byte)),
        ("line", offset_of!(blk_large_place_info, line)),
    ]),
    ("blk_large_undone", size_of::<blk_large_undone>(), &[
        ("size", offset_of!(blk_large_undone, size)),
        ("is_more", offset_of!(blk_large_undone, is_more)),
        ("start", offset_of!(blk_large_undone, start)),
        ("end", offset_of!(blk_large_undone, end)),
    ]),
    ("blk_large_erased", size_of::<blk_large_erased>(), &[
        ("size", offset_of!(blk_large_erased, size)),
        ("has_changed", offset_of!(blk_large_erased, has_changed)),
        ("start", offset_of!(blk_large_erased, start)),
        ("end", offset_of!(blk_large_erased, end)),
        ("reserved", offset_of!(blk_large_erased, reserved)),
    ]),
    ("blk_large_find_options", size_of::<blk_large_find_options>(), &[
        ("size", offset_of!(blk_large_find_options, size)),
        ("flags", offset_of!(blk_large_find_options, flags)),
        ("pattern", offset_of!(blk_large_find_options, pattern)),
        ("pattern_bytes", offset_of!(blk_large_find_options, pattern_bytes)),
        ("separators", offset_of!(blk_large_find_options, separators)),
        ("separators_bytes", offset_of!(blk_large_find_options, separators_bytes)),
        ("from", offset_of!(blk_large_find_options, from)),
        ("pages", offset_of!(blk_large_find_options, pages)),
        ("reserved", offset_of!(blk_large_find_options, reserved)),
    ]),
    ("blk_large_found", size_of::<blk_large_found>(), &[
        ("size", offset_of!(blk_large_found, size)),
        ("text_bytes", offset_of!(blk_large_found, text_bytes)),
        ("start", offset_of!(blk_large_found, start)),
        ("end", offset_of!(blk_large_found, end)),
        ("next", offset_of!(blk_large_found, next)),
        ("reserved", offset_of!(blk_large_found, reserved)),
    ]),
    ("blk_large_replaced", size_of::<blk_large_replaced>(), &[
        ("size", offset_of!(blk_large_replaced, size)),
        ("has_changed", offset_of!(blk_large_replaced, has_changed)),
        ("next", offset_of!(blk_large_replaced, next)),
        ("count", offset_of!(blk_large_replaced, count)),
        ("skipped", offset_of!(blk_large_replaced, skipped)),
        ("reserved", offset_of!(blk_large_replaced, reserved)),
    ]),
    ("blk_large_page", size_of::<blk_large_page>(), &[
        ("size", offset_of!(blk_large_page, size)),
        ("flags", offset_of!(blk_large_page, flags)),
        ("number", offset_of!(blk_large_page, number)),
        ("age", offset_of!(blk_large_page, age)),
        ("from", offset_of!(blk_large_page, from)),
        ("to", offset_of!(blk_large_page, to)),
        ("read_from", offset_of!(blk_large_page, read_from)),
        ("read_to", offset_of!(blk_large_page, read_to)),
        ("next", offset_of!(blk_large_page, next)),
    ]),
    ("blk_large_counts", size_of::<blk_large_counts>(), &[
        ("size", offset_of!(blk_large_counts, size)),
        ("lines", offset_of!(blk_large_counts, lines)),
        ("sum", offset_of!(blk_large_counts, sum)),
        ("flags", offset_of!(blk_large_counts, flags)),
        ("number", offset_of!(blk_large_counts, number)),
        ("age", offset_of!(blk_large_counts, age)),
        ("from", offset_of!(blk_large_counts, from)),
        ("to", offset_of!(blk_large_counts, to)),
    ]),
];

/// Each number of the header, for the tests.
#[doc(hidden)]
pub const NUMBERS: &[(&str, i64)] = &[
    ("BLK_LARGE_WAITS", BLK_LARGE_WAITS as i64),
    ("BLK_LARGE_CHANGED", BLK_LARGE_CHANGED as i64),
    ("BLK_LARGE_NOT_UTF8", BLK_LARGE_NOT_UTF8 as i64),
    ("BLK_LARGE_NOT_COUNTED", BLK_LARGE_NOT_COUNTED as i64),
    ("BLK_LARGE_CONTINUES", BLK_LARGE_CONTINUES as i64),
    ("BLK_LARGE_IS_REPLACED", BLK_LARGE_IS_REPLACED as i64),
    ("BLK_LARGE_FIND_IGNORES_CASE", BLK_LARGE_FIND_IGNORES_CASE as i64),
    ("BLK_LARGE_FIND_BACK", BLK_LARGE_FIND_BACK as i64),
];
