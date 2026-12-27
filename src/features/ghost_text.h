// The letters of a suggestion that are not in the text yet, and where to paint them: the ghost text
// of Monaco (`computeGhostText`). With `foo` in the text and `foo(bar)` suggested, it is `(bar)`.
//
// There is only one if the suggestion keeps all that is there. Otherwise it cannot be seen so.
#pragma once

#include "base/units.h"
#include "features/letter_diff.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// Of what is replaced, and of what is suggested, in one line. With more there is no ghost text.
#define BK_GHOST_LETTERS_MAX 5000U

/// `inlineSuggest.mode`.
typedef enum bk_ghost_mode {
    BK_GHOST_PREFIX,        // Only at the end of what is replaced.
    BK_GHOST_SUBWORD,       // In any place.
    BK_GHOST_SUBWORD_SMART, // In any place after the cursor.
} bk_ghost_mode;

/// A line whose blanks somebody read, for who asks about many places of it while the text is the
/// same. It starts with zeros.
typedef struct bk_ghost_line {
    uint32_t start;
    uint32_t indentation; // Where the blanks at its start end.
    bool is_known;
} bk_ghost_line;

typedef struct bk_ghost_question {
    bk_byte start; // What the suggestion replaces.
    bk_byte end;
    const uint8_t *text; // As it would be in the document: valid, and with only `\n`.
    uint32_t text_bytes;
    uint32_t preview_bytes; // At its end, which only a preview of a proposal would add.
    uint32_t cursor;        // A byte, or `BK_INDEX_NONE`. Only the last mode looks at it.
    bk_ghost_mode mode;
    bk_ghost_line *line; // The last one that was read, or NULL if nobody asks again.
} bk_ghost_question;

/// Letters that go between two of the text.
typedef struct bk_ghost_part {
    bk_byte place;
    uint32_t start; // Bytes of the text of the suggestion.
    uint32_t end;
    bool is_preview;
} bk_ghost_part;

typedef struct bk_ghost_parts {
    bk_ghost_part *parts;
    uint32_t max;
    uint32_t count; // Zero if the text has it all already.
} bk_ghost_parts;

/// How much of the end of `text` is left without the start that the document has from `start` to
/// `end`, in whole letters: `singleTextRemoveCommonPrefix`.
uint32_t bk_ghost_prefix(
    const bk_reader *reader, bk_byte start, bk_byte end, const uint8_t *text, uint32_t text_bytes);

/// False if there is no ghost text for it, or if it does not fit in `parts`. `diff` needs room for
/// `BK_GHOST_LETTERS_MAX`.
bool bk_ghost_text(const bk_reader *reader, const bk_ghost_question *question, bk_letter_diff *diff,
    bk_ghost_parts *parts);
