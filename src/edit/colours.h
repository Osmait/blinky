// The line colours of a document (D15): the state of Monarch before each line, and up to where it
// is right, so that a command colours a line of the text as it is now. `docs/budgets/edit.md` says
// what it holds.
#pragma once

#include "base/arena.h"
#include "base/stretches.h"
#include "blinky.h"
#include "edit/tokens.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "rules/lexer_cut.h"
#include "rules/lexer_line.h"
#include "rules/names.h"
#include "text/document.h"

#include <stdbool.h>
#include <stdint.h>

// One for each letter of the longest line that has colours.
#define BK_COLOURS_TOKENS_USUAL BK_LINE_UNITS_MAX
#define BK_COLOURS_COMMAND_LINES_USUAL 1000U
#define BK_COLOURS_KEPT_USUAL 1024U

typedef struct bk_colours_limits {
    uint32_t lines_max;     // States: one for each line, and the one after the text.
    uint32_t tokens_max;    // Of one line.
    uint32_t command_lines; // That one command may colour to move the right states down.
    uint32_t kept_max;      // Stretches of old states. Zero is the usual one.
    uint32_t stacks_max;    // Of the lexer, and as many states. Zero is the usual one.
} bk_colours_limits;

/// A layer above that keeps something made from the tokens of each line, such as its brackets.
typedef struct bk_colours_listener {
    void *context;
    /// A line got the tokens of the text as it is now, valid until the call ends. It does not call
    /// the colours. The lines after an edit whose state comes out the same are not told.
    void (*line)(void *context, uint32_t line, const bk_token *tokens, uint32_t count);
} bk_colours_listener;

struct bk_colours {
    bk_lexer lexer;
    const bk_colours_listener *listener; // NULL for none.
    bk_colours_limits limits;
    const bk_document *document; // NULL until it is opened.
    uint64_t version;            // Of the document, when it last followed it.
    uint32_t language;           // `BK_INDEX_NONE`: a plain text.
    uint32_t lines_count;        // Of the text followed.
    // The state before each line. The ones after the last edit are at the end of the room, so an
    // edit moves only the ones between it and the edit before it.
    uint32_t *states;
    uint32_t states_before; // How many are at the start of the room.
    uint32_t states_after;  // And at its end.
    uint32_t known;         // The states before the lines up to here are right.
    uint64_t epoch;         // Up when a number may get another meaning, or for lack of room.
    uint32_t room_wait;     // Lines to colour before the lexer may make room again.
    bool room_has_old;      // The last time that it made room, old states took some of it.
    // The first line that had no room for its state, or `BK_INDEX_NONE`. The states of the lines
    // before it take all the room by themselves, so an edit below it does not help. When one of
    // them goes, the lines from this one on are coloured again.
    uint32_t short_first;
    // Old states after some edits, over one place for each state: each stretch is right if the
    // state that it starts with comes out the same. None starts before `known`.
    bk_stretches kept;
    uint8_t *line;
    blk_token *raw;
    bk_token *tokens;
    // The line that `tokens` has, while the document, `epoch` and the state before it are these:
    // all the cursors of a command, or all the rows of the line, may ask for the same one.
    uint32_t seen_line; // `BK_INDEX_NONE` for none.
    uint32_t seen_count;
    uint32_t seen_state;
    bool seen_was_full; // Of the lexer.
    uint64_t seen_version;
    uint64_t seen_epoch;
    // The same for `bk_colours_inserting`: how to go on from the middle of a line.
    bk_lexer_places places;
    uint32_t places_line;
    uint64_t places_version;
    uint64_t places_epoch;
    // The line that `line` has without what the last cut took out, and the places of it.
    bk_lexer_marks *marks;
    uint32_t cut_line; // `BK_INDEX_NONE` for none.
    uint32_t cut_size;
    uint64_t cut_version;
    uint64_t cut_epoch;
};

/// Over an arena that measures it only counts. The languages have to live longer.
bk_colours bk_colours_create(
    bk_arena *arena, const bk_languages *languages, const bk_colours_limits *limits);

/// The usual limits for a document of so many bytes: one line for each 8 bytes, and 1,000 more. An
/// edit leaves one stretch of old states, so they are enough for a command with 1,000 of them.
bk_colours_limits bk_colours_limits_usual(uint64_t text_bytes);

/// Room for the states of so many lines, for `bk_colours_grow`.
uint32_t *bk_colours_states_create(bk_arena *arena, uint32_t lines_max);

/// Goes to a larger room, and what is known stays so. The one before is not used any more.
void bk_colours_grow(bk_colours *colours, uint32_t *states, uint32_t lines_max);

/// Starts again over a document in a language, or `BK_INDEX_NONE`. Nothing is right but the start.
void bk_colours_open(bk_colours *colours, const bk_document *document, uint32_t language);

/// Tells a listener the lines that are coloured from now on, instead of the one that there was. It
/// lives until there is another one. NULL for none.
void bk_colours_listen(bk_colours *colours, const bk_colours_listener *listener);

/// Moves the states with the changes of the last command of the document. It has to be called after
/// each one, as a follower does: when it misses one, nothing is right but the start.
void bk_colours_follow(bk_colours *colours);

/// Colours up to `*lines` lines after the right ones, and takes them from `*lines`. A long line is
/// as many as it is worth, one for each 256 bytes, here and below. If `*lines` is not zero, at
/// least one is coloured. Whether every line is right, as `hasAccurateTokensForLine` of the last
/// one.
bool bk_colours_run(bk_colours *colours, uint32_t *lines);

/// Whether every line is right.
bool bk_colours_is_complete(const bk_colours *colours);

/// The tokens of a line, at least one, valid until the next call. It may colour the lines before
/// it, up to `*lines` of them. False if that is not enough.
bool bk_colours_line(
    bk_colours *colours, uint32_t line, uint32_t *lines, const bk_token **first, uint32_t *count);

/// The same to paint it: if that is not enough, with the state that it had before the last edits.
/// False if it never had one.
bool bk_colours_show(
    bk_colours *colours, uint32_t line, uint32_t *lines, const bk_token **first, uint32_t *count);

/// Some bytes of a line that go.
typedef struct bk_colours_cut {
    uint32_t line;
    uint32_t start;
    uint32_t end;
} bk_colours_cut;

/// Before an edit that only takes out these bytes, in order: whether every line is right, and each
/// letter that is left goes on being code, a comment, a text or a pattern, in the same language,
/// with the same states. To know it for many cuts of one line, one after the other, the line is
/// read once and then only near each cut. False too if it is not known.
bool bk_colours_keeps(bk_colours *colours, const bk_colours_cut *cuts, uint32_t count);

/// After that edit, if the answer was true: every line is right again, without colouring any. The
/// listener is not told.
void bk_colours_kept(bk_colours *colours, const bk_colours_cut *cuts, uint32_t count);

typedef enum bk_colours_sure {
    BK_COLOURS_UNKNOWN = 0,
    BK_COLOURS_OLD, // It was right before the last edits, and it may still be.
    BK_COLOURS_RIGHT,
} bk_colours_sure;

/// The state before a line, and how sure it is. With the same text, `epoch` and state, a line has
/// the same tokens. It is `BK_LEXER_NONE` for a plain line, and for one that nobody knows.
bk_colours_sure bk_colours_state(bk_colours *colours, uint32_t line, uint32_t *state);

/// `getTokenTypeIfInsertingCharacter`: the kind of code of a letter inserted at a byte of a line.
/// False as `bk_colours_line`.
bool bk_colours_inserting(
    bk_colours *colours, const bk_tokens_need *need, uint32_t *lines, uint32_t *kind);

/// The tokens of a line that is not in the text, as one that somebody suggests, from the state
/// before it. How many there are, at least one, valid until the next call. `*state` is the one
/// after it. If the lexer has no room for that state, the line has no colours: nothing is forgotten
/// for a line that may never be written.
uint32_t bk_colours_loose(
    bk_colours *colours, uint32_t *state, bk_name text, const bk_token **first);
