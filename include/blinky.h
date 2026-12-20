// Blinky: the core of a code editor, to put inside of an app. This is all that an app sees of it.
//
// - A function that can fail answers `blk_result`: zero is success, and errors are negative.
// - A struct with `size` is filled by the app with its `sizeof`, so that it can grow. Every other
//   field may be zero, unless it says something else.
// - Places are bytes of the text, from zero, and always between two letters. Lines are from zero.
// - Inside there is only `\n`. How each line ends is said once, and it is used when saving.
// - One thread at a time uses a document. A snapshot, and its text, can be used from any thread.
// - Memory is only asked for where it says **Allocates**. Nothing calls the app from another place.
// - Each pointer that comes out says until when it can be used.
#ifndef BLINKY_H
#define BLINKY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BLK_VERSION_MAJOR 0
#define BLK_VERSION_MINOR 2
#define BLK_VERSION_PATCH 0

// Results -----------------------------------------------------------------------------------------

typedef int32_t blk_result;
#define BLK_OK 0
// A limit given when the object was created is full. Nothing changed.
#define BLK_LIMIT_REACHED (-1)
// A place outside of the text or inside of a letter, text that is not UTF-8, or a struct that this
// version does not know.
#define BLK_INVALID (-2)
// There would be room without the oldest snapshot.
#define BLK_SNAPSHOT_HOLDS_MEMORY (-3)
#define BLK_NOTHING_TO_DO (-4)
// The allocator of the app gave nothing.
#define BLK_OUT_OF_MEMORY (-5)
// Something that depends on the object is still alive.
#define BLK_BUSY (-6)

// Memory ------------------------------------------------------------------------------------------

// The memory of the app. Only the thread that writes in a document calls its allocator.
typedef struct blk_allocator {
    void *context;
    // NULL if there is none.
    void *(*allocate)(void *context, uint64_t size_bytes, uint64_t alignment_bytes);
    // With the same size and alignment as when it was asked for.
    void (*release)(void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes);
} blk_allocator;

// Documents ---------------------------------------------------------------------------------------

typedef struct blk_document blk_document;
typedef struct blk_snapshot blk_snapshot;

// What is not UTF-8 becomes U+FFFD. Without it, that text is refused.
#define BLK_DOCUMENT_REPLACES_INVALID 1U

typedef struct blk_document_options {
    uint32_t size; // sizeof(blk_document_options)
    uint32_t flags;
    blk_allocator allocator;
    const uint8_t *text; // Copied. It may be NULL if there is none.
    uint64_t text_bytes;
    // Of the text and its undo together, up to 4 GiB. It may not be zero. All of it is reserved
    // now.
    uint64_t text_bytes_max;
    uint32_t undo_steps_max; // Zero is 1,000.
    uint32_t edits_max;      // How many changes of one command are told one by one. Zero is 100.
    uint32_t anchors_max;    // Zero is 250.
    uint32_t reserved;       // Zero.
} blk_document_options;

// **Allocates**, once. `*document` lives until it is destroyed. The text may start with a byte
// order mark, and end its lines with `\n`, `\r\n` or `\r`.
blk_result blk_document_create(const blk_document_options *options, blk_document **document);

// Releases its memory. BLK_BUSY, and nothing happens, while it has snapshots.
blk_result blk_document_destroy(blk_document *document);

// **Allocates**, once. Room for so many bytes more. Nothing that was there moves.
blk_result blk_document_reserve(blk_document *document, uint64_t text_bytes);

#define BLK_NEWLINE_LF 0U
#define BLK_NEWLINE_CRLF 1U

typedef struct blk_document_info {
    uint32_t size;         // sizeof(blk_document_info)
    uint32_t newline;      // BLK_NEWLINE_...: how lines end when saving. The kind that most had.
    uint64_t version;      // It goes up with each change.
    uint32_t content;      // The same number means the same text: after undo it is the old one.
    uint8_t has_mark;      // The file started with a byte order mark.
    uint8_t newline_mixed; // The file had more than one kind of line ending.
    uint8_t can_undo;
    uint8_t can_redo;
    uint64_t reserved_bytes; // All the memory that it asked for.
} blk_document_info;

blk_result blk_document_info_get(const blk_document *document, blk_document_info *info);

// Edits -------------------------------------------------------------------------------------------

// The anchors that touch the edit go to the end of the new text, also the ones that would stay.
#define BLK_EDIT_MOVES_ANCHORS 1U

// Changes the bytes from `start` to `end` for a text.
typedef struct blk_edit {
    uint64_t start;
    uint64_t end;
    const uint8_t *text; // Copied. It may be NULL if it has no bytes.
    uint64_t text_bytes;
    uint32_t flags;
    uint32_t reserved; // Zero.
} blk_edit;

// It is undone together with the command before it.
#define BLK_COMMAND_CONTINUES 1U
// It may forget the oldest undo to have room, as a key has to.
#define BLK_COMMAND_FORGETS 2U

typedef struct blk_command {
    uint32_t size; // sizeof(blk_command)
    uint32_t flags;
    // From the first place to the last one, and without two over the same text. All the places are
    // the ones of the text before the command.
    const blk_edit *edits;
    uint32_t count;
    uint32_t tag; // Of the app. Undo gives it back, to undo the same command in other documents.
} blk_command;

typedef struct blk_answer {
    uint32_t size;           // sizeof(blk_answer)
    uint32_t undo_forgotten; // How many of the oldest edits cannot be undone any more.
    uint64_t missing_bytes;  // With BLK_LIMIT_REACHED: how much to reserve.
    uint32_t tag;            // With undo and redo: the one of that command.
    uint32_t is_almost_full; // Above 75%. It is better to reserve now than in the middle of a key.
} blk_answer;

// All of it is done, or nothing is. `answer` may be NULL.
blk_result blk_document_edit(
    blk_document *document, const blk_command *command, blk_answer *answer);

// Changes how lines end when saving. Of the flags, only BLK_COMMAND_CONTINUES.
blk_result blk_document_newline_set(
    blk_document *document, uint32_t newline, uint32_t flags, blk_answer *answer);

// BLK_NOTHING_TO_DO if there is none. `answer` may be NULL.
blk_result blk_document_undo(blk_document *document, blk_answer *answer);
blk_result blk_document_redo(blk_document *document, blk_answer *answer);

// A place, counted in every way.
typedef struct blk_place {
    uint64_t byte;
    uint64_t line;
    uint64_t point; // Of Unicode.
    uint64_t unit;  // Of UTF-16.
} blk_place;

// What the last command did. The places of each change are the ones of its own moment, so they can
// be applied one after the other.
typedef struct blk_change {
    blk_place start;
    blk_place end_old;
    blk_place end_new;
} blk_change;

// Copies the changes of the last command, undo or redo, and answers how many there are. With
// `changes` NULL it only counts.
uint32_t blk_document_changes(
    const blk_document *document, blk_change *changes, uint32_t changes_max);

// Anchors -----------------------------------------------------------------------------------------

// A place that follows the text in every edit, undo and redo.
typedef struct blk_anchor {
    uint32_t index;
    uint32_t age;
} blk_anchor;

// Where an anchor stays when something is inserted just there.
#define BLK_SIDE_BEFORE 0U
#define BLK_SIDE_AFTER 1U

blk_result blk_anchor_add(blk_document *document, uint64_t byte, uint32_t side, blk_anchor *anchor);

// BLK_INVALID if it was already removed.
blk_result blk_anchor_remove(blk_document *document, blk_anchor anchor);
blk_result blk_anchor_place(const blk_document *document, blk_anchor anchor, uint64_t *byte);

// Reading -----------------------------------------------------------------------------------------

// A text that does not change.
typedef struct blk_text blk_text;

// The text as it is now. Valid until the next change of the document.
const blk_text *blk_document_text(blk_document *document);

// Keeps the text as it is now. It costs the same for any size. BLK_LIMIT_REACHED if there are
// already 16. `*snapshot` lives until it is released.
blk_result blk_snapshot_take(blk_document *document, blk_snapshot **snapshot);

// From any thread. It never waits.
void blk_snapshot_release(blk_snapshot *snapshot);

// From any thread. Valid until the snapshot is released.
const blk_text *blk_snapshot_text(const blk_snapshot *snapshot);

// The place after the last letter, so also how long the text is. It has one line more than this
// one.
blk_place blk_text_end(const blk_text *text);

// Some letters in a row from a byte on, without copying. Valid as long as the text. At the end
// there are zero bytes.
blk_result blk_text_chunk(
    const blk_text *text, uint64_t byte, const uint8_t **letters, uint64_t *letters_bytes);

// Copies from a byte as much as fits, and says how much. It may cut the last letter.
blk_result blk_text_read(const blk_text *text, uint64_t byte, uint8_t *buffer,
    uint64_t buffer_bytes, uint64_t *copied_bytes);

// Everything about a byte. BLK_INVALID if it is not between two letters.
blk_result blk_text_place(const blk_text *text, uint64_t byte, blk_place *place);

// Where a line starts, and where it ends without its line break. BLK_INVALID if there is none.
blk_result blk_text_line(
    const blk_text *text, uint64_t line, uint64_t *start_byte, uint64_t *end_byte);

// The units of a column. Monaco uses UTF-16, and a server of the LSP says which one it wants.
#define BLK_ENCODING_UTF8 0U
#define BLK_ENCODING_UTF16 1U
#define BLK_ENCODING_UTF32 2U

typedef struct blk_position {
    uint64_t line;
    uint64_t column;
} blk_position;

// A position always gives a place: the end of the line if the column is too long, the end of the
// text if there is no such line, and the start of a letter if it is inside of one.
blk_result blk_text_position_find(
    const blk_text *text, blk_position position, uint32_t encoding, uint64_t *byte);
blk_result blk_text_position_of(
    const blk_text *text, uint64_t byte, uint32_t encoding, blk_position *position);

// Both places of a range, in any order. The letters that it cuts are inside.
blk_result blk_text_range_find(const blk_text *text, blk_position first, blk_position last,
    uint32_t encoding, uint64_t *start_byte, uint64_t *end_byte);

// The next place, or the one before, where a cursor can be. At the ends of the text it stays.
blk_result blk_text_grapheme_after(const blk_text *text, uint64_t byte, uint64_t *after);
blk_result blk_text_grapheme_before(const blk_text *text, uint64_t byte, uint64_t *before);

// Saving ------------------------------------------------------------------------------------------

#define BLK_SAVE_MARK 1U // With a byte order mark.

// How far a text is written. The app fills the first three, and the rest with zeros.
typedef struct blk_save {
    uint32_t size;    // sizeof(blk_save)
    uint32_t newline; // BLK_NEWLINE_...
    uint32_t flags;   // BLK_SAVE_...
    uint32_t stage;
    uint64_t byte;
} blk_save;

// Writes the next part of a file, and says how many bytes. Zero at the end.
blk_result blk_text_save(const blk_text *text, blk_save *save, uint8_t *buffer,
    uint64_t buffer_bytes, uint64_t *written_bytes);

// Searching ---------------------------------------------------------------------------------------

// The letters of another case are the same, as Unicode says for one letter by one letter.
#define BLK_SEARCH_IGNORES_CASE 1U
// A word also ends where the range does.
#define BLK_SEARCH_APART 2U

// Everything here belongs to the app, and has to last as long as the search.
typedef struct blk_search_options {
    uint32_t size; // sizeof(blk_search_options)
    uint32_t flags;
    const uint8_t *pattern; // With `\n` in each line break.
    uint64_t pattern_bytes;
    // Only whole words: the letters that end one, besides spaces and line breaks. NULL for any.
    const uint8_t *separators;
    uint64_t separators_bytes;
    uint64_t start;
    uint64_t end;
} blk_search_options;

// The app gives its memory, and does not look inside.
typedef struct blk_search {
    uint64_t inside[32];
} blk_search;

typedef struct blk_match {
    uint64_t start;
    uint64_t end;
} blk_match;

// The search is valid as long as the text.
blk_result blk_search_open(
    const blk_text *text, const blk_search_options *options, blk_search *search);

#define BLK_SEARCH_END 0U   // There are no more.
#define BLK_SEARCH_FOUND 1U // The next call looks for the one after it.
#define BLK_SEARCH_MORE 2U  // It did its work, and there is text left.

// Looks at `work_bytes` more or less, and answers one of those three.
uint32_t blk_search_next(blk_search *search, uint32_t work_bytes, blk_match *match);

// Grammars ----------------------------------------------------------------------------------------

// How the code of a language is coloured, as data. `blinky_grammars.h` has the ones of Monaco. What
// is inside is not for the app.
typedef struct blk_grammar {
    uint32_t size; // sizeof(blk_grammar)
    uint32_t numbers_count;
    const uint32_t *numbers;
    const uint8_t *text;
    uint64_t text_bytes;
} blk_grammar;

// What is known about some languages: their colours, their words and their files. It never
// changes, so every document and every thread can use the same one. A language is its place in the
// list of grammars.
typedef struct blk_languages blk_languages;

// **Allocates** twice, and gives one back before it ends. The grammars are not used after it.
// BLK_INVALID if the data of one is not good. `*languages` lives until it is destroyed.
blk_result blk_languages_create(const blk_allocator *allocator, const blk_grammar *const *grammars,
    uint32_t grammars_count, blk_languages **languages);

// Everything that was made with them goes first.
void blk_languages_destroy(blk_languages *languages);

// By its id, as `cpp`, one of its other names, as `C++`, or its type, as `text/css`.
// BLK_NOTHING_TO_DO if there is none.
blk_result blk_language_find(
    const blk_languages *languages, const uint8_t *name, uint64_t name_bytes, uint32_t *language);

// Its id. Valid as long as the languages.
blk_result blk_language_name(
    const blk_languages *languages, uint32_t language, const uint8_t **name, uint64_t *name_bytes);

// Colours -----------------------------------------------------------------------------------------

// Colours code, line by line. Each line starts with the state at the end of the one before it. A
// state and a type are numbers of this object, and the same number always means the same: when a
// line ends as it did before, the lines after it keep their colours.
typedef struct blk_lexer blk_lexer;

// **Allocates**, once, 1.6 MiB. `*lexer` lives until it is destroyed.
blk_result blk_lexer_create(
    const blk_allocator *allocator, const blk_languages *languages, blk_lexer **lexer);
void blk_lexer_destroy(blk_lexer *lexer);

// Forgets every state and every type that it gave.
void blk_lexer_clear(blk_lexer *lexer);

// The state before the first line of a text.
blk_result blk_lexer_start(blk_lexer *lexer, uint32_t language, uint32_t *state);

// It is not one of the languages: the rest of the number is its name, as a type.
#define BLK_LANGUAGE_UNKNOWN 0x80000000U

// From here to the next one, or to the end of the line.
typedef struct blk_token {
    uint32_t start; // A byte of the line.
    uint32_t type;
    uint32_t language; // The one that coloured it, as CSS inside of HTML.
} blk_token;

#define BLK_COLOURS_GOOD 0U
// Without these, the line has one token without a colour, and the next line starts as this one.
#define BLK_COLOURS_TOO_LONG 1U // 20,000 letters, as in Monaco.
#define BLK_COLOURS_WRONG 2U    // The grammar has a mistake there.
#define BLK_COLOURS_SLOW 3U     // It asked for too much work.

typedef struct blk_line_colours {
    uint32_t size;  // sizeof(blk_line_colours)
    uint32_t state; // The one before the line. It comes back as the one after it.
    uint64_t text_bytes;
    const uint8_t *text; // The line, without its line break.
    blk_token *tokens;   // The room for them. An empty line may have none.
    uint32_t tokens_max;
    uint32_t tokens_count;
    uint32_t outcome; // BLK_COLOURS_...
    uint32_t is_cut;  // There were more tokens than room. The state is good.
} blk_line_colours;

// BLK_LIMIT_REACHED if there is no room for more states: after `blk_lexer_clear`, the text is
// coloured again from its start.
blk_result blk_lexer_line(blk_lexer *lexer, blk_line_colours *colours);

// The name of a type, as `string.escape.cpp`. A theme looks for its longest start. Valid until the
// next call with this object.
blk_result blk_lexer_type(
    const blk_lexer *lexer, uint32_t type, const uint8_t **name, uint64_t *name_bytes);

// The language of a file, by its name, and then by its first line. BLK_NOTHING_TO_DO if nobody
// knows. Each text may be NULL if it has no bytes.
blk_result blk_lexer_language_of_file(blk_lexer *lexer, const uint8_t *path, uint64_t path_bytes,
    const uint8_t *first_line, uint64_t first_line_bytes, uint32_t *language);

// The library -------------------------------------------------------------------------------------

// Called once, when the library finds that it is wrong or that it is used wrong, before the program
// stops. The text lives until it returns.
typedef void (*blk_failure_handler)(
    void *context, const char *condition, const char *file, uint32_t line);

// For the whole process. Call it before anything else. NULL removes it.
void blk_failure_handler_set(blk_failure_handler handler, void *context);

// The size of each struct and the place of each field, as JSON, for languages that cannot read this
// file. Copies as much as fits, and answers how many bytes it has. `buffer` may be NULL.
uint64_t blk_layout_json(char *buffer, uint64_t buffer_bytes);

#ifdef __cplusplus
}
#endif
#endif
