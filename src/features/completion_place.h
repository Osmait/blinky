// What a session of proposals knows of the line of the cursor: `LineContext` of Monaco.
#pragma once

#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "features/completion_model.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// Columns are in units of UTF-16, but for the ones that say another thing.
typedef struct bk_completion_place {
    bk_line line;
    uint32_t column;
    uint32_t line_units;   // Of the whole line.
    uint32_t blanks_bytes; // Zero until `bk_completion_place_blanks`.
    uint32_t blanks_hash;
    uint32_t word_start; // Without a word, all three are the column.
    uint32_t word_end;   // Of the whole word, which may go on after the cursor.
    /// `shouldAutoTrigger`: the cursor is at the end of a word, or after its first letter, and the
    /// word is not a number.
    bool is_automatic;
    bk_name text; // The last bytes of the line before the cursor.
    bk_name word; // Before the cursor. Empty if there is none, or if it is longer than `text`.
} bk_completion_place;

/// Reads it at the primary cursor. `room` has BK_COMPLETION_LINE_BYTES_MAX, and the texts are in
/// it. In a line longer than what the editor reads of one, there are no words. It takes the same in
/// a line of any size.
bk_completion_place bk_completion_place_read(bk_editor *editor, uint8_t *room);

/// The spaces and tabs at the start of the line, before the cursor, of a place that was just read.
/// It reads all of them, so only what compares them with others asks for it.
void bk_completion_place_blanks(const bk_editor *editor, bk_completion_place *place);

/// The unit of UTF-16 at a column of a line, or 0 if the line ends before it.
uint32_t bk_completion_place_unit(const bk_editor *editor, bk_line line, uint32_t column);

/// A place that the next text has to start by.
typedef struct bk_completion_prefix {
    uint32_t bytes;
    uint32_t hash;
} bk_completion_prefix;

/// The line before the cursor, without its last letters that are not blanks and the blanks after
/// them.
bk_completion_prefix bk_completion_prefix_read(const bk_editor *editor);

/// Whether the line before the cursor starts by it and goes on with some letters, none of which is
/// a blank.
bool bk_completion_prefix_goes_on(const bk_editor *editor, const bk_completion_prefix *prefix);
