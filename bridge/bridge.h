// What the packages of other languages share. It is an app over `blinky.h`, as `web/` is: a
// document with all its parts, an editor that gets what it asks for, and a view. Each language has
// over it a thin layer in C that turns its objects into these (`python/`, `kotlin/`). ADR 0025 says
// why.
//
// - **Places** are the ones of a string of the language: what its document `counts`. They are bytes
//   only here inside, and one that is in the middle of a letter is `BLK_INVALID`.
// - **Who may call.** A document says it when it opens, for itself, its editors and its views: one
//   thread, or any thread but one call at a time. `blk_bridge_enter` comes before anything that
//   says "inside", and `blk_bridge_exit` after it. It refuses the others, and what the app calls in
//   the middle, as from the function that measures letters.
// - **The end.** `..._leave` is for a finalizer: any thread, any order and any moment. What was
// left
//   goes when nobody can be using it. `..._close` is for a person, and says if something is alive.
#pragma once

#define BLK_UNSTABLE
#include <blinky.h>

#include <stdbool.h>
#include <stdint.h>

// Besides the results of `blinky.h`.
#define BLK_BRIDGE_OTHER_THREAD (-100)
#define BLK_BRIDGE_STALE (-101) // The row is not on the screen any more, or it is another one.

// What a place counts.
#define BLK_BRIDGE_COUNTS_BYTES 0U
#define BLK_BRIDGE_COUNTS_POINTS 1U // Of Unicode, as Python.
#define BLK_BRIDGE_COUNTS_UNITS 2U  // Of UTF-16, as Java.

// Who may call.
#define BLK_BRIDGE_CALLERS_ONE_THREAD 0U // The one that opened it, or the last that adopted it.
// Who comes while somebody is inside is refused, and does not wait. It is for a language that moves
// what runs from one thread to another, as Go with a goroutine and Swift with an actor.
#define BLK_BRIDGE_CALLERS_ONE_AT_A_TIME 1U

/// The looks that the bridge paints by itself. The ones of an app are below them.
#define BLK_BRIDGE_LOOK_BRACKET_MATCH 0xFFFFFF00U
#define BLK_BRIDGE_LOOK_BRACKET_ALONE 0xFFFFFF01U
#define BLK_BRIDGE_LOOK_BRACKET_FIRST 0xFFFFFF02U // One for each level, and then again.
#define BLK_BRIDGE_LOOK_BRACKETS 6U
#define BLK_BRIDGE_LOOK_FOUND 0xFFFFFF08U
#define BLK_BRIDGE_LOOK_FOUND_CURRENT 0xFFFFFF09U

typedef struct blk_bridge_document blk_bridge_document;
typedef struct blk_bridge_editor blk_bridge_editor;
typedef struct blk_bridge_view blk_bridge_view;
typedef struct blk_bridge_snapshot blk_bridge_snapshot;

/// Before the core stops the program, because something is wrong in it or in who uses it, the
/// reason goes to the standard error. Who wants another thing calls `blk_failure_handler_set` after
/// this.
void blk_bridge_failures_written(void);

// Memory ------------------------------------------------------------------------------------------

/// The one of the system, for any thread.
extern const blk_allocator blk_bridge_allocator;
/// The bytes that are taken now, for the tests.
uint64_t blk_bridge_memory_taken(void);
/// Nobody gets more than so many bytes in all. For the tests of what happens then.
void blk_bridge_memory_limit(uint64_t bytes);

/// Something that grows. All zeros is an empty one.
typedef struct blk_bridge_bytes {
    uint8_t *items;
    uint64_t used;
    uint64_t room;
} blk_bridge_bytes;

/// Room for `more` bytes after the ones that are used, or false.
bool blk_bridge_bytes_grow(blk_bridge_bytes *self, uint64_t more);
void blk_bridge_bytes_free(blk_bridge_bytes *self);

// Languages ---------------------------------------------------------------------------------------

/// All that were compiled. They are made the first time, by any thread, and stay until the end of
/// the program. NULL if there was no memory, which is no language at all.
const blk_languages *blk_bridge_languages(void);
uint32_t blk_bridge_languages_count(void);
/// By its name, or BLK_LANGUAGE_UNKNOWN.
uint32_t blk_bridge_language_find(blk_piece name);
uint32_t blk_bridge_language_of_file(blk_piece path, blk_piece first_line);
/// `plaintext` for none.
blk_piece blk_bridge_language_name(uint32_t language);

// Texts -------------------------------------------------------------------------------------------

/// The one of a document, inside, or the one of a snapshot, in any thread.
typedef struct blk_bridge_text {
    const blk_text *text;
    uint32_t counts;
    bool is_plain; // Every letter has one byte, so a place is a byte.
} blk_bridge_text;

blk_bridge_text blk_bridge_text_of(const blk_text *text, uint32_t counts);
/// The place of a letter as the language counts, from all the ways of counting.
uint64_t blk_bridge_text_place(const blk_bridge_text *self, const blk_place *place);
/// BLK_INVALID out of the text or inside of a letter.
blk_result blk_bridge_text_byte(const blk_bridge_text *self, uint64_t place, uint64_t *byte);
blk_result blk_bridge_text_count(const blk_bridge_text *self, uint64_t byte, uint64_t *place);
/// The place of a line and a column. BLK_INVALID if there is none, where the core gives the one
/// before.
blk_result blk_bridge_text_position_find(
    const blk_bridge_text *self, blk_position position, uint32_t encoding, uint64_t *place);
/// Both ends of a part of it, in bytes.
blk_result blk_bridge_text_range(
    const blk_bridge_text *self, uint64_t start, uint64_t end, blk_range *range);
/// Copies the bytes of a range.
void blk_bridge_text_copy(const blk_bridge_text *self, blk_range range, uint8_t *to);
/// Where a line is, without its line break.
blk_result blk_bridge_text_line(const blk_bridge_text *self, uint64_t line, blk_range *places);

#define BLK_BRIDGE_SEARCH_IGNORES_CASE 1U
#define BLK_BRIDGE_SEARCH_WHOLE_WORDS 2U

/// Adds a `blk_range` of places for each match.
blk_result blk_bridge_text_search(
    const blk_bridge_text *self, blk_piece pattern, uint32_t flags, blk_bridge_bytes *found);
/// Adds the bytes of a file.
blk_result blk_bridge_text_save(
    const blk_bridge_text *self, uint32_t newline, bool has_mark, blk_bridge_bytes *file);

/// How many a string of the language counts for some letters.
uint32_t blk_bridge_count(const uint8_t *text, uint32_t bytes, uint32_t counts);
/// The byte of a place of a string, or false if it is out of it or inside of a letter.
bool blk_bridge_count_byte(blk_piece text, uint32_t counts, uint32_t place, uint32_t *byte);

// Documents ---------------------------------------------------------------------------------------

/// Zero is the usual one of each.
typedef struct blk_bridge_document_options {
    blk_piece text; // Copied. What is not UTF-8 becomes U+FFFD.
    uint32_t language;
    uint32_t counts;      // BLK_BRIDGE_COUNTS_...
    uint32_t cursors_max; // Of each editor: 10,000.
    uint32_t marks_max;   // 10,000.
    uint32_t lines_max;   // That one command may change, if they will be many more than now.
    uint32_t callers;     // BLK_BRIDGE_CALLERS_...
    uint64_t room_bytes;  // That can be written before it asks for more memory.
} blk_bridge_document_options;

/// With one thread, it is the one that calls this.
blk_result blk_bridge_document_open(
    const blk_bridge_document_options *options, blk_bridge_document **document);
/// Inside. BLK_BUSY while an editor or a snapshot is alive, and if not, the document is gone and
/// nobody calls `blk_bridge_exit`.
blk_result blk_bridge_document_close(blk_bridge_document *self);
void blk_bridge_document_leave(blk_bridge_document *self);

/// BLK_BUSY in the middle of another call, or BLK_BRIDGE_OTHER_THREAD if it is of one thread.
blk_result blk_bridge_enter(blk_bridge_document *self);
void blk_bridge_exit(blk_bridge_document *self);
/// This thread is the one of the document from now on, if it is of one. BLK_BUSY in the middle of a
/// call.
blk_result blk_bridge_document_adopt(blk_bridge_document *self);

// All of these are inside.

blk_bridge_text blk_bridge_document_text(blk_bridge_document *self);
blk_document *blk_bridge_document_raw(const blk_bridge_document *self);
blk_document_info blk_bridge_document_info(const blk_bridge_document *self);
bool blk_bridge_document_replaced_invalid(const blk_bridge_document *self);
uint32_t blk_bridge_document_language(const blk_bridge_document *self);
blk_result blk_bridge_document_language_set(blk_bridge_document *self, uint32_t language);

/// The places of the edits change to bytes in the list itself.
blk_result blk_bridge_document_edit(blk_bridge_document *self, blk_edit *edits, uint32_t count);
blk_result blk_bridge_document_undo(blk_bridge_document *self, bool is_redo);
blk_result blk_bridge_document_newline_set(blk_bridge_document *self, uint32_t newline);
/// Adds a `blk_change` for each change of the last command.
blk_result blk_bridge_document_changes(const blk_bridge_document *self, blk_bridge_bytes *changes);

/// The places of the mark are of the language, to put it and to read it.
blk_result blk_bridge_mark_add(
    blk_bridge_document *self, const blk_decoration_options *mark, blk_mark *added);
blk_result blk_bridge_mark_get(blk_bridge_document *self, blk_mark mark, blk_range *places);
blk_result blk_bridge_mark_remove(blk_bridge_document *self, blk_mark mark);
void blk_bridge_marks_clear(blk_bridge_document *self, uint32_t owner);

/// The name of a colour of the last frame, until the next one.
blk_piece blk_bridge_document_colour(const blk_bridge_document *self, uint32_t token);

// Snapshots ---------------------------------------------------------------------------------------

/// Inside.
blk_result blk_bridge_snapshot_take(blk_bridge_document *document, blk_bridge_snapshot **snapshot);
/// From any thread, as its end.
blk_bridge_text blk_bridge_snapshot_text(const blk_bridge_snapshot *self);
void blk_bridge_snapshot_leave(blk_bridge_snapshot *self);

// Editors -----------------------------------------------------------------------------------------

/// Four blanks, or what the text already has.
blk_editor_settings blk_bridge_settings_of(blk_bridge_document *document);

/// Inside of its document, as all that follows.
blk_result blk_bridge_editor_open(
    blk_bridge_document *document, const blk_editor_settings *settings, blk_bridge_editor **editor);
/// BLK_BUSY while it has a view.
blk_result blk_bridge_editor_close(blk_bridge_editor *self);
/// As `blk_bridge_document_leave`: not inside.
void blk_bridge_editor_leave(blk_bridge_editor *self);

blk_bridge_document *blk_bridge_editor_document(const blk_bridge_editor *self);
blk_editor *blk_bridge_editor_raw(const blk_bridge_editor *self);
/// The view that it has, or NULL.
blk_bridge_view *blk_bridge_editor_view(const blk_bridge_editor *self);

/// Runs a command to its end: colours, widths and memory are given here. `place` and `from` are of
/// the language.
blk_result blk_bridge_editor_run(blk_bridge_editor *self, const blk_editor_command *command);
/// As `blk_bridge_document_edit`, with the cursors.
blk_result blk_bridge_editor_edit(blk_bridge_editor *self, blk_edit *edits, uint32_t count);
/// Adds a `blk_copied` for each part, in bytes.
blk_result blk_bridge_editor_copied(blk_bridge_editor *self, blk_bridge_bytes *parts);
/// Adds a `blk_selection` for each one.
blk_result blk_bridge_editor_selections(blk_bridge_editor *self, blk_bridge_bytes *selections);
/// The places change to bytes in the list itself.
blk_result blk_bridge_editor_select(
    blk_bridge_editor *self, blk_selection *selections, uint32_t count);
blk_result blk_bridge_editor_word(blk_bridge_editor *self, uint64_t place, blk_range *word);
blk_editor_settings blk_bridge_editor_settings(const blk_bridge_editor *self);
blk_result blk_bridge_editor_settings_set(
    blk_bridge_editor *self, const blk_editor_settings *settings);
void blk_bridge_editor_focus_set(blk_bridge_editor *self, bool has_focus);
/// Some of what is left for when nobody types. True when there is no more.
bool blk_bridge_editor_rest(blk_bridge_editor *self);

#define BLK_BRIDGE_FOLD_NONE 0U
#define BLK_BRIDGE_FOLD_OPEN 1U
#define BLK_BRIDGE_FOLD_CLOSED 2U

uint32_t blk_bridge_editor_fold_at(const blk_bridge_editor *self, uint32_t line);
/// `kind` is BLK_FOLDS_DO_... With `line` it is only for the one that starts there.
blk_result blk_bridge_editor_fold(blk_bridge_editor *self, uint32_t kind, const uint32_t *line);

/// What is searched, with the flags of `blk_finding_asked`. All of the text is searched here.
blk_result blk_bridge_find(
    blk_bridge_editor *self, uint32_t flags, blk_piece text, blk_piece replacement);
/// The same without waiting: `blk_bridge_editor_rest` searches, some of it each time, and also
/// after the text changes.
blk_result blk_bridge_find_ask(
    blk_bridge_editor *self, uint32_t flags, blk_piece text, blk_piece replacement);
/// As far as it has searched, with BLK_FINDING_IS_BUSY if there is more. BLK_NOTHING_TO_DO if
/// nothing is searched.
blk_result blk_bridge_find_now(const blk_bridge_editor *self, blk_finding_state *state);
/// One match, by its number from zero, of the ones that `blk_bridge_find_now` counts, or
/// BLK_NOTHING_TO_DO.
blk_result blk_bridge_find_match(blk_bridge_editor *self, uint32_t index, blk_range *places);
/// BLK_FINDING_NEXT and the ones after it, to their end.
blk_result blk_bridge_find_do(blk_bridge_editor *self, uint32_t command, uint32_t index);
/// BLK_NOTHING_TO_DO if nothing is searched. It searches again if the text changed.
blk_result blk_bridge_find_state(blk_bridge_editor *self, blk_finding_state *state);
/// Adds a `blk_range` for each match that is known, up to 19,999.
blk_result blk_bridge_find_matches(blk_bridge_editor *self, blk_bridge_bytes *matches);
void blk_bridge_find_end(blk_bridge_editor *self);

// Views -------------------------------------------------------------------------------------------

/// Writes the width of each letter, in units. False if it cannot, and then what asked for it is
/// BLK_NEEDS_WIDTHS.
typedef bool (*blk_bridge_measure)(void *context, blk_letter_width *letters, uint32_t count);

typedef struct blk_bridge_view_options {
    const blk_view_settings *settings;
    blk_bridge_measure measure; // NULL if every letter is as wide as the settings say.
    void *context;
    /// Nobody measures with `context` any more, so it can go away. NULL if nobody has to know.
    /// After `blk_bridge_view_leave` it may take until somebody is inside again, or until the
    /// document goes, and any thread calls it. It uses nothing of the document.
    void (*forget)(void *context);
} blk_bridge_view_options;

#define BLK_BRIDGE_UNITS 64U // In a pixel. A cell of a terminal is one.

/// The settings of Monaco for letters of some pixels, or the ones of a terminal, in cells, if
/// `letter_width` is zero.
blk_view_settings blk_bridge_look(uint32_t row_height, double letter_width);

/// Wraps at a column, or at the width of the view if it comes before or `column` is zero. A
/// terminal keeps one column for the cursor.
void blk_bridge_look_wrap(blk_view_settings *look, uint32_t column);

/// Inside, as all that follows. An editor has one: BLK_BUSY.
blk_result blk_bridge_view_open(
    blk_bridge_editor *editor, const blk_bridge_view_options *options, blk_bridge_view **view);
void blk_bridge_view_close(blk_bridge_view *self);
/// As `blk_bridge_document_leave`: not inside. Nobody starts to measure for it after this, but
/// another thread may be doing it: `forget` says when `context` can go.
void blk_bridge_view_leave(blk_bridge_view *self);

blk_bridge_editor *blk_bridge_view_editor(const blk_bridge_view *self);
blk_view *blk_bridge_view_raw(const blk_bridge_view *self);
void *blk_bridge_view_context(const blk_bridge_view *self);

/// Valid until the next call with this document.
blk_result blk_bridge_view_frame(blk_bridge_view *self, const blk_frame **frame);
blk_result blk_bridge_view_settings_set(blk_bridge_view *self, const blk_view_settings *settings);
void blk_bridge_view_font_changed(blk_bridge_view *self);
blk_result blk_bridge_view_info(blk_bridge_view *self, blk_view_info *info);
blk_result blk_bridge_view_scroll(blk_bridge_view *self, uint64_t top, uint64_t left);
blk_result blk_bridge_view_reveal(
    blk_bridge_view *self, uint64_t start, uint64_t end, uint32_t kind);
/// `place` is of the language.
blk_result blk_bridge_view_hit(blk_bridge_view *self, int32_t x, int32_t y, blk_view_hit *hit);
blk_result blk_bridge_view_box(blk_bridge_view *self, uint64_t place, blk_view_box *box);

/// The number that an app has for a row of the last frame. It is another one only if what is
/// painted in the row changed, and no other view has it.
uint64_t blk_bridge_row_stamp(const blk_bridge_view *self, const blk_frame_row *row);
/// Of a row of the last frame, by that number: BLK_BRIDGE_STALE if its letters are not there any
/// more. Adds a `blk_row_letter` for each letter, in bytes of the row.
blk_result blk_bridge_row_letters(blk_bridge_view *self, uint64_t stamp, blk_bridge_bytes *letters);
/// Units from the left of the row to where a cursor before a byte of it goes, as `blk_view_box_get`
/// says for a place: a letter that goes from right to left starts at its right side.
blk_result blk_bridge_row_left(
    blk_bridge_view *self, uint64_t stamp, uint32_t byte, uint64_t *left);
