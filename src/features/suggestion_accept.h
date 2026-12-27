// What accepting a suggestion writes: `accept`, `acceptNextWord` and `acceptNextLine` of the inline
// suggestions of Monaco. The same goes to every cursor that has the same text around it.
#pragma once

#include "base/units.h"
#include "edit/cursor.h"
#include "features/ghost_text.h"
#include "features/letter_diff.h"
#include "features/suggestions.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "rules/pattern_match.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

typedef enum bk_accept_part {
    BK_ACCEPT_ALL,
    BK_ACCEPT_WORD, // Of the first letters that are painted.
    BK_ACCEPT_LINE,
} bk_accept_part;

typedef struct bk_accept_question {
    const bk_suggestion_edit *edit;
    // The same one trimmed, which is what goes to the other cursors, or NULL. To find what is the
    // same at both ends all of it is read, so it is done once and not for each cursor.
    const bk_suggestion_edit *trimmed;
    const bk_byte *cursors; // The first one is the main one. All of them are different.
    uint32_t cursors_count;
    uint32_t preview_bytes; // At the end of `edit`: more than the proposal of a list would write.
    bk_ghost_mode mode;
    // Two, which stay while the text is the same, or NULL: the line of the main cursor, and the
    // last one of the others. So the blanks of a line are read once for all the cursors in it.
    bk_ghost_line *lines;
    bk_accept_part part;
    const bk_language *language; // Of the words, or NULL.
    bk_pattern_room *patterns;
} bk_accept_question;

/// What is painted at one of the cursors, and what accepting all of it writes there: `edit` for the
/// main one, and the same one there for the others. False if nothing is painted.
bool bk_suggestion_paint(const bk_reader *reader, const bk_accept_question *question,
    uint32_t cursor, bk_letter_diff *diff, bk_ghost_parts *parts, bk_suggestion_edit *painted);

/// With room for one of each for each cursor.
typedef struct bk_accept_edits {
    bk_suggestion_edit *edits; // Their text is the one of the suggestion.
    bk_spot *ends;             // Where the cursor of each one goes, in the text after.
    uint32_t *order;           // From the first one in the text to the last one.
    uint32_t count;
    bool is_whole; // Nothing of it is left to write.
} bk_accept_edits;

/// Fills `ends` and `order` for its edits. With `is_trimmed`, each one goes before what was the
/// same already at the end of its edit.
void bk_suggestion_ends(const bk_reader *reader, bk_accept_edits *accepted, bool is_trimmed);

/// False if nothing of it is painted, and then nothing is accepted.
bool bk_suggestion_accept(const bk_reader *reader, const bk_accept_question *question,
    bk_letter_diff *diff, bk_ghost_parts *parts, bk_accept_edits *accepted);
