// The suggestions that are seen inside of the text, as `inlineSuggest` of Monaco: which ones follow
// what is typed, which one is seen, and what accepting it writes, whole or in part. One for each
// editor. `docs/budgets/suggestions.md` has its memory.
//
// Nobody is asked from here and there is no clock. The app asks its sources, and gives all that
// they answer at once. `features/ghost_text.h` says which letters are painted.
#pragma once

#include "base/arena.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "rules/names.h"
#include "text/change.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// Text that takes the place of some of the document.
typedef struct bk_suggestion_edit {
    bk_byte start;
    bk_byte end;
    bk_name text; // Valid, with only `\n`.
} bk_suggestion_edit;

/// `removeCommonSuffixPrefix`: without what is the same at its start, and then at its end. In whole
/// letters.
bk_suggestion_edit bk_suggestion_trim(const bk_reader *reader, const bk_suggestion_edit *edit);

/// The same edit for another cursor, as `getSecondaryEdits`: as far from it as the first one is
/// from the first cursor, and trimmed. False if the text between them is not the same there.
bool bk_suggestion_repeat(const bk_reader *reader, const bk_suggestion_edit *edit, bk_byte first,
    bk_byte other, bk_suggestion_edit *repeated);

/// The line of a cursor, as far as some suggestion needed it: one for all the ones that are asked
/// about, while the text is the same. So its indentation is read once.
typedef struct bk_suggestion_line {
    bk_byte cursor;
    uint32_t line;
    uint32_t start;
    uint32_t indent; // Where its indentation ends, or BK_INDEX_NONE if nobody asked yet.
    uint32_t blanks; // Up to here everything is blank, also after the indentation.
    bool is_known;   // What is there is not blank.
} bk_suggestion_line;

bk_suggestion_line bk_suggestion_line_open(const bk_reader *reader, bk_byte cursor);

/// `inlineCompletionIsVisible`: what is typed up to the cursor is the start of what is suggested,
/// and the letters after the cursor are in the rest, in order and in any case.
bool bk_suggestion_agrees(
    const bk_reader *reader, const bk_suggestion_edit *edit, bk_suggestion_line *line);

typedef struct bk_suggestions_limits {
    uint32_t count;
    uint32_t text_bytes; // Of all of them.
} bk_suggestions_limits;

/// One that follows the edits of the document.
typedef struct bk_suggestion {
    bk_byte start;
    bk_byte end;
    bk_spot first;  // Where it started when it came. In another place, it is not seen.
    uint32_t lines; // How much it replaced then.
    uint32_t column;
    uint32_t text_start; // In the text of the list.
    uint32_t text_bytes;
    uint32_t id; // Of the app.
    // Only while a list is made, when the text does not change: how much of the ends of its text
    // the document has already, and where the ones with the same `hash` of the rest are.
    uint32_t prefix;
    uint32_t suffix;
    uint32_t hash;
    uint32_t next; // Or BK_INDEX_NONE.
} bk_suggestion;

typedef struct bk_suggestions {
    bk_suggestions_limits limits;
    bk_suggestion *items;
    uint32_t count;
    uint32_t *heads; // The last one of each group of hashes, or BK_INDEX_NONE.
    uint32_t heads_count;
    uint8_t *text;
    uint32_t text_bytes;
    uint32_t selected; // An `id` of the list, or BK_INDEX_NONE for the first one that is seen.
    uint32_t turn;     // It changes with the list, and with what is seen of it.
    bool has_kept;     // The first one is of the list before.
} bk_suggestions;

bk_suggestions bk_suggestions_create(bk_arena *arena, const bk_suggestions_limits *limits);

/// After each change of the document, with the new text.
void bk_suggestions_follow(bk_suggestions *self, const bk_reader *reader, const bk_change *change);

void bk_suggestions_clear(bk_suggestions *self);

/// Starts a new list. With `is_kept`, the one that is seen stays the first one if it is still good:
/// after a word of it was accepted, after undo and redo, and when the person asked. The ones of a
/// source that is stable stay always (`enableForwardStability`).
void bk_suggestions_start(
    bk_suggestions *self, const bk_reader *reader, bk_byte cursor, bool is_kept);

/// The next one of the new list. One that writes the same as another one is left out. If it writes
/// the same as the one that was kept, it takes its place. An `id` is never of two lists. False if
/// it does not fit, and nothing changes. The text is the one of `bk_suggestions_start`, or of the
/// first one after there was none.
bool bk_suggestions_add(
    bk_suggestions *self, const bk_reader *reader, const bk_suggestion_edit *edit, uint32_t id);

bk_suggestion_edit bk_suggestions_edit(const bk_suggestions *self, uint32_t at);

/// Whether one is seen with the cursor there.
bool bk_suggestions_is_visible(
    const bk_suggestions *self, const bk_reader *reader, uint32_t at, bk_suggestion_line *line);

/// `singleTextRemoveCommonPrefix`: an edit without what the text has already at its start, looking
/// only up to `end`.
bk_suggestion_edit bk_suggestion_unprefix(
    const bk_reader *reader, const bk_suggestion_edit *edit, bk_byte end);

/// `_computeAugmentation`: the first one that goes on from what accepting a proposal of a list
/// would write, which comes without what the text has already. It answers where it is in the list,
/// with what it writes without that too, or BK_INDEX_NONE.
uint32_t bk_suggestions_behind(const bk_suggestions *self, const bk_reader *reader,
    const bk_suggestion_edit *proposal, bk_suggestion_edit *edit);

typedef struct bk_suggestions_seen {
    uint32_t at;    // In the list, or BK_INDEX_NONE if there is none.
    uint32_t index; // Among the ones that can be seen.
    uint32_t count;
} bk_suggestions_seen;

/// The one that is seen with the cursor of that line.
bk_suggestions_seen bk_suggestions_look(
    bk_suggestions *self, const bk_reader *reader, bk_suggestion_line *line);

/// The next one or the one before, around the ends.
void bk_suggestions_select(
    bk_suggestions *self, const bk_reader *reader, bk_byte cursor, bool is_next);
