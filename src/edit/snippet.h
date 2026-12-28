// The tree of a snippet, as the markers of `snippetParser` of Monaco: text, placeholders, choices
// and variables, one inside another. `docs/budgets/snippets.md` says how it is kept.
//
// The markers are numbers in a room. When something does not fit, the room keeps the reason in
// `result`, and what comes after does nothing useful but is safe: whoever started looks at it once,
// at the end.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "rules/names.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_MARKER_NONE UINT32_MAX

typedef enum bk_marker_kind {
    BK_MARKER_ROOT, // `TextmateSnippet`.
    BK_MARKER_TEXT,
    BK_MARKER_PLACEHOLDER,
    BK_MARKER_CHOICE, // The only child of a placeholder. Its children are the options.
    BK_MARKER_VARIABLE,
    BK_MARKER_TRANSFORM, // Of a placeholder or a variable. It is in no list.
    BK_MARKER_FORMAT,    // `FormatString`, inside of a transform.
} bk_marker_kind;

/// What a format writes.
typedef enum bk_format_shape {
    BK_FORMAT_GROUP, // The group.
    BK_FORMAT_CASE,  // The group in another case, by a name such as `upcase`.
    BK_FORMAT_IF,
    BK_FORMAT_ELSE,
    BK_FORMAT_IF_ELSE,
} bk_format_shape;

/// The flags of the regular expression of a transform.
#define BK_REGEX_INDICES 1U
#define BK_REGEX_GLOBAL 2U
#define BK_REGEX_IGNORES_CASE 4U
#define BK_REGEX_LINES 8U
#define BK_REGEX_DOT_ALL 16U
#define BK_REGEX_UNICODE 32U
#define BK_REGEX_SETS 64U
#define BK_REGEX_STICKY 128U

/// A range of the text of the room.
typedef struct bk_slice {
    uint32_t start;
    uint32_t bytes;
} bk_slice;

typedef struct bk_marker {
    uint64_t index;     // Of a placeholder, or the group of a format.
    bk_slice text;      // The text, the name, the regular expression, or the case or the if.
    bk_slice other;     // The else. While a placeholder or a variable is open, how it started.
    uint32_t parent;    // `BK_MARKER_NONE` in the root.
    uint32_t cell;      // Where it is in the list of its parent.
    uint32_t first;     // The cell of its first child.
    uint32_t last;      // The one of its last child.
    uint32_t count;     // Of children.
    uint32_t transform; // Of a placeholder or a variable, or `BK_MARKER_NONE`.
    uint32_t chain;     // The next placeholder that waits for a text. In a session, its stop.
    uint8_t kind;
    uint8_t shape;   // Of a format, or the flags of a transform.
    bool is_default; // Its children are the text of others.
    bool is_split;   // And its list is no longer the one that they take.
} bk_marker;

/// A child in a list.
typedef struct bk_cell {
    uint32_t marker;
    uint32_t next;
} bk_cell;

/// The first placeholder of a number that has a text.
typedef struct bk_snippet_default {
    uint64_t index;
    uint32_t first; // The list of its children, as it was.
    bool is_open;   // It is being copied into another one now.
} bk_snippet_default;

/// How many of them one snippet may have.
#define BK_SNIPPET_DEFAULTS_MAX 1024U

typedef struct bk_snippet_limits {
    uint32_t markers_max;
    uint32_t text_bytes_max;
} bk_snippet_limits;

/// Steps of the engine for all the transforms of one command.
#define BK_SNIPPET_CHANGE_STEPS_MAX 10000000U

typedef struct bk_snippet_room {
    bk_marker *markers;
    bk_cell *cells;
    uint8_t *text;
    bk_snippet_default *defaults;
    bk_pattern_room *patterns; // Of the editor. Whoever starts sets it.
    bk_pattern_workshop shop;
    uint32_t markers_max;
    uint32_t markers_count;
    uint32_t cells_max;
    uint32_t cells_count;
    uint32_t text_max;
    uint32_t text_count;
    uint32_t defaults_count;
    uint32_t steps_left; // Of reading one template.
    // Of the transforms. Whoever starts a command sets it, and so does forgetting every tree.
    uint64_t change_steps_left;
    bk_result result; // The first thing that went wrong.
    bk_limit limit;   // With BK_LIMIT_REACHED there: which one.
} bk_snippet_room;

bk_snippet_room bk_snippet_room_create(bk_arena *arena, const bk_snippet_limits *limits);

/// Forgets every tree.
void bk_snippet_room_clear(bk_snippet_room *room);

/// How much of the room is used, to go back to it: what was added since then is forgotten, and so
/// is the reason. Nothing that was there before may have changed.
typedef struct bk_snippet_mark {
    uint32_t markers;
    uint32_t cells;
    uint32_t text;
} bk_snippet_mark;

bk_snippet_mark bk_snippet_room_mark(const bk_snippet_room *room);
void bk_snippet_room_back(bk_snippet_room *room, bk_snippet_mark mark);

/// Keeps the first reason.
void bk_snippet_fail(bk_snippet_room *room, bk_result reason);

/// It does not fit in one of the limits of the app.
void bk_snippet_full(bk_snippet_room *room, bk_limit limit);

// Text -------------------------------------------------------------------------------------------

/// Adds some bytes at the end of the text of the room. No bytes, and a reason, if they do not fit.
bk_slice bk_snippet_put(bk_snippet_room *room, bk_name text);

/// Room for some bytes that the caller writes, or NULL.
uint8_t *bk_snippet_reserve(bk_snippet_room *room, uint32_t bytes);

/// One text after another. If they touch nothing is copied.
void bk_slice_join(bk_snippet_room *room, bk_slice *slice, bk_slice more);

bk_name bk_slice_name(const bk_snippet_room *room, bk_slice slice);

// Markers ----------------------------------------------------------------------------------------

/// A marker that is in no list.
uint32_t bk_marker_add(bk_snippet_room *room, bk_marker_kind kind);

/// `appendChild`: a text after a text is joined to it.
void bk_marker_append(bk_snippet_room *room, uint32_t parent, uint32_t child);

/// The same, for a new text.
void bk_marker_append_text(bk_snippet_room *room, uint32_t parent, bk_slice text);

/// One more option of a choice. Two of them are never joined. All of them go one after another:
/// nothing else is put in a list between the first one and the last one.
void bk_marker_option_add(bk_snippet_room *room, uint32_t choice, bk_slice text);
/// The text of an option, without going through the ones before it.
bk_slice bk_marker_option(const bk_snippet_room *room, uint32_t choice, uint32_t index);

/// Moves all the children of a marker to the end of another one.
void bk_marker_append_all(bk_snippet_room *room, uint32_t parent, uint32_t from);

/// `clone`, with everything inside.
uint32_t bk_marker_clone(bk_snippet_room *room, uint32_t source);

/// `replace` with one marker.
void bk_marker_replace(bk_snippet_room *room, uint32_t old, uint32_t with);

/// `replace` with all the children of `from`, which ends empty. The answer is the cell of the last
/// one, for `bk_marker_put_back`, or `BK_MARKER_NONE` if there was no room.
uint32_t bk_marker_replace_all(bk_snippet_room *room, uint32_t old, uint32_t from);

/// The marker that was replaced takes its place again, and what is there up to the cell `last`
/// goes. What was replaced later comes back before.
void bk_marker_put_back(bk_snippet_room *room, uint32_t old, uint32_t last);

/// Its only child is a text.
void bk_marker_text_set(bk_snippet_room *room, uint32_t marker, bk_slice text);

// Reading a tree ---------------------------------------------------------------------------------

/// The marker after `at` as `walk` goes: first what is inside, but for the options of a choice.
/// `BK_MARKER_NONE` after the last one inside of `root`, which is never an answer.
uint32_t bk_marker_next(const bk_snippet_room *room, uint32_t root, uint32_t at);

/// The bytes that a marker writes by itself, as `len`: a text, or the first option of a choice.
bk_slice bk_marker_own_text(const bk_snippet_room *room, uint32_t marker);

/// `toString`, and `fullLen` with `to` NULL. How many bytes it is, or UINT32_MAX for that many or
/// more: places with one number share their text, so a small tree may write more than 4 GiB.
uint32_t bk_snippet_write(const bk_snippet_room *room, uint32_t marker, uint8_t *to);

/// The choice of a placeholder, or `BK_MARKER_NONE`.
uint32_t bk_marker_choice(const bk_snippet_room *room, uint32_t placeholder);

/// `compareByIndex`: by number, and the final one after the others.
int32_t bk_placeholder_compare(uint64_t one, uint64_t other);
