// What the module gives to `blinky.js`, and the two calls that go out to it. A place is a double:
// a text has less than 4 GiB, so it is exact. What a function answers besides its result goes to
// `web_numbers`, and the structs of `blinky.h` that it gives are good until the next call.
#pragma once

#define BLK_UNSTABLE
#include <blinky.h>

#include "check.h" // `web_fail`, which is also a call to the page.

#include <stdint.h>

#if defined(__wasm__)
#define WEB_EXPORT(name) __attribute__((export_name(#name))) name
#define WEB_IMPORT(name) __attribute__((import_module("blinky"), import_name(#name)))
#else
#define WEB_EXPORT(name) name
#define WEB_IMPORT(name)
#endif

#define WEB_NUMBERS 8U
#define WEB_BUFFER_BYTES 65536U

/// The looks of what the layer paints by itself. The ones of a page start after them.
#define WEB_LOOK_BRACKET_FIRST 1U // One for each level, and then again.
#define WEB_LOOK_BRACKETS 6U
#define WEB_LOOK_BRACKET_ALONE 7U
#define WEB_LOOK_BRACKET_MATCH 8U
#define WEB_LOOK_MATCH 9U
#define WEB_LOOK_MATCH_CURRENT 10U
#define WEB_LOOK_SCOPE 11U
#define WEB_LOOK_PAGE 16U

typedef struct web_document web_document;
typedef struct web_editor web_editor;

/// Writes the width of each letter, in units. It may not call the module.
WEB_IMPORT(measure)
void web_measure(const web_editor *editor, blk_letter_width *letters, uint32_t count);

// The module
// ---------------------------------------------------------------------------------------

/// Once, before anything else.
blk_result web_start(void);

double *web_numbers(void);
uint8_t *web_buffer(void);

/// A block for a text that does not fit in the buffer. NULL if there is no memory.
void *web_take(uint32_t bytes);
void web_give(void *block, uint32_t bytes);

/// The bytes that are taken, and how long the heap is, to the numbers.
void web_memory(void);

/// `blk_layout_json`.
uint32_t web_layout(char *text, uint32_t text_bytes);

/// A language by its name, or BLK_LANGUAGE_UNKNOWN.
uint32_t web_language(const uint8_t *name, uint32_t name_bytes);
uint32_t web_language_of_file(
    const uint8_t *path, uint32_t path_bytes, const uint8_t *first_line, uint32_t first_line_bytes);
uint32_t web_languages_count(void);
/// Its bytes go to the numbers.
const uint8_t *web_language_name(uint32_t language);

// Documents ---------------------------------------------------------------------------------------

/// Numbers in: bytes of room for edits, cursors, marks and lines that it may come to have; zero is
/// the usual. Numbers out: the result, and 1 if what was not UTF-8 was replaced.
web_document *web_document_open(const uint8_t *text, uint32_t text_bytes, uint32_t language);
/// BLK_BUSY while it has editors or snapshots.
blk_result web_document_close(web_document *self);
const blk_document_info *web_document_info(web_document *self);
blk_result web_document_language_set(web_document *self, uint32_t language);
uint32_t web_document_language(const web_document *self);

/// Edits of the page, all in one step of undo. The document asks for more memory if it needs it,
/// and forgets its oldest undo only after some 128 MiB, as with the commands of an editor.
blk_result web_document_edit(web_document *self, const blk_edit *edits, uint32_t count);
blk_result web_document_newline_set(web_document *self, uint32_t newline);

/// `blk_document_changes_from`, to the buffer.
uint32_t web_document_changes(const web_document *self, uint32_t first);
double web_document_changes_since(const web_document *self);

/// A mark, whose two numbers go to the numbers.
blk_result web_mark_add(web_document *self, const blk_decoration_options *options);
blk_result web_mark_change(
    web_document *self, uint32_t index, uint32_t age, const blk_decoration_options *options);
blk_result web_mark_remove(web_document *self, uint32_t index, uint32_t age);
/// Where it is now, to the numbers.
blk_result web_mark_get(const web_document *self, uint32_t index, uint32_t age);
void web_marks_clear(web_document *self, uint32_t owner);

/// The text as it is now, or as it was: NULL if there are too many snapshots.
const blk_text *web_document_text(web_document *self);
blk_snapshot *web_snapshot_take(web_document *self);
const blk_text *web_snapshot_text(const blk_snapshot *snapshot);
void web_snapshot_release(web_document *self, blk_snapshot *snapshot);

/// The byte, the line, the point and the unit of its end, to the numbers.
void web_text_end(const blk_text *text);
/// Copies to the buffer, and says how much. It never cuts a letter.
uint32_t web_text_read(const blk_text *text, double start, double end);
/// Where a line starts and ends, to the numbers.
blk_result web_text_line(const blk_text *text, uint32_t line);
/// Units of UTF-16.
double web_text_place(const blk_text *text, uint32_t line, uint32_t column);
blk_result web_text_position(const blk_text *text, double place);
/// The next part of a file, to the buffer. Zero at the end. It starts with `is_first`.
uint32_t web_text_save(const blk_text *text, uint32_t newline, uint32_t flags, uint32_t is_first);

// Editors -----------------------------------------------------------------------------------------

/// The document lives longer. The result goes to the numbers.
/// With `has_order` it orders the letters of a row, for text from right to left.
web_editor *web_editor_open(web_document *document, uint32_t has_order);
void web_editor_close(web_editor *self);

/// To change some fields of what it has, and call the function after it.
blk_editor_settings *web_editor_settings(const web_editor *self);
blk_result web_editor_settings_set(web_editor *self);
blk_view_settings *web_editor_look(const web_editor *self);
blk_result web_editor_look_set(web_editor *self, uint32_t is_other_font);

void web_editor_focus(web_editor *self, uint32_t has_focus);

/// The command that `web_editor_run` does, all zeros but its size.
blk_editor_command *web_editor_command(web_editor *self);
blk_result web_editor_run(web_editor *self);
const blk_editor_answer *web_editor_answer(const web_editor *self);

uint32_t web_editor_selections(web_editor *self, blk_selection *selections, uint32_t count);
blk_result web_editor_select(web_editor *self, const blk_selection *selections, uint32_t count);
uint32_t web_editor_copied(web_editor *self, blk_copied *copied, uint32_t count);
/// The word of a place, to the numbers.
blk_result web_editor_word(web_editor *self, double place);

/// What is left to do when nobody writes, up to so many lines. 1 when there is nothing.
uint32_t web_editor_rest(web_editor *self, uint32_t lines);

blk_result web_editor_fold(web_editor *self, uint32_t kind, uint32_t levels);
blk_result web_editor_fold_press(web_editor *self, uint32_t line, uint32_t is_recursive);
/// 0 if nothing starts in a line, 1 if it is open and 2 if it is folded.
uint32_t web_editor_fold_of(const web_editor *self, uint32_t line);

/// The box of find. It is made the first time.
blk_result web_find_open(web_editor *self);
void web_find_close(web_editor *self);
blk_result web_find_change(web_editor *self, const blk_finding_asked *asked);
blk_result web_find_do(web_editor *self, uint32_t command, uint32_t index);
/// NULL while it is closed.
const blk_finding_state *web_find_state(web_editor *self);
/// The bytes of what a box takes from the selection, which goes to the buffer.
uint32_t web_find_seed(web_editor *self, uint32_t flags);

// Drawing -----------------------------------------------------------------------------------------

/// NULL if it cannot be made, with the result in the numbers.
const blk_frame *web_editor_frame(web_editor *self);
/// The guides of the rows of the last frame, to the buffer.
uint32_t web_editor_guides(web_editor *self, uint32_t row_first, uint32_t rows_count);
/// Where the letters of a row are, from the one number `first` on. It says how many the row has,
/// and walks all of it.
uint32_t web_editor_letters(
    web_editor *self, uint32_t row, uint32_t first, blk_row_letter *letters, uint32_t letters_max);
/// The runs of a row with letters from right to left, and the boxes of some of its bytes. As the
/// letters.
uint32_t web_editor_runs(
    web_editor *self, uint32_t row, uint32_t first, blk_row_run *runs, uint32_t runs_max);
uint32_t web_editor_boxes(web_editor *self, uint32_t row, uint32_t start, uint32_t end,
    blk_row_box *boxes, uint32_t boxes_max);
/// The name of the type of a token of the last frame. Its bytes go to the numbers.
const uint8_t *web_editor_type(const web_editor *self, uint32_t type);

const blk_view_info *web_editor_view(web_editor *self);
blk_result web_editor_scroll(web_editor *self, double top, double left);
blk_result web_editor_reveal(
    web_editor *self, double start, double end, uint32_t kind, uint32_t flags);
const blk_view_hit *web_editor_hit(web_editor *self, int32_t x, int32_t y);
const blk_view_box *web_editor_box(web_editor *self, double place, uint32_t aside);
