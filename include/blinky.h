// Blinky: the core of a code editor, to put inside of an app. This is all that an app sees of it.
//
// - A function that can fail answers `blk_result`: zero is success, and errors are negative.
// - A struct with `size` is filled by the app with its `sizeof`, also when it is for an answer, so
//   that it can grow at its end. Every other field may be zero, unless it says something else. An
//   app that was built with an older version keeps working: what its struct does not have counts as
//   zero, and nothing is read nor written after its end. One that is newer than the library is
//   `BLK_UNSUPPORTED`.
// - A struct without `size` never grows: the ones that go in a list, as `blk_edit`, and the small
//   ones, as `blk_range`.
// - A field `reserved` that the app gives is zero, or it is `BLK_UNSUPPORTED`.
// - Where a number says yes or no, zero is no, and any other one is yes.
// - Places are bytes of the text, from zero, and always between two letters. Lines are from zero.
// - A line has 32 bits in all that needs `BLK_UNSTABLE`, as no text has more lines. In the rest it
//   has 64, as a place.
// - Inside there is only `\n`. How each line ends is said once, and it is used when saving.
// - One thread at a time uses a document. A snapshot, and its text, can be used from any thread.
// - Memory is only asked for where it says **Allocates**. Nothing else calls the app, but what it
//   gives in `blk_author`.
// - Each pointer that comes out says until when it can be used.
#ifndef BLINKY_H
#define BLINKY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BLK_VERSION_MAJOR 0
#define BLK_VERSION_MINOR 8
#define BLK_VERSION_PATCH 0
// The three in one number, to compare: 1002003 is the version 1.2.3.
#define BLK_VERSION                                                                                \
    ((BLK_VERSION_MAJOR * 1000000U) + (BLK_VERSION_MINOR * 1000U) + BLK_VERSION_PATCH)

// Results -----------------------------------------------------------------------------------------

typedef int32_t blk_result;
#define BLK_OK 0
// A limit given when the object was created is full. Nothing changed, unless `text_done`
// of `blk_editor_answer` says so.
#define BLK_LIMIT_REACHED (-1)
// A place outside of the text or inside of a letter, text that is not UTF-8, a limit that is too
// large, or a `size` that no version of its struct had. It is a mistake of the app. Three functions
// say BLK_LIMIT_REACHED of a limit that is too large, and so does the comment of each one:
// `blk_document_create`, `blk_suggestions_create` and `blk_smaller_create`.
#define BLK_INVALID (-2)
// There would be room without the oldest snapshot.
#define BLK_SNAPSHOT_HOLDS_MEMORY (-3)
#define BLK_NOTHING_TO_DO (-4)
// The allocator of the app gave nothing.
#define BLK_OUT_OF_MEMORY (-5)
// Something that depends on the object is still alive.
#define BLK_BUSY (-6)
// A command needs tokens of the text that are not ready. Nothing changed, unless `is_open` or
// `text_done` of `blk_editor_answer` say so.
#define BLK_NEEDS_TOKENS (-7)
// This version does not have it, and a later one may: a struct with more fields, a command, a flag
// or a value that it does not know, a `reserved` that is not zero, or a grammar for another
// version. Nothing changed. If something else is wrong too, it may be BLK_INVALID.
#define BLK_UNSUPPORTED (-8)
// A view needs the width of some letters, which the app has. Nothing changed.
#define BLK_NEEDS_WIDTHS (-9)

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
    // Of the text and its undo together, up to 3,900,000,000: with the room that it needs around
    // them, places take 32 bits. It may not be zero. All of it is reserved now.
    uint64_t text_bytes_max;
    // Edits that can be undone, of 32 bytes: a word typed with 100 cursors is 100 of them, and one
    // that is deleted letter by letter may be 100 for each letter. A command with more edits is
    // refused, and more memory does not help it. So is one that goes on with a step of undo that
    // would have more, unless it may forget. Zero is 65,536.
    uint32_t undo_steps_max;
    // How many changes of one command are told one by one. With more, the lines between them are
    // new for who follows the text, as the colours, so it should not be less than the cursors of a
    // person. Up to so many in its step of undo, a command that may forget undo never lacks
    // anything but bytes, and neither does its undo. With more, as a word typed with thousands of
    // cursors, it may be BLK_LIMIT_REACHED before it forgets the first edits of its own step, and
    // it fits after reserving.
    //
    // **Each one takes 1 KiB**, nearly all of it for that promise: 16,384 are 16 MiB for each
    // document. Zero is not the same as any number: 16,384 changes are told, of 48 bytes, and the
    // promise is for 1,000 edits. It is less than 2 MiB. The lines of the file are for the
    // `edits_max` of an editor, and not for this one.
    uint32_t edits_max;
    // The places that follow the text, of 12 bytes. An editor needs two for each cursor, two more
    // while a command keeps the selections, and three for each pair that it closed. A snippet needs
    // two for each of its places at each cursor, and linked ranges two for each one. Zero is
    // 131,072: 10,000 cursors with all of that.
    uint32_t anchors_max;
    uint32_t reserved; // Zero.
} blk_document_options;

// **Allocates**, once. `*document` lives until it is destroyed. The text may start with a byte
// order mark, and end its lines with `\n`, `\r\n` or `\r`. BLK_LIMIT_REACHED if the text is longer
// than `text_bytes_max`, and also if a limit is too large, or if that one is zero.
blk_result blk_document_create(const blk_document_options *options, blk_document **document);

// Releases its memory. BLK_BUSY, and nothing happens, while it has snapshots, or while something
// that was made for it is alive: an editor, colours, brackets, decorations.
blk_result blk_document_destroy(blk_document *document);

// **Allocates**: once for the text, and once for each one of its colours, its brackets and its
// indentation, with the allocator that each one has. Room for so many bytes more, and in those
// three for the lines and the brackets that may come with them, also if the app chose their limit.
// What was known stays so, and what was folded too: an app does nothing else. All of them grow or
// none does: with BLK_OUT_OF_MEMORY nothing changed. One that `is_full` gets room for the lines
// that the text has, and twice as many brackets.
// It can be done 31 times, and `missing_bytes` asks for more each time, so a document can grow to
// some 3.6 GiB.
blk_result blk_document_reserve(blk_document *document, uint64_t text_bytes);

#define BLK_NEWLINE_LF 0U
#define BLK_NEWLINE_CRLF 1U

typedef struct blk_document_info {
    uint32_t size;    // sizeof(blk_document_info)
    uint32_t newline; // BLK_NEWLINE_...: how lines end when saving. The kind that most had.
    uint64_t version; // It goes up with each change.
    // The same number means the same text: after undo it is the old one. After 4,294,967,296 edits
    // the numbers start again. So who keeps one for that long keeps `version` with it: two that are
    // the same are of one text if their versions are less than 4,294,967,296 apart.
    uint32_t content;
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

// Changes the bytes from `start` to `end` for a text, which is not the one that `blk_text_chunk`
// gives of this same document: that is BLK_INVALID.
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
// It may forget the oldest undo to have room, as a key has to. But not the start of the step that
// it goes on with, while the document can grow: then it is BLK_LIMIT_REACHED, with `missing_bytes`.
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
    uint32_t size; // sizeof(blk_answer)
    // How many of the oldest edits cannot be undone any more. With undo and redo, also the ones
    // that cannot be redone: undo gives the text back also if it has no room to keep them.
    uint32_t undo_forgotten;
    // How much to reserve so that it fits. With BLK_LIMIT_REACHED, zero if that does not help: the
    // command, or its step of undo, has more edits than `undo_steps_max`. With
    // BLK_SNAPSHOT_HOLDS_MEMORY, it is the other way to go on without waiting. Nothing was
    // forgotten for a command that is refused for good.
    uint64_t missing_bytes;
    uint32_t tag;            // With undo and redo: the one of that command.
    uint32_t is_almost_full; // Above 75%. It is better to reserve now than in the middle of a key.
} blk_answer;

// All of it is done, or nothing is. `answer` may be NULL.
//
// In any text that goes in, a `\r` alone is a line break, as `\n` and `\r\n` are. But in a document
// of BLK_NEWLINE_CRLF, the last `\r` of a text that goes in where a line ends is half of the break
// that is there, and it is not written. It is so for what a person types or pastes too, and at the
// end of the document, as in Monaco, but not for a snippet. With BLK_HOW_KEYBOARD each letter goes
// in alone, so it is so for each `\r` there. A terminal sends `\r` for Enter and for each break of
// a paste: its app gives a `\n` for each one.
blk_result blk_document_edit(
    blk_document *document, const blk_command *command, blk_answer *answer);

// Changes how lines end when saving. Of the flags, only BLK_COMMAND_CONTINUES, and with it, it may
// be BLK_LIMIT_REACHED as an edit.
blk_result blk_document_newline_set(
    blk_document *document, uint32_t newline, uint32_t flags, blk_answer *answer);

// BLK_NOTHING_TO_DO if there is none. `answer` may be NULL.
blk_result blk_document_undo(blk_document *document, blk_answer *answer);
blk_result blk_document_redo(blk_document *document, blk_answer *answer);

// The `tag` of what undo would take out now, or of what redo would put back. An edit of several
// documents has the same one in all of them: while each one says it, all can be undone, each one
// with its own undo or with the one of its editor. If one says another, it was edited later, and
// only the other ones can. BLK_NOTHING_TO_DO if there is nothing.
blk_result blk_document_undo_tag(const blk_document *document, uint32_t is_redo, uint32_t *tag);

// A place, counted in every way.
typedef struct blk_place {
    uint64_t byte;
    uint64_t line;
    uint64_t point; // Of Unicode.
    uint64_t unit;  // Of UTF-16.
} blk_place;

// What the last command did, of the document or of an editor, which may make several edits. The
// places of each change are the ones of its own moment, so they can be applied one after the other.
// The text that one adds may go away in a later one: what is left of it is in the text at the end.
// If there are more than `edits_max`, some are told as one that covers them. A command that changed
// nothing leaves the ones from before: the `version` of the document says it.
typedef struct blk_change {
    blk_place start;
    blk_place end_old;
    blk_place end_new;
} blk_change;

// Copies the changes of the last command, undo or redo, and answers how many there are. With
// `changes` NULL it only counts.
uint32_t blk_document_changes(
    const blk_document *document, blk_change *changes, uint32_t changes_max);

// The same from the one number `first` on, to read them some at a time. It also answers how many
// there are in all.
uint32_t blk_document_changes_from(
    const blk_document *document, uint32_t first, blk_change *changes, uint32_t changes_max);

// The `version` that the document had before the first of those changes. One command of an editor
// may add several to it, as typing some letters at once. Who follows the text and saw that version
// missed nothing. If not, there was another command.
uint64_t blk_document_changes_since(const blk_document *document);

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

// The text as it is now. Valid until the next call that may change the document, also if nothing
// changes: an edit that is refused, `blk_document_edit_room` and `blk_document_reserve` may move
// its letters to recover memory. Ask for it again after them. What has to live longer is a
// snapshot.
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

// Whether it has separators of lines or paragraphs of Unicode, U+2028 or U+2029, which Monaco calls
// unusual line terminators: 1 or 0. It reads the text up to the first one, so an app asks once when
// it opens a file, and then of what it inserts. BLK_DO_UNUSUAL_BREAKS removes them.
uint32_t blk_text_has_unusual_breaks(const blk_text *text);

// The indentation that the text already has: the size of a tab, and 1 to insert spaces or 0 for
// tabs. The app gives the usual ones, and what the text says nothing about stays as it was. An app
// asks once when it opens a file, before it makes the editor, as `detectIndentation` of Monaco,
// which also takes the size for `indent_size`. It looks at the first 10,000 lines.
void blk_text_guess_indentation(const blk_text *text, uint32_t *tab_size, uint32_t *inserts_spaces);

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

// Writes the next part of a file, and says how many bytes. Zero at the end, so there is room for
// one at least. With BLK_SAVE_MARK the first part needs room for four, or it is BLK_INVALID.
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

// The search is valid as long as the text. BLK_LIMIT_REACHED if the pattern or the separators have
// 4 GiB or more.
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
// BLK_INVALID if the data of one is not good, and BLK_UNSUPPORTED if it was made for another
// version. `*languages` lives until it is destroyed.
blk_result blk_languages_create(const blk_allocator *allocator, const blk_grammar *const *grammars,
    uint32_t grammars_count, blk_languages **languages);

// Everything that was made with them goes first, and the editors that have one of them. If not, the
// program stops here, and so it does with anything below that says who leaves it or goes first.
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

// The state before the first line of a text. BLK_LIMIT_REACHED if there is no room for more states:
// `blk_lexer_clear` makes it.
blk_result blk_lexer_start(blk_lexer *lexer, uint32_t language, uint32_t *state);

// It is not one of the languages: the rest of the number is its name, as a type.
//
// Alone, it is a text without a language, for everything that takes `languages` and `language`.
// NULL as `languages` says the same, and then the number is not looked at. Any other number is one
// of them, or it is BLK_INVALID.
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

// BLK_LIMIT_REACHED if there is no room for more states, and `state` stays as it was. If the lexer
// coloured other texts before, `blk_lexer_clear` makes room, and the text is coloured again from
// its start. But a text may need more than the 4,096 that there are: in JSON each way to be inside
// of lists and objects is one. Then it stops at the same line again. The app leaves that line
// without colours and gives the next one with the same `state`, as `blk_document_colours` does.
blk_result blk_lexer_line(blk_lexer *lexer, blk_line_colours *colours);

// The name of a type, as `string.escape.cpp`. A theme looks for its longest start. Valid until the
// next call with this object.
blk_result blk_lexer_type(
    const blk_lexer *lexer, uint32_t type, const uint8_t **name, uint64_t *name_bytes);

// The language of a file, by its name, and then by its first line. BLK_NOTHING_TO_DO if nobody
// knows. Each text may be NULL if it has no bytes. A name is known whole or by its end, so for a
// file as `Dockerfile.dev` an app asks `blk_language_find` for the language that it wants.
blk_result blk_lexer_language_of_file(blk_lexer *lexer, const uint8_t *path, uint64_t path_bytes,
    const uint8_t *first_line, uint64_t first_line_bytes, uint32_t *language);

// The library -------------------------------------------------------------------------------------

// Called once, when the library finds that it is wrong or that it is used wrong, before the program
// stops. The text lives until it returns.
typedef void (*blk_failure_handler)(
    void *context, const char *condition, const char *file, uint32_t line);

// For the whole process. Call it before anything else. NULL removes it.
void blk_failure_handler_set(blk_failure_handler handler, void *context);

// BLK_VERSION of the library that is running, which may be newer than this header. Any thread may
// ask for it.
uint32_t blk_version(void);

// "BLK_INVALID" for BLK_INVALID, to write it in a log, or "unknown". It is never NULL, and it lives
// as long as the library. Any thread may ask for it.
const char *blk_result_name(blk_result result);

// The size of each struct and the place of each field, as JSON, for languages that cannot read this
// file. The ones that load a library while they run use the target `blinky_shared` of CMake.
// Copies as much as fits, and answers how many bytes it has. `buffer` may be NULL.
uint64_t blk_layout_json(char *buffer, uint64_t buffer_bytes);

#ifdef __cplusplus
}
#endif
#endif // BLINKY_H

// Editors -----------------------------------------------------------------------------------------

// Apart from the rest, so that it is there also when `blinky.h` was included before without it.
#if defined(BLK_UNSTABLE) && !defined(BLINKY_UNSTABLE_H)
#define BLINKY_UNSTABLE_H

#ifdef __cplusplus
extern "C" {
#endif

// For the `flags` of `blk_document_options`: undo and redo do nothing, here and in its editors, as
// if there were none. The app has an undo of its own, because the places of this one say nothing to
// it: the document of `blinky_large.h` is only a part of a file, and not always the same one.
#define BLK_DOCUMENT_REFUSES_UNDO 2U

// Whether a command would fit now, for who can still wait: the text does not change. After BLK_OK
// the same command is done, and so are `more_edits` after it that add `more_bytes` in all: 65,535
// at most, and less than 1 GiB. If not, `answer` is as the one of the command. With
// BLK_COMMAND_FORGETS the oldest undo may go away already. `answer` may be NULL.
//
// One that changes nothing asks only for the others, and opens no step of undo. So the first of
// them has to come with the `flags` of the command: with a BLK_COMMAND_CONTINUES that the command
// did not have it goes on in the step of before, which was not counted, and it may not fit.
blk_result blk_document_edit_room(blk_document *document, const blk_command *command,
    uint32_t more_edits, uint64_t more_bytes, blk_answer *answer);

// The same for undo, or for redo with `is_redo`. Undo without room is done too, but then nothing
// can be redone, so here it is BLK_LIMIT_REACHED. BLK_NOTHING_TO_DO if there is none.
blk_result blk_document_undo_room(blk_document *document, uint32_t is_redo, blk_answer *answer);

// The tags of all the steps of undo, or of redo with `is_redo`, one after another, for who goes to
// a moment: `blinky_vim` keeps when each step was done. With `place` at zero it is the tag of
// `blk_document_undo_tag`, and each call leaves in `place` where the step after it is, further from
// now. BLK_NOTHING_TO_DO after the last one. A place is good until the document changes, and
// BLK_INVALID is for one that no call gave.
blk_result blk_document_undo_step(
    const blk_document *document, uint32_t is_redo, uint32_t *place, uint32_t *tag);

// Several people in one text ------

// `blinky_together` does all of this. It is here for who has another way to join what several
// people write.

// A command that is not of the person of this document: undo does not know it, and what can be done
// again stays. BLK_INVALID without an author.
//
// What others did may change nothing in this text, as deleting what this person deleted too. Then a
// command without edits says it: `content` and `version` stay, but undo and redo do not give back a
// `content` of before, as its text would not be the same.
//
// What others write at an end of a selection of an editor is not selected, and a cursor stays
// before it. What a command without this writes there is selected.
// Alone in `blk_document_newline_set`, others changed how the lines end.
#define BLK_COMMAND_OF_OTHERS 4U

// What `undo` of an author is asked for.
#define BLK_AUTHOR_REDO 1U
#define BLK_AUTHOR_IS_LAST 2U   // Of the calls of this step.
#define BLK_AUTHOR_ONLY_ROOM 4U // Only whether it fits: nothing changes.

// Who keeps what the person of this document does, to undo it when others write in the same text.
// The document still says what a step of undo is. It keeps two counts for each one: the author
// counts one for each byte that this person takes out or writes, in the order that it is done.
//
// These functions may read the document. Only `undo` writes in it.
typedef struct blk_author {
    uint32_t size;     // sizeof(blk_author)
    uint32_t reserved; // Zero.
    void *context;
    // Before a command, with nothing changed yet: whether the author has room for it, and for
    // `more_edits` after it, that write and delete so many bytes in all. The texts are as the app
    // gave them, so a document may write a little less. Any answer but BLK_OK refuses the command:
    // BLK_BUSY, BLK_INVALID and BLK_SNAPSHOT_HOLDS_MEMORY are what the app gets, and any other one
    // is BLK_LIMIT_REACHED for it.
    // After `blk_document_edit_room` nobody knows what the next edits delete, and it is zero.
    blk_result (*fits)(void *context, const blk_edit *edits, uint32_t count, uint32_t more_edits,
        uint64_t more_written, uint64_t more_deleted);
    // Before each change of a command, from the last one of the text to the first, while the old
    // text can be read. It cannot refuse. It answers what the count was before the change. With
    // `starts`, undo may be asked later to come back to here.
    uint32_t (*change)(
        void *context, uint64_t start, uint64_t end, uint64_t written_bytes, uint32_t starts);
    // Undoes what goes from one count to another, or does it again, with commands that have
    // BLK_COMMAND_OF_OTHERS. A step may need several calls. Everything is done in the last one, or
    // nothing, if it does not answer BLK_OK. The app gets the same answers as from `fits`, and also
    // BLK_NOTHING_TO_DO as it is. `missing_bytes` goes to the answer of the document.
    blk_result (*undo)(
        void *context, uint32_t first, uint32_t end, uint32_t flags, uint64_t *missing_bytes);
} blk_author;

// Sets who it is, or takes it away with NULL. What there was to undo is forgotten. The document
// cannot be destroyed until it is taken away. BLK_BUSY in the middle of a sequence of an editor.
blk_result blk_document_author_set(blk_document *document, const blk_author *author);

// Something that is not of this header keeps the document, as `blinky_lsp.h`, and it left it.
// Between both, destroying the document is BLK_BUSY. Each start has its end.
void blk_document_use_start(blk_document *document);
void blk_document_use_end(blk_document *document);

// Cursors over a document, and the commands of Monaco that move them and edit. Only with
// `BLK_UNSTABLE`: this part may change in any version until it is stable.
typedef struct blk_editor blk_editor;

// What a cursor selects: from the place where the selection started to the one of the cursor.
typedef struct blk_selection {
    uint64_t anchor;
    uint64_t cursor;
} blk_selection;

// Compares two lines to sort them, as a collator does: below zero if `a` goes first.
typedef int32_t (*blk_line_compare)(
    void *context, const uint8_t *a, uint64_t a_bytes, const uint8_t *b, uint64_t b_bytes);

// What differs from Monaco. Zero is what Monaco does.
#define BLK_SETTING_TABS 1U                 // `insertSpaces` off: indentation is tabs.
#define BLK_SETTING_STICKY_TAB_STOPS 2U     // `stickyTabStops`.
#define BLK_SETTING_KEEPS_OVERLAPS 4U       // `multiCursorMergeOverlapping` off.
#define BLK_SETTING_IGNORES_TAB_STOPS 8U    // `useTabStops` off.
#define BLK_SETTING_OVERTYPE 16U            // The input mode `overtype`.
#define BLK_SETTING_KEEPS_AUTO_SPACES 32U   // `trimAutoWhitespace` off.
#define BLK_SETTING_PASTE_INSERTS 64U       // `overtypeOnPaste` off.
#define BLK_SETTING_EMPTY_CUTS_NOTHING 128U // `emptySelectionClipboard` off.
#define BLK_SETTING_COMMENT_NO_SPACE 256U   // `comments.insertSpace` off.
#define BLK_SETTING_COMMENT_BLANKS 512U     // `comments.ignoreEmptyLines` off.
#define BLK_SETTING_READ_ONLY 1024U         // `readOnly`: commands that edit do nothing.
// `autoIndentOnPaste`: a paste with BLK_HOW_KEYBOARD is a sequence, the paste and then the
// indentation of what it wrote, as two groups of undo.
#define BLK_SETTING_PASTE_INDENTS 2048U
#define BLK_SETTING_PASTE_STRINGS_KEPT 4096U // `autoIndentOnPasteWithinString` off.
#define BLK_SETTING_TRIMS_ON_DELETE 8192U    // `trimWhitespaceOnDelete`.

// `autoIndent`.
#define BLK_INDENT_FULL 0U
#define BLK_INDENT_ADVANCED 1U
#define BLK_INDENT_BRACKETS 2U
#define BLK_INDENT_KEEP 3U
#define BLK_INDENT_NONE 4U

// `autoClosingBrackets`, `autoClosingQuotes` and `autoClosingComments`.
#define BLK_CLOSE_BY_LANGUAGE 0U
#define BLK_CLOSE_ALWAYS 1U
#define BLK_CLOSE_BEFORE_WHITESPACE 2U
#define BLK_CLOSE_NEVER 3U

// `autoClosingOvertype` and `autoClosingDelete`.
#define BLK_CLOSED_AUTO 0U
#define BLK_CLOSED_ALWAYS 1U
#define BLK_CLOSED_NEVER 2U

// `autoSurround`.
#define BLK_SURROUND_BY_LANGUAGE 0U
#define BLK_SURROUND_QUOTES 1U
#define BLK_SURROUND_BRACKETS 2U
#define BLK_SURROUND_NEVER 3U

// `multiCursorPaste`.
#define BLK_PASTE_SPREAD 0U
#define BLK_PASTE_FULL 1U

// `selectedTextMatchMode`: how the occurrences of a selection compare letters.
#define BLK_MATCH_FIND 0U     // `findOptions`: as find does.
#define BLK_MATCH_CASE 1U     // `caseSensitive`.
#define BLK_MATCH_ANY_CASE 2U // `caseInsensitive`.

typedef struct blk_editor_settings {
    uint32_t size;           // sizeof(blk_editor_settings)
    uint32_t flags;          // BLK_SETTING_...
    uint32_t tab_size;       // Zero is 4.
    uint32_t indent_size;    // Zero is the size of a tab.
    uint32_t cursors_limit;  // `multiCursorLimit`. Zero is 10,000.
    uint32_t page_size;      // Lines that a page moves. Zero is the one of its view, or one.
    uint32_t auto_indent;    // BLK_INDENT_...
    uint32_t close_brackets; // BLK_CLOSE_...
    uint32_t close_quotes;
    uint32_t close_comments;
    uint32_t overtype_closed; // BLK_CLOSED_...
    uint32_t delete_closed;
    uint32_t surround;    // BLK_SURROUND_...
    uint32_t multi_paste; // BLK_PASTE_...
    uint32_t match_mode;  // BLK_MATCH_...: `selectedTextMatchMode`.
    uint32_t reserved;    // Zero.
    // `wordSeparators`, of the app while the editor lives or until others are set. NULL for the
    // ones of Monaco.
    uint64_t word_separators_bytes;
    const uint8_t *word_separators;
    // For sorting lines, as `Intl.Collator`. NULL compares code points.
    blk_line_compare compare;
    void *compare_context;
} blk_editor_settings;

// Each limit is reserved when the editor is made. Zero is the usual one, and BLK_INVALID if one is
// above 1,073,741,822.
typedef struct blk_editor_options {
    uint32_t size;        // sizeof(blk_editor_options)
    uint32_t cursors_max; // 10,000.
    blk_allocator allocator;
    blk_document *document;       // `anchors_max` says the room that it needs.
    uint32_t edits_max;           // Of one command: 16,384.
    uint32_t text_bytes_max;      // That one command writes, besides the text of the app: 1 MiB.
    uint32_t undo_groups_max;     // 1,000.
    uint32_t undo_selections_max; // Kept before and after the groups of undo: 16,384.
    uint32_t line_bytes_max;      // Of a line that the rules of the language read: 64 KiB.
    uint32_t closed_max;          // Pairs that it closed and remembers: `cursors_max`, or 1,024.
    uint32_t compose_bytes_max;   // The lines of the cursors when a composition starts: 64 KiB.
    uint32_t sort_lines_max;      // That sorting lines looks at: 100,000.
    uint32_t cursor_undo_selections_max; // Of `cursorUndo` and of `cursorRedo`: 16,384.
    uint32_t find_bytes_max;             // Of the text that find or the occurrences search: 16 KiB.
    // Of a snippet, with all of its cursors and the ones inside of it: 65,536 texts, places and
    // variables, two at least, and 1 MiB of their text. Each place needs two anchors of the
    // document.
    uint32_t snippet_markers_max;
    uint32_t snippet_bytes_max;
    uint32_t snippet_edits_max;          // Of `blk_snippet`: 1,024.
    uint32_t linked_ranges_max;          // Of `blk_editor_link`: 1,024.
    const blk_editor_settings *settings; // Only read while it is made. NULL is the usual ones.
} blk_editor_options;

// **Allocates**, once. The editor has one cursor at the start of the text. `*editor` lives until it
// is destroyed, and its document longer.
blk_result blk_editor_create(const blk_editor_options *options, blk_editor **editor);

// Its anchors leave its document, and its memory goes back.
void blk_editor_destroy(blk_editor *editor);

// The document that it was made with.
blk_document *blk_editor_document(const blk_editor *editor);

// Something that is not of this header keeps the editor, as a window of `blinky_vim.h`, and it left
// it. Destroying the editor between both stops the program there, and not later, when somebody
// reads memory that went back. Each start has its end.
void blk_editor_use_start(blk_editor *editor);
void blk_editor_use_end(blk_editor *editor);

blk_result blk_editor_settings_set(blk_editor *editor, const blk_editor_settings *settings);
// The ones that it has now, as they were given: what was zero is zero. To change one of them, the
// app gets them, changes it and gives them back. The app fills `size` first.
blk_result blk_editor_settings_get(const blk_editor *editor, blk_editor_settings *settings);

// The language of its text, for words, indentation, pairs and comments. `languages` may be NULL
// for none, whatever `language` is, and else lives longer than the editor.
blk_result blk_editor_language_set(
    blk_editor *editor, const blk_languages *languages, uint32_t language);

// Whether the editor has the keyboard. Undo gives back the selections that it saved only then: what
// the editor takes back by itself, as a sequence that is cancelled, gives them always. Without it,
// a find that is revealed has what the occurrences search.
void blk_editor_focus_set(blk_editor *editor, uint32_t has_focus);

// The state of find, as `FindReplaceState` of Monaco: the find widget of the app changes it, and
// the occurrences of a selection (BLK_DO_ADD_NEXT_MATCH and the ones beside it) read it, and
// change its text and how its options look while they last.
#define BLK_FIND_TEXT 1U
#define BLK_FIND_REVEALED 2U
#define BLK_FIND_REGEX 4U
#define BLK_FIND_WHOLE_WORD 8U
#define BLK_FIND_MATCHING_CASE 16U

typedef struct blk_find {
    uint32_t size;   // sizeof(blk_find)
    uint32_t fields; // BLK_FIND_...: what a change gives. Reading gives them all.
    uint64_t text_bytes;
    const uint8_t *text;
    uint32_t is_revealed;
    uint32_t is_regex;
    uint32_t is_whole_word;
    uint32_t is_matching_case;
} blk_find;

// Changes the fields that `find` gives; the options look as they are again. BLK_LIMIT_REACHED if
// the text is longer than `find_bytes_max`, and nothing changes.
blk_result blk_editor_find_set(blk_editor *editor, const blk_find *find);

// What find has, with its options as they look. The text is valid until the editor changes.
blk_result blk_editor_find_get(blk_editor *editor, blk_find *find);

// Copies as many selections as fit, the main one first, and answers how many there are.
uint32_t blk_editor_selections(
    blk_editor *editor, blk_selection *selections, uint32_t selections_max);

// A part of the text.
typedef struct blk_range {
    uint64_t start;
    uint64_t end;
} blk_range;

// Lines from `start` up to the one before `end`. It is not a `blk_range`, so that nobody gives
// lines where bytes go.
typedef struct blk_line_range {
    uint32_t start;
    uint32_t end;
} blk_line_range;

// How many bytes the first word of a text has, wherever it is, or zero if there is none. The text
// is valid until it returns.
typedef uint64_t (*blk_first_word)(void *context, const uint8_t *text, uint64_t text_bytes);

// Linked editing: ranges with the same text, as the two names of an HTML tag, that change together.
// The app asks its language server for them, and gives them here instead of the ones before; none
// ends it, as Escape does. What this editor writes in the range of the cursor goes to the others,
// in the same step of undo.
//
// `first_word` is for the pattern that the server may send, and lives with `context` as long as the
// ranges; NULL takes the words of the language. When the range of the cursor is not one word any
// more, or the cursor leaves it, or there is another cursor, or something does not fit, they end.
// So they do when another change leaves one of them with a text that is not the one of the others.
// The app asks again when the cursor moves and there are none, and after any change of the text
// that was not made in the range of the cursor.
//
// BLK_NOTHING_TO_DO if the only cursor is not in one of them, and BLK_LIMIT_REACHED if there are
// more than `linked_ranges_max` or the document has no room for their anchors: there are none then.
// BLK_BUSY, and nothing changes, while a sequence is open.
blk_result blk_editor_link(blk_editor *editor, const blk_range *ranges, uint32_t ranges_count,
    blk_first_word first_word, void *context);

// Copies as many linked ranges as fit, the one of the cursor first, and answers how many there are.
// While a sequence is open the others may still have the text of before it.
uint32_t blk_editor_linked(blk_editor *editor, blk_range *ranges, uint32_t ranges_max);

// `getWordAtPosition`: the word at a place, or that ends there, as the language of the place says
// where words are. An app asks for it to rename or to look something up. BLK_NOTHING_TO_DO if there
// is none, and BLK_LIMIT_REACHED if the line is longer than `line_bytes_max`.
blk_result blk_editor_word(blk_editor *editor, uint64_t place, blk_range *word);

// `doubleClickSelectsBlock`: what a double click selects just inside of a bracket or of a quote,
// which is everything up to the other one, and may be empty. The brackets are the ones of
// `blk_editor_brackets_set`. BLK_NOTHING_TO_DO anywhere else, and then BLK_DO_WORD_SELECT is for
// that click.
blk_result blk_editor_block(blk_editor *editor, uint64_t place, blk_range *block);

// The indentation, in columns, that the rules of the language give to the line that starts if a
// line break goes in at `place`, with tabs of `tab_size` and levels of `indent_size`, up to 100.
// Zero is the one of the settings of the editor, but an indentation of zero with a tab size is one
// tab. Who writes the line itself may have other sizes than the editor. It is the one of Enter, for
// an app that writes the line break by itself, as the Vim module does, without what a rule writes
// after it, as the star of a comment. But where a tab is not as wide as a level, Enter takes each
// tab of the line for one level, as Monaco does: with tabs of 8 and levels of 4, after a tab and a
// bracket that opens, it writes 8 blanks, or two tabs. This is 12, one level more than what is
// seen. Between two brackets, where Enter writes two line breaks, it is the one of the bracket that
// closes. BLK_NOTHING_TO_DO if the language says nothing of that place: the line keeps the
// indentation of the one before. BLK_NEEDS_TOKENS as `blk_editor_do`, but not with
// BLK_HOW_WITHOUT_TOKENS in `flags`, which takes no other.
blk_result blk_editor_new_line_indent(blk_editor *editor, uint64_t place, uint32_t tab_size,
    uint32_t indent_size, uint32_t flags, uint32_t *columns);

// Between two brackets, or two tags, Enter writes two line breaks. These are the columns of the
// line of the cursor, which is inside, and of the one of the bracket that closes.
typedef struct blk_block_indent {
    uint32_t inside;
    uint32_t after;
} blk_block_indent;

// As `blk_editor_new_line_indent`. BLK_NOTHING_TO_DO where Enter writes one line break.
blk_result blk_editor_new_block_indent(blk_editor *editor, uint64_t place, uint32_t tab_size,
    uint32_t indent_size, uint32_t flags, blk_block_indent *indent);

// A part of what the selections copy. An empty one copies its line, once for all the ones there,
// with a line break after it that is not in the range, as the last line of a text has none. If
// another one has some text of that line, the empty one copies nothing, and BLK_DO_CUT leaves the
// rest there.
typedef struct blk_copied {
    uint64_t start;
    uint64_t end;
    uint32_t is_line;
    uint32_t reserved;
} blk_copied;

// What goes to the clipboard, in the order of the text: copies as many parts as fit, and answers
// how many there are. The clipboard has the parts with a line break between each two of them. For a
// paste, `texts` is each part if there are more than one, and BLK_HOW_WHOLE_LINE_TEXT says that
// one empty selection was all there was. With BLK_SETTING_EMPTY_CUTS_NOTHING, empty ones copy
// nothing.
uint32_t blk_editor_copied(blk_editor *editor, blk_copied *copied, uint32_t copied_max);

// `limit_full` of `blk_editor_answer`: which limit refused a command with BLK_LIMIT_REACHED. Only
// the first one that was found: with that one larger, there may be another.
#define BLK_FULL_NONE 0U             // It was refused by none, or it was done.
#define BLK_FULL_FIXED 1U            // The same for everybody, as the steps of a snippet.
#define BLK_FULL_TEXT 2U             // `text_bytes_max` of the document: see `missing_bytes`.
#define BLK_FULL_UNDO_STEPS 3U       // `undo_steps_max` of the document.
#define BLK_FULL_ANCHORS 4U          // `anchors_max` of the document.
#define BLK_FULL_EDITS 5U            // `edits_max` of the editor, as all of the next ones.
#define BLK_FULL_EDITS_TEXT 6U       // `text_bytes_max`.
#define BLK_FULL_LINE 7U             // `line_bytes_max`.
#define BLK_FULL_SORT_LINES 8U       // `sort_lines_max`.
#define BLK_FULL_FIND 9U             // `find_bytes_max`.
#define BLK_FULL_SNIPPET_MARKERS 10U // `snippet_markers_max`.
#define BLK_FULL_SNIPPET_BYTES 11U   // `snippet_bytes_max`.
#define BLK_FULL_SNIPPET_EDITS 12U   // `snippet_edits_max`.
#define BLK_FULL_OTHER_EDITS 13U     // `edits_max` of `blk_suggestions_options`.
#define BLK_FULL_AUTHOR 14U          // What `blk_document_author_set` gave has no room.

// What a command did.
typedef struct blk_editor_answer {
    uint32_t size;             // sizeof(blk_editor_answer)
    uint32_t cursors_left_out; // Over the limit of cursors.
    // With BLK_LIMIT_REACHED from the document, or BLK_SNAPSHOT_HOLDS_MEMORY: how much to reserve.
    // Zero if it is another limit, which `limit_full` says, and then more memory does not help.
    uint64_t missing_bytes;
    uint32_t undo_forgotten; // Of the document, as `blk_answer`.
    uint32_t is_almost_full;
    uint32_t line_needed; // With BLK_NEEDS_TOKENS: the line whose tokens were not ready.
    // 1 with BLK_NEEDS_TOKENS: the command is a sequence that stays open. Its first part changed
    // the text, and only BLK_DO_SEQUENCE_CONTINUE or BLK_DO_SEQUENCE_CANCEL end it.
    uint32_t is_open;
    // 1 when the find widget should show its options a moment (`highlightFindOptions`).
    uint32_t is_showing_find_options;
    // BLK_DO_TYPE with BLK_HOW_KEYBOARD is one command for each letter. If one is refused, the
    // bytes of the letters before it, which went in: the app types the rest, or not.
    uint32_t text_done;
    // The transforms of a snippet whose text does not fit. The rest of the command was done.
    uint32_t transforms_left_out;
    uint32_t reserved; // Zero.
    // 1 if the text is another one than before the call: `content` of `blk_document_info` changed.
    // Also when it is not BLK_OK, as after a part of a text that was typed.
    uint32_t is_edited;
    uint32_t limit_full; // With BLK_LIMIT_REACHED: BLK_FULL_..., which one. Else zero.
} blk_editor_answer;

// The selections, which have to be places of the text. `answer` may be NULL. BLK_BUSY, and nothing
// changes, while a sequence is open. The screen and the folds stay as they are: to go to a place,
// `blk_folds_reveal` and `blk_view_reveal` come after it.
blk_result blk_editor_select(
    blk_editor *editor, const blk_selection *selections, uint32_t count, blk_editor_answer *answer);

// The commands. Each one is a command of Monaco, which the comment names. BLK_DO_MOVE_TO is a
// click: from a place that is hidden the cursor goes to one that is seen, so `blk_editor_select` is
// what goes to any line. BLK_DO_COLUMN_SELECT starts a rectangle, and with BLK_HOW_CONTINUING goes
// on with it, as each move of the mouse does.
#define BLK_DO_MOVE_TO 0U           // `_moveTo`: the main cursor goes to `place`.
#define BLK_DO_LAST_MOVE_TO 1U      // `_lastCursorMoveToSelect`.
#define BLK_DO_LEFT 2U              // `cursorMove` left, `count` units of UTF-16.
#define BLK_DO_RIGHT 3U             // `cursorMove` right.
#define BLK_DO_LEFT_HALF 4U         // `cursorMove` left by half a line.
#define BLK_DO_RIGHT_HALF 5U        // `cursorMove` right by half a line.
#define BLK_DO_UP 6U                // `cursorMove` up, `count` lines.
#define BLK_DO_DOWN 7U              // `cursorMove` down.
#define BLK_DO_BLANK_BEFORE 8U      // `cursorMove` to `prevBlankLine`.
#define BLK_DO_BLANK_AFTER 9U       // `cursorMove` to `nextBlankLine`.
#define BLK_DO_ROW_START 10U        // `cursorMove` to `wrappedLineStart`.
#define BLK_DO_ROW_FIRST_TEXT 11U   // `wrappedLineFirstNonWhitespaceCharacter`.
#define BLK_DO_ROW_CENTER 12U       // `wrappedLineColumnCenter`.
#define BLK_DO_ROW_END 13U          // `wrappedLineEnd`.
#define BLK_DO_ROW_LAST_TEXT 14U    // `wrappedLineLastNonWhitespaceCharacter`.
#define BLK_DO_HOME 15U             // `cursorHome`.
#define BLK_DO_END 16U              // `cursorEnd`; with BLK_HOW_STICKY it stays at the ends.
#define BLK_DO_LINE_START 17U       // `cursorLineStart`.
#define BLK_DO_LINE_END 18U         // `cursorLineEnd`.
#define BLK_DO_TOP 19U              // `cursorTop`.
#define BLK_DO_BOTTOM 20U           // `cursorBottom`.
#define BLK_DO_SELECT_ALL 21U       // `SelectAll`.
#define BLK_DO_LINE_SELECT 22U      // `_lineSelect`, and `_lineSelectDrag` when selecting.
#define BLK_DO_LAST_LINE_SELECT 23U // `lastCursorLineSelect`.
#define BLK_DO_EXPAND_LINE 24U      // `expandLineSelection`.
#define BLK_DO_COLUMN_SELECT 25U    // `columnSelect`: from `visible` of the line of `place`.
#define BLK_DO_COLUMN_LEFT 26U      // `cursorColumnSelectLeft`.
#define BLK_DO_COLUMN_RIGHT 27U     // `cursorColumnSelectRight`.
#define BLK_DO_COLUMN_UP 28U        // `cursorColumnSelectUp`, a page with BLK_HOW_PAGED.
#define BLK_DO_COLUMN_DOWN 29U      // `cursorColumnSelectDown`.
#define BLK_DO_ADD_UP 30U           // `editor.action.insertCursorAbove`.
#define BLK_DO_ADD_DOWN 31U         // `editor.action.insertCursorBelow`.
#define BLK_DO_CREATE_CURSOR 32U    // `createCursor` at `place`.
#define BLK_DO_WORD_LEFT 33U        // `cursorWord*Left*`, by `way`: BLK_WORD_...
#define BLK_DO_WORD_RIGHT 34U       // `cursorWord*Right*`.
#define BLK_DO_WORD_SELECT 35U      // `_wordSelect`, and `_wordSelectDrag` when selecting.
#define BLK_DO_LAST_WORD_SELECT 36U // `lastCursorWordSelect`.
// `cancelSelection`. The Escape of Monaco is BLK_DO_ONE_CURSOR if there are several cursors, this
// if something is selected, and if not, nothing: both of them end the group of undo.
#define BLK_DO_CANCEL 37U
#define BLK_DO_ONE_CURSOR 38U   // `removeSecondaryCursors`.
#define BLK_DO_TYPE 39U         // `type`: `text`. Enter is `\n`: `blk_document_edit` says why.
#define BLK_DO_DELETE_LEFT 40U  // `deleteLeft`.
#define BLK_DO_DELETE_RIGHT 41U // `deleteRight`.
// `paste`: `text`. And also `texts` if several selections copied it: they are used if there is one
// for each cursor, and if not, `text` has all of them, with a line break between each two.
#define BLK_DO_PASTE 42U
#define BLK_DO_CUT 43U     // `cut`.
#define BLK_DO_TAB 44U     // `tab`.
#define BLK_DO_OUTDENT 45U // `outdent`. Each line once, whatever cursors it has.
#define BLK_DO_INDENT 46U  // `editor.action.indentLines`. The same.
// What an input method writes letter by letter. The start and the end have BLK_HOW_KEYBOARD, or
// what is done when a word is typed, as closing a pair, is not done at the end. A cursor with a
// selection is left as it is by a BLK_DO_COMPOSE that edits: the first letters go over it with
// BLK_DO_TYPE. Without `text`, `units_before` and `units_after` it only moves the cursors by
// `units_moved`, and then every one of them loses its selection.
#define BLK_DO_COMPOSE_START 47U     // `startComposition`.
#define BLK_DO_COMPOSE 48U           // `compositionType`: `text` in place of units around.
#define BLK_DO_COMPOSE_END 49U       // `endComposition`.
#define BLK_DO_WORD_DELETE_LEFT 50U  // `deleteWord*Left`, by `way`.
#define BLK_DO_WORD_DELETE_RIGHT 51U // `deleteWord*Right`.
#define BLK_DO_DELETE_WORD 52U       // `deleteInsideWord`.
#define BLK_DO_COPY_LINES 53U        // `editor.action.copyLines*Action`.
#define BLK_DO_DUPLICATE 54U         // `editor.action.duplicateSelection`: a line once.
#define BLK_DO_MOVE_LINES 55U        // `editor.action.moveLines*Action`.
#define BLK_DO_SORT_LINES 56U        // `editor.action.sortLines*`.
#define BLK_DO_DELETE_DUPLICATES 57U // `editor.action.removeDuplicateLines`.
#define BLK_DO_REVERSE_LINES 58U     // `editor.action.reverseLines`.
#define BLK_DO_DELETE_LINES 59U      // `editor.action.deleteLines`.
#define BLK_DO_LINE_BEFORE 60U       // `editor.action.insertLineBefore`.
#define BLK_DO_LINE_AFTER 61U        // `editor.action.insertLineAfter`.
#define BLK_DO_DELETE_ALL_LEFT 62U   // `deleteAllLeft`.
#define BLK_DO_DELETE_ALL_RIGHT 63U  // `deleteAllRight`.
#define BLK_DO_JOIN_LINES 64U        // `editor.action.joinLines`.
#define BLK_DO_TRANSPOSE 65U         // `editor.action.transpose`.
#define BLK_DO_CARET_LEFT 66U        // `editor.action.moveCarretLeftAction`.
#define BLK_DO_CARET_RIGHT 67U       // `editor.action.moveCarretRightAction`.
#define BLK_DO_TRANSPOSE_LETTERS 68U // `editor.action.transposeLetters`.
#define BLK_DO_CASE 69U              // `editor.action.transformTo*`, by `way`: BLK_CASE_...
#define BLK_DO_LINE_COMMENT 70U      // The line comments, by `way`: BLK_COMMENT_...
#define BLK_DO_BLOCK_COMMENT 71U     // `editor.action.blockComment`.
#define BLK_DO_TRIM_WHITESPACE 72U   // `editor.action.trimTrailingWhitespace`.
#define BLK_DO_CURSOR_UNDO 73U       // `cursorUndo`.
#define BLK_DO_CURSOR_REDO 74U       // `cursorRedo`.
#define BLK_DO_UNDO 75U              // `undo`.
#define BLK_DO_REDO 76U              // `redo`.
// The indentation of the whole text, kept to the first selection. The app changes its setting.
#define BLK_DO_INDENTATION_TO_SPACES 77U // `editor.action.indentationToSpaces`.
#define BLK_DO_INDENTATION_TO_TABS 78U   // `editor.action.indentationToTabs`.
// By the indentation rules of the language, in one group of undo. BLK_NEEDS_TOKENS as typing.
#define BLK_DO_REINDENT 79U          // `editor.action.reindentlines`: all the lines.
#define BLK_DO_REINDENT_SELECTED 80U // `editor.action.reindentselectedlines`.
// The end of a sequence that answered BLK_NEEDS_TOKENS with `is_open`: the rest of it, now
// that the tokens are ready or with BLK_HOW_WITHOUT_TOKENS, or undo of all of it. Until then the
// editor answers BLK_BUSY to any other command, and its document to whatever would change it. So
// does what works for that editor and has to read its cursors or to write: links, proposals,
// suggestions, arguments, folds, hints and formats. Both of these work also if the editor became
// read-only while the sequence waited.
#define BLK_DO_SEQUENCE_CONTINUE 81U
#define BLK_DO_SEQUENCE_CANCEL 82U
// The occurrences of the selection, or of the word at the caret, or of what find searches when it
// has the focus. They select only; BLK_UNSUPPORTED for the regular expressions of find. For one
// without special letters, as `foo`, only selecting all of them says so.
#define BLK_DO_ADD_NEXT_MATCH 83U      // `editor.action.addSelectionToNextFindMatch` (Ctrl+D).
#define BLK_DO_ADD_PREVIOUS_MATCH 84U  // `editor.action.addSelectionToPreviousFindMatch`.
#define BLK_DO_MOVE_NEXT_MATCH 85U     // `editor.action.moveSelectionToNextFindMatch`.
#define BLK_DO_MOVE_PREVIOUS_MATCH 86U // `editor.action.moveSelectionToPreviousFindMatch`.
// `editor.action.selectHighlights`. BLK_UNSUPPORTED if it is for a find with a pattern: then the
// box of find does it, with BLK_FINDING_SELECT_ALL.
#define BLK_DO_SELECT_MATCHES 87U
// The snippet that `blk_editor_snippet` left open. BLK_NOTHING_TO_DO if there is none.
#define BLK_DO_SNIPPET_NEXT 88U     // `jumpToNextSnippetPlaceholder`.
#define BLK_DO_SNIPPET_PREVIOUS 89U // `jumpToPrevSnippetPlaceholder`.
#define BLK_DO_SNIPPET_FINISH 90U   // `SnippetController2.finish`: to the last place.
#define BLK_DO_SNIPPET_LEAVE 91U    // `leaveSnippet`: only the main cursor stays.
// The mark of a selection: a place that follows the text. BLK_NOTHING_TO_DO if there is none. It
// is one anchor of the document, and BLK_LIMIT_REACHED says that there was no room for it.
#define BLK_DO_MARK_SET 92U    // `editor.action.setSelectionAnchor`: at the main cursor.
#define BLK_DO_MARK_GO 93U     // `editor.action.goToSelectionAnchor`.
#define BLK_DO_MARK_SELECT 94U // `editor.action.selectFromAnchorToCursor`: the mark goes.
#define BLK_DO_MARK_CANCEL 95U // `editor.action.cancelSelectionAnchor`.
// The mouse over text that is selected. With the button down there, the app waits: if it moves, it
// drags the text, and BLK_DO_DROP does the rest when the button goes up. If not, it was a click.
#define BLK_DO_DROP_NOTHING 96U // The click, at `place`; with BLK_HOW_SELECTING if Shift is down.
#define BLK_DO_DROP 97U         // `DragAndDropCommand`: the selection at `from` goes to `place`.
// The next value of the main selection, or of the word there: a number, `true`, `public`...
#define BLK_DO_VALUE_PREVIOUS 98U  // `editor.action.inPlaceReplace.up`.
#define BLK_DO_VALUE_NEXT 99U      // `editor.action.inPlaceReplace.down`.
#define BLK_DO_FINAL_BREAK 100U    // `editor.action.insertFinalNewLine`.
#define BLK_DO_UNUSUAL_BREAKS 101U // `removeUnusualLineTerminators`: U+2028 and U+2029 go.

// These read the brackets of `blk_editor_brackets_set`, and without them there is nothing to do.
// Lines that nobody read yet are read first.
#define BLK_DO_BRACKET_JUMP 102U          // `editor.action.jumpToBracket`: to the other one.
#define BLK_DO_BRACKET_SELECT 103U        // `editor.action.selectToBracket`.
#define BLK_DO_BRACKET_SELECT_INSIDE 104U // The same without the brackets.
#define BLK_DO_BRACKET_REMOVE 105U        // `editor.action.removeBrackets`: both of the pair.
// These need `blk_editor_growing_set`, and without it there is nothing to do.
#define BLK_DO_GROW 106U   // `editor.action.smartSelect.expand`.
#define BLK_DO_SHRINK 107U // `editor.action.smartSelect.shrink`.
// Cursors in other lines. As many as fit, from the closest line to the farthest one.
#define BLK_DO_ADD_LINE_ENDS 108U // `editor.action.insertCursorAtEndOfEachLineSelected`.
#define BLK_DO_ADD_TO_BOTTOM 109U // `editor.action.addCursorsToBottom`.
#define BLK_DO_ADD_TO_TOP 110U    // `editor.action.addCursorsToTop`.
// Another cursor is the main one, in the order in which they were made.
#define BLK_DO_NEXT_CURSOR 111U     // `editor.action.focusNextCursor`.
#define BLK_DO_PREVIOUS_CURSOR 112U // `editor.action.focusPreviousCursor`.
#define BLK_DO_LINE_BREAK 113U      // `lineBreakInsert`: Enter, and the cursor stays before it.

// How a command goes.
#define BLK_HOW_SELECTING 1U        // It selects as it moves.
#define BLK_HOW_STICKY 2U           // BLK_DO_END keeps the cursor at the ends of the lines.
#define BLK_HOW_PAGED 4U            // Up and down go by pages.
#define BLK_HOW_WHOLE_LINE 8U       // BLK_DO_CREATE_CURSOR selects a line.
#define BLK_HOW_CONTINUING 16U      // Column selection goes on from the last one.
#define BLK_HOW_KEYBOARD 32U        // Typed, so Enter, brackets and quotes do more.
#define BLK_HOW_WHOLE_LINE_TEXT 64U // `pasteOnNewLine`: a line copied without a selection.
#define BLK_HOW_BLOCK 128U          // The pasted text was a column selection.
#define BLK_HOW_SPACING 256U        // `whitespaceHeuristics` of deleting words.
#define BLK_HOW_WORD_ONLY 512U      // `onlyWord` of `deleteInsideWord`.
#define BLK_HOW_DOWN 1024U          // Lines go down, or sort descending.
#define BLK_HOW_AUTO_SAVE 2048U     // `reason: 'auto-save'` of trimming.
// After BLK_NEEDS_TOKENS: it goes on as Monaco does with a line that is too far to colour. Enter
// keeps the indentation, and pairs do not close.
#define BLK_HOW_WITHOUT_TOKENS 4096U
#define BLK_HOW_COPYING 8192U // BLK_DO_DROP leaves the text also where it was.
// `files.trimTrailingWhitespaceInRegexAndStrings` when it is false: trimming leaves the blanks at
// the end of a line in a string or a regex. It needs the tokens of the lines that end in blanks.
#define BLK_HOW_KEEPING_STRINGS 16384U

// The ways of words.
#define BLK_WORD_START 0U
#define BLK_WORD_START_FAST 1U
#define BLK_WORD_END 2U
#define BLK_WORD_ACCESSIBLE 3U
#define BLK_WORD_PART 4U

// The ways of cases.
#define BLK_CASE_UPPER 0U
#define BLK_CASE_LOWER 1U
#define BLK_CASE_TITLE 2U
#define BLK_CASE_SNAKE 3U
#define BLK_CASE_CAMEL 4U
#define BLK_CASE_PASCAL 5U
#define BLK_CASE_KEBAB 6U

// The ways of line comments.
#define BLK_COMMENT_TOGGLE 0U
#define BLK_COMMENT_ADD 1U
#define BLK_COMMENT_REMOVE 2U

// A text of the app, until the call returns. It has at most 2 GiB. If it is to be written in a
// document, it is not one that `blk_text_chunk` gives of that same document, as in `blk_edit`: the
// app gives a copy, or it may be BLK_INVALID.
typedef struct blk_piece {
    const uint8_t *text;
    uint64_t text_bytes;
} blk_piece;

typedef struct blk_editor_command {
    uint32_t size;  // sizeof(blk_editor_command)
    uint32_t kind;  // BLK_DO_...
    uint32_t flags; // BLK_HOW_...
    uint32_t count; // Of units or lines. Zero is one.
    uint64_t place; // Where the mouse is: a place of the text.
    uint64_t from;  // Of BLK_DO_DROP: where the button went down.
    uint64_t text_bytes;
    uint32_t visible; // The visible column of the mouse, for column selection.
    uint32_t way;     // Of words, cases or comments, by the command.
    uint32_t texts_count;
    uint32_t units_before;  // `replacePrevCharCnt` of a composition, in units of UTF-16.
    uint32_t units_after;   // `replaceNextCharCnt`.
    int32_t units_moved;    // `positionDelta`: where the cursor ends, from the end of the text.
    uint32_t aside;         // Of `place`, as `blk_view_hit` gives it. Zero without a view.
    uint32_t reserved;      // Zero.
    const uint8_t *text;    // As a `blk_piece`. It may be NULL if it has no bytes.
    const blk_piece *texts; // `multicursorText`: one for each selection, or NULL.
} blk_editor_command;

// BLK_NOTHING_TO_DO when there was nothing to do, as undo without a step, or a command that edits
// in a read-only editor. BLK_INVALID when the edits of two cursors overlap, as when two of them
// change the case of one word. BLK_NEEDS_TOKENS when the tokens of a line that it reads are not
// ready: the app colours more lines and calls it again, or calls it with BLK_HOW_WITHOUT_TOKENS.
// BLK_NEEDS_WIDTHS as `blk_view_frame`, when it moves the cursors of an editor with a view. Any
// result but BLK_OK changed nothing, except what `is_open` and `text_done` say. `answer` may be
// NULL.
blk_result blk_editor_do(
    blk_editor *editor, const blk_editor_command *command, blk_editor_answer *answer);

// What a letter does with the pairs of the language, for an app that writes it by itself.
#define BLK_PAIR_DOES_NOTHING 0U // It is only a letter.
#define BLK_PAIR_CLOSES 1U       // `close` goes after it, and the cursor between both.
#define BLK_PAIR_GOES_OVER 2U    // The same letter is there, and the cursor goes after it.

// What BLK_DO_TYPE would do with `letter`, which is one, with the only cursor at `place`: by the
// settings of the editor, and with its pairs. `close` is of the languages of the editor.
// BLK_NEEDS_TOKENS as `blk_editor_do`, but not with BLK_HOW_WITHOUT_TOKENS in `flags`, which takes
// no other. An app that closes a pair says it with `blk_editor_pair_closed`.
blk_result blk_editor_pair_typed(blk_editor *editor, uint64_t place, blk_piece letter,
    uint32_t flags, uint32_t *does, blk_piece *close);

// The two letters of a pair, if deleting the one before `place` deletes both. If not,
// BLK_NOTHING_TO_DO.
blk_result blk_editor_pair_deleted(blk_editor *editor, uint64_t place, blk_range *pair);

// The app wrote a pair, and what closes it starts at `place`. From then on it is as one that the
// editor closed: typing what closes it goes over it, and deleting what opens it deletes both, as
// long as the cursor stays inside. So the cursor goes there before, with `blk_editor_select`.
// BLK_BUSY while a sequence is open, and BLK_INVALID if `place` is not inside of the pair, or if
// the pair is not in one line.
blk_result blk_editor_pair_closed(blk_editor *editor, uint64_t place, blk_range pair);

// How many of them the editor remembers, its own ones too. It forgets a pair when a cursor is not
// inside. So with zero, an app that writes the letters by itself may leave the cursor of the editor
// where it was until it has written them all.
uint32_t blk_editor_pairs_count(const blk_editor *editor);

// What the app does before it runs the command again.
#define BLK_NEXT_END 0U     // Nothing goes next: the result says how it went.
#define BLK_NEXT_WIDTHS 1U  // Gives the widths of `blk_view_widths_missing`.
#define BLK_NEXT_COLOURS 2U // Colours more lines, up to `line_needed`, or stops waiting for them.
#define BLK_NEXT_ROOM 3U    // Reserves `missing_bytes` or more, or leaves it.

// After `blk_editor_do`: changes the command to the one that goes next, and says BLK_NEXT_... An
// app has a loop around both, until BLK_NEXT_END. What is left is only the text after `text_done`,
// and after `is_open` it is BLK_DO_SEQUENCE_CONTINUE. The app decides how long a key waits: when it
// does not wait for colours any more, it adds BLK_HOW_WITHOUT_TOKENS to `flags`.
uint32_t blk_editor_command_next(
    blk_editor_command *command, blk_result result, const blk_editor_answer *answer);

// Edits of the app or of a server, as `executeEdits` of Monaco, in any order and with the places of
// the text as it is now. They are one step of undo, and each cursor goes with its text. With
// `blk_document_edit` it does too, but only from here does undo give back the cursors that there
// were, to an editor with the focus (`blk_editor_focus_set`).
//
// BLK_INVALID if two of them overlap, or if a text is one of the same document. BLK_NOTHING_TO_DO
// if they change nothing, or if the editor is read-only: then an app uses `blk_document_edit`.
// BLK_LIMIT_REACHED with more than `edits_max` of the editor. BLK_BUSY while a sequence waits. With
// any result but BLK_OK, the text is as it was. `answer` may be NULL.
blk_result blk_editor_edit(
    blk_editor *editor, const blk_edit *edits, uint32_t count, blk_editor_answer *answer);

// A text that somebody types with the keyboard and that the app writes by itself, with
// `blk_document_edit` and `blk_editor_select`, as `blinky_vim` does in Insert mode. What it does
// between the two calls is for the proposals, the arguments and the format what BLK_DO_TYPE with
// BLK_HOW_KEYBOARD is, and with an empty text what BLK_DO_DELETE_LEFT is. As there, a proposal that
// `text` accepts goes in first. Whoever starts it ends it: until then they hear nothing. BLK_BUSY
// if it had started, or while a sequence is open.
blk_result blk_editor_typing_start(blk_editor *editor, blk_piece text);
void blk_editor_typing_end(blk_editor *editor);

// How a snippet goes in.
#define BLK_SNIPPET_KEEPING_BLANKS 1U  // Not `adjustWhitespace`: its lines are not indented.
#define BLK_SNIPPET_JOINED_TO_LAST 2U  // Not `undoStopBefore`.
#define BLK_SNIPPET_JOINED_TO_NEXT 4U  // Not `undoStopAfter`.
#define BLK_SNIPPET_HAS_TIME 8U        // `time_ms` and `offset_minutes` are known.
#define BLK_SNIPPET_HAS_RANDOM 16U     // `random_first` and `random_second` are.
#define BLK_SNIPPET_WINDOWS_PATHS 32U  // The paths have `\` and letters of drives.
#define BLK_SNIPPET_WITHOUT_TOKENS 64U // As BLK_HOW_WITHOUT_TOKENS.

// `keepWhitespace` of an edit.
#define BLK_BLANKS_USUAL 0U // As the snippet.
#define BLK_BLANKS_ADJUSTED 1U
#define BLK_BLANKS_KEPT 2U

// `ISnippetEdit`: a template in place of a range.
typedef struct blk_snippet_edit {
    uint64_t start;
    uint64_t end;
    blk_piece text;
    uint32_t blanks;   // BLK_BLANKS_...
    uint32_t reserved; // Zero.
} blk_snippet_edit;

// A template of VS Code and TextMate for every cursor, or edits that are one snippet together
// (`SnippetController2.insert` and `apply`). What only the app knows is for its variables: a piece
// without a text is not known, and its variable is worth what the template has inside of it.
typedef struct blk_snippet {
    uint32_t size;  // sizeof(blk_snippet)
    uint32_t flags; // BLK_SNIPPET_...
    blk_piece text;
    const blk_snippet_edit *edits; // None for `text`. Without a text, NULL is an empty one.
    uint32_t edits_count;
    uint32_t units_before;  // `overwriteBefore` of each cursor, in units of UTF-16.
    uint32_t units_after;   // `overwriteAfter`.
    int32_t offset_minutes; // From the local time to UTC, as `getTimezoneOffset`.
    int64_t time_ms;        // Since 1970, in UTC.
    uint64_t random_first;  // Any two numbers, others for each snippet: `RANDOM` and `UUID`.
    uint64_t random_second;
    blk_piece path;             // `TM_FILEPATH`, and the names in it.
    blk_piece relative_path;    // `RELATIVE_FILEPATH`.
    blk_piece workspace_name;   // `WORKSPACE_NAME`.
    blk_piece workspace_folder; // `WORKSPACE_FOLDER`.
    blk_piece clipboard;        // `CLIPBOARD`.
    blk_piece timezone;         // `CURRENT_TIMEZONE_NAME`.
} blk_snippet;

// Writes a snippet and goes to its first place. It stays open until the last place, until a
// selection leaves the places, until undo takes it out, or until BLK_DO_SNIPPET_LEAVE. A template
// goes inside of the snippet that is open. BLK_INVALID if two edits overlap; BLK_UNSUPPORTED for a
// pattern that only JavaScript has; and BLK_LIMIT_REACHED if it does not fit, also for a pattern
// that is too large. Nothing changes then.
// BLK_NOTHING_TO_DO for a list without edits.
// The transforms of the place that it leaves are apart: `transforms_left_out`. `answer` may be
// NULL.
blk_result blk_editor_snippet(
    blk_editor *editor, const blk_snippet *snippet, blk_editor_answer *answer);

// The snippet that is open: `inSnippetMode`, `hasPrevTabstop` and `hasNextTabstop` of Monaco, and
// the choice at its active place, if it has options.
typedef struct blk_snippet_state {
    uint32_t size; // sizeof(blk_snippet_state)
    uint32_t is_open;
    uint32_t has_previous;
    uint32_t has_next;
    uint32_t options_count;
    uint32_t reserved;
    uint64_t choice_start;
    uint64_t choice_end;
} blk_snippet_state;

blk_result blk_editor_snippet_state(blk_editor *editor, blk_snippet_state *state);

// One option of that choice. Its text is valid until the editor changes. BLK_INVALID if there is no
// such option, or no choice there.
blk_result blk_editor_snippet_option(blk_editor *editor, uint32_t index, blk_piece *option);

// The colours of the lines of a document, for the commands that read tokens: the state of Monarch
// before each line, and up to which line it is right. The editors of that document share it, and it
// follows every change, whoever makes it. Without colours, nor tokens of the app, a command reads
// no tokens.
typedef struct blk_document_colours blk_document_colours;

typedef struct blk_document_colours_options {
    uint32_t size;          // sizeof(blk_document_colours_options)
    uint32_t lines_max;     // Lines after it are plain. Zero is one for each 8 bytes of room, and
                            // 1,000. `blk_document_reserve` adds more, here and in the two below.
    uint32_t command_lines; // That one command may colour: 1,000.
    uint32_t language;      // Or BLK_LANGUAGE_UNKNOWN.
    blk_allocator allocator;
    const blk_languages *languages; // They live longer. Or NULL: every line is plain.
    blk_document *document;         // It lives longer.
} blk_document_colours_options;

// **Allocates**, once, 2.5 MiB and 4 bytes for each line. `*colours` lives until it is destroyed.
// BLK_LIMIT_REACHED if too many objects follow the document: `BLK_FOLLOWERS_MAX`.
blk_result blk_document_colours_create(
    const blk_document_colours_options *options, blk_document_colours **colours);

// The editors that use them leave them first.
void blk_document_colours_destroy(blk_document_colours *colours);

// Another language of the same ones, or the same one again, from the start of the text.
// `editor.action.forceRetokenize` is this, and then `blk_document_colours_run` with all the lines.
blk_result blk_document_colours_language_set(blk_document_colours *colours, uint32_t language);

// Colours up to `lines` more lines. A long one counts as one more for each 256 bytes that it has,
// so a number of lines takes more or less the same time in any text: here, in `command_lines`, and
// in `colour_lines` of a view. At least one is coloured, if `lines` is not zero. 1 when every line
// is right, as Monaco after the tokenizer ends, or when the next ones have no room.
uint32_t blk_document_colours_run(blk_document_colours *colours, uint32_t lines);

typedef struct blk_document_colours_info {
    uint32_t size;        // sizeof(blk_document_colours_info)
    uint32_t lines_known; // The colours of these lines, the first ones, are right.
    uint32_t lines_max;   // The lines after these ones are plain: they have no room.
    uint32_t is_full;     // 1 if the text has more lines than that.
} blk_document_colours_info;

blk_result blk_document_colours_info_get(
    blk_document_colours *colours, blk_document_colours_info *info);

// The colours that the commands of an editor read, of the same document. NULL for none.
blk_result blk_editor_colours_set(blk_editor *editor, blk_document_colours *colours);

// The type of a token of a frame, as `keyword.js`, which says its colour. It is valid until the
// next frame.
blk_result blk_document_colours_type(
    const blk_document_colours *colours, uint32_t type, const uint8_t **name, uint64_t *name_bytes);

// Brackets ----------------------------------------------------------------------------------------

// The brackets of a document, and which ones are pairs. The editors and the views of that document
// share them, if they have the same `tab_size`: the guides have the one of the last editor that
// took them or changed its settings. An editor with another size needs its own, with its own
// colours. With them, what is typed never reads the text from its start to find a bracket, and a
// view can paint each pair by how deep it is.
typedef struct blk_document_brackets blk_document_brackets;

typedef struct blk_document_brackets_options {
    uint32_t size;         // sizeof(blk_document_brackets_options)
    uint32_t brackets_max; // Zero is one for each 10 bytes of room, and 1,000.
    blk_allocator allocator;
    // The ones in strings and comments are not brackets, and the language is the one of the
    // colours. They live longer, and only one object reads them. Or NULL.
    blk_document_colours *colours;
    const blk_languages *languages; // Without colours. They live longer. Or NULL.
    blk_document *document;         // It lives longer.
    uint32_t language;              // Without colours. Or BLK_LANGUAGE_UNKNOWN: it has none.
    uint32_t reserved;
} blk_document_brackets_options;

// **Allocates**, once, up to 14 bytes for each one of `brackets_max`, and 240 KB. BLK_BUSY if the
// colours have others, and BLK_LIMIT_REACHED if too many objects follow the document.
blk_result blk_document_brackets_create(
    const blk_document_brackets_options *options, blk_document_brackets **brackets);

// The editors that use them leave them first.
void blk_document_brackets_destroy(blk_document_brackets *brackets);

// Reads up to `lines` lines more. 1 when there is nothing left to read. It is called after each
// change of the text and after `blk_document_colours_run`, and a first time before the colours: a
// line without them is read much faster, and then its colours correct it. An edit that brings more
// than 1,024 lines leaves the ones from there on to be read by this, unless they are 4,096 at most
// and there is more text than that below them.
// After a command in thousands of lines these are the first ones that it reads. If more than
// `lines` wait, and hundreds of them for their colours, it colours so many instead, which gives
// their brackets too. A question, or a command that needs the brackets, reads all of them at once.
uint32_t blk_document_brackets_run(blk_document_brackets *brackets, uint32_t lines);

typedef struct blk_document_brackets_info {
    uint32_t size;        // sizeof(blk_document_brackets_info)
    uint32_t lines_known; // The brackets of these lines, the first ones, are known.
    uint64_t version;     // It goes up when some bracket or some pair may be another one.
    uint32_t is_full;     // 1 if the ones of the next lines have no room.
    uint32_t reserved;
} blk_document_brackets_info;

blk_result blk_document_brackets_info_get(
    const blk_document_brackets *brackets, blk_document_brackets_info *info);

typedef struct blk_bracket_pair {
    blk_range open;
    blk_range close;     // Empty, at `end`, if nothing closes it.
    uint64_t end;        // Where the pair ends: with no closing one, with the pair around it.
    uint32_t level;      // How many pairs are around it.
    uint32_t level_same; // How many of those open with the same text.
    uint32_t is_closed;
    uint32_t reserved;
} blk_bracket_pair;

#define BLK_BRACKET_BESIDE 0U    // `matchBracket`: a closed one, with a bracket at the place.
#define BLK_BRACKET_ENCLOSING 1U // `findEnclosingBrackets`: the closest closed one around it.
#define BLK_BRACKET_AROUND 2U    // The closest one around it, also if nothing closes it.

// A pair of a place. BLK_NOTHING_TO_DO if there is none in the lines that are known.
blk_result blk_document_brackets_pair(
    blk_document_brackets *brackets, uint32_t how, uint64_t place, blk_bracket_pair *pair);

// The bracket of the text after a place, or before it if `is_back`. BLK_NOTHING_TO_DO if there is
// none in the lines that are known.
blk_result blk_document_brackets_next(
    blk_document_brackets *brackets, uint64_t place, uint32_t is_back, blk_range *bracket);

// The brackets of its document that an editor uses, or NULL for none. Its `tabSize` is the one of
// their guides. NULL before they are destroyed.
blk_result blk_editor_brackets_set(blk_editor *editor, blk_document_brackets *brackets);

// Tokens of the app -------------------------------------------------------------------------------

// An app with its own lexer says here what the colours of a document would say: which parts of each
// line are comments, strings or regular expressions. The commands and the brackets read it, and
// nothing is painted with it: `blk_given` does that.
#define BLK_CODE_PLAIN 0U
#define BLK_CODE_COMMENT 1U
#define BLK_CODE_STRING 2U
#define BLK_CODE_REGEX 3U

#define BLK_LANGUAGE_OF_TEXT 0xFFFFFFFFU // The one of the editor or of the brackets.

// From here to the next one, or to the end of the line.
typedef struct blk_code_token {
    // A byte of its line where a letter starts, or its end. It is 0 for the first one of a line.
    uint32_t start;
    // BLK_LANGUAGE_OF_TEXT, or another one of the same `blk_languages`, or BLK_LANGUAGE_UNKNOWN
    // for one that is not in them: there the commands have no comments, brackets or rules.
    uint32_t language;
    uint32_t kind;         // BLK_CODE_...
    uint32_t type;         // Zero.
    uint32_t has_brackets; // 1 if the brackets in it are brackets, for plain code. It is the usual.
} blk_code_token;

// The kind that a letter would have if it were inserted in a place.
typedef struct blk_code_inserted {
    uint32_t line;
    uint32_t column; // In bytes.
    uint32_t letter; // A code point.
    uint32_t kind;   // BLK_CODE_...
} blk_code_inserted;

// The arrays are of the app, and nobody copies them. They stay as they are until the text changes,
// or until the app gives others or takes these out: after that nobody reads them.
typedef struct blk_code_tokens {
    uint32_t size;        // sizeof(blk_code_tokens)
    uint32_t lines_count; // The lines from here on are not ready.
    uint64_t version; // Of the document. After an edit, no line is ready until there are others.
    const blk_code_token *tokens; // Of every line, one after another.
    // `lines_count + 1` of them: the line L has the tokens from `line_first[L]` to before
    // `line_first[L + 1]`. A line without any is not ready: an empty line has one too.
    const uint32_t *line_first;
    const blk_code_inserted *inserted; // What commands asked for (`blk_editor_tokens_need`).
    uint32_t tokens_count;
    uint32_t inserted_count;
} blk_code_tokens;

// The tokens that the commands of an editor read, in the place of its colours, or NULL for none.
// They are checked, all of them: BLK_INVALID, and nothing changes, if the version is not the one of
// the text, if something is out of its place, or if the editor does not have a language. A command
// that needs a line that is not ready answers BLK_NEEDS_TOKENS. `blk_editor_language_set` leaves
// every line not ready.
blk_result blk_editor_tokens_set(blk_editor *editor, const blk_code_tokens *tokens);

typedef struct blk_code_need {
    uint32_t size; // sizeof(blk_code_need)
    uint32_t line;
    uint32_t column; // With a letter, where it would go.
    uint32_t letter; // A code point: its kind goes in `inserted`. Or 0: the tokens of the line.
} blk_code_need;

// What the last command that answered BLK_NEEDS_TOKENS asked for. The app adds it to what it gave,
// and calls the command again. With many cursors, each one may ask for the same letter in its own
// place, and the app may give all of them at once. BLK_NOTHING_TO_DO if the text changed since.
blk_result blk_editor_tokens_need(blk_editor *editor, blk_code_need *need);

// The same tokens for the brackets of a document that were made without colours: with them it is
// BLK_INVALID. The lines from `line_start` to before `line_end` have other tokens than before, or
// have them for the first time; the ones that an edit touched need not be there. Each line is
// compared with the same line before the edits, which `blk_document_changes` tells: several edits
// move the lines by different numbers. Telling more lines is right too. The first time,
// and with NULL, every line is read again. `blk_document_brackets_run` goes after it. Until a line
// has tokens it is plain, and until there are tokens for an edit no line more is read. Typing finds
// a bracket in them, and not from the start of the text, if the editor has the same `tokens`.
blk_result blk_document_brackets_tokens_set(blk_document_brackets *brackets,
    const blk_code_tokens *tokens, uint32_t line_start, uint32_t line_end);

// Decorations -------------------------------------------------------------------------------------

// Two numbers of something that was added: a decoration, a hint, a zone. One that was removed is
// never the same as another one.
typedef struct blk_mark {
    uint32_t index;
    uint32_t age;
} blk_mark;

// What a mark does when something is written just at its ends. Without these, both ends stay before
// it: the mark grows at its start. `stickiness` of Monaco.
#define BLK_MARK_START_AFTER 1U // Its start goes after the new text.
#define BLK_MARK_END_AFTER 2U   // Its end goes after it, so the mark grows.
#define BLK_MARK_COLLAPSES 4U   // When all of it is replaced, it stays empty.

// What a decoration paints. In Monaco each of these is the name of a class.
#define BLK_PAINT_TEXT 1U         // The letters: `inlineClassName`.
#define BLK_PAINT_BACK 2U         // A box behind or over them: `className`.
#define BLK_PAINT_BLOCK 4U        // One box for all its rows: `blockClassName`.
#define BLK_PAINT_BEFORE 8U       // Something before it: `beforeContentClassName`.
#define BLK_PAINT_AFTER 16U       // `afterContentClassName`.
#define BLK_PAINT_GLYPH 32U       // `glyphMarginClassName`.
#define BLK_PAINT_LINES 64U       // Between the numbers and the text: `linesDecorations...`.
#define BLK_PAINT_FIRST_LINE 128U // The same, only in its first line.
#define BLK_PAINT_MARGIN 256U     // `marginClassName`.
#define BLK_PAINT_NUMBER 512U     // `lineNumberClassName`.
#define BLK_PAINT_RULER 1024U     // `overviewRuler`.
#define BLK_PAINT_MINIMAP 2048U

#define BLK_DECORATION_WHOLE_LINE 1U
#define BLK_DECORATION_SHOW_EMPTY 2U // `showIfCollapsed`.
// Its letters may be wider or narrower than the others, so only the app knows where they are.
#define BLK_DECORATION_MOVES_LETTERS 4U
#define BLK_DECORATION_HIDE_IN_COMMENT 8U
#define BLK_DECORATION_HIDE_IN_STRING 16U
#define BLK_DECORATION_IS_PROBLEM 32U  // An error or a warning, which a view may leave out.
#define BLK_DECORATION_IS_FONT 64U     // Another font, which a view may leave out too.
#define BLK_DECORATION_KEEPS_LANE 128U // Every line has the lane of its glyph.
// The lines that it touches go to one side, whatever it paints, in a view that has `bidi_bytes_max`
// and only if it is of `blk_decorations`: `textDirection`. With several, the most of them win.
#define BLK_DECORATION_FROM_LEFT 256U
#define BLK_DECORATION_FROM_RIGHT 512U

#define BLK_GIVEN_LAYERS 2U // One over another, in one view.

// A token that the app gives: the semantic tokens of a language server, or the ones of another
// parser. The value is a number of the app, which knows what colour it is, but not
// BLK_PIECE_NO_TYPE.
typedef struct blk_given_token {
    uint32_t start; // Bytes of the text.
    uint32_t end;
    uint32_t value;
} blk_given_token;

// What somebody says of a part of a document, which may have changed since it was asked.
typedef struct blk_given_answer {
    uint32_t size;    // sizeof(blk_given_answer)
    uint32_t count;   // Of the tokens.
    uint64_t version; // Of the document that it is about.
    uint64_t start;   // The part of that text. The tokens that touch it are forgotten.
    uint64_t end;
    const blk_given_token *tokens; // By where they start. What is over the one before is cut.
} blk_given_answer;

// A token may go on in the next lines, as a comment does. An answer changes only the letters of its
// part: a token that goes out of it keeps the others. Whoever gives parts of a text with tokens of
// several lines needs it, as `blk_ts_parse_publish` does. Without it a token that touches the part
// is forgotten whole.
#define BLK_GIVEN_KEEPS_LINES 1U

// Tokens that go over the colours of a document. Each one follows the text, and the views of the
// document share them.
typedef struct blk_given blk_given;

// **Allocates**, once, 25 bytes for each token that there may be, and 16 KiB. The document lives
// longer. `flags` are BLK_GIVEN_... BLK_LIMIT_REACHED if too many objects follow the document.
blk_result blk_given_create(const blk_allocator *allocator, blk_document *document,
    uint32_t count_max, uint32_t flags, blk_given **given);

// The views that use them leave them first.
void blk_given_destroy(blk_given *given);

// Puts an answer in the place of what there was. An answer that comes late goes through the edits
// that it missed. BLK_INVALID if there were more than 256 of them, or if the tokens are not in
// order: then nothing changes, and the app asks again. `*left_out` is how many did not fit.
blk_result blk_given_set(blk_given *given, const blk_given_answer *answer, uint32_t *left_out);

// Forgets all of them.
void blk_given_clear(blk_given *given);

// The number of the app for a type of a language server and its modifiers, one in each bit, or
// BLK_PIECE_NO_TYPE if it paints nothing for them. Then it is as if that token had not come.
typedef uint32_t (*blk_server_value)(void *context, uint32_t type, uint32_t modifiers);

// `SemanticTokens` of the LSP: five numbers for each token.
typedef struct blk_server_tokens {
    uint32_t size;     // sizeof(blk_server_tokens)
    uint32_t encoding; // BLK_ENCODING_..., what the server counts its columns in.
    const uint32_t *numbers;
    uint32_t count; // Of numbers.
    uint32_t reserved;
    blk_server_value value_of;
    void *context;
} blk_server_tokens;

// Writes the tokens that a server means, for `blk_given_set`. `text` is the one that it was asked
// about, so an app takes a snapshot when it asks. `tokens` has room for `count / 5` of them.
// `*wrong` is how many made no sense, and are left out: before the one that came before, over it,
// or where there are no letters. Any thread.
blk_result blk_server_tokens_read(const blk_text *text, const blk_server_tokens *said,
    blk_given_token *tokens, uint32_t *tokens_count, uint32_t *wrong);

// `SemanticTokensEdit` of the LSP: some numbers instead of others.
typedef struct blk_server_edit {
    uint32_t start; // In the numbers of the answer before.
    uint32_t removed;
    const uint32_t *numbers;
    uint32_t count;
    uint32_t reserved;
} blk_server_edit;

typedef struct blk_server_change {
    uint32_t size; // sizeof(blk_server_change)
    uint32_t count;
    const uint32_t *numbers;      // Of the answer before. The app keeps them.
    const blk_server_edit *edits; // In order.
    uint32_t edits_count;
    uint32_t reserved;
} blk_server_change;

// Writes the numbers of the new answer in another place. BLK_INVALID if the edits are not of the
// answer before, and BLK_LIMIT_REACHED if there are more than `max`: then the app asks for all of
// them again. Any thread.
blk_result blk_server_tokens_change(
    const blk_server_change *change, uint32_t *numbers, uint32_t max, uint32_t *count);

// How something that marks the text is painted. `look` is a number of the app, which knows what
// colour or picture it is.
typedef struct blk_decoration {
    uint32_t look;
    uint32_t owner; // The number of a view, or zero for all of them.
    int32_t order;  // `zIndex`: the higher ones are painted over the others.
    uint32_t paint; // BLK_PAINT_...
    uint32_t flags; // BLK_DECORATION_...
    uint32_t lane;  // Of a glyph, less than 8, or of the ruler.
} blk_decoration;

typedef struct blk_decoration_options {
    uint32_t size;  // sizeof(blk_decoration_options)
    uint32_t marks; // BLK_MARK_...
    uint64_t start; // Places of the text.
    uint64_t end;
    blk_decoration decoration;
} blk_decoration_options;

// What marks a document: errors, results of a search, breakpoints. Each one follows the text. The
// views of the document share it.
typedef struct blk_decorations blk_decorations;

// **Allocates**, once, 56 bytes for each one that there may be. The document lives longer.
// BLK_LIMIT_REACHED if too many objects follow it: `BLK_FOLLOWERS_MAX`.
blk_result blk_decorations_create(const blk_allocator *allocator, blk_document *document,
    uint32_t count_max, blk_decorations **decorations);

// The views that use them leave them first.
void blk_decorations_destroy(blk_decorations *decorations);

// BLK_LIMIT_REACHED if there are already `count_max`.
blk_result blk_decorations_add(
    blk_decorations *decorations, const blk_decoration_options *options, blk_mark *added);

// Another place, or another look. BLK_NOTHING_TO_DO if it was removed.
blk_result blk_decorations_change(
    blk_decorations *decorations, blk_mark decoration, const blk_decoration_options *options);
blk_result blk_decorations_remove(blk_decorations *decorations, blk_mark decoration);

// Removes the ones of an owner.
void blk_decorations_clear(blk_decorations *decorations, uint32_t owner);

// Where one is now. BLK_NOTHING_TO_DO if it was removed.
blk_result blk_decorations_get(
    const blk_decorations *decorations, blk_mark decoration, blk_decoration_options *options);

typedef struct blk_decoration_found {
    blk_mark mark;
    uint64_t start;
    uint64_t end;
    blk_decoration decoration;
} blk_decoration_found;

// The ones that touch a range, also with an end, by where they start: copies as many as fit, and
// answers how many there are.
uint32_t blk_decorations_find(const blk_decorations *decorations, uint64_t start, uint64_t end,
    blk_decoration_found *found, uint32_t found_max);

// Views -------------------------------------------------------------------------------------------

// What an editor shows: its rows with wrapping, hidden lines, hints and zones, and which of them
// are on the screen. After each command of the editor, the view moves until what Monaco would show
// is seen. Pixels are of the app, and what is wider or narrower than one is in units, a part of a
// pixel that the app chooses.
//
// While lines above the screen were not measured, the number of a row and heights are a guess. What
// stays on the screen is the text, so nothing moves when they are measured.
typedef struct blk_view blk_view;

// `wordWrap`, and its overrides.
#define BLK_WRAP_OFF 0U
#define BLK_WRAP_ON 1U      // At the width of the view, without its bar and two pixels more.
#define BLK_WRAP_COLUMN 2U  // At `wrap_column`.
#define BLK_WRAP_BOUNDED 3U // At the first of the two.
#define BLK_WRAP_INHERIT 4U // Only of an override: as the one before it.

// `wrappingIndent`: how far the rows after the first one start.
#define BLK_WRAP_INDENT_NONE 0U
#define BLK_WRAP_INDENT_SAME 1U // As the line.
#define BLK_WRAP_INDENT_ONE 2U  // One tab more.
#define BLK_WRAP_INDENT_DEEP 3U // Two tabs more.

// `renderWhitespace`.
#define BLK_WHITESPACE_NONE 0U
#define BLK_WHITESPACE_BOUNDARY 1U // All, but for a single space between two words.
#define BLK_WHITESPACE_SELECTED 2U
#define BLK_WHITESPACE_TRAILING 3U
#define BLK_WHITESPACE_ALL 4U

// The app gives the width of each letter (`blk_view_widths_set`). Without it all of them are
// `narrow`, `wide` or `control`, as with `wrappingStrategy: simple`.
#define BLK_VIEW_MEASURES_LETTERS 1U
#define BLK_VIEW_KEEPS_WORDS 2U         // `wordBreak: keepAll`: Han and Kana are not cut.
#define BLK_VIEW_CUTS_ESCAPED 4U        // `wrapOnEscapedLineFeeds`.
#define BLK_VIEW_WRAP_INDICATOR 8U      // `wordWrapIndicator`: the last column is for it.
#define BLK_VIEW_PAST_LAST_LINE 16U     // `scrollBeyondLastLine`.
#define BLK_VIEW_ROWS_AROUND_ALWAYS 32U // `cursorSurroundingLinesStyle: all`.
#define BLK_VIEW_SHOWS_CONTROL 64U      // `renderControlCharacters`.
#define BLK_VIEW_HIDES_PROBLEMS 128U    // `renderValidationDecorations` off.
#define BLK_VIEW_HIDES_FONTS 256U       // Decorations with BLK_DECORATION_IS_FONT.
// A screen reader reads a text that is almost all long lines: they wrap, unless an override says
// something.
#define BLK_VIEW_IS_FOR_LONG_LINES 512U
// The letters of `break_before` and `break_after` stay as they are in the view, and the two are
// NULL. Not when it is made.
#define BLK_VIEW_KEEPS_BREAKS 1024U

// To which side the lines go that no decoration speaks of (`BLK_DECORATION_FROM_RIGHT`).
#define BLK_DIRECTION_FROM_LEFT 0U // As in Monaco.
#define BLK_DIRECTION_FROM_RIGHT 1U
#define BLK_DIRECTION_BY_TEXT 2U // The one of the first letter of the line that has one.

// `blk_view_settings_usual` gives the ones of Monaco, and the app fills `size` first, as with any
// answer. The app gives the size of the screen, and the ones of a row and of the letters, which
// cannot be zero.
typedef struct blk_view_settings {
    uint32_t size;       // sizeof(blk_view_settings)
    uint32_t flags;      // BLK_VIEW_...
    uint32_t width;      // Pixels of the text: `contentWidth`. All of the pixels, up to 65,535.
    uint32_t height;     // Of the screen. Zero until the app knows it.
    uint32_t row_height; // `lineHeight`. Not zero.
    uint32_t units;      // In a pixel, up to 1,024.
    uint32_t narrow;     // Units of a letter of ASCII, the width of a column. Not zero.
    uint32_t wide;       // Units of a letter of East Asia: `fullwidthCharacterWidth`.
    uint32_t control;    // Units of a control character that is shown.
    uint32_t wrap;       // BLK_WRAP_...
    uint32_t wrap_override_first; // `wordWrapOverride1`.
    uint32_t wrap_override_last;  // `wordWrapOverride2`, which goes over the other one.
    uint32_t wrap_column;         // `wordWrapColumn`: 80.
    uint32_t wrap_indent;         // BLK_WRAP_INDENT_...
    uint32_t space_top;           // `padding.top`, in pixels.
    uint32_t space_bottom;
    uint32_t bar_width;     // Pixels of the vertical bar over the text.
    uint32_t bar_height;    // And of the horizontal one.
    uint32_t columns_after; // `scrollBeyondLastColumn`: 4.
    // `cursorSurroundingLines`. Monaco takes `stickyScroll.maxLineCount`, 5, if it is more.
    uint32_t rows_around;
    uint32_t reveal_left;   // Pixels seen on the left of what is revealed: 30, as in Monaco.
    uint32_t reveal_right;  // `revealHorizontalRightPadding`: 15.
    uint32_t whitespace;    // BLK_WHITESPACE_...
    uint32_t row_bytes_max; // `stopRenderingLineAfter`, in bytes. Zero is the most there may be.
    // That a call of `blk_view_frame` may colour before it is late: 1,000. An app that asks for
    // several frames for one screen, or that has little time for each, gives less.
    uint32_t colour_lines;
    uint32_t owner; // Of the decorations that it paints, with the ones of zero. Zero is all.
    // `wordWrapBreakBeforeCharacters` and `wordWrapBreakAfterCharacters`. NULL for the ones of
    // Monaco. They are copied.
    blk_piece break_before;
    blk_piece break_after;
    uint32_t direction; // BLK_DIRECTION_FROM_LEFT or another. It needs `bidi_bytes_max`.
    uint32_t reserved;
} blk_view_settings;

blk_result blk_view_settings_usual(blk_view_settings *settings);

// Each limit is reserved when the view is made. Zero is the usual one.
typedef struct blk_view_options {
    uint32_t size; // sizeof(blk_view_options)
    // Parts of the text whose lines wrap in another way: 73,728, which is enough for any text. At
    // least six, four more for each zone, and one more for each 65,535 bytes that the document may
    // ever have: less is BLK_INVALID. Each range that is folded needs two more, besides the two
    // that are kept for each zone: the usual number hides some 35,000 of them.
    uint32_t spans_max;
    uint32_t zones_max;       // 1,024.
    uint32_t tall_max;        // Ranges of rows with their own height: 1,024.
    uint32_t hints_max;       // 16,384.
    uint32_t hint_bytes_max;  // Of all of the hints together: 1 MiB.
    uint32_t letters_max;     // Whose width the app gives: 16,384.
    uint32_t rows_max;        // On the screen: 512.
    uint32_t text_bytes_max;  // Of all the rows on the screen: 512 KiB.
    uint32_t row_bytes_max;   // The most that `row_bytes_max` of the settings may be: 10,000.
    uint32_t pieces_max;      // Of all the rows on the screen: 32,768.
    uint32_t tokens_max;      // Of one row: 10,000, one for each byte.
    uint32_t decorations_max; // Parts of them in rows on the screen: 16,384.
    uint32_t selections_max;  // The same: 10,000.
    uint32_t guides_max;      // Of the pairs of brackets that `blk_view_guides` looks at: 4,096.
    uint32_t reserved;
    blk_allocator allocator;
    blk_editor *editor; // It has one view at most.
    // Only read while it is made. It may not be NULL: only the app knows how large a letter is.
    const blk_view_settings *settings;
    // Zero, the usual one, is for an app without text from right to left: all of it goes to the
    // right. With more, the letters of a row are ordered as Unicode says, in lines of up to so many
    // bytes. A longer one is ordered row by row. It is not less than `row_bytes_max`, and each byte
    // takes 35 of memory: 10,000 is a good one.
    uint32_t bidi_bytes_max;
    uint32_t reserved_more;
} blk_view_options;

// How many objects follow the changes of one document at most. After them, creating or opening one
// is BLK_LIMIT_REACHED. These are one each: a view, decorations, given tokens, the colours, the
// brackets, the indentation, the folds, and one more if the folds have a view; the sticky lines,
// the proposals, the suggestions, the next edit, and what asks for a formatter. A box of find that
// is open is three, and echoes that are open are two. An editor is none. So sixteen editors with a
// view each leave room for sixteen more, and there are 32 decorations at most.
#define BLK_FOLLOWERS_MAX 32U

// **Allocates**, once. BLK_BUSY if the editor has a view, and BLK_LIMIT_REACHED if too many objects
// follow its document: `BLK_FOLLOWERS_MAX`.
blk_result blk_view_create(const blk_view_options *options, blk_view **view);

// Before its editor.
void blk_view_destroy(blk_view *view);

// The editor that it was made with. The other two are as the ones of an editor.
blk_editor *blk_view_editor(const blk_view *view);
void blk_view_use_start(blk_view *view);
void blk_view_use_end(blk_view *view);

// Another size, another font or another option. The text that was on the screen stays there.
blk_result blk_view_settings_set(blk_view *view, const blk_view_settings *settings);
// The ones that it has now, as they were given, to change one of them. If its break letters are of
// the app, they have BLK_VIEW_KEEPS_BREAKS: the view knows the letters and not their text.
blk_result blk_view_settings_get(const blk_view *view, blk_view_settings *settings);

// The decorations of its document that it paints, or NULL for none.
blk_result blk_view_decorations_set(blk_view *view, blk_decorations *decorations);

// The tokens of its document that go over its colours, or NULL for none. The ones of a layer go
// over the ones of the layers before, and each piece of a row says what every layer gave.
blk_result blk_view_given_set(blk_view *view, uint32_t layer, const blk_given *given);

#define BLK_BRACKETS_SHOW_NEVER 0U  // `matchBrackets`.
#define BLK_BRACKETS_SHOW_NEAR 1U   // The pair of the bracket beside a cursor.
#define BLK_BRACKETS_SHOW_ALWAYS 2U // Without one, also the pair around it.

// How the brackets of the editor are painted.
typedef struct blk_bracket_looks {
    uint32_t size;  // sizeof(blk_bracket_looks)
    uint32_t shows; // BLK_BRACKETS_SHOW_..., only while the editor has the focus.
    // Of both brackets of those pairs. If it paints the ruler, only the ones beside a cursor do.
    blk_decoration match;
    // `bracketPairColorization`: the letters of a pair have the look `look_first` plus how many
    // pairs are around it, and after `looks_count` it starts again. Zero looks for none.
    uint32_t look_first;
    uint32_t looks_count;
    uint32_t look_unexpected; // Of one without its pair, if there are looks.
    int32_t order;            // As the one of a decoration.
    uint32_t is_by_kind;      // `independentColorPoolPerBracketType`.
} blk_bracket_looks;

// The looks of the brackets of `blk_editor_brackets_set`, or NULL for none.
blk_result blk_view_brackets_set(blk_view *view, const blk_bracket_looks *looks);
// The ones that it has now. All zero for none.
blk_result blk_view_brackets_get(const blk_view *view, blk_bracket_looks *looks);

typedef struct blk_view_info {
    uint32_t size;                 // sizeof(blk_view_info)
    uint32_t rows_count;           // Of all the text.
    uint64_t height;               // Pixels of all of it: `scrollHeight`.
    uint64_t scroll_top;           // Where the screen starts.
    uint32_t width;                // `scrollWidth`.
    uint32_t scroll_left;          // Pixels to the left of the screen.
    uint32_t columns_seen;         // `viewportColumn`.
    uint32_t wrap_column;          // `wrappingColumn`, or zero if lines never wrap.
    uint32_t is_wrapping_at_width; // `isViewportWrapping`.
    uint32_t page_size;            // The rows of a page. The editor has it if its own is zero.
    uint32_t zones_width;          // The `min_width` of the widest zone.
    uint32_t rows_seen;            // Whole rows of the usual height that fit in the screen.
} blk_view_info;

// BLK_NEEDS_WIDTHS if some letter has no width.
blk_result blk_view_info_get(blk_view *view, blk_view_info *info);

// The guides of a view: `editor.guides`.
#define BLK_GUIDES_INDENTS 1U        // `indentation`, with `blk_editor_indents_set`.
#define BLK_GUIDES_PAIRS 2U          // `bracketPairs`, with `blk_editor_brackets_set`.
#define BLK_GUIDES_PAIR_ACTIVE 4U    // The same, only the pair around the cursor: `active`.
#define BLK_GUIDES_ACROSS 8U         // `bracketPairsHorizontal`, of the ones that are painted.
#define BLK_GUIDES_ACROSS_ACTIVE 16U // The same, only of the pair around the cursor.
#define BLK_GUIDES_LIGHT_PAIR 32U    // `highlightActiveBracketPair`.
#define BLK_GUIDES_LIGHT_INDENT 64U  // `highlightActiveIndentation`.
#define BLK_GUIDES_LIGHT_BOTH 128U   // Also where there are guides of pairs: `always`.
#define BLK_GUIDES_BY_KIND 256U      // `independentColorPoolPerBracketType`.

#define BLK_GUIDE_INDENT 0U
#define BLK_GUIDE_PAIR 1U   // Down, at `x`.
#define BLK_GUIDE_TOP 2U    // Across, at the top of the row.
#define BLK_GUIDE_BOTTOM 3U // Across, at its bottom.

typedef struct blk_guide {
    uint32_t row;
    uint32_t kind;  // BLK_GUIDE_...
    uint32_t level; // From zero, for its colour. The one of a pair is the one of its brackets.
    uint32_t is_active;
    uint64_t x;     // Units from the left of the text, also in a line from right to left.
    uint64_t width; // Of one across. The others have the width of a column.
} blk_guide;

typedef struct blk_guides {
    uint32_t size;       // sizeof(blk_guides)
    uint32_t flags;      // BLK_GUIDES_INDENTS and the ones after it.
    uint32_t row_first;  // The ones of the last frame, or other ones. Past the end, the last one.
    uint32_t rows_count; // Up to `rows_max` of the view.
    blk_guide *guides;   // Where they go: by row, and from the start of its line on.
    uint32_t guides_max;
    // What it answers.
    uint32_t guides_count;
    uint32_t has_more; // Some did not fit.
    uint32_t is_guess; // Some lines around were not read yet, and there may be others.
} blk_guides;

// BLK_NEEDS_WIDTHS as `blk_view_frame`.
blk_result blk_view_guides(blk_view *view, blk_guides *guides);

// Measures some of the lines that nobody saw, when the app has nothing to do. 1 when all of them
// are measured, and heights are not a guess any more. It does nothing while a width is missing.
uint32_t blk_view_step(blk_view *view);

// A letter as a person sees it, in a kind of font.
#define BLK_FONT_NORMAL 0U
#define BLK_FONT_BOLD 1U
#define BLK_FONT_ITALIC 2U
#define BLK_FONT_BOLD_ITALIC 3U

typedef struct blk_letter_width {
    uint8_t text[32]; // Only the first bytes of a longer one.
    uint32_t text_bytes;
    uint32_t font;  // BLK_FONT_...
    uint32_t width; // Units.
    uint32_t reserved;
} blk_letter_width;

// The letters whose width something needed after BLK_NEEDS_WIDTHS: copies as many as fit, and
// answers how many there are. Nobody asks for more than `letters_max`: a letter without room is as
// wide as without BLK_VIEW_MEASURES_LETTERS, and nobody asks for it later either. A frame that has
// one says it in `widths_left_out`, and then the app forgets the ones that are not on the screen
// any more, with `blk_view_widths_clear`, and asks for the frame again. Only once for each frame:
// if some are left out again, the lines of the screen have more than `letters_max`.
uint32_t blk_view_widths_missing(
    const blk_view *view, blk_letter_width *letters, uint32_t letters_max);

// The width of some letters, also of ones that nobody asked for. BLK_UNSUPPORTED without
// BLK_VIEW_MEASURES_LETTERS, BLK_INVALID if one is not a letter, or is a tab or another control
// character, and BLK_LIMIT_REACHED if there is no room for all of them. Then none changes.
blk_result blk_view_widths_set(
    blk_view *view, const blk_letter_width *letters, uint32_t letters_count);

// Forgets all of them: another font. After a frame with `widths_left_out` it is the same font: what
// that frame had to show, as the cursor after a command, is shown again with the right widths, and
// the screen stays as far to the right as it was.
void blk_view_widths_clear(blk_view *view);

// Moves the screen. Past the end is the end, but what was asked is kept: if more text comes, the
// screen goes after it for that long, and with UINT64_MAX for always. To stay where it is, an app
// that adds a turn of the wheel asks for no more than `height` of the view less the one of the
// screen. BLK_NEEDS_WIDTHS if some width is missing.
blk_result blk_view_scroll_set(blk_view *view, uint64_t top, uint64_t left);

// After a frame: a row that the app painted is so wide, in pixels, because it has letters with a
// look of their own (BLK_FRAME_ROW_MOVES_LETTERS). The view knows the others.
void blk_view_widest_add(blk_view *view, uint32_t width);

// Where something is left. The ones that say OUTSIDE do nothing if it is already seen.
#define BLK_REVEAL_NEAREST 0U
#define BLK_REVEAL_CENTER 1U
#define BLK_REVEAL_CENTER_OUTSIDE 2U
#define BLK_REVEAL_TOP 3U
#define BLK_REVEAL_BOTTOM 4U
#define BLK_REVEAL_NEAR_TOP 5U
#define BLK_REVEAL_NEAR_TOP_OUTSIDE 6U

#define BLK_REVEAL_IS_MINIMAL 1U  // Without rows around it.
#define BLK_REVEAL_IS_MOUSE 2U    // The person is looking at it already.
#define BLK_REVEAL_IS_VERTICAL 4U // Nothing moves sideways.

// Moves the screen until a part of the text is seen. BLK_NEEDS_WIDTHS if the place is not known
// yet: the frame that has them shows it.
blk_result blk_view_reveal(
    blk_view *view, uint64_t start, uint64_t end, uint32_t kind, uint32_t flags);

// Hides or shows lines, as `setHiddenAreas` with a source of its own: a line is seen when neither
// the app nor a fold hides it. BLK_INVALID if none would be seen, and BLK_LIMIT_REACHED if there
// would be too many ranges.
blk_result blk_view_lines_hide(blk_view *view, uint32_t line, uint32_t lines);
blk_result blk_view_lines_show(blk_view *view, uint32_t line, uint32_t lines);

// On which side of a hint the cursor may stop: `InjectedTextCursorStops`.
#define BLK_STOPS_BOTH 0U
#define BLK_STOPS_RIGHT 1U
#define BLK_STOPS_LEFT 2U
#define BLK_STOPS_NONE 3U

// Text that is seen in a line and is not in the document: an inlay hint, a ghost text.
typedef struct blk_hint {
    uint32_t size;  // sizeof(blk_hint)
    uint32_t marks; // BLK_MARK_...
    uint64_t start; // Places of the text.
    uint64_t end;
    uint32_t is_after; // It goes at the end of the range, and not at its start.
    uint32_t stops;    // BLK_STOPS_...
    uint32_t look;     // Of the app: how it is painted.
    uint32_t width;    // Units, or zero if it is as wide as its letters. Without letters, not zero.
    blk_piece text;    // Of one line, up to 65,535 bytes. It is copied.
} blk_hint;

blk_result blk_view_hint_add(blk_view *view, const blk_hint *hint, blk_mark *added);
// BLK_NOTHING_TO_DO if it was removed, also in the ones below.
blk_result blk_view_hint_remove(blk_view *view, blk_mark hint);

// A height in rows is in parts of this: one row and a half is `BLK_ROW_PARTS * 3 / 2`.
#define BLK_ROW_PARTS 65536U

#define BLK_ZONE_IN_ROWS 1U   // `height` is in parts of a row, and not in pixels.
#define BLK_ZONE_IS_FIRST 2U  // Before the first row, and `place` says nothing.
#define BLK_ZONE_IN_HIDDEN 4U // It is seen where lines are hidden too.
#define BLK_ZONE_AT_LEFT 8U   // Where two rows meet at its place, it goes after the first one.

// Room between two rows, which the app fills with what it wants: `IViewZone`.
typedef struct blk_zone {
    uint32_t size;  // sizeof(blk_zone)
    uint32_t flags; // BLK_ZONE_...
    uint64_t place; // It goes after the row that has this place of the text.
    uint32_t height;
    uint32_t min_width; // Pixels.
    int32_t ordinal;    // After one row, the smaller ones go first. Or else, the ones added before.
    uint32_t look;      // Of the app.
} blk_zone;

blk_result blk_view_zone_add(blk_view *view, const blk_zone *zone, blk_mark *added);
// Another height, as the one that it had: in pixels or in parts of a row. This one and the next one
// are BLK_NOTHING_TO_DO if there is no such zone by now.
blk_result blk_view_zone_change(blk_view *view, blk_mark zone, uint32_t height);
blk_result blk_view_zone_remove(blk_view *view, blk_mark zone);

// The rows of a range have this height, in parts of a row: `lineHeight` of a decoration. If a row
// has several, the highest one.
blk_result blk_view_tall_add(
    blk_view *view, uint64_t start, uint64_t end, uint32_t height, blk_mark *added);
// BLK_NOTHING_TO_DO if it is not there by now.
blk_result blk_view_tall_remove(blk_view *view, blk_mark tall);

// What is under a pixel.
typedef struct blk_view_hit {
    uint32_t size;  // sizeof(blk_view_hit)
    uint32_t aside; // For the commands of the mouse, with `place`.
    // The closest one of the row. Under the last row, or out of the screen under it or at its
    // right, the end of the row. Over the first one, or out of the screen over it or at its left,
    // the start: as Monaco.
    uint64_t place;
    uint32_t visible; // The visible column, for column selection.
    uint32_t row;
    uint32_t line;
    uint32_t is_past_row; // It is after the last letter of the row.
    uint32_t is_past_end; // Below the last row.
    uint32_t is_in_zone;  // `zone` is there, and `place` is of the row after it.
    blk_mark zone;
} blk_view_hit;

// Pixels from the top left corner of the screen, which may be outside of it. BLK_NEEDS_WIDTHS as
// `blk_view_frame`.
blk_result blk_view_hit_get(blk_view *view, int32_t x, int32_t y, blk_view_hit *hit);

// Where a place of the text is, in pixels from the start of everything. `aside` is zero for the
// usual side of a cut, or the one of a cursor or of a hit.
typedef struct blk_view_box {
    uint32_t size; // sizeof(blk_view_box)
    uint32_t left;
    uint64_t top;
    uint32_t height;
    uint32_t row;
    uint32_t flags; // BLK_BOX_...
    uint32_t reserved;
} blk_view_box;

// The letter after the place, or the last one at the end of its row, goes from right to left. So it
// starts at its right side. Where letters of both kinds meet there are two places on the screen,
// and the box is the one at the left, as in Monaco.
#define BLK_BOX_IS_FROM_RIGHT 1U
#define BLK_BOX_LINE_FROM_RIGHT 2U // Its line does, whatever the letter: the left arrow goes on.

// BLK_NEEDS_WIDTHS as `blk_view_frame`.
blk_result blk_view_box_get(blk_view *view, uint64_t place, uint32_t aside, blk_view_box *box);

// What a screen reader has around the main cursor, as `SimplePagedScreenReaderStrategy` of Monaco:
// the page of rows where its selection starts and the one where it ends. The app reads the text
// from the document, and speaks to the system. What each command added or removed is in
// `blk_document_changes`, and a snapshot from before it still has what is not there any more.
typedef struct blk_reader_page {
    uint32_t size;        // sizeof(blk_reader_page)
    uint32_t rows_before; // In the page, before the row where the selection starts.
    uint64_t start;       // Of the text of the page.
    uint64_t end;
    blk_selection selection; // The main one. It is inside.
    // The pages in the middle of a long selection, which Monaco changes for three dots. Two equal
    // places if there is nothing to skip.
    uint64_t skipped_start;
    uint64_t skipped_end;
    // 1 when the selection ends in an empty last line. A reader is there only if the app gives it
    // one line break more, after the text.
    uint32_t is_last_line_empty;
    uint32_t reserved;
} blk_reader_page;

// `rows` is `accessibilityPageSize`, which is 10 in Monaco. BLK_INVALID if it is zero, and
// BLK_NEEDS_WIDTHS as `blk_view_frame`.
blk_result blk_view_reader_page(blk_view *view, uint32_t rows, blk_reader_page *page);

// Frames ------------------------------------------------------------------------------------------

// Bytes of a row. In a frame, none of them is after the `bytes` of its row: what is after the cut
// of one with BLK_FRAME_ROW_IS_CUT is not there, and its decorations and its selections go on.
typedef struct blk_row_range {
    uint32_t start;
    uint32_t end;
} blk_row_range;

#define BLK_FRAME_ROW_IS_LAST 1U // Of its line.
#define BLK_FRAME_ROW_IS_CUT 2U  // It has more letters, which are not here.
#define BLK_FRAME_ROW_IS_LATE 4U // It has no colours yet.
// It has letters with BLK_DECORATION_MOVES_LETTERS, so where they are is what the app paints.
#define BLK_FRAME_ROW_MOVES_LETTERS 8U
// The empty line after the last line break, whose number `renderFinalNewline` may hide.
#define BLK_FRAME_ROW_IS_FINAL 16U
// It has letters from right to left. `blk_view_runs` says where they are, and its `start_width` and
// its `width` are its left and its right side on the screen.
#define BLK_FRAME_ROW_IS_ORDERED 32U
// Its line goes from right to left, against the right side of the screen. It is ordered too.
#define BLK_FRAME_ROW_FROM_RIGHT 64U

typedef struct blk_frame_row {
    uint64_t stamp; // Another number only if what is painted in the row changed.
    uint64_t top;   // Pixels from the start of everything, as `scroll_top`.
    uint32_t height;
    uint32_t row;
    uint32_t line;
    uint32_t row_in_line;  // The number of its line is only in the first one.
    uint64_t start_width;  // Units of the blanks before it, if it is not the first one of its line.
    uint64_t width_before; // The visible width of its line before it, in units, for the tabs.
    uint64_t width;        // Units from the start of the text to its end, with the blanks before.
    uint32_t text;         // Where its letters start in `text` of the frame.
    uint32_t bytes;
    uint32_t pieces; // The first one, in `pieces` of the frame.
    uint32_t pieces_count;
    uint32_t decorations; // The same, the ones that are painted first at the start.
    uint32_t decorations_count;
    uint32_t flags; // BLK_FRAME_ROW_...
    uint32_t reserved;
} blk_frame_row;

#define BLK_PIECE_BLANKS 1U  // Blanks that are shown.
#define BLK_PIECE_CONTROL 2U // A control character that is shown.
// It has no letters, and its looks say what goes before a place, after it, or in the room there.
#define BLK_PIECE_BEFORE 4U
#define BLK_PIECE_AFTER 8U
#define BLK_PIECE_WIDTH 16U
#define BLK_PIECE_NO_TYPE 4294967295U

// Some letters of a row that are painted in one way.
typedef struct blk_row_piece {
    blk_row_range range;
    uint32_t token; // The type of its colour (`blk_document_colours_type`), or BLK_PIECE_NO_TYPE.
    uint32_t flags; // BLK_PIECE_...
    uint32_t looks; // The first one, in `looks` of the frame.
    uint32_t looks_count;
    // What each layer of given tokens says of it, or BLK_PIECE_NO_TYPE (`blk_view_given_set`).
    uint32_t given[BLK_GIVEN_LAYERS];
} blk_row_piece;

#define BLK_ROW_STARTS 1U // It starts in this row, and not in one before.
#define BLK_ROW_ENDS 2U
// Its flags say that it is not painted over a comment or a string, and it is over one.
#define BLK_ROW_IS_HIDDEN 4U

// The part of a decoration that is in a row.
typedef struct blk_row_decoration {
    blk_row_range range;
    blk_decoration decoration;
    uint32_t row_flags; // BLK_ROW_...
} blk_row_decoration;

typedef struct blk_frame_zone {
    blk_mark zone;
    uint32_t look;
    uint32_t height;
    uint64_t top; // As the one of a row.
} blk_frame_zone;

// The part of a selection that is in a row.
typedef struct blk_frame_selection {
    uint32_t selection; // As `blk_editor_selections` gives them: the main one is zero.
    uint32_t row;       // Of `rows` of the frame.
    blk_row_range range;
    uint32_t row_flags; // BLK_ROW_STARTS and BLK_ROW_ENDS. Without the second one it goes on.
} blk_frame_selection;

typedef struct blk_frame_cursor {
    uint32_t selection;
    uint32_t row; // Of `rows` of the frame.
    uint32_t at;  // A byte of the row.
} blk_frame_cursor;

// What is on the screen. All of it is valid until the next frame, whatever happens to the text.
typedef struct blk_frame {
    uint32_t size; // sizeof(blk_frame)
    // Things that did not fit. Letters are lost only in a row that is cut. One without room for its
    // width (`letters_max`) counts too, and its row may be wider or narrower than it says. So does
    // a row whose line has no colours because the lexer had no room for the state after it.
    uint32_t left_out;
    uint64_t scroll_top; // Pixels.
    uint32_t scroll_left;
    // Some colours or brackets are not the right ones yet: the next frames go on. It is only of the
    // lines on the screen. The pair of a bracket may be in others, whose colours changed too: it is
    // right in the frame after `blk_document_colours_run` answers 1.
    uint32_t is_late;
    uint32_t rows_count;
    uint32_t text_bytes;
    uint32_t pieces_count;
    uint32_t looks_count;
    uint32_t decorations_count;
    uint32_t zones_count;
    uint32_t selections_count;
    uint32_t cursors_count;
    const blk_frame_row *rows;
    const uint8_t *text; // The letters of the rows, with their hints.
    const blk_row_piece *pieces;
    const uint32_t *looks;
    const blk_row_decoration *decorations;
    const blk_frame_zone *zones;
    const blk_frame_selection *selections;
    const blk_frame_cursor *cursors;
    // Of `left_out`, the letters without room for their width: `blk_view_widths_missing` says what
    // to do. A letter counts each time that it is there.
    uint32_t widths_left_out;
    uint32_t reserved;
} blk_frame;

// Makes the next frame. A row that did not change is not made again, and keeps its stamp.
// BLK_NEEDS_WIDTHS if some letter has no width: the last frame is still valid then, and the app
// gives the ones that are missing and asks again.
blk_result blk_view_frame(blk_view *view, blk_frame *frame);

// A letter of a row as a person sees it, with all that is joined to it. A hint that has a width of
// its own is only one, maybe without bytes.
typedef struct blk_row_letter {
    blk_row_range range;
    uint64_t left; // Units, as the `width` of a row.
    uint64_t right;
} blk_row_letter;

// Where the letters of a row are, for an app that paints them with a font: it splits no text, and
// needs no table of Unicode. `row` is the one of a `blk_frame_row`, and the text is the one of now,
// so it goes with the frame that was just made. Copies as many as fit from the one number `first`
// on, and `*count` is how many the row has up to `row_bytes_max`. It reads all of the row, so an
// app asks again only for a row with another stamp. BLK_INVALID if there is no such row.
// BLK_NEEDS_WIDTHS as `blk_view_frame`, for the letters that the frame left out.
blk_result blk_view_letters(blk_view *view, uint32_t row, uint32_t first, blk_row_letter *letters,
    uint32_t letters_max, uint32_t *count);

// Letters of a row that are together in the text and on the screen, and go to one side.
typedef struct blk_row_run {
    blk_row_range range;
    uint64_t left; // Units, as the `width` of a row.
    uint64_t right;
    uint32_t level; // Of Unicode (UAX #9). They go from right to left if it is odd.
    uint32_t reserved;
} blk_row_run;

// The runs of a row, from the left of the screen, for an app that shapes the letters: a font joins
// letters inside of a run, and never two runs. `row`, `first`, `*count` and what it answers are as
// in `blk_view_letters`. A row that is not BLK_FRAME_ROW_IS_ORDERED is one run, and an app does not
// need to ask.
blk_result blk_view_runs(blk_view *view, uint32_t row, uint32_t first, blk_row_run *runs,
    uint32_t runs_max, uint32_t *count);

typedef struct blk_row_box {
    uint64_t left; // Units, as the `width` of a row.
    uint64_t right;
} blk_row_box;

// Where some letters of a row are, as the ones of a selection or of a decoration: several boxes if
// it goes to both sides, from the left, and two that touch are one. Letters without width, as the
// marks of direction, have none. The bytes are the ones of a `blk_row_range`, and what is after the
// end of the row counts as its end. The rest is as in `blk_view_runs`.
blk_result blk_view_boxes(blk_view *view, uint32_t row, blk_row_range range, blk_row_box *boxes,
    uint32_t boxes_max, uint32_t *count);

// Pixels of a ruler.
typedef struct blk_ruler_part {
    uint32_t from;
    uint32_t to;
} blk_ruler_part;

typedef struct blk_ruler_mark {
    blk_ruler_part part;
    uint32_t look;
    int32_t order;
    uint32_t lane;
} blk_ruler_mark;

// All the text in the pixels next to the scroll bar, with a mark where the decorations with
// BLK_PAINT_RULER are, the ones that are painted first at the start. A mark has `height_min` pixels
// at least, which is not zero. Copies as many as fit, and answers how many there are. It changes
// with the decorations and with the height of everything. With thousands of marks it takes longer
// than a frame, so an app may ask for it some time after an edit, and not before each frame. While
// a frame `is_late` the marks of the brackets beside a cursor may be the ones of before: the app
// asks for it again after one that is not.
uint32_t blk_view_ruler(blk_view *view, uint32_t height, uint32_t height_min, blk_ruler_mark *marks,
    uint32_t marks_max);

// How many glyphs are side by side in the margin of some line, one at least, and in `always` a bit
// for each lane that every line has.
uint32_t blk_view_lanes(const blk_view *view, uint32_t *always);
// A bit for each lane of a line. Zero is the one in the center.
uint32_t blk_view_lanes_at(const blk_view *view, uint32_t line, uint32_t always);

// Find and replace --------------------------------------------------------------------------------

// The box of find over an editor: what it searches, the matches, and the commands of its buttons.
// One box is enough for all the editors of an app, because it goes from one to another.
//
// Nothing looks at all the text in one call. What a command starts goes on in `blk_finding_step`,
// which the app calls in each frame until there is nothing left. While a search goes on, the old
// matches are still there.
typedef struct blk_finding blk_finding;

// How each part is painted. One with no `paint` is not, and a glyph in the margin is not for them.
typedef struct blk_finding_looks {
    blk_decoration match;
    blk_decoration current;      // The one that the editor selected.
    blk_decoration current_line; // Its lines, usually with BLK_DECORATION_WHOLE_LINE.
    blk_decoration scope;        // Each part where it searches, if it is not all the text.
} blk_finding_looks;

// Zero is the usual limit.
typedef struct blk_finding_options {
    uint32_t size;           // sizeof(blk_finding_options)
    uint32_t text_bytes_max; // Of what is searched, and of what is written instead: 16 KiB.
    blk_allocator allocator;
    uint32_t matches_max;       // That it shows of each part where it searches: 19,999.
    uint32_t shown_max;         // Of all the parts together, and not less than the one above.
    uint32_t scopes_max;        // Parts where it searches: 64.
    uint32_t edits_max;         // Of one step that replaces all, not above the editor's: 16,384.
    uint32_t written_bytes_max; // That one step writes, or one match: 1 MiB.
    uint32_t selections_max;    // Of selecting all, with the one of before: 10,000.
    blk_finding_looks looks;
} blk_finding_options;

// **Allocates**, once. It is closed.
blk_result blk_finding_create(const blk_finding_options *options, blk_finding **finding);

// It is closed first if it is open. The views that show it leave it before.
void blk_finding_destroy(blk_finding *finding);

// Goes over an editor, which lives until the box is closed. It searches nothing yet.
// BLK_NOTHING_TO_DO if it is already open, BLK_INVALID if `edits_max` is more than the one of the
// editor, and BLK_LIMIT_REACHED if too many objects follow the document. While it is closed, the
// ones below that look for something, go or replace are BLK_INVALID.
blk_result blk_finding_open(blk_finding *finding, blk_editor *editor);

// Forgets the matches and the parts where it searches. What was replaced already stays.
void blk_finding_close(blk_finding *finding);

#define BLK_FINDING_REGEX 1U // The text is a pattern of JavaScript, with the flags `gmu`.
#define BLK_FINDING_WHOLE_WORD 2U
#define BLK_FINDING_MATCHING_CASE 4U
#define BLK_FINDING_KEEPING_CASE 8U // `preserveCase`: what is written has the case of the match.
#define BLK_FINDING_LOOPING 16U     // After the last match comes the first one.
#define BLK_FINDING_MOVING 32U      // If it searches again, the cursor goes to the first match.

typedef struct blk_finding_asked {
    uint32_t size;         // sizeof(blk_finding_asked)
    uint32_t flags;        // BLK_FINDING_...
    blk_piece text;        // With `\n` in each line break.
    blk_piece replacement; // With any line breaks: the document keeps `\n` for each of them.
} blk_finding_asked;

// What is written in the box now. It searches again only if that may find something else.
// BLK_LIMIT_REACHED if a text is too long, and BLK_BUSY while all is replaced.
blk_result blk_finding_change(blk_finding *finding, const blk_finding_asked *asked);

// Searches only in these parts, or in all the text with none. `flags` is BLK_FINDING_MOVING or
// zero, as below. A part of several lines takes them whole, without the last one if it ends where
// that one starts. BLK_LIMIT_REACHED with more than `scopes_max`, BLK_BUSY while all is replaced,
// and BLK_INVALID for a part that is not of the text, or before `blk_finding_open`. Nothing changes
// then.
blk_result blk_finding_scopes_set(
    blk_finding *finding, const blk_range *scopes, uint32_t count, uint32_t flags);

// An empty selection does not count, and a line break alone does not take its line. So does the
// button of Monaco, and not `autoFindInSelection`.
#define BLK_FINDING_TRIMMED 64U

// Searches only in the selections. BLK_NOTHING_TO_DO if they are empty.
blk_result blk_finding_scopes_take(blk_finding *finding, uint32_t flags);

#define BLK_SEED_MULTIPLE 1U   // Also a selection of several lines.
#define BLK_SEED_ONLY_TAKEN 2U // Nothing for a cursor alone. Or else, the word where it is.
#define BLK_SEED_REGEX 4U      // For a box with BLK_FINDING_REGEX: a pattern of that same text.

// Copies what a box takes from the first selection when it opens, and says how long it is.
// BLK_NOTHING_TO_DO if there is nothing, and BLK_LIMIT_REACHED if it does not fit.
blk_result blk_editor_seed(
    blk_editor *editor, uint32_t flags, uint8_t *text, uint32_t text_max, uint32_t *text_bytes);

#define BLK_FINDING_SEARCH 0U // Again, some time after an edit. Monaco waits 100 ms.
#define BLK_FINDING_NEXT 1U
#define BLK_FINDING_PREVIOUS 2U
#define BLK_FINDING_GO 3U // To a match by its number, from zero.
#define BLK_FINDING_REPLACE 4U
#define BLK_FINDING_REPLACE_ALL 5U // Nobody else edits the document until it ends.
#define BLK_FINDING_SELECT_ALL 6U

// Starts a command, and `index` is only of BLK_FINDING_GO. BLK_BUSY if there is something else to
// finish, and BLK_NOTHING_TO_DO if the editor is read only. It uses the matches of the last search:
// after an edit the app searches first, or replacing all may do nothing because there were none.
// Replacing all takes a snapshot until it ends: BLK_LIMIT_REACHED if the document has 16 already.
blk_result blk_finding_do(blk_finding *finding, uint32_t command, uint32_t index);

// The app calls it after a command of the editor that was not of the box: the next search while
// somebody writes in it starts from the cursor. BLK_BUSY while all is replaced.
blk_result blk_finding_moved(blk_finding *finding);

// Goes on for `work` steps, more or less, and answers 1 when there is nothing left. A step takes
// some 10 to 50 nanoseconds, whatever is searched: it is one of a pattern, or 256 bytes of a text,
// and each match takes a few of them. So 10,000 are less than half a millisecond. Two things may be
// longer, and the call ends after them: writing up to `edits_max` matches, when all are replaced,
// and selecting up to `selections_max`.
uint32_t blk_finding_step(blk_finding *finding, uint32_t work);

#define BLK_FINDING_IS_CUT 1U // There are more matches than the ones that it shows.
// From where the cursor is, once `blk_finding_moved` says that it moved. Without
// BLK_FINDING_LOOPING only if there is a match in that direction, or if it is cut: then it always
// goes around the text.
#define BLK_FINDING_CAN_GO_NEXT 2U
#define BLK_FINDING_CAN_GO_BACK 4U
#define BLK_FINDING_HAS_SCOPES 8U
#define BLK_FINDING_IS_BUSY 16U // There are steps left.

#define BLK_PATTERN_GOOD 0U
#define BLK_PATTERN_WRONG 1U     // JavaScript does not take it either.
#define BLK_PATTERN_UNKNOWN 2U   // JavaScript takes it, and this does not.
#define BLK_PATTERN_TOO_LARGE 3U // It has no room.

typedef struct blk_finding_state {
    uint32_t size;  // sizeof(blk_finding_state)
    uint32_t flags; // BLK_FINDING_IS_CUT and the ones after it.
    uint32_t count; // Matches.
    uint32_t at;    // The number of the one where the last search or command left the cursor, from
                    // one, or of the last one before it. Zero is none.
    uint32_t pattern; // BLK_PATTERN_...
    // Lines that may have more matches: the pattern takes too long there, or needs too much room.
    uint32_t lines_left;
    uint32_t left_out; // Matches that did not fit when all were selected.
    // How the last command ended. BLK_BUSY if somebody edited before it did, or changed what ends a
    // word, or made the editor read only before all was replaced: then nothing was.
    // BLK_LIMIT_REACHED if something had no room: replacing all is all or nothing, so the text is
    // as it was, and `missing_bytes` says how much to reserve, or zero if that does not help: the
    // texts do not fit in the box, or its edits in `undo_steps_max` of the document.
    // BLK_SNAPSHOT_HOLDS_MEMORY only for a snapshot of the app.
    blk_result result;
    uint64_t missing_bytes;
    uint32_t undo_forgotten; // Of the document, as `blk_answer`.
    uint32_t reserved;       // Zero.
} blk_finding_state;

// BLK_NOTHING_TO_DO while it is closed.
blk_result blk_finding_get(const blk_finding *finding, blk_finding_state *state);

// Where a match is now, by its number from zero. BLK_NOTHING_TO_DO if there is no such match.
blk_result blk_finding_match(const blk_finding *finding, uint32_t index, blk_range *match);

// The box whose matches a view paints, or NULL for none. They are in its frames and in its ruler as
// decorations, while the box is open over the editor of the view.
void blk_view_finding_set(blk_view *view, blk_finding *finding);

// Folds ------------------------------------------------------------------------------------------

// How each line of a document starts: how deep it is, and whether it has anything else. Folds and
// guides need nothing else of the text. One is enough for all the editors of a document that have
// the same `tab_size`. It has the one of the last editor that took it or changed its settings, for
// all of them, so an editor with another size needs its own.
typedef struct blk_document_indents blk_document_indents;

typedef struct blk_document_indents_options {
    uint32_t size;           // sizeof(blk_document_indents_options)
    uint32_t lines_max;      // The ones after them have no folds. Zero is one for each 16 bytes of
                             // the longest text that the document may have, and 1,024 more.
    uint32_t line_bytes_max; // A longer line is not looked at for `#region`. Zero is 16 KiB, and
                             // less than that is BLK_INVALID.
    uint32_t language;       // Of `languages`, or BLK_LANGUAGE_UNKNOWN.
    blk_allocator allocator;
    blk_document *document;         // It lives longer.
    const blk_languages *languages; // The same. For its regions, and whether blank lines belong to
                                    // what is above them. Or NULL.
    uint64_t reserved;
} blk_document_indents_options;

// **Allocates**, once, 4.2 bytes for each line, and 100 KiB. It reads nothing yet.
blk_result blk_document_indents_create(
    const blk_document_indents_options *options, blk_document_indents **indents);
// After the editors that use it.
void blk_document_indents_destroy(blk_document_indents *indents);

// Reads up to so many lines more, and at least 1,024. One if there are none left. An edit reads
// what it touches, so later there is nearly always nothing to do.
uint32_t blk_document_indents_run(blk_document_indents *indents, uint32_t lines);

typedef struct blk_document_indents_info {
    uint32_t size;        // sizeof(blk_document_indents_info)
    uint32_t lines_known; // How these lines start, the first ones, is known.
    uint32_t lines_max;   // The ones after these have no room.
    uint32_t is_full;     // 1 if the lines after the known ones have none. `blk_document_reserve`
                          // makes room for them.
} blk_document_indents_info;

blk_result blk_document_indents_info_get(
    const blk_document_indents *indents, blk_document_indents_info *info);

// Another language of the same ones.
blk_result blk_document_indents_language_set(blk_document_indents *indents, uint32_t language);

// The folds and the guides of an editor use them. NULL for none, which is not possible while the
// editor has folds: others, or none, are BLK_BUSY then. The tab of the editor is theirs too, and of
// the other editors that use them.
blk_result blk_editor_indents_set(blk_editor *editor, blk_document_indents *indents);

// What can be folded in an editor, and what is folded: `FoldingController`. If the editor has a
// view, it hides the lines, and the selections go out of them.
typedef struct blk_folds blk_folds;

#define BLK_FOLDS_OFF 1U             // Without `folding`: there are none.
#define BLK_FOLDS_HAS_RANGES 2U      // The app gives them, as a server does. `foldingStrategy`.
#define BLK_FOLDS_FOLDS_IMPORTS 4U   // `foldingImportsByDefault`.
#define BLK_FOLDS_OPENS_AFTER_END 8U // `unfoldOnClickAfterEndOfLine`.

typedef struct blk_folds_options {
    uint32_t size;      // sizeof(blk_folds_options)
    uint32_t flags;     // BLK_FOLDS_OFF and the ones after it.
    uint32_t limit;     // `foldingMaximumRegions`. Zero is 5,000.
    uint32_t limit_max; // What `limit` may be later. Zero is the same. Up to 65,000. To hide all
                        // of them, `spans_max` of the view is twice this and what it was.
    uint32_t kept_max;  // Besides them, the ones made by hand or that nobody finds now. Zero is
                        // 500, and with `limit_max` they are up to 65,534.
    uint32_t reserved;
    blk_allocator allocator;
    blk_editor *editor; // It lives longer, and it has `blk_editor_indents_set`.
} blk_folds_options;

// **Allocates**, once. BLK_BUSY if the editor has them, BLK_INVALID if it has no indentation.
blk_result blk_folds_create(const blk_folds_options *options, blk_folds **folds);
// Everything that was folded opens. Before the editor, and before or after its view.
void blk_folds_destroy(blk_folds *folds);

// With another limit, or when they are turned off or on, all of them are forgotten, as in Monaco.
// BLK_BUSY while a command of the editor is open, and BLK_INVALID above `limit_max`.
blk_result blk_folds_settings_set(blk_folds *folds, uint32_t flags, uint32_t limit);
// The flags that they have now. `limit` may be NULL.
uint32_t blk_folds_settings_get(const blk_folds *folds, uint32_t *limit);

#define BLK_FOLDS_DONE 0U         // Until the text changes.
#define BLK_FOLDS_MORE 1U         // There are more steps.
#define BLK_FOLDS_NEEDS_RANGES 2U // `blk_folds_give`, for the text as it is now.

// A part of the work after an edit, less than a millisecond, but for the last one with thousands of
// cursors, which looks at each one of them. Until then, the folds move with the text. BLK_BUSY
// while a command of the editor is open.
blk_result blk_folds_step(blk_folds *folds, uint32_t *state);

#define BLK_FOLD_PLAIN 0U // Nobody knows what it is.
#define BLK_FOLD_COMMENT 1U
#define BLK_FOLD_IMPORTS 2U
#define BLK_FOLD_REGION 3U
#define BLK_FOLD_OWN 4U // From here to 255, of the app.

typedef struct blk_fold_given {
    uint32_t start_line;
    uint32_t end_line; // The last one. Without more lines than the first one, it is left out.
    uint32_t reserved; // The core writes here.
    uint32_t kind;     // BLK_FOLD_PLAIN, or one of the ones after it.
} blk_fold_given;

// The ranges for one version of the document, which are put in order where they are. With NULL the
// app has none, and then the indentation says them. BLK_NOTHING_TO_DO if the document has another
// version now, and the next step asks again, or if folding is off. BLK_INVALID if they were made
// without BLK_FOLDS_HAS_RANGES.
blk_result blk_folds_give(
    blk_folds *folds, uint64_t document_version, blk_fold_given *ranges, uint32_t count);

// The app has other ranges for the same text: the next step asks for them.
void blk_folds_forget_given(blk_folds *folds);

#define BLK_FOLDS_ALL_LEVELS UINT32_MAX

// The commands of `folding.ts`. `levels` is only of the ones that say it, and zero is the usual.
#define BLK_FOLDS_DO_FOLD                                                                          \
    0U                             // With `levels`, that many inside. Without them, the closest
                                   // one that is open.
#define BLK_FOLDS_DO_UNFOLD 1U     // `levels`: 1.
#define BLK_FOLDS_DO_FOLD_UP 2U    // `levels` of the ones around: 1.
#define BLK_FOLDS_DO_UNFOLD_UP 3U  // The same.
#define BLK_FOLDS_DO_TOGGLE 4U     // `levels`: 1.
#define BLK_FOLDS_DO_FOLD_LEVEL 5U // The ones of one level, `levels`: 1. Not around the lines.
#define BLK_FOLDS_DO_FOLD_ALL 6U
#define BLK_FOLDS_DO_UNFOLD_ALL 7U
#define BLK_FOLDS_DO_FOLD_REST 8U   // `foldAllExcept`.
#define BLK_FOLDS_DO_UNFOLD_REST 9U // `unfoldAllExcept`.
#define BLK_FOLDS_DO_FOLD_COMMENTS 10U
#define BLK_FOLDS_DO_FOLD_REGIONS 11U
#define BLK_FOLDS_DO_UNFOLD_REGIONS 12U
#define BLK_FOLDS_DO_TOGGLE_IMPORTS 13U
#define BLK_FOLDS_DO_MAKE 14U        // From what is selected: `createFoldingRangeFromSelection`.
#define BLK_FOLDS_DO_REMOVE_MADE 15U // `removeManualFoldingRanges`. After it there are steps left.
// The cursor goes where another one starts, and what hides that line opens.
#define BLK_FOLDS_DO_GO_PARENT 16U
#define BLK_FOLDS_DO_GO_PREVIOUS 17U
#define BLK_FOLDS_DO_GO_NEXT 18U

typedef struct blk_folds_command {
    uint32_t size;         // sizeof(blk_folds_command)
    uint32_t kind;         // BLK_FOLDS_DO_...
    uint32_t levels;       // Or BLK_FOLDS_ALL_LEVELS, for the recursive ones.
    uint32_t lines_count;  // Zero for the lines where the selections start.
    const uint32_t *lines; // In order, and all of them in the text.
} blk_folds_command;

// BLK_BUSY if there are steps left, or while a command of the editor is open: the app ends them
// and asks again. BLK_NOTHING_TO_DO if everything was already so. BLK_LIMIT_REACHED if some range
// made by hand had no room. After it, the main selection is seen.
blk_result blk_folds_do(blk_folds *folds, const blk_folds_command *command);

// A click with the mouse, on the arrow of a line or after its text.
#define BLK_FOLDS_PRESS_ICON 0U
#define BLK_FOLDS_PRESS_END 1U   // After the last letter, and just there.
#define BLK_FOLDS_PRESS_AFTER 2U // Further away, where there is nothing.

typedef struct blk_folds_press {
    uint32_t size; // sizeof(blk_folds_press)
    uint32_t line;
    uint32_t where;        // BLK_FOLDS_PRESS_...
    uint32_t is_around;    // With Alt: the ones that are not around it nor inside of it.
    uint32_t is_recursive; // With Shift, or with the middle button.
} blk_folds_press;

// It answers as `blk_folds_do`.
blk_result blk_folds_press_do(blk_folds *folds, const blk_folds_press *press);

// Opens what hides the place where some selection starts. Monaco does it 200 ms after the cursors
// moved. BLK_NOTHING_TO_DO if nothing hides it. BLK_BUSY as `blk_folds_do`: after an edit there are
// steps left, so the app ends them and asks again.
blk_result blk_folds_reveal(blk_folds *folds);

typedef struct blk_folds_info {
    uint32_t size;               // sizeof(blk_folds_info)
    uint32_t count;              // Ranges that there are.
    uint32_t found;              // How many there would be without a limit.
    uint32_t left_out;           // Of the ones that were kept: they had no room.
    uint32_t hidden_left_out;    // Ranges that the view could not hide or show.
    uint32_t is_stale;           // There are steps left.
    uint32_t has_folded_imports; // BLK_FOLDS_FOLDS_IMPORTS did it already. It does it once.
    uint32_t reserved;
    uint64_t version; // It goes up when something that is shown changes, but for an edit.
} blk_folds_info;

blk_result blk_folds_info_get(const blk_folds *folds, blk_folds_info *info);

#define BLK_FOLD_FOUND 0U     // From the indentation, or from the app.
#define BLK_FOLD_MADE 1U      // By hand.
#define BLK_FOLD_RECOVERED 2U // It was folded, and nobody finds it now.

typedef struct blk_fold {
    uint32_t start_line; // It is always seen.
    uint32_t end_line;   // The last one that it hides.
    uint32_t kind;       // BLK_FOLD_PLAIN, or one of the ones after it.
    uint32_t source;     // BLK_FOLD_FOUND, or one of the ones after it.
    uint32_t is_collapsed;
} blk_fold;

// They are in order of their first line, and no two have the same one. Each one hides some line.
// Only while `is_stale` they are as an edit left them: one may have a single line, which hides
// nothing, start where another one does, or be after one that starts later. And after thousands of
// edits that join or move lines without a step, only the ones that a step keeps are there: what is
// folded, and what a person made.
blk_result blk_folds_get(const blk_folds *folds, uint32_t at, blk_fold *fold);
// The number of the first one that starts at a line or after it, or how many there are, to go over
// the ones of some lines. It is zero if an edit left them out of order.
uint32_t blk_folds_from(const blk_folds *folds, uint32_t line);
// The one that starts in a line and hides some other, as for the arrow of a row on the screen and
// for a click on it, at any moment. BLK_NOTHING_TO_DO if there is none, and `*fold` stays.
blk_result blk_folds_at_line(const blk_folds *folds, uint32_t line, blk_fold *fold);

// One that is folded or was made by hand, to keep it from one session to the next.
typedef struct blk_fold_saved {
    uint32_t start_line;
    uint32_t end_line;
    int32_t checksum; // Of its second line and its last one, or 0 if nobody knows it.
    uint32_t source;
    uint32_t is_collapsed;
} blk_fold_saved;

// It answers how many there are, and writes as many as fit.
uint32_t blk_folds_save(const blk_folds *folds, blk_fold_saved *saved, uint32_t saved_max);
// Puts them back in order, if their lines are still the same ones. No cursor moves.
// `has_folded_imports` is what the information said when they were saved. BLK_LIMIT_REACHED if some
// had no room, and BLK_BUSY, and nothing changes, while a command of the editor is open.
// BLK_NOTHING_TO_DO if there is none to put back, as with a count of zero.
blk_result blk_folds_restore(
    blk_folds *folds, const blk_fold_saved *saved, uint32_t count, uint32_t has_folded_imports);

// Completion --------------------------------------------------------------------------------------

// A range as a language server gives it: lines, and units of UTF-16 of each one.
typedef struct blk_unit_range {
    uint32_t line;
    uint32_t start;
    uint32_t line_end;
    uint32_t end;
} blk_unit_range;

typedef struct blk_unit_edit {
    blk_unit_range range;
    blk_piece text;
} blk_unit_edit;

// What was accepted before, to select it again (`suggestMemory`). One is enough for all the editors
// of an app, which may save it.
typedef struct blk_picks blk_picks;

#define BLK_PICKS_FIRST 0U  // `suggestSelection`.
#define BLK_PICKS_RECENT 1U // `recentlyUsed`.
#define BLK_PICKS_RECENT_BY_PREFIX 2U

typedef struct blk_picks_options {
    uint32_t size;           // sizeof(blk_picks_options)
    uint32_t picks_max;      // Zero is 300. Up to 65,535. One more takes the oldest third away.
    uint32_t text_bytes_max; // Of all of them. Zero is 16 KiB.
    uint32_t selection;      // BLK_PICKS_...
    blk_allocator allocator;
    uint64_t reserved;
} blk_picks_options;

// **Allocates**, once. The proposals that use them go first.
blk_result blk_picks_create(const blk_picks_options *options, blk_picks **picks);
void blk_picks_destroy(blk_picks *picks);

// Another way to select forgets all of them, as each way remembers another thing. The same one
// changes nothing.
blk_result blk_picks_selection_set(blk_picks *picks, uint32_t selection);
uint32_t blk_picks_selection_get(const blk_picks *picks);

// One, as it is saved.
typedef struct blk_pick {
    blk_piece key;
    blk_piece insert;
    uint32_t kind;
    uint32_t reserved;
} blk_pick;

uint32_t blk_picks_count(const blk_picks *picks);
// From the oldest one. The texts are valid until the next change.
blk_result blk_picks_get(const blk_picks *picks, uint32_t at, blk_pick *pick);
// Puts back one that was saved, in the same order. One that says nothing is left out. BLK_INVALID,
// and nothing changes, with the texts that `blk_picks_get` gave of the same ones: the app copies
// them before. The ones of another `blk_picks` are fine.
blk_result blk_picks_restore(blk_picks *picks, const blk_pick *pick);

// The proposals of an editor: when they are asked, which ones match and in what order, which one is
// selected, and what accepting one does. All of it as Monaco.
//
// The core asks nobody and has no clock. After anything that the editor does, the app reads
// `blk_completion_state`: if there is a request, it asks its sources, which may take their time,
// and gives the answer. If `is_quick`, it calls `blk_completion_tick` after its delay.
typedef struct blk_completion blk_completion;

#define BLK_COMPLETION_NONE UINT32_MAX
#define BLK_COMPLETION_SOURCES_MAX 63U
#define BLK_COMPLETION_CHOICES UINT32_MAX // The source of the options of a snippet: the core.
#define BLK_COMPLETION_BLOCKS_MAX 64U

#define BLK_COMPLETION_DEPRECATED 1U          // `suggest.showDeprecated`.
#define BLK_COMPLETION_LETTERS 2U             // `suggestOnTriggerCharacters`.
#define BLK_COMPLETION_COMMITS 4U             // `acceptSuggestionOnCommitCharacter`.
#define BLK_COMPLETION_REPLACE 8U             // `suggest.insertMode` is `replace`.
#define BLK_COMPLETION_GRACEFUL 16U           // `suggest.filterGraceful`.
#define BLK_COMPLETION_WEAK 32U               // Without `suggest.matchOnWordStartOnly`.
#define BLK_COMPLETION_REOPEN 64U             // `suggest.reopenOnDelete`.
#define BLK_COMPLETION_QUIET_IN_SNIPPETS 128U // `suggest.snippetsPreventQuickSuggestions`.
#define BLK_COMPLETION_LOCALITY 256U          // `suggest.localityBonus`. It needs `near_max`.

#define BLK_QUICK_OFF 0U // `quickSuggestions`.
#define BLK_QUICK_ON 1U
#define BLK_QUICK_INLINE 2U        // Only as ghost text, which is of the app.
#define BLK_QUICK_WITHOUT_GHOST 3U // `offWhenInlineCompletions`.

#define BLK_SNIPPETS_INLINE 0U // `snippetSuggestions`.
#define BLK_SNIPPETS_TOP 1U
#define BLK_SNIPPETS_BOTTOM 2U
#define BLK_SNIPPETS_NONE 3U

#define BLK_FOCUS_ALWAYS 0U // `suggest.selectionMode`.
#define BLK_FOCUS_NEVER 1U
#define BLK_FOCUS_LETTER 2U // `whenTriggerCharacter`.
#define BLK_FOCUS_QUICK 3U  // `whenQuickSuggestion`.

#define BLK_ENTER_OFF 0U // `acceptSuggestionOnEnter`.
#define BLK_ENTER_ON 1U
#define BLK_ENTER_SMART 2U // Only if the text would change.

typedef struct blk_completion_settings {
    uint32_t size;        // sizeof(blk_completion_settings)
    uint32_t flags;       // BLK_COMPLETION_DEPRECATED and the ones after it.
    uint32_t quick_plain; // BLK_QUICK_...
    uint32_t quick_comments;
    uint32_t quick_strings;
    uint32_t snippets;     // BLK_SNIPPETS_...
    uint32_t focus;        // BLK_FOCUS_...
    uint32_t enter;        // BLK_ENTER_...
    uint32_t hidden_kinds; // A bit for each kind: `suggest.showMethods` and the others.
    uint32_t reserved;
} blk_completion_settings;

// The ones of Monaco. The app fills `size` first, as with any answer.
blk_result blk_completion_settings_usual(blk_completion_settings *settings);

typedef struct blk_completion_options {
    uint32_t size;             // sizeof(blk_completion_options)
    uint32_t items_max;        // Proposals of all the lists. Zero is 10,000.
    uint32_t text_bytes_max;   // Of their texts. Zero is 64 for each one.
    uint32_t near_max;         // How many may have a distance. Zero is none.
    uint32_t insert_bytes_max; // Of the text that one inserts. Zero is 64 KiB.
    uint32_t edits_max;        // The other edits of one. Zero is 256.
    uint32_t typed_bytes_max;  // Of what is typed over, for `TM_SELECTED_TEXT`. Zero is 64 KiB.
    uint32_t letters_max;      // Letters that open the proposals. Zero is 256.
    blk_allocator allocator;
    blk_editor *editor; // It lives longer.
    blk_picks *picks;   // They live longer. It may not be NULL.
    // Only read while they are made. NULL is the ones of `blk_completion_settings_usual`.
    const blk_completion_settings *settings;
} blk_completion_options;

// **Allocates**, once: 1.9 MiB with the usual limits. From then on it knows what
// `blk_editor_do`, `blk_editor_select` and `blk_editor_snippet` do, and also a find and an echo.
// BLK_BUSY if the editor has other ones.
blk_result blk_completion_create(
    const blk_completion_options *options, blk_completion **completion);
void blk_completion_destroy(blk_completion *completion);

// Closes what is open.
blk_result blk_completion_settings_set(
    blk_completion *completion, const blk_completion_settings *settings);
// The ones that they have now, to change one of them. It closes nothing.
blk_result blk_completion_settings_get(
    const blk_completion *completion, blk_completion_settings *settings);

// The sources of the app are the numbers from 0 to `count - 1`, and these are the letters that open
// each one: `triggerCharacters`. BLK_LIMIT_REACHED, and nothing changes, if there are too many.
blk_result blk_completion_sources_set(
    blk_completion *completion, const blk_piece *letters, uint32_t count);

// Whether there is ghost text that wants no proposals.
void blk_completion_ghost_set(blk_completion *completion, uint32_t has_ghost);

// The text or the cursors changed, and it was not a call of this editor. Any other call does it
// first if the text is another one, but for `blk_completion_state_get`, which only says that
// nothing is seen.
void blk_completion_follow(blk_completion *completion);

// After the delay, if `is_quick`. With BLK_NEEDS_TOKENS, `*line_needed` has no colours yet: the app
// calls it again when it has them. BLK_NOTHING_TO_DO if nothing is asked, as in the middle of a
// word, without the focus (`blk_editor_focus_set`), or before `blk_completion_sources_set`.
// BLK_BUSY while a sequence is open.
blk_result blk_completion_tick(blk_completion *completion, uint32_t *line_needed);

// `editor.action.triggerSuggest`. If `is_best`, `insertBestCompletion`: nobody sees them, and then
// the `task` of the state says what to do. BLK_BUSY while a sequence is open.
blk_result blk_completion_ask(blk_completion *completion, uint32_t is_best);

// As Escape, or when the editor loses the focus.
void blk_completion_cancel(blk_completion *completion);

#define BLK_COMPLETION_HIDDEN 0U
#define BLK_COMPLETION_EMPTY 1U // "No suggestions."
#define BLK_COMPLETION_OPEN 2U
#define BLK_COMPLETION_FROZEN 3U // Nothing matches any more, but they stay as they were.

#define BLK_COMPLETION_INVOKED 0U // `CompletionTriggerKind`.
#define BLK_COMPLETION_LETTER 1U
#define BLK_COMPLETION_INCOMPLETE 2U

#define BLK_COMPLETION_ACCEPT 1U    // Accept `best`, with BLK_ACCEPT_BEST.
#define BLK_COMPLETION_FALL_BACK 2U // There is none: do what the key does without proposals.

typedef struct blk_completion_state {
    uint32_t size;     // sizeof(blk_completion_state)
    uint32_t seen;     // BLK_COMPLETION_HIDDEN, or one of the ones after it.
    uint32_t count;    // Of the ones that are seen.
    uint32_t selected; // Or BLK_COMPLETION_NONE.
    uint32_t is_quick; // It waits for `blk_completion_tick`.
    uint32_t is_enter; // Enter accepts the one that is selected.
    uint32_t task; // For the app to do after the last call, or zero. The next one takes it away.
    uint32_t best;
    uint32_t left_out;         // Of the last answer: they had no room.
    uint32_t others_are_ready; // `blk_completion_other` has one.
    // What the app is asked. All zero if it is nothing.
    uint32_t request; // It only goes up. Another one, or none, takes its place at any time.
    uint32_t cause;   // BLK_COMPLETION_INVOKED, or one of the ones after it.
    uint32_t letter;  // With BLK_COMPLETION_LETTER: a code point.
    uint32_t line;
    uint32_t unit; // Of UTF-16, in the line.
    uint32_t reserved;
    uint64_t sources; // A bit for each one that is asked.
} blk_completion_state;

blk_result blk_completion_state_get(const blk_completion *completion, blk_completion_state *state);

// `CompletionItemKind` of Monaco, in its order. The numbers of LSP are others.
#define BLK_PROPOSAL_METHOD 0U
#define BLK_PROPOSAL_FUNCTION 1U
#define BLK_PROPOSAL_CONSTRUCTOR 2U
#define BLK_PROPOSAL_FIELD 3U
#define BLK_PROPOSAL_VARIABLE 4U
#define BLK_PROPOSAL_CLASS 5U
#define BLK_PROPOSAL_STRUCT 6U
#define BLK_PROPOSAL_INTERFACE 7U
#define BLK_PROPOSAL_MODULE 8U
#define BLK_PROPOSAL_PROPERTY 9U
#define BLK_PROPOSAL_EVENT 10U
#define BLK_PROPOSAL_OPERATOR 11U
#define BLK_PROPOSAL_UNIT 12U
#define BLK_PROPOSAL_VALUE 13U
#define BLK_PROPOSAL_CONSTANT 14U
#define BLK_PROPOSAL_ENUM 15U
#define BLK_PROPOSAL_ENUM_MEMBER 16U
#define BLK_PROPOSAL_KEYWORD 17U
#define BLK_PROPOSAL_TEXT 18U
#define BLK_PROPOSAL_COLOR 19U
#define BLK_PROPOSAL_FILE 20U
#define BLK_PROPOSAL_REFERENCE 21U
#define BLK_PROPOSAL_CUSTOM_COLOR 22U
#define BLK_PROPOSAL_FOLDER 23U
#define BLK_PROPOSAL_TYPE_PARAMETER 24U
#define BLK_PROPOSAL_USER 25U
#define BLK_PROPOSAL_ISSUE 26U
#define BLK_PROPOSAL_TOOL 27U
#define BLK_PROPOSAL_SNIPPET 28U
#define BLK_PROPOSAL_KINDS 29U

#define BLK_PROPOSAL_RANGE 1U        // It has ranges. Without them, the word of the cursor.
#define BLK_PROPOSAL_TEMPLATE 2U     // `insert` is a snippet.
#define BLK_PROPOSAL_KEEPS_BLANKS 4U // Its lines are not indented as the one of the cursor.
#define BLK_PROPOSAL_PRESELECTED 8U
#define BLK_PROPOSAL_IS_DEPRECATED 16U
#define BLK_PROPOSAL_EDITS 32U // It has other edits, that the app gives when it is accepted.

// The core copies the texts. The detail, the documentation, the letters that accept it and its
// command stay in the app, with `id`.
typedef struct blk_proposal {
    blk_piece label;
    blk_piece filter; // `filterText`. Without a text, the label.
    blk_piece sort;   // `sortText`. The same.
    blk_piece insert; // `insertText`.
    // Both start at the same place of the line that was asked. One that does not is left out.
    blk_unit_range range_insert;
    blk_unit_range range_replace;
    uint32_t kind;  // BLK_PROPOSAL_METHOD, or one of the ones after it.
    uint32_t id;    // Of the app.
    uint32_t flags; // BLK_PROPOSAL_RANGE, or one of the ones after it.
    uint32_t reserved;
} blk_proposal;

// The proposals of one source.
typedef struct blk_completion_list {
    uint32_t source;
    uint32_t is_incomplete; // It has more, and it is asked again when something is typed.
    const blk_proposal *proposals;
    uint32_t count;
    uint32_t reserved;
} blk_completion_list;

typedef struct blk_completion_answer {
    uint32_t size;    // sizeof(blk_completion_answer)
    uint32_t request; // The number of the state.
    const blk_completion_list *lists;
    const blk_range *blocks; // For BLK_COMPLETION_LOCALITY: the pairs of brackets around the
                             // place, from the smallest one (`blk_document_brackets_pair`).
    uint32_t lists_count;
    uint32_t blocks_count; // Up to BLK_COMPLETION_BLOCKS_MAX.
    uint64_t reserved;
} blk_completion_answer;

// What the sources that were asked said, once each. BLK_NOTHING_TO_DO if nobody waits for it any
// more. If something in it is wrong it is BLK_INVALID, and the request still waits. So it is with a
// label that `blk_completion_get` gave of the same object. BLK_BUSY while a sequence is open, and
// after it the app gives it again: it may still be waited for. BLK_LIMIT_REACHED with more blocks
// than BLK_COMPLETION_BLOCKS_MAX.
blk_result blk_completion_answer_give(
    blk_completion *completion, const blk_completion_answer *answer);

typedef struct blk_completion_item {
    blk_piece label; // Valid until something changes.
    uint32_t id;
    uint32_t source; // Or BLK_COMPLETION_CHOICES.
    uint32_t kind;
    uint32_t reserved;
} blk_completion_item;

// One of the ones that are seen, in their order.
blk_result blk_completion_get(blk_completion *completion, uint32_t at, blk_completion_item *item);

// The letters of its label that match what is written, as bytes of the label. How many there are,
// up to 128, also if they do not fit.
uint32_t blk_completion_letters(
    blk_completion *completion, uint32_t at, uint32_t *places, uint32_t places_max);

#define BLK_COMPLETION_NEXT 0U
#define BLK_COMPLETION_PREVIOUS 1U
#define BLK_COMPLETION_FIRST 2U
#define BLK_COMPLETION_LAST 3U

// BLK_NOTHING_TO_DO if none is seen.
blk_result blk_completion_select(blk_completion *completion, uint32_t go);
blk_result blk_completion_select_at(blk_completion *completion, uint32_t at);

// `atEndOfWord`: whether Tab may complete.
uint32_t blk_completion_is_word_end(blk_completion *completion);

// Before a text is typed, only for an app with letters that accept: `commits` are the ones of the
// proposal that is selected. If `*accepts` is 1, the app accepts it first, with BLK_ACCEPT_COMMIT,
// and then it types the text. BLK_BUSY while a sequence is open.
blk_result blk_completion_will_type(
    blk_completion *completion, blk_piece text, blk_piece commits, uint32_t *accepts);

#define BLK_ACCEPT_OTHER_MODE 1U  // The mode that is not the one of BLK_COMPLETION_REPLACE.
#define BLK_ACCEPT_WITH_OTHERS 2U // `blk_completion_other` may put another one in its place.
#define BLK_ACCEPT_COMMIT 4U      // As `blk_completion_will_type` said.
#define BLK_ACCEPT_BEST 8U        // The `best` of the state.
#define BLK_ACCEPT_INSTEAD 16U    // In place of the last one, as `blk_completion_other` said.
#define BLK_ACCEPT_ASKS 32U       // Its command asks for proposals again.
// Its other edits come later: `blk_completion_late_edits`. With some `edits`, those are all.
#define BLK_ACCEPT_LATE 64U

typedef struct blk_completion_accept {
    uint32_t size; // sizeof(blk_completion_accept)
    uint32_t at;   // Of the ones that are seen.
    uint32_t flags;
    uint32_t edits_count;
    const blk_unit_edit *edits; // `additionalTextEdits`, of the text that was asked. Or none.
    const blk_snippet *values;  // For its variables: only what the app knows is read. Or NULL.
} blk_completion_accept;

typedef struct blk_completion_accepted {
    uint32_t size; // sizeof(blk_completion_accepted)
    uint32_t id;
    uint32_t source;
    uint32_t line_needed; // These four, as `blk_editor_answer`.
    uint64_t missing_bytes;
    uint32_t undo_forgotten;
    uint32_t is_almost_full;
} blk_completion_accepted;

// Accepts one. BLK_NOTHING_TO_DO if the editor is read-only, and nothing changes. Also with
// BLK_ACCEPT_INSTEAD, if another person deleted something that the last one had replaced: that one
// stays then.
//
// If it is refused, the text and the list are as they were, and after giving what is missing it can
// be accepted again. Only if it is BLK_ACCEPT_INSTEAD and has other edits, the one that was there
// may be gone. If its other edits had room and its text did not, they went in and out again: a
// cursor of another editor that was in what they replace may be beside it. BLK_INVALID also when
// two cursors would write over the same letters, as two of them in one word. BLK_LIMIT_REACHED also
// with more edits than the `edits_max` of the proposals, and BLK_BUSY while a sequence is open.
// `accepted` may be NULL.
blk_result blk_completion_accept_one(blk_completion *completion,
    const blk_completion_accept *accept, blk_completion_accepted *accepted);

// What accepting one would write at the main cursor, without its other edits, to show it before.
// The variables of a snippet have only their text by default. `flags` is zero or
// BLK_ACCEPT_OTHER_MODE. The text goes to `text`, and `edit` says the rest. BLK_LIMIT_REACHED if it
// does not fit, and `edit->text_bytes` is what it needs, or zero if it is the editor who has no
// room. BLK_BUSY while a sequence is open.
blk_result blk_completion_preview(blk_completion *completion, uint32_t at, uint32_t flags,
    uint8_t *text, uint64_t text_bytes_max, blk_edit *edit);

// Which one takes the place of the last one that was accepted with BLK_ACCEPT_WITH_OTHERS.
// BLK_NOTHING_TO_DO if there is none, or if the text is another one since then, by anybody: what
// somebody else wrote is never taken out with it.
blk_result blk_completion_other(blk_completion *completion, uint32_t is_next, uint32_t *at);

// The other edits of the last one, that came late. BLK_NOTHING_TO_DO if something changed before
// them or in what one of them replaces, or if undo took out the one that they are of: then none
// goes in, and they are of no use. If they are refused, they can be given again: BLK_BUSY while a
// sequence is open, and BLK_LIMIT_REACHED as above. Before the proposal is accepted they are not
// late: they go in `edits` with it. `accepted` may be NULL.
blk_result blk_completion_late_edits(blk_completion *completion, const blk_unit_edit *edits,
    uint32_t edits_count, blk_completion_accepted *accepted);

// Hints of a server -------------------------------------------------------------------------------

// What an app needs to show the inlay hints and the code lenses of a language server. It asks for
// the text of `blk_view_near` when the view moves, and some time after the text changes. A hint
// goes to `blk_view_hint_add` with the range of `blk_editor_hint_place`, and a lens is a zone above
// its line. When the answer comes, the app removes the ones that it had in those ranges and adds
// the new ones: what is on the screen stays where it is.

// The text on the screen, and another screen above and below, without hidden lines. Each range has
// `lines_more` lines more at each end, and the ones that share a line are one. Monaco has 30 of
// them for hints. Copies as many as fit, and `*count` is how many there are. BLK_NEEDS_WIDTHS as
// `blk_view_frame`.
blk_result blk_view_near(
    blk_view *view, uint32_t lines_more, blk_range *ranges, uint32_t ranges_max, uint32_t *count);

// What the hint of a place goes with: the part of its word before it, and then it goes after that
// range, or the rest of the word. Without a word, of its token. The marks of Monaco are
// BLK_MARK_END_AFTER, and BLK_MARK_COLLAPSES if the range is not empty.
typedef struct blk_hint_place {
    uint32_t size; // sizeof(blk_hint_place)
    uint32_t is_after;
    uint64_t start;
    uint64_t end;
} blk_hint_place;

// BLK_BUSY while a sequence is open.
blk_result blk_editor_hint_place(blk_editor *editor, uint64_t place, blk_hint_place *found);

#define BLK_HINT_ROOM_ANY UINT32_MAX

#define BLK_HINT_LABEL_HIDDEN 0U
#define BLK_HINT_LABEL_WHOLE 1U
#define BLK_HINT_LABEL_CUT 2U // After `shown_bytes` goes one letter: `…`.

// A part of the text of a hint. The parts of a hint go together, in order, and the hints by where
// they are.
typedef struct blk_hint_label {
    blk_piece text; // Up to 65,535 bytes.
    uint32_t line;
    uint32_t hint; // A number of the app: larger for each hint of a line.
    uint32_t room; // Units of UTF-16 that all of the hint takes, or BLK_HINT_ROOM_ANY.
    // What it answers.
    uint32_t shown; // BLK_HINT_LABEL_...
    uint32_t shown_bytes;
    uint32_t shown_units; // With the letter of a cut one.
    uint32_t pad;         // Thin spaces after it, U+200A, until it takes its room.
    uint32_t reserved;    // Zero.
} blk_hint_label;

// Says how much of each one is seen. `units_max` is `editor.inlayHints.maximumLength`, of the hints
// of one line together: 43 in Monaco, and zero is all of them. Any thread.
blk_result blk_hint_labels_fit(blk_hint_label *labels, uint32_t count, uint32_t units_max);

// While a person writes, the hints before the cursor take as much room as the ones that they
// replace, so the cursor does not jump. `now` has only the ones of its line that end before it, and
// `had` the units that each one of before was shown with. Monaco does it for 800 ms, and then asks
// `blk_hint_labels_fit` again without a room. Any thread.
blk_result blk_hint_labels_keep(
    blk_hint_label *now, uint32_t now_count, const uint32_t *had, uint32_t had_count);

// Formatting --------------------------------------------------------------------------------------

// When the formatter of a language is asked, and whether its answer is still good: `formatOnType`,
// `formatOnPaste` and the command to format of Monaco. One for each editor.
//
// The core asks nobody. After anything that the editor does, the app reads `blk_formatting_state`.
// If there is a request, it asks its server, makes the edits smaller with `blk_smaller_run`, and
// gives them to `blk_formatting_answer`. The request is dropped when the answer would be of
// another text: after a letter, when something changes up to its line, and otherwise with any
// change and when the cursor moves. After a letter the text below its line may change, but an
// answer that goes as far as what changed there comes late too, and none of its edits goes in.
typedef struct blk_formatting blk_formatting;

#define BLK_FORMATTING_ON_TYPE 1U  // `formatOnType`
#define BLK_FORMATTING_ON_PASTE 2U // `formatOnPaste`

typedef struct blk_formatting_options {
    uint32_t size; // sizeof(blk_formatting_options)
    uint32_t flags;
    blk_allocator allocator;
    blk_editor *editor; // It lives longer.
} blk_formatting_options;

// **Allocates**, once, less than 1 KiB. BLK_BUSY if the editor has one already.
blk_result blk_formatting_create(
    const blk_formatting_options *options, blk_formatting **formatting);
void blk_formatting_destroy(blk_formatting *formatting);

uint32_t blk_formatting_flags_get(const blk_formatting *formatting);
// These two drop what was asked.
blk_result blk_formatting_flags_set(blk_formatting *formatting, uint32_t flags);
// `autoFormatTriggerCharacters`: the letters after which the server wants to format. More than 64
// are BLK_LIMIT_REACHED, and nothing changes.
blk_result blk_formatting_letters_set(blk_formatting *formatting, blk_piece letters);

// By hand, or before saving. A NULL range is all of the text. BLK_BUSY while a sequence is open.
blk_result blk_formatting_ask(blk_formatting *formatting, const blk_range *range);
void blk_formatting_cancel(blk_formatting *formatting);

#define BLK_FORMATTING_TYPED 1U // `textDocument/onTypeFormatting`, at `start`.
#define BLK_FORMATTING_PASTED 2U
#define BLK_FORMATTING_ASKED 3U

typedef struct blk_formatting_state {
    uint32_t size;    // sizeof(blk_formatting_state)
    uint32_t request; // Zero if nobody is asked.
    uint32_t cause;
    uint32_t letter; // The code point that was typed, or zero.
    uint64_t start;  // What to format.
    uint64_t end;
} blk_formatting_state;

blk_result blk_formatting_state_get(blk_formatting *formatting, blk_formatting_state *state);

// Applies the answer to a request, in a group of undo of its own, and the cursors stay where they
// were. Monaco has BLK_EDIT_MOVES_ANCHORS in every edit, but not in one that changes all of the
// text. BLK_NOTHING_TO_DO if it came late: the text is as it was. With any other result that is not
// BLK_OK the text is as it was too, and the same answer can be given again: after BLK_BUSY, once
// the sequence that is open ends, and after BLK_LIMIT_REACHED, once `missing_bytes` are reserved.
// `answer` may be NULL.
blk_result blk_formatting_answer(blk_formatting *formatting, uint32_t request,
    const blk_edit *edits, uint32_t count, blk_editor_answer *answer);

// Signatures --------------------------------------------------------------------------------------

// When the signatures of a function are asked, seen and closed while its arguments are written, as
// `parameterHints` of Monaco. The app has their texts and paints them: here is only how many there
// are and which one is seen.
//
// The core asks nobody and has no clock. After anything that the editor does, the app reads
// `blk_signatures_state`. If there is a request, it asks its source and gives the answer. While
// `is_waiting`, it calls `blk_signatures_tick` after a delay, which is 120 ms in Monaco and starts
// again each time that `turn` changes.
typedef struct blk_signatures blk_signatures;

#define BLK_SIGNATURES_AUTOMATIC 1U // `parameterHints.enabled`: a letter asks for them.
#define BLK_SIGNATURES_CYCLE 2U     // `parameterHints.cycle`. Monaco has both.

typedef struct blk_signatures_options {
    uint32_t size; // sizeof(blk_signatures_options)
    uint32_t flags;
    blk_allocator allocator;
    blk_editor *editor; // It lives longer.
} blk_signatures_options;

// **Allocates**, once: less than 1 KiB. From then on they know what the editor does. BLK_BUSY if it
// has them already.
blk_result blk_signatures_create(
    const blk_signatures_options *options, blk_signatures **signatures);
void blk_signatures_destroy(blk_signatures *signatures);

// Without BLK_SIGNATURES_AUTOMATIC they are closed.
blk_result blk_signatures_flags_set(blk_signatures *signatures, uint32_t flags);
uint32_t blk_signatures_flags_get(const blk_signatures *signatures);

// The letters that open them, and the ones that only ask again: `triggerCharacters` and
// `retriggerCharacters`. They are closed. BLK_LIMIT_REACHED, and nothing changes, if there are more
// than 64 of them.
blk_result blk_signatures_letters_set(
    blk_signatures *signatures, blk_piece letters, blk_piece again);

// The text or the cursors changed, and it was not a call of this editor.
void blk_signatures_follow(blk_signatures *signatures);

void blk_signatures_tick(blk_signatures *signatures);

// `editor.action.triggerParameterHints`.
void blk_signatures_ask(blk_signatures *signatures);

// As Escape, or when the editor loses the focus.
void blk_signatures_cancel(blk_signatures *signatures);

#define BLK_SIGNATURES_INVOKED 1U // `SignatureHelpTriggerKind`, as in LSP.
#define BLK_SIGNATURES_LETTER 2U
#define BLK_SIGNATURES_CHANGE 3U // The text or the cursor.

typedef struct blk_signatures_state {
    uint32_t size;  // sizeof(blk_signatures_state)
    uint32_t seen;  // The request that the ones that are seen answered. Zero if there are none.
    uint32_t count; // Of them.
    uint32_t active;
    uint32_t is_waiting; // For `blk_signatures_tick`.
    uint32_t turn;
    // What the app is asked. All zero if it is nothing. The source is told which ones are seen.
    uint32_t request;  // It only goes up. Another one, or none, takes its place at any time.
    uint32_t cause;    // BLK_SIGNATURES_INVOKED, or one of the ones after it.
    uint32_t letter;   // With BLK_SIGNATURES_LETTER: a code point.
    uint32_t is_again; // `isRetrigger`.
    uint32_t line;
    uint32_t unit; // Of UTF-16, in the line.
} blk_signatures_state;

// BLK_BUSY while a sequence is open: what was asked is of the place before it, and at its end it is
// asked again.
blk_result blk_signatures_state_get(blk_signatures *signatures, blk_signatures_state *state);

// How many there are, and which one is the best: the first one if `active` is none of them, as LSP
// says. None, or an error of the source, closes them.
// BLK_NOTHING_TO_DO if nobody waits for it any more, and then the app forgets those texts. BLK_BUSY
// while a sequence is open, and they are of no use after it.
blk_result blk_signatures_answer(
    blk_signatures *signatures, uint32_t request, uint32_t count, uint32_t active);

// `showNextParameterHint` and `showPrevParameterHint`.
void blk_signatures_select(blk_signatures *signatures, uint32_t is_next);

// Suggestions -------------------------------------------------------------------------------------

// Text that a source suggests, seen inside of the text before it is accepted: `inlineSuggest` of
// Monaco. The app asks its sources and paints. Here is which one is seen, which letters are painted
// and where, and what accepting it writes.
//
// The app asks when the text or the cursor changes, after a delay, and gives all the answers
// together. The ones that there are follow each edit of the document, whoever makes it.
typedef struct blk_suggestions blk_suggestions;

#define BLK_SUGGESTIONS_PREFIX 0U // `mode`: only at the end of what it replaces.
#define BLK_SUGGESTIONS_SUBWORD 1U
#define BLK_SUGGESTIONS_SUBWORD_SMART 2U // The one of Monaco: not before the cursor.

typedef struct blk_suggestions_options {
    uint32_t size; // sizeof(blk_suggestions_options)
    uint32_t mode;
    blk_allocator allocator;
    blk_editor *editor;          // It lives longer.
    uint32_t count_max;          // 64.
    uint32_t text_bytes_max;     // Of all of them: 256 KiB.
    uint32_t parts_max;          // Of one of them: 256.
    uint32_t edits_max;          // Of `others`, when one is accepted: 64.
    uint32_t proposal_bytes_max; // Of the text of `blk_suggestions_behind`: 16 KiB.
    uint32_t reserved;           // Zero.
} blk_suggestions_options;

// **Allocates**, once. A zero in a limit is the number that its comment says. BLK_LIMIT_REACHED if
// one is too large, or if too many objects follow the document.
blk_result blk_suggestions_create(
    const blk_suggestions_options *options, blk_suggestions **suggestions);
void blk_suggestions_destroy(blk_suggestions *suggestions);

typedef struct blk_suggestion {
    uint64_t start; // What it replaces, of the text as it is now.
    uint64_t end;
    blk_piece text;    // Copied. Its line breaks are only `\n`.
    uint32_t id;       // Never the one of another list. Not UINT32_MAX.
    uint32_t reserved; // Zero.
} blk_suggestion;

// The one that is seen stays first if it is still good. Monaco does it after undo, redo or a part
// that was accepted, when the person asks, and with a source that is stable.
#define BLK_SUGGESTIONS_KEEP 1U

// A new list, in the place of the one that there was. None clears it. BLK_INVALID, and nothing
// changes, if a place or a text is wrong, or if a text is one that these suggestions paint.
// BLK_LIMIT_REACHED if some of the last ones did not fit.
blk_result blk_suggestions_set(
    blk_suggestions *suggestions, const blk_suggestion *list, uint32_t count, uint32_t flags);

typedef struct blk_ghost_part {
    uint64_t place;      // Of the document.
    blk_piece text;      // Until the next call about these suggestions or their document.
    uint32_t is_further; // With `blk_suggestions_behind`: more than its proposal would write.
    uint32_t reserved;
} blk_ghost_part;

typedef struct blk_suggestions_state {
    uint32_t size;        // sizeof(blk_suggestions_state)
    uint32_t count;       // The ones that can be seen now. Zero if there are none.
    uint32_t index;       // Of the one that is seen, among those.
    uint32_t id;          // UINT32_MAX without one.
    uint32_t parts_count; // Zero if it cannot be painted so. A proposal that is seen alone
                          // (`blk_suggestions_behind`) has parts, and no `count` and no `id`.
    uint32_t reserved;
    const blk_ghost_part *parts; // Until the next call about these suggestions or their document.
} blk_suggestions_state;

// What is seen at one of the cursors of the editor. The first one is the main one, and the other
// ones have what `blk_suggestions_accept` would write there.
blk_result blk_suggestions_state_get(
    blk_suggestions *suggestions, uint32_t cursor, blk_suggestions_state *state);

// The next one or the one before, around the ends.
void blk_suggestions_select(blk_suggestions *suggestions, uint32_t is_next);

// While a list of proposals is open, only a suggestion that goes on from what the proposal that is
// selected would write is seen, and that is what is accepted (`suggestWidgetInlineCompletions`).
// `blk_completion_preview` says what it would write. With `is_preview`, the proposal is seen also
// alone (`suggest.preview`), and accepting it is of its list. `mode` is `suggest.previewMode`.
//
// The app says it again after each change of the text or of the list, and NULL when it closes.
// After a change nothing is seen until then. BLK_LIMIT_REACHED if its text does not fit, and then
// nothing is seen either. BLK_INVALID, and nothing changes, if it is the text of a proposal that
// these suggestions paint.
blk_result blk_suggestions_behind(
    blk_suggestions *suggestions, const blk_edit *proposal, uint32_t mode, uint32_t is_preview);

#define BLK_SUGGESTIONS_ALL 0U
#define BLK_SUGGESTIONS_WORD 1U // The next word of it.
#define BLK_SUGGESTIONS_LINE 2U

// Writes it, or a part of it, at every cursor where it is painted, and the other cursors go away.
// All of it clears the list. In one group of undo. BLK_NOTHING_TO_DO if none is painted.
//
// `others` are its `additionalTextEdits`, such as an import, in the text as it is now. They are
// written only if nothing of it is left, with any line breaks. BLK_INVALID, and nothing changes, if
// one of them overlaps. BLK_BUSY while a sequence is open.
blk_result blk_suggestions_accept(blk_suggestions *suggestions, uint32_t part,
    const blk_edit *others, uint32_t others_count, blk_editor_answer *answer);

// Suggested edits ---------------------------------------------------------------------------------

// An edit that a source suggests anywhere in the text, that may take out what is there: the inline
// edits of Monaco. It is cut in the pieces that really change, which follow what is typed. Doing a
// part of one by hand leaves the rest of it. Any other change that touches a piece drops them all,
// and so do 20 commands without any of it. The app asks its sources, and paints.
typedef struct blk_next_edit blk_next_edit;

typedef struct blk_next_edit_options {
    uint32_t size;     // sizeof(blk_next_edit_options)
    uint32_t reserved; // Zero.
    blk_allocator allocator;
    blk_editor *editor;      // It lives longer.
    uint32_t pieces_max;     // 256.
    uint32_t text_bytes_max; // Of what it takes out, and of what it writes: 64 KiB.
    uint32_t lines_max;      // The same: 2,048.
    uint32_t reserved_more;  // Zero.
    // Of one answer of `blk_next_edit_show`. Zero is for an app that never asks for them, and then
    // it takes no memory. 1,024 are enough for a screen.
    uint32_t boxes_max;
    // Of the lines that change, as they would be: 64 KiB. Only with `boxes_max`.
    uint32_t lines_bytes_max;
} blk_next_edit_options;

// **Allocates**, three times. A zero in a limit is the number that its comment says.
// BLK_LIMIT_REACHED if too many objects follow the document.
blk_result blk_next_edit_create(const blk_next_edit_options *options, blk_next_edit **next_edit);
void blk_next_edit_destroy(blk_next_edit *next_edit);

// In the place of the one that there was. NULL only clears it. BLK_NOTHING_TO_DO if it changes
// nothing, and BLK_LIMIT_REACHED if it does not fit. In both cases there is none.
//
// It compares what goes out with what comes in, all of it in this call, and who types waits for
// it: 4 ms for 20 lines where every one changes in part, measured in one computer of 2026. It
// stops after 4 million steps, which are 20 to 45 ms there, and then what it did not compare is
// one piece. To see each change of a larger edit, it is better cut in several.
blk_result blk_next_edit_set(blk_next_edit *next_edit, const blk_suggestion *edit);

typedef struct blk_next_edit_state {
    uint32_t size;          // sizeof(blk_next_edit_state)
    uint32_t pieces_count;  // Zero without an edit.
    const blk_edit *pieces; // In order. Until the next call about it or about its document.
    uint32_t is_near;       // The main cursor is in its lines, or in the line before or after them.
    uint32_t is_typed;      // The last command did a part of it.
} blk_next_edit_state;

blk_result blk_next_edit_state_get(blk_next_edit *next_edit, blk_next_edit_state *state);

// Writes all the pieces, in one group of undo, and leaves one cursor after the last one.
// BLK_NOTHING_TO_DO if there is none, or if it is only a place to go to. BLK_BUSY while a sequence
// is open.
blk_result blk_next_edit_accept(blk_next_edit *next_edit, blk_editor_answer *answer);

// It changes nothing: `edit.start` is a place to go to, and its text and its end do not count.
#define BLK_OFFER_PLACE 1U
// What it does is told at `label`, with a text of the app, until the person goes there. Then it is
// as any other edit: Tab goes to it before it is accepted, if some of it is not on the screen. With
// the cursor beside the label, Tab accepts it from there, as the person has read what it does.
#define BLK_OFFER_LABEL 2U
#define BLK_OFFER_RENAME 4U // It is another name for something: it is shown word by word.
#define BLK_OFFER_ASKED 8U  // The person asked for it, so what is on the screen needs one Tab.

typedef struct blk_offer {
    uint32_t size;  // sizeof(blk_offer)
    uint32_t flags; // BLK_OFFER_...
    blk_suggestion edit;
    uint64_t label;
} blk_offer;

// As `blk_next_edit_set`, with what else its source knows. With the `id` of the one that there is,
// it is the same one again: it goes on as it was, and its source is not told that it ended. While
// some letter on the screen has no width, nobody knows if it is seen, and Tab goes there first: the
// app gives them and offers it again. BLK_INVALID with BLK_OFFER_PLACE and BLK_OFFER_LABEL at
// once.
blk_result blk_next_edit_offer(blk_next_edit *next_edit, const blk_offer *offer);

// In which way it is shown, with the rules of Monaco.
#define BLK_WAY_HIDDEN 0U    // There is none.
#define BLK_WAY_INSERTION 1U // Its letters go in the row, as ghost text.
#define BLK_WAY_ROWS 2U      // The same, with more rows.
#define BLK_WAY_DELETION 3U  // What goes out has a mark.
// Each new word is under the old one, or over it if it would not be on the screen.
#define BLK_WAY_WORDS 4U
#define BLK_WAY_LINES 5U  // The new lines are under the old ones.
#define BLK_WAY_BESIDE 6U // They are at the right of the old ones.
#define BLK_WAY_MARK 7U   // Only that there is one. The first Tab shows it.
#define BLK_WAY_PLACE 8U
#define BLK_WAY_LABEL 9U

#define BLK_BOX_OLD 0U         // Around what goes out.
#define BLK_BOX_OLD_LETTERS 1U // The letters that go out.
#define BLK_BOX_NEW 2U         // Around what comes in. What is under it is not seen.
#define BLK_BOX_NEW_LETTERS 3U // Behind the letters that come in.
#define BLK_BOX_TEXT 4U        // Letters of `text` of the answer. None of them is a tab.
#define BLK_BOX_TEXT_OLD 5U    // Letters of the document. One may be a tab only as a blank.
#define BLK_BOX_COVER 6U       // Letters of a row that are painted in another place: only the back.
#define BLK_BOX_ARROW 7U       // From a word to the new one.
#define BLK_BOX_MARK 8U        // Something small under the place.
#define BLK_BOX_PLACE 9U       // Where to go, or where the label starts. It has no width.
#define BLK_BOX_FAR 10U        // Around the small window for what is out of the screen.
// Only of a view with `bidi_bytes_max`: as the ones without it, but from right to left. A box of
// letters goes to one side, and the first ones of a `_FROM_RIGHT` are at its right.
#define BLK_BOX_TEXT_FROM_RIGHT 11U
#define BLK_BOX_TEXT_OLD_FROM_RIGHT 12U
#define BLK_BOX_ARROW_FROM_RIGHT 13U

// A part of what is painted, in the order in which it is. As in `blk_view_box`, the pixels are from
// the start of everything.
typedef struct blk_next_edit_box {
    uint64_t top;
    uint32_t left;
    uint32_t width;
    uint32_t height;
    uint32_t kind;       // BLK_BOX_...
    uint32_t text;       // Where its letters start, in `text` or in the document.
    uint32_t text_bytes; // Zero without letters.
    uint32_t colours_first;
    uint32_t colours_count;
} blk_next_edit_box;

typedef struct blk_next_edit_colour {
    uint32_t end;  // In `text`: up to here. It may be out of the box.
    uint32_t type; // As in `blk_token`.
} blk_next_edit_colour;

// How the app wants them. Zero is as Monaco does if nobody says anything.
#define BLK_SHOW_KEEPS_ROWS 1U    // No row moves to leave room: `allowCodeShifting` "horizontal".
#define BLK_SHOW_KEEPS_LETTERS 2U // Nor does the rest of a row: "never".
#define BLK_SHOW_NOT_BESIDE 4U    // `renderSideBySide` "never".
#define BLK_SHOW_MARKS 8U         // `showCollapsed`: a mark, until the person goes there.
#define BLK_SHOW_NOT_FAR 16U      // Without `showLongDistanceHint`.

#define BLK_SIDE_SEEN 0U
#define BLK_SIDE_ABOVE 1U // It is out of the screen, or in a fold.
#define BLK_SIDE_BELOW 2U

typedef struct blk_next_edit_shown {
    uint32_t size; // sizeof(blk_next_edit_shown)
    uint32_t way;  // BLK_WAY_...
    // The room that it asks for. The app makes it, with a zone after `room_line` or a hint at
    // `room_place`, and takes it out when the answer has no room.
    uint64_t room_place;
    const blk_next_edit_box *boxes; // Until the next call about it or about its document.
    const uint8_t *text;
    const blk_next_edit_colour *colours;
    uint32_t boxes_count;
    uint32_t left_out;    // The boxes that did not fit.
    uint32_t room_line;   // UINT32_MAX without a zone, or before the first line.
    uint32_t room_height; // Zero without a zone.
    uint32_t room_width;  // Zero without a hint.
    uint32_t line;        // The first one that changes, for the margin.
    uint32_t side;        // BLK_SIDE_...
    uint32_t is_first;    // It was never shown before: only one answer says it.
} blk_next_edit_shown;

// What to paint over the view of the editor. The app asks after each frame, as with what else is
// over the text. BLK_NEEDS_WIDTHS as `blk_view_frame`, and BLK_UNSUPPORTED without a view or
// without `boxes_max`. Its letters have no colours until the lines above it do, which below the
// screen takes some `blk_document_colours_run`.
blk_result blk_next_edit_show(blk_next_edit *next_edit, uint32_t flags, blk_next_edit_shown *shown);

#define BLK_KEY_NONE 0U   // It is of the editor, such as an indentation.
#define BLK_KEY_JUMP 1U   // `blk_next_edit_jump`.
#define BLK_KEY_ACCEPT 2U // `blk_next_edit_accept`.

// What Tab does now, as it was shown last. Nothing changes, however many times an app asks. An edit
// that is all in a fold needs BLK_KEY_JUMP first, also beside the line of the cursor.
uint32_t blk_next_edit_key(blk_next_edit *next_edit);

// The cursor goes there and the screen shows it. Then Tab accepts it, until `blk_next_edit_show`
// finds the cursor somewhere else.
// A place to go to ends here, accepted. If it is in a fold, `blk_folds_reveal` opens it, as after
// any other move. BLK_NOTHING_TO_DO if there is none, and BLK_BUSY while a sequence is open.
blk_result blk_next_edit_jump(blk_next_edit *next_edit);

// Escape. BLK_NOTHING_TO_DO if there is none.
blk_result blk_next_edit_reject(blk_next_edit *next_edit);

#define BLK_END_IGNORED 0U // Another one came, or the text changed there.
#define BLK_END_ACCEPTED 1U
#define BLK_END_REJECTED 2U // Only one that was shown.

typedef struct blk_next_edit_end {
    uint32_t size; // sizeof(blk_next_edit_end)
    uint32_t id;
    uint32_t ending; // BLK_END_...
    uint32_t way;    // The first one in which it was shown, or BLK_WAY_HIDDEN if it never was.
    uint32_t is_typed_over; // The person wrote something else there.
    uint32_t next;          // The `id` of the one that took its place, or UINT32_MAX.
    uint32_t lost;          // How many ends there were before it that nobody asked for in time.
    uint32_t reserved;
} blk_next_edit_end;

// How the oldest one ended that the app was not told of, for its source: each one ends once. Up to
// 8 of them wait. BLK_NOTHING_TO_DO if there is none.
blk_result blk_next_edit_end_get(blk_next_edit *next_edit, blk_next_edit_end *end);

typedef struct blk_rename_guess {
    uint32_t size; // sizeof(blk_rename_guess)
    uint32_t names_count;
    uint64_t place;     // Of the old name, to ask a server for the rename.
    blk_piece name_old; // The texts and the edits live until the next call about this object.
    blk_piece name_new;
    const blk_edit *names;  // The places of the edit where the name changes.
    const blk_edit *others; // What else it does.
    uint32_t others_count;
    uint32_t reserved;
} blk_rename_guess;

// Whether an edit is really another name for something, as `renameSymbolProcessor` of Monaco. It
// needs the colours of its lines. BLK_NOTHING_TO_DO if it is not, and BLK_BUSY while a sequence is
// open.
blk_result blk_next_edit_rename(
    blk_next_edit *next_edit, const blk_suggestion *edit, blk_rename_guess *guess);

// Echoes ------------------------------------------------------------------------------------------

// Marks the places of a text that are the same as what is selected, or as the word at the cursor.
// An app has one object for each of both. The ones of the word may come from a language server.
//
// As with `blk_finding`, nothing looks at all the text in one call: `blk_echoes_step` goes on. A
// file of any size may have them.
typedef struct blk_echoes blk_echoes;

#define BLK_ECHO_TEXT 0U // `DocumentHighlightKind`.
#define BLK_ECHO_READ 1U
#define BLK_ECHO_WRITE 2U
#define BLK_ECHO_KINDS 3U

typedef struct blk_echoes_options {
    uint32_t size;           // sizeof(blk_echoes_options)
    uint32_t text_bytes_max; // Of what is searched. Zero is 16 KiB.
    uint32_t matches_max;    // Zero is 999: the first ones, as in Monaco.
    uint32_t reserved;       // Zero.
    blk_allocator allocator;
    blk_decoration looks[BLK_ECHO_KINDS]; // Of each kind. One with no `paint` is not painted.
} blk_echoes_options;

// **Allocates**, once. They are closed.
blk_result blk_echoes_create(const blk_echoes_options *options, blk_echoes **echoes);

// They are closed first if they are open. The views that show them leave them before.
void blk_echoes_destroy(blk_echoes *echoes);

// Goes over an editor, which lives until they are closed. There are no marks yet.
// BLK_NOTHING_TO_DO if they are already open, and BLK_LIMIT_REACHED if too many objects follow the
// document. While they are closed, the ones below that mark something or go are BLK_INVALID.
blk_result blk_echoes_open(blk_echoes *echoes, blk_editor *editor);
void blk_echoes_close(blk_echoes *echoes);

#define BLK_ECHOES_SEVERAL_LINES 1U // `selectionHighlightMultiline`.

// Marks what is equal to the selection. The app calls it after each command, also one of the box of
// find. `units_max` is `selectionHighlightMaxLength`, or zero for any. After an edit the old marks
// stay until the new ones are ready; and if the selection is of another text, they go at once.
// BLK_LIMIT_REACHED if that text is too long: then there are none.
blk_result blk_echoes_of_selection(blk_echoes *echoes, uint32_t flags, uint32_t units_max);

// Marks the word at the cursor, whole and with its case. While the cursor is on one of the marks
// they stay. The app calls it some time after a person moves the cursor, and `blk_echoes_clear`
// after an edit or if something else moves it: so does Monaco.
blk_result blk_echoes_of_word(blk_echoes *echoes);

typedef struct blk_echo {
    blk_range range;
    uint32_t kind; // BLK_ECHO_...
    uint32_t reserved;
} blk_echo;

// Marks these, which come from a language server, for the text as it is now. BLK_INVALID, and
// nothing changes, if a place is not one of the text, or if they are not in order, both by their
// starts and by their ends. They may be one over another. BLK_LIMIT_REACHED, and nothing changes
// either, with more than `matches_max`.
blk_result blk_echoes_give(blk_echoes *echoes, const blk_echo *given, uint32_t count);

void blk_echoes_clear(blk_echoes *echoes);

// Goes on for `work` steps, as `blk_finding_step`. 1 when there is nothing left.
uint32_t blk_echoes_step(blk_echoes *echoes, uint32_t work);

// The marks that touch a range, by where they start: copies as many as fit, and answers how many
// there are. The ones that are selected are not marked.
uint32_t blk_echoes_find(
    blk_echoes *echoes, uint64_t start, uint64_t end, blk_echo *found, uint32_t found_max);

// `editor.action.wordHighlight.next` and `prev`: the cursor goes to another mark, and after the
// last one comes the first one. BLK_NOTHING_TO_DO if there are none.
blk_result blk_echoes_go(blk_echoes *echoes, uint32_t is_back);

// The marks that a view paints, or NULL for none. `place` is 0 or 1, as the ones of the selection
// and the ones of the word are two objects; the ones of 1 are over the others. They are in its
// frames and in its ruler as decorations, while they are open over the editor of the view.
blk_result blk_view_echoes_set(blk_view *view, uint32_t place, blk_echoes *echoes);

// The difference of two texts ---------------------------------------------------------------------

// What changed from one text to another: lines, the parts of them, and lines that went to another
// place. The same answer as the diff editor of Monaco (`diffAlgorithm: advanced`).
//
// It is made once, for texts up to some size, and compares any number of pairs, one after another.
// It works in steps, and another thread may do it: nobody else touches the object meanwhile, and
// the texts are the ones of two snapshots.
typedef struct blk_diff blk_diff;

typedef struct blk_diff_options {
    uint32_t size;           // sizeof(blk_diff_options)
    uint32_t lines_max;      // Of each text, up to 2^28.
    uint64_t text_bytes_max; // Of each text. A longer one has an answer that may say less.
    blk_allocator allocator;
} blk_diff_options;

// **Allocates**, once: 1.5 MiB for 1,000 lines of 40 bytes, and 23 MiB for 100,000.
blk_result blk_diff_create(const blk_diff_options *options, blk_diff **diff);
void blk_diff_destroy(blk_diff *diff);

#define BLK_DIFF_IGNORES_BLANKS 1U // `ignoreTrimWhitespace`: the ones at the ends of the lines.
#define BLK_DIFF_WORD_PARTS 2U     // `extendToSubwords`: `foo` in `fooBar` changes whole.
#define BLK_DIFF_MOVES 4U          // `experimental.showMoves`.

typedef struct blk_diff_question {
    uint32_t size;  // sizeof(blk_diff_question)
    uint32_t flags; // BLK_DIFF_...
    const blk_text *original;
    const blk_text *modified;
    // When to stop looking for a better answer, as Monaco does after `maxComputationTime`: here it
    // is a number of comparisons, and the same texts always have the same answer. Zero for never.
    // A good number is 500,000,000, which is like the 5 seconds of its diff editor.
    uint64_t steps_max;
} blk_diff_question;

// Starts with two texts, which stay as they are until the end, and forgets the answer before.
// BLK_LIMIT_REACHED if one has more lines than `lines_max`.
blk_result blk_diff_open(blk_diff *diff, const blk_diff_question *question);

// Looks at more or less so many letters or lines. 1 if there is an answer, and 0 if it needs more.
uint32_t blk_diff_run(blk_diff *diff, uint32_t work);

typedef struct blk_diff_info {
    uint32_t size; // sizeof(blk_diff_info)
    uint32_t changes_count;
    uint32_t moves_count;
    uint32_t is_late;     // The steps ended: some changes are larger than they should.
    uint32_t is_coarse;   // Some changes may be larger than they should, for want of memory.
    uint32_t lacks_moves; // There may be more moves: the steps ended, or there was no room.
} blk_diff_info;

// The answer. With its changes the first text is the second one, whatever these numbers say.
// BLK_BUSY until `blk_diff_run` says 1, and BLK_INVALID if there are no texts.
blk_result blk_diff_info_get(const blk_diff *diff, blk_diff_info *info);

// If `start` and `end` are the same, the change goes before that line.
typedef struct blk_diff_lines {
    blk_line_range original;
    blk_line_range modified;
} blk_diff_lines;

typedef struct blk_diff_change {
    blk_diff_lines lines;
    uint32_t parts_first; // In the list of `blk_diff_parts`.
    uint32_t parts_count;
} blk_diff_change;

// Bytes of each text.
typedef struct blk_diff_part {
    blk_range original;
    blk_range modified;
} blk_diff_part;

// Lines that went to another place, and what changed in them on the way.
typedef struct blk_diff_move {
    blk_diff_lines lines;
    uint32_t changes_first; // In the list of `blk_diff_changes`, after the ones of the texts.
    uint32_t changes_count;
} blk_diff_move;

// Copy as many as fit, from one of them on, and say how many. The changes are in the order of the
// text, `changes_count` of them, and after them come the ones that are inside of a move.
uint32_t blk_diff_changes(
    const blk_diff *diff, uint32_t first, blk_diff_change *changes, uint32_t changes_max);
uint32_t blk_diff_parts(
    const blk_diff *diff, uint32_t first, blk_diff_part *parts, uint32_t parts_max);
uint32_t blk_diff_moves(
    const blk_diff *diff, uint32_t first, blk_diff_move *moves, uint32_t moves_max);

// Smaller edits -----------------------------------------------------------------------------------

// Makes the edits of a formatter as small as they can be, as `computeMoreMinimalEdits` of Monaco.
// Many answer with the whole text again: with that, marks and cursors go to its end and undo keeps
// all of it. What is left here goes to `blk_document_edit`, in one command.
//
// The text of the document does not change here. One object is for one thread at a time.
typedef struct blk_smaller blk_smaller;

typedef struct blk_smaller_options {
    uint32_t size; // sizeof(blk_smaller_options)
    // Of what goes out and of what comes in, in one edit: 100,000. A larger edit stays as it is,
    // unless it changes nothing.
    uint32_t letters_max;
    blk_allocator allocator;
    uint32_t edits_max;      // Given, and left: 16,384.
    uint32_t text_bytes_max; // Of all that the ones that are left write: 1 MiB.
    // How much of a comparison is remembered: 1,447, with 8 bytes for each one of its square. With
    // less, two texts that share little may get another answer than in Monaco, as short.
    uint32_t rounds_max;
    uint32_t reserved; // Zero.
} blk_smaller_options;

// **Allocates**, once. A zero in a limit is the number that its comment says: 23 MiB with all.
// BLK_LIMIT_REACHED if one is too large.
blk_result blk_smaller_create(const blk_smaller_options *options, blk_smaller **smaller);
void blk_smaller_destroy(blk_smaller *smaller);

// Where there is a choice, a change goes where a person would say.
#define BLK_SMALLER_PRETTY 1U

typedef struct blk_smaller_question {
    uint32_t size; // sizeof(blk_smaller_question)
    uint32_t flags;
    // In any order, with the places of the text as it is now, and without two over the same text.
    // Monaco formats with BLK_EDIT_MOVES_ANCHORS in all of them, which the smaller ones keep.
    const blk_edit *edits;
    uint32_t count;
    uint32_t reserved; // Zero.
    // How many letters it may look at in each edit. The call does not go in parts, and a million
    // take some 2 to 6 ms: with 50,000,000 a whole file is a third of a second at most. Zero is not
    // a usual number but no limit, and then a file of 50 KB that was in one line may take seconds.
    uint64_t steps_max;
} blk_smaller_question;

typedef struct blk_smaller_answer {
    uint32_t size;  // sizeof(blk_smaller_answer)
    uint32_t count; // Zero if nothing changes.
    // In order. They last until the next run, and as long as the texts that the app gave.
    const blk_edit *edits;
    uint32_t is_coarse; // 1 if some edit stayed as it was, for want of memory or of steps.
    uint32_t reserved;
} blk_smaller_answer;

// BLK_INVALID if a document would not take the edits, or if a text is not UTF-8. A `\r\n` that is
// cut between two edits that touch is one break. BLK_LIMIT_REACHED if they are more than
// `edits_max`, also when half of a break that is cut has to be one more.
blk_result blk_smaller_run(blk_smaller *smaller, const blk_document *document,
    const blk_smaller_question *question, blk_smaller_answer *answer);

// Symbols and problems ----------------------------------------------------------------------------

// A symbol of a text, as the server of its language gives them. The list has each one before the
// ones inside of it, and the app keeps their names. These functions **do not allocate**, and only
// look at the lists that they are given.
typedef struct blk_symbol {
    uint64_t start; // Of all of it, and not of its name.
    uint64_t end;
    uint32_t depth; // Zero for the ones that are in no other.
    // What `blk_symbols_mark` writes.
    uint32_t parent;   // UINT32_MAX for the ones that are in no other.
    uint32_t marks;    // The problems that are in it and not in one inside of it.
    uint32_t severity; // The worst one in it or inside of it. Zero if there are none.
} blk_symbol;

// Where the cursor is, as Monaco says it: the first symbol of depth zero with the place inside, or
// at an end; then the first one inside of that one, and so on until none has it. UINT32_MAX in
// `found` if there is none. So where one ends and the next one starts it is in the one that ends,
// even if the next one has a deeper one there.
blk_result blk_symbols_at(
    const blk_symbol *symbols, uint32_t count, uint64_t place, uint32_t *found);

// A problem of the text, to say which symbols have some.
typedef struct blk_outline_mark {
    uint64_t start;
    uint64_t end;
    uint64_t reach;    // Written: up to where this one and the ones before it go.
    uint32_t severity; // The larger, the worse. Not zero.
    uint32_t symbol;   // Written: the one that it stays in, or UINT32_MAX.
} blk_outline_mark;

// Says which problems each symbol has. The problems are in order, by where they start and then by
// where they end; BLK_INVALID if they are not, or if a symbol is more than one deeper than the one
// before.
blk_result blk_symbols_mark(
    blk_symbol *symbols, uint32_t count, blk_outline_mark *marks, uint32_t marks_count);

typedef struct blk_problem {
    uint64_t start; // An empty one is easier to find with the range of its word: blk_editor_word.
    uint64_t end;
    uint32_t file;     // The app numbers its files, in the order to go through them.
    uint32_t severity; // The larger, the worse.
    uint32_t id;       // Of the app.
    uint32_t reserved; // Zero.
} blk_problem;

#define BLK_PROBLEMS_BY_PLACE 0U
#define BLK_PROBLEMS_BY_SEVERITY 1U // The worst first, in each file.

// Puts them in the order to go through them. BLK_INVALID if one ends before it starts.
blk_result blk_problems_sort(blk_problem *problems, uint32_t count, uint32_t order);

typedef struct blk_problems_question {
    uint64_t place;    // Of the cursor.
    uint32_t file;     // Of the cursor.
    uint32_t current;  // The one that is shown, or UINT32_MAX.
    uint32_t is_next;  // 1 for the next one, and 0 for the one before.
    uint32_t reserved; // Zero.
} blk_problems_question;

// The next problem or the one before, going around. If none is shown, it is the first one of the
// file, in the order of the list, that has the cursor or starts after it; to go back, the one
// before that one if it does not have the cursor. So by place the one under the cursor goes first,
// and by severity, as in Monaco, a worse one after the cursor goes before it.
// BLK_NOTHING_TO_DO if there are none. From the one that is shown it reads only that one and the
// one that it answers, so a step takes the same in a list of any size.
blk_result blk_problems_next(const blk_problem *problems, uint32_t count,
    const blk_problems_question *question, uint32_t *next);

// References and actions --------------------------------------------------------------------------

// A place that a language server gives, for a definition or for the references of a symbol. Its
// file may not be open, so it has lines and UTF-16 units, as the server says them.
typedef struct blk_reference {
    blk_piece file; // Its address. The app writes the same one for the same file.
    uint32_t line;
    uint32_t unit;
    uint32_t line_end;
    uint32_t unit_end;
    uint32_t id; // Of the app: its place in the answer. The first one to go to is usually the 0.
    uint32_t reserved; // Zero.
} blk_reference;

// Puts them in the order to go through them, by file and place, and takes out the ones that are
// there twice. `left` is how many there are then. These functions **do not allocate**.
blk_result blk_references_sort(blk_reference *references, uint32_t count, uint32_t *left);

// The nearest to a place, which only needs its file, its line and its unit: the address that starts
// with more of the letters of the one of the place goes first, and then the lines decide. As in
// Monaco, one that only goes on after that address, as `main.cpp` for `main.c`, is as near as the
// same file. BLK_NOTHING_TO_DO if there are none.
blk_result blk_references_nearest(
    const blk_reference *references, uint32_t count, const blk_reference *place, uint32_t *nearest);

// The next one or the one before, going around. It reads only these two, so a step takes the same
// in a list of any size.
blk_result blk_references_next(const blk_reference *references, uint32_t count, uint32_t current,
    uint32_t is_next, uint32_t *next);

#define BLK_ACTION_SOLVES 1U    // The server says which problems it solves.
#define BLK_ACTION_PREFERRED 2U // The best one for its problem.
#define BLK_ACTION_DISABLED 4U  // To show it with the reason why it cannot be used.
#define BLK_ACTION_OF_AI 8U
#define BLK_ACTION_FLAGS 15U // All of them.

// An action that a language server offers for a place. The app keeps its name and what it does.
typedef struct blk_action {
    blk_piece kind; // As the server says it, such as `refactor.extract`. It may be empty.
    uint32_t id;    // Of the app: its place in the answers of all the servers.
    uint32_t flags; // BLK_ACTION_*
} blk_action;

#define BLK_ACTIONS_OF_SOURCE 1U // Also the ones of the whole file, of the kind `source`.
#define BLK_ACTIONS_PREFERRED 2U // Only those.

typedef struct blk_actions_filter {
    uint32_t size;             // sizeof(blk_actions_filter)
    uint32_t flags;            // BLK_ACTIONS_*
    blk_piece include;         // Only what is of this kind. A NULL text is no kind in particular.
    const blk_piece *excludes; // The kinds that are left out, unless `include` is a part of them.
    uint32_t excludes_count;
    uint32_t reserved; // Zero.
} blk_actions_filter;

// What there is after the filter. It says which lamp to show.
typedef struct blk_actions_info {
    uint32_t count;
    uint32_t good;    // The ones that are not disabled.
    uint32_t has_fix; // A `quickfix` that is preferred.
    uint32_t has_ai;
    uint32_t is_all_ai; // Also when there are none.
    uint32_t reserved;
} blk_actions_info;

// Leaves the actions that the filter lets pass, in the order to show them, as Monaco:
// - The ones with BLK_ACTION_OF_AI go after all the others, also if they solve a problem.
// - Then the ones that solve a problem go first.
// - Then the preferred ones go first.
// - What is the same in all of that goes by `id`. The disabled ones are among the others.
blk_result blk_actions_choose(
    blk_action *actions, uint32_t count, const blk_actions_filter *filter, blk_actions_info *info);

// Writes 1 in `may` if a server that offers a kind may give something that the filter lets pass,
// and 0 if there is no need to ask it.
blk_result blk_actions_may_give(
    const blk_actions_filter *filter, const blk_piece *kind, uint32_t *may);

// Writes 1 in `is_on_code` if the main selection has something, or touches a letter that is not a
// blank. An app that shows a lamp only there (`lightbulb.enabled: onCode`) asks no server
// otherwise.
blk_result blk_actions_on_code(blk_editor *editor, uint32_t *is_on_code);

// Headings ----------------------------------------------------------------------------------------

// The headings of a text, to write them over a small picture of it, as Monaco does in its minimap.
// They are its regions, as `// #region Tests`, and its marks, as `// MARK: Tests`.
//
// It reads the text in steps and never changes it, so another thread may do it over a snapshot.
typedef struct blk_headings blk_headings;

#define BLK_HEADINGS_REGIONS 1U // `showRegionSectionHeaders`.
#define BLK_HEADINGS_MARKS 2U   // `showMarkSectionHeaders`.

typedef struct blk_headings_options {
    uint32_t size;  // sizeof(blk_headings_options)
    uint32_t flags; // BLK_HEADINGS_..., at least one.
    blk_allocator allocator;
    // `markSectionHeaderRegex`: a pattern of JavaScript with a group `label`, and a group
    // `separator` if some of the marks have a line above. Without it, the one of Monaco.
    blk_piece pattern;
} blk_headings_options;

// **Allocates**, once. BLK_INVALID if JavaScript would not take the pattern, or if it takes an
// empty text; BLK_UNSUPPORTED if only this does not take it; and BLK_LIMIT_REACHED if it is too
// long. They are not over any text.
blk_result blk_headings_create(const blk_headings_options *options, blk_headings **headings);
void blk_headings_destroy(blk_headings *headings);

// Starts with a text, which stays as it is until the last one. The language says what a region is,
// and what the end of a comment is, which is not in the name of a mark. Without a language, there
// are no regions.
blk_result blk_headings_open(blk_headings *headings, const blk_text *text,
    const blk_languages *languages, uint32_t language);

typedef struct blk_heading {
    blk_range range; // All of it.
    // Its name, which is empty if it is only a line. With a pattern of the app it may be outside of
    // `range`.
    blk_range label;
    uint32_t has_line;
    uint32_t is_mark; // Then it is a heading only if it is in a comment: its colour says so.
} blk_heading;

// The next one: all the regions, and then all the marks. BLK_BUSY if it looked at more or less
// `work` bytes and there is more text, and BLK_NOTHING_TO_DO after the last one. BLK_INVALID before
// `blk_headings_open`.
blk_result blk_headings_next(blk_headings *headings, uint32_t work, blk_heading *heading);

// What is written in a text -----------------------------------------------------------------------

// Reads a text and finds what an editor marks in it. It allocates nothing and keeps no text, so
// another thread may do it over a snapshot. Nothing of this goes from one line to the next one:
// after an edit, only the lines that changed are read again.
#define BLK_SCAN_ADDRESSES 0U  // `https://...`: `LinkComputer`.
#define BLK_SCAN_TINTS 1U      // Colours, as `#ff8800` or `hsl(30, 100%, 50%)`.
#define BLK_SCAN_LOOKALIKES 2U // Letters that are not what they seem: `unicodeHighlight`.

#define BLK_LOOKALIKE_FOREIGN 1U   // It is not of ASCII: `nonBasicASCII`.
#define BLK_LOOKALIKE_INVISIBLE 2U // It is not seen: `invisibleCharacters`.
#define BLK_LOOKALIKE_AMBIGUOUS 4U // It looks like one of ASCII: `ambiguousCharacters`.

#define BLK_LOOKALIKE_ALLOWED_MAX 256U

typedef struct blk_lookalike_options {
    uint32_t size;      // sizeof(blk_lookalike_options)
    uint32_t kinds;     // BLK_LOOKALIKE_..., what is looked for.
    uint32_t languages; // `allowedLocales`: what `blk_lookalike_language` says of each one, joined.
    uint32_t allowed_count;
    const uint32_t *allowed; // `allowedCharacters`, in order and once each.
} blk_lookalike_options;

// The bit of a language, as `es` or `pt-BR`. Zero if nothing is known of it.
uint32_t blk_lookalike_language(const char *name, uint64_t name_bytes);

// In which other languages an ambiguous letter would be a usual one: their bits.
uint32_t blk_lookalike_usual_in(const blk_lookalike_options *options, uint32_t letter);

// The name of a language by its bit, or NULL.
const char *blk_lookalike_language_name(uint32_t language);

typedef struct blk_tint {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint8_t reserved;
    uint32_t alpha; // In thousandths: 1,000 is a whole colour.
} blk_tint;

// Where a scan is. The app keeps it, and only reads or writes it with these calls.
typedef struct blk_scan {
    uint32_t size; // sizeof(blk_scan)
    uint32_t what; // BLK_SCAN_...
    uint32_t inside[8];
} blk_scan;

typedef struct blk_scan_found {
    blk_range range;
    blk_tint tint;       // Of BLK_SCAN_TINTS.
    uint32_t lookalike;  // Of BLK_SCAN_LOOKALIKES: BLK_LOOKALIKE_...
    uint32_t looks_like; // The letter of ASCII, if it is an ambiguous one.
} blk_scan_found;

// From the start of a line. `options` is only for BLK_SCAN_LOOKALIKES, and lives as long as the
// scan does.
blk_result blk_scan_open(const blk_text *text, uint32_t what, uint32_t line, blk_scan *scan);

// Finds the next one before a place, which is where a line starts or the end of the text.
// BLK_NOTHING_TO_DO if there are no more. It reads up to `*bytes` bytes, which goes down with what
// it read: BLK_BUSY if they were not enough, and the next call goes on. BLK_INVALID, and nothing is
// read, if the scan is not of this text or if the text changed since then: the app opens another
// one. A snapshot is the same text as its document when it was taken.
blk_result blk_scan_next(const blk_text *text, blk_scan *scan, const blk_lookalike_options *options,
    uint64_t to, uint64_t *bytes, blk_scan_found *found);

#define BLK_TINT_RGB 0U // `rgb(255, 136, 0)`, or `rgba` if it is not whole.
#define BLK_TINT_HSL 1U
#define BLK_TINT_HEX 2U
#define BLK_TINT_TEXT_MAX 32U

// Writes a colour in one of the forms, without a zero at the end. `*text_bytes` is how many it has.
blk_result blk_tint_write(
    const blk_tint *tint, uint32_t form, uint8_t text[BLK_TINT_TEXT_MAX], uint32_t *text_bytes);

// Growing the selection ---------------------------------------------------------------------------

// Remembers how the selections of an editor grew, so that they shrink by the same steps:
// `SmartSelectController`. One is enough for all the editors of an app.
typedef struct blk_growing blk_growing;

#define BLK_GROW_LINES 1U    // `selectLeadingAndTrailingWhitespace` of `smartSelect`.
#define BLK_GROW_SUBWORDS 2U // `selectSubwords`.

// **Allocates**, once. `cursors_max` is the most that any of the editors has.
blk_result blk_growing_create(
    const blk_allocator *allocator, uint32_t cursors_max, blk_growing **growing);
void blk_growing_destroy(blk_growing *growing);

// The one that BLK_DO_GROW and BLK_DO_SHRINK of an editor use, or NULL for none. It starts again
// from the selections that there are. They look at the brackets of `blk_editor_brackets_set` too.
// NULL before it is destroyed. BLK_INVALID if it is for fewer cursors than the editor may have.
blk_result blk_editor_growing_set(blk_editor *editor, blk_growing *growing, uint32_t flags);
// Its BLK_GROW_... flags.
uint32_t blk_editor_growing_get(const blk_editor *editor);

// The lines that stay at the top ------------------------------------------------------------------

// The lines that stay at the top of a view while what they start is under them: `stickyScroll`.
// They are the first lines of the folds of its editor, so without `blk_folds` there are none.
//
// What a command shows may be under them. As Monaco does, the app sets `rows_around` of the view
// to at least `lines_max`.
typedef struct blk_sticky blk_sticky;

#define BLK_STICKY_MAX 20U

typedef struct blk_sticky_options {
    uint32_t size;      // sizeof(blk_sticky_options)
    uint32_t lines_max; // `maxLineCount`: zero is 5. They take a quarter of the
                        // screen at most.
    blk_allocator allocator;
    blk_view *view; // It lives longer.
} blk_sticky_options;

// **Allocates**, once. BLK_LIMIT_REACHED if too many objects follow the document.
blk_result blk_sticky_create(const blk_sticky_options *options, blk_sticky **sticky);
void blk_sticky_destroy(blk_sticky *sticky);

// These lines, for the last frame of the view: one row for each one, from the outside in, with no
// selections. They go over the ones of the view, and each one over the ones after it: the last one
// goes up while what it starts ends. `end_lines` may be NULL, or have room for BLK_STICKY_MAX: the
// last line of what each one starts. What it gives is valid until the next one, and
// BLK_NEEDS_WIDTHS is as in `blk_view_frame`. The rows go with the `scroll_top` of this same frame.
// If it is not the one of the last frame of the view, the lines above were measured now, and the
// view needs another frame. Each one has the height that its row has in the view, which
// `blk_view_tall_add` may have changed, and none goes above the start of everything.
blk_result blk_sticky_frame(blk_sticky *sticky, blk_frame *frame, uint32_t *end_lines);

// Patterns ----------------------------------------------------------------------------------------

// A regular expression of JavaScript that an app runs over a text by itself, for what is not find:
// a search of its own, or what a line has. It is of one thread at a time.
typedef struct blk_pattern blk_pattern;

#define BLK_PATTERN_IGNORES_CASE 1U // `i`
#define BLK_PATTERN_UNICODE 2U      // `u`
#define BLK_PATTERN_LINES 4U        // `m`
#define BLK_PATTERN_DOT_ALL 8U      // `s`
// As Vim reads a text: a class, a dot and the ones like them take a letter with its marks, as `e`
// and U+0301, and do not start in the middle of one. A letter of the pattern is only itself, and no
// match ends before a mark.
#define BLK_PATTERN_WHOLE_LETTERS 32U
// `\<` and `\>` are where a word starts and where it ends, by `blk_pattern_words_set`.
#define BLK_PATTERN_WORDS 64U
// As Vim looks behind: `(?<=a)` and `(?<!a)` do not go farther than the line before. `(?<3=a)` and
// `(?<3!a)`, its `\@3<=` and `\@3<!`, look only some 3 bytes back: a letter that starts there is
// looked at whole. In the line before they start again from its end.
#define BLK_PATTERN_LOOK_LIMITS 128U
#define BLK_PATTERN_GROUPS_MAX 24U // With the whole match, which is the first one.

// **Allocates**, once, 1.6 MiB. It has no pattern yet.
blk_result blk_pattern_create(const blk_allocator *allocator, blk_pattern **pattern);
void blk_pattern_destroy(blk_pattern *pattern);

// Of which kind of word a letter is: a number of the app, or zero if it is of no word.
typedef uint32_t (*blk_letter_kind)(void *context, uint32_t letter);

// What BLK_PATTERN_WORDS asks: a word ends where the kind of its letters changes, so `変数` and
// `foo` may be two words with nothing between them. Both live as long as the pattern, or until the
// next ones. If the pattern of now asks for them, it has to be set again. NULL takes them away.
void blk_pattern_words_set(blk_pattern *pattern, blk_letter_kind kind, void *context);

// Compiles one in the place of the last one. BLK_INVALID if JavaScript would not take it either,
// BLK_UNSUPPORTED if only this does not. BLK_INVALID too if it asks for words and there are no
// kinds. BLK_LIMIT_REACHED if it is too long, if it has more groups than fit, or if something is
// repeated a number of times larger than 65,534 for one letter, as in `.{2000,}`, or than 1,000 for
// anything else.
blk_result blk_pattern_set(
    blk_pattern *pattern, const uint8_t *source, uint64_t source_bytes, uint32_t flags);

// The first match that starts at a byte or after it. What is before can be looked at. A group that
// took no part is from UINT64_MAX. BLK_NOTHING_TO_DO if there is none, and BLK_LIMIT_REACHED if it
// would take too long to know.
blk_result blk_pattern_find(blk_pattern *pattern, const blk_text *text, uint64_t from,
    blk_range groups[BLK_PATTERN_GROUPS_MAX], uint32_t *groups_count);

// A text in the place of what a document has up to a byte.
typedef struct blk_pattern_before {
    blk_piece text;
    uint64_t start; // The byte of the document that goes after it.
} blk_pattern_before;

// The same in another text: the one of `before`, and then what `text` has from its `start` on. It
// is for who replaces one match after another and does not write yet: it is what there will be
// there, so a `^` or a look behind see that, and not what goes away. `from` and the groups are
// places of that text, counted from its first byte. BLK_INVALID also if `before` is not UTF-8,
// and BLK_LIMIT_REACHED also if all of it has 4 GiB or more. NULL is nothing, and a start of 0.
blk_result blk_pattern_find_after(blk_pattern *pattern, const blk_text *text,
    const blk_pattern_before *before, uint64_t from, blk_range groups[BLK_PATTERN_GROUPS_MAX],
    uint32_t *groups_count);

// How many columns a letter takes where they are counted: 2 for the ones of East Asia and most
// emoji, as `editor.column` of Monaco does, and 1 for any other.
uint32_t blk_letter_columns(uint32_t point);

#ifdef __cplusplus
}
#endif
#endif // BLINKY_UNSTABLE_H
