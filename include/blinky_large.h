// Files larger than memory. It is a library of its own, and an app that does not link it pays
// nothing. Everything here may still change: it needs `BLK_UNSTABLE`.
//
// The document of the core has a window of the file, of 1 MiB more or less, around what is on the
// screen. The app makes its editor, its view and its colours for that document, as for any other,
// and nothing in them knows that there is more. After each command and before each frame it says
// what the screen has, and the window moves with it.
//
// - A byte is a place of the whole file as it would be saved now, from zero and with 64 bits. A
//   byte order mark at the start is not counted. A place of the document is a byte of the window.
// - The app reads the file, with a function that it gives. It is called from inside of the ones
//   that say **Reads**, and from no other one. It may answer that it has nothing yet: then nothing
//   changed, unless it says something else, and the app calls the same function again later.
// - All the memory is asked for when it is created. With the usual limits, a file of 10 GB asks the
//   allocator for 43 MiB, and for 81 with an editor and a view: an app with a fixed pool needs
//   them. With 1 TiB they are 143 and 182. Much less is touched, and a system that gives its memory
//   when it is touched gives only that: `docs/budgets/large.md` says how much.
// - One thread at a time uses it, and it is the one of its document. Only `blk_large_count` can be
//   called from any thread.
//
// What needs all the text at once is only of the window: folds, brackets, exact colours, cursors
// far from each other. `docs/guide/large.md` says what an app does in their place.
#ifndef BLINKY_LARGE_H
#define BLINKY_LARGE_H

#include "blinky.h"

#ifdef BLK_UNSTABLE

#ifdef __cplusplus
extern "C" {
#endif

typedef struct blk_large blk_large;

// Results, besides the ones of `blinky.h` ---------------------------------------------------------

// What has to be read is not there yet. The app calls again when it is, and keeps what it has read
// until that function ends: some of them look at two or three pages.
#define BLK_LARGE_WAITS (-100)
// The file is not the one that it was: it is shorter, or a page has other bytes. The app looks at
// the file again and says how it is.
#define BLK_LARGE_CHANGED (-101)
// Something that is not UTF-8 is in that page of 64 KiB, or of more in a file of more than 16 GiB.
// It can be read and not edited, because in the document it is U+FFFD, and saving would write that.
#define BLK_LARGE_NOT_UTF8 (-102)
// Nobody has counted the lines up to there.
#define BLK_LARGE_NOT_COUNTED (-103)

// Copies `bytes` of the file from `byte` on, and says how many there were. With less than what was
// asked the file is taken as shorter, so it does not stop in the middle. Any negative result goes
// out as it is, BLK_LARGE_WAITS too. Bytes of the file count from its start, with its mark.
typedef blk_result (*blk_large_read)(
    void *context, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *read_bytes);

typedef struct blk_large_options {
    uint32_t size; // sizeof(blk_large_options)
    // Of text around the screen, 256 KiB at least. Zero is 1 MiB, and more with files of more than
    // 64 GiB: up to 4 MiB with 256 GiB. A smaller one takes more memory for the pages of such a
    // file.
    uint32_t window_bytes;
    blk_allocator allocator;
    blk_large_read read;
    void *read_context;
    uint64_t file_bytes;
    // How long the file may be later, with what is written in it. Zero is 1 GiB more than now. It
    // takes 24 bytes for each 64 KiB, and for each page once there are 262,144: 6 MiB for 16 GiB,
    // and 24 MiB for 1 TiB.
    uint64_t file_bytes_max;
    // How much text of what was edited may be away from the window. An edit takes all of its page,
    // until the file is saved. As much as the window at least: 1 MiB if `window_bytes` is zero, and
    // more in a file whose window is larger. Zero is 16 MiB, which are 256 pages of 64 KiB, and 64
    // pages at least in a file whose pages are longer.
    uint64_t edited_bytes_max;
    // The text that undo may put back, and the one that redo may. 64 KiB at least. Zero is 8 MiB.
    // Each edit takes 24 bytes too, and there is room for one of them for each 64 bytes of this.
    uint64_t undo_bytes_max;
    uint32_t anchors_max; // Of the document, as in `blk_document_options`.
    uint32_t reserved;    // Zero.
} blk_large_options;

// **Allocates**, twice: this object and its document. It reads nothing, and the document is empty
// until `blk_large_show`.
blk_result blk_large_create(const blk_large_options *options, blk_large **large);

// BLK_BUSY, and nothing happens, while something that was made for its document is alive. If the
// document was edited and `blk_large_edited` was not called, that is written down as with any other
// function of these. It does not read.
blk_result blk_large_destroy(blk_large *large);

// It lives as long as `large`, and the app does not destroy it.
blk_document *blk_large_document(blk_large *large);

typedef struct blk_large_info {
    uint32_t size;    // sizeof(blk_large_info)
    uint32_t newline; // BLK_NEWLINE_...: what most lines of its start have.
    uint64_t bytes;   // Of the whole file, as it would be saved now.
    // The lines of what was counted, and of how many bytes. All of it when both `bytes` are equal,
    // and then the file has `lines`. Until then an app may guess the rest with these two.
    uint64_t lines;
    uint64_t counted_bytes;
    // Which bytes the document has. If they are not the ends of the file, its first line and its
    // last one may be cut. Both are far from the screen, unless a line is as long as the window.
    uint64_t window_start;
    uint64_t window_end;
    uint64_t reserved_bytes;    // All the memory that it asked for, with its document.
    uint64_t edits;             // It goes up with each change of the file, with undo too.
    uint64_t edited_bytes_left; // Of `edited_bytes_max`.
    uint8_t has_mark;           // The file starts with a byte order mark.
    uint8_t has_invalid; // The document has something that is not UTF-8, which is U+FFFD there.
    uint8_t can_undo;
    uint8_t can_redo;
    // A part that the document has ends its lines in more than one way. An edit in that part leaves
    // all of its lines with one, and so the file changes in lines that nobody touched.
    uint8_t newline_mixed;
    uint8_t reserved[3];
} blk_large_info;

blk_result blk_large_info_get(const blk_large *large, blk_large_info *info);

// Moving ------------------------------------------------------------------------------------------

// **Reads**. The window goes to a byte, if it is not there, and `*place` is where it is in the
// document. The cursors that were in the text that leaves are left at an end of the document, so
// an app that wants them back keeps `blk_large_place` of them. A byte inside of a letter is the
// letter. BLK_INVALID after the end.
blk_result blk_large_show(blk_large *large, uint64_t byte, uint64_t *place);

// The same for the start of a line, from zero. BLK_LARGE_NOT_COUNTED if there is some page before
// it that nobody has counted, and BLK_INVALID if there is no such line.
blk_result blk_large_show_line(blk_large *large, uint64_t line, uint64_t *place);

// **Reads**. The app says which part of the document is on the screen, before each frame. If there
// is too little text around it, some enters at that side and as much leaves at the other one. What
// is on the screen does not change, but its places do, and `*start` and `*end` are the new ones.
// The view follows them by itself, unless `*start` was the start of the document: then the app
// scrolls to the new one. BLK_NOTHING_TO_DO if the window is good as it is. After BLK_OK there may
// be more to do, which can wait for the next frame.
blk_result blk_large_slide(blk_large *large, uint64_t *start, uint64_t *end);

typedef struct blk_large_place_info {
    uint32_t size;          // sizeof(blk_large_place_info)
    uint32_t is_line_known; // Whether all the lines before it were counted.
    uint64_t byte;
    // Of the file, from zero. If it is not known, only from the start of the document.
    uint64_t line;
} blk_large_place_info;

// Where a place of the document is in the file. It only **reads** in a page with lines that end in
// more than one way, or with something that is not UTF-8.
blk_result blk_large_place(blk_large *large, uint64_t place, blk_large_place_info *info);

// Edits -------------------------------------------------------------------------------------------

// The app edits the document with its editor, as any other one, and then it says so.

// It is undone together with the one before it, as BLK_COMMAND_CONTINUES.
#define BLK_LARGE_CONTINUES 1U

// The app calls it after each command that may have changed the document. BLK_NOTHING_TO_DO if it
// did not. What is typed letter by letter is one step of undo for each word.
//
// Two answers say that it cannot be, and then the document is again as it was before the command:
// BLK_LARGE_NOT_UTF8, and BLK_LIMIT_REACHED if there is no room for more edited text, or if what
// was edited, from its first page to its last one, would be more than twice the window. Any other
// one is from putting it back, as BLK_SNAPSHOT_HOLDS_MEMORY. After a paste in all of a long window
// there may be no memory for both texts: then the document is empty for a moment, and it **reads**
// again the pages that it had. The next call of any function does only that, and once the document
// is as it was it answers one of those two.
//
// BLK_SNAPSHOT_HOLDS_MEMORY, here or from the document itself, is about snapshots of the app. It
// lets them go and calls this function, also if nothing was edited, and then it edits again.
//
// In a window that is nearly full, what is far from the edit may leave the document to make room.
// If that is before the edit, the places after it are others, and the cursors follow them, as
// after `blk_large_slide`.
//
// The lines of a page that is edited are all saved with the same ending: the one that they had, or
// the one of the file if there were several. If undo has no room for the command, it forgets it
// all, and `can_undo` says it.
blk_result blk_large_edited(blk_large *large, uint32_t flags);

typedef struct blk_large_undone {
    uint32_t size;    // sizeof(blk_large_undone)
    uint32_t is_more; // The step is not over: the app calls again, now or after a frame.
    uint64_t start;   // What came back, in the document.
    // The app puts its cursor here, and selects nothing: what is typed next would take the place of
    // what came back.
    uint64_t end;
} blk_large_undone;

// **Reads**. Undo, or redo, of the whole file: the window goes to where it was. An app calls it in
// the place of the ones of its editor and of the document. BLK_NOTHING_TO_DO if there is nothing.
// After BLK_LARGE_WAITS, or BLK_LIMIT_REACHED if there is no room for more edited text, a step may
// be half done, and the next call goes on with it.
blk_result blk_large_undo(blk_large *large, uint32_t is_redo, blk_large_undone *undone);

typedef struct blk_large_erased {
    uint32_t size;        // sizeof(blk_large_erased)
    uint32_t has_changed; // There is a step of undo.
    uint64_t start;       // Bytes of the file: the app says them, and here is what is left.
    uint64_t end;
    uint64_t reserved;
} blk_large_erased;

// **Reads**. Deletes from a byte to another one, for a selection that is longer than the window.
// The app writes both and zeros in the rest, and gives the same struct again until it is
// BLK_NOTHING_TO_DO: then both are where the text was, and `blk_large_show` goes there. All of it
// is one step of undo. To write something in its place, it edits after that with
// BLK_LARGE_CONTINUES.
//
// Pages that go away whole are not read, so 10 GB take some milliseconds, and nothing of them stays
// in memory. Undo brings them back until the file is saved. BLK_LARGE_NOT_UTF8, before anything is
// done, if one of the ends is in the middle of such a page. After BLK_LIMIT_REACHED, what was done
// stays and may be undone, and after saving the app may go on with the same struct. If undo was
// what had no room, the rest is another step.
blk_result blk_large_erase(blk_large *large, blk_large_erased *erased);

// Saving ------------------------------------------------------------------------------------------

// **Reads**. Copies the bytes of the file from any one on, as they would be saved now: to save it,
// or to copy a part of it that is not in the document. `*copied` is zero only at the end. It may be
// less than `bytes` before that, and the app goes on from there. The mark, if `has_mark` says that
// there is one, is not copied. Each call reads whole pages, so a buffer of 1 MiB or more is good.
blk_result blk_large_copy(
    blk_large *large, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *copied);

// The app wrote all that `blk_large_copy` gives to **another** file, after the mark if there is
// one, and from now on its function reads that one. `edits` is the one of `blk_large_info` before
// the first copy. The app looks at it again **before** the function reads the new file: if it is
// another number, somebody edited meanwhile, what was written has parts of two moments, and the app
// writes it again, without letting anybody edit.
//
// Here that is BLK_LARGE_CHANGED and nothing happens, so the function has to read the old file
// until all is written again. If it reads the new one, what is seen and what is saved next is
// wrong, and BLK_LARGE_IS_REPLACED does not help: it is for a file that somebody else wrote.
//
// Nothing is edited any more, so all of its room is free. Undo goes on, but for whole pages that
// were deleted: their text was only in the old file.
blk_result blk_large_saved(blk_large *large, uint64_t edits);

// The bytes that were there may be others.
#define BLK_LARGE_IS_REPLACED 1U

// **Reads**. How the file is now, when the app sees that it changed or after BLK_LARGE_CHANGED.
//
// - It has more bytes, as a log: they are at the end. What is on the screen stays where it was.
// - It has less, or with BLK_LARGE_IS_REPLACED: all is forgotten but the pages that were edited,
//   which go where they were. The lines are counted again, undo is empty and so is the document:
//   the app calls `blk_large_show`.
//
// What other threads are counting is of no use after this and after saving, so when there is
// nothing more to ask, the app asks once more from zero. BLK_LIMIT_REACHED if it is longer than
// `file_bytes_max`, and BLK_NOTHING_TO_DO if it has as many bytes as before and was not replaced.
blk_result blk_large_file_set(blk_large *large, uint64_t file_bytes, uint32_t flags);

// Finding -----------------------------------------------------------------------------------------

// What an editor finds is only in the window. This one goes over the whole file, some pages in each
// call, and it does not move the window: it has a small document of its own.
typedef struct blk_large_find blk_large_find;

// **Allocates**, twice: 8 MiB, and more with pages of more than 64 KiB: 51 MiB in a file of 1 TiB.
blk_result blk_large_find_create(blk_large *large, blk_large_find **find);
// The large file is BLK_BUSY for its own `destroy` until then.
blk_result blk_large_find_destroy(blk_large_find *find);

#define BLK_LARGE_FIND_IGNORES_CASE 1U
#define BLK_LARGE_FIND_BACK 2U // The last one that starts before `from`.

typedef struct blk_large_find_options {
    uint32_t size; // sizeof(blk_large_find_options)
    uint32_t flags;
    // A literal text with `\n` in each line break, of 4 KiB at most.
    const uint8_t *pattern;
    uint64_t pattern_bytes;
    // Only whole words, as in `blk_search_options`. NULL for any.
    const uint8_t *separators;
    uint64_t separators_bytes;
    uint64_t from;  // A byte of the file. `blk_large_replace` does not look at it.
    uint32_t pages; // How many of them one call looks at. Zero is 16.
    uint32_t reserved;
} blk_large_find_options;

typedef struct blk_large_found {
    uint32_t size;       // sizeof(blk_large_found)
    uint32_t text_bytes; // Of the match, in a document. Zero if there is none in those pages.
    uint64_t start;      // Bytes of the file. `blk_large_show` goes there.
    uint64_t end;
    uint64_t next; // The `from` of the next question, for this match or without it.
    uint64_t reserved;
} blk_large_found;

// **Reads**. The first match from `from` on, or the last one that starts before it.
// BLK_NOTHING_TO_DO if there is none up to the end of the file, or to its start: who wants to go
// around asks again from the other end. After BLK_LARGE_WAITS `found` says up to where it got.
// BLK_LIMIT_REACHED if what it looks for, or the letters that separate words, are too long.
blk_result blk_large_find_next(
    blk_large_find *find, const blk_large_find_options *options, blk_large_found *found);

typedef struct blk_large_replaced {
    uint32_t size;        // sizeof(blk_large_replaced)
    uint32_t has_changed; // There is a step of undo.
    uint64_t next;        // Up to which byte it is done.
    uint64_t count;
    uint64_t skipped; // The ones in a page that has something that is not UTF-8.
    uint64_t reserved;
} blk_large_replaced;

// **Reads**. Replaces all the matches, some pages in each call: the app starts with zeros and gives
// the same struct again until it is BLK_NOTHING_TO_DO. All of it is one step of undo. The window
// goes to what is replaced, so an app keeps the byte of its screen and shows it at the end.
//
// It may stop before: BLK_LIMIT_REACHED if there is no room for more edited text, or for its undo.
// What is done stays, `replaced` says how much, and after saving the app may go on with the same
// struct. If undo was what had no room, what comes then is another step of it. When `next` and
// `count` are the same after that, one match with its new text is more than half of
// `undo_bytes_max`, and no step can have it. If the file is edited in the middle, `next` is of no
// use. It always goes forward: BLK_INVALID with BLK_LARGE_FIND_BACK.
blk_result blk_large_replace(blk_large_find *find, const blk_large_find_options *options,
    const uint8_t *text, uint64_t text_bytes, blk_large_replaced *replaced);

// Counting ----------------------------------------------------------------------------------------

// Nobody knows how many lines a file has until all of it is read. With 10 GB that is as long as the
// disk takes, and some four seconds of work. An app asks for pages, reads them and counts them in
// as many threads as it wants, and gives back what they answer.
typedef struct blk_large_page {
    uint32_t size;  // sizeof(blk_large_page)
    uint32_t flags; // These three are only for `blk_large_count`.
    uint32_t number;
    uint32_t age;
    uint64_t from;
    uint64_t to;
    uint64_t read_from; // What to read: bytes of the file.
    uint64_t read_to;
    uint64_t next; // For the `after` of the next question.
} blk_large_page;

typedef struct blk_large_counts {
    uint32_t size; // sizeof(blk_large_counts)
    uint32_t lines;
    uint32_t sum; // These are only for `blk_large_counted`.
    uint32_t flags;
    uint32_t number;
    uint32_t age;
    uint64_t from;
    uint64_t to;
} blk_large_counts;

// The first page from `after` on that nobody has counted: zero, and then `next` of the last one.
// BLK_NOTHING_TO_DO if there is none. No page has more than 3 MiB.
blk_result blk_large_ask(const blk_large *large, uint64_t after, blk_large_page *page);

// **From any thread**. `bytes` are the ones from `read_from` to `read_to`.
blk_result blk_large_count(
    const blk_large_page *page, const uint8_t *bytes, blk_large_counts *counts);

// BLK_NOTHING_TO_DO if it is of no use any more, as that page was counted or edited since then.
blk_result blk_large_counted(blk_large *large, const blk_large_counts *counts);

// **Reads**. The three together for the next `pages`, for an app with one thread: 64 KiB take 25 us
// when they are in memory. BLK_NOTHING_TO_DO when all of them are counted.
blk_result blk_large_count_run(blk_large *large, uint32_t pages);

#ifdef __cplusplus
}
#endif

#endif // BLK_UNSTABLE

#endif // BLINKY_LARGE_H
