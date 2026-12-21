// Paste and cut, as `PasteOperation` and `DeleteOperations.cut` of Monaco. The app has the
// clipboard: the editor gets the text, and says what goes.
#pragma once

#include "edit/editor.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// Runs BK_DO_PASTE or BK_DO_CUT.
bk_done bk_paste_do(bk_editor *editor, const bk_do *command);

/// A part of what the selections copy.
typedef struct bk_copied {
    bk_selection range;
    bool is_line; // Of an empty selection: its line, and a line break goes after it.
} bk_copied;

/// `getPlainTextToCopy`: the parts in the order of the text, as many as fit in `copied`. Answers
/// how many there are, and never more than the cursors.
uint32_t bk_paste_copied(bk_editor *editor, bk_copied *copied, uint32_t copied_max);

/// `strings.splitLines`: how many lines a text has, with CR LF, CR and LF as line breaks.
uint32_t bk_paste_lines(const uint8_t *text, uint32_t text_bytes);

/// The line of a text that starts at `at`, without its line break. `next` is where the next one
/// starts, past the end after the last one.
bk_name bk_paste_line(const uint8_t *text, uint32_t text_bytes, uint32_t at, uint32_t *next);
