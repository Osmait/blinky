// Visible columns: where a letter is on the screen, counting a tab up to its next stop and a wide
// letter as two. The same as `CursorColumns` of Monaco, which the cursor uses to go up and down.
#pragma once

#include "base/grapheme.h"
#include "base/units.h"
#include "text/letters.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// `isEmojiImprecise` of Monaco: most emoji, and some letters that are not.
bool bk_columns_is_emoji(uint32_t point);

/// `isFullWidthCharacter` of Monaco: a wide letter of East Asia. An emoji is not one.
bool bk_columns_is_full_width(uint32_t point);

/// Whether a letter takes two columns: of East Asia, and most emoji. The ranges of Monaco, not the
/// ones of Unicode.
bool bk_columns_is_wide(uint32_t point);

/// The visible column of a byte of a line, from zero. A byte past the end counts as the end.
uint32_t bk_columns_visible(
    const bk_reader *reader, bk_line line, uint32_t column, uint32_t tab_size);

/// The visible column after a text that starts at `visible`, with spaces before it, as Monaco
/// measures a line that is not in the text yet.
uint32_t bk_columns_visible_after(
    const uint8_t *text, uint32_t text_bytes, uint32_t visible, uint32_t tab_size);

/// The same in a line whose bytes are known, for who asks about places that are close.
uint32_t bk_columns_visible_in(const bk_reader *reader, bk_line_bytes line, uint32_t column,
    uint32_t tab_size, bk_reader_near *near);

/// The byte of a line whose visible column is closest to `visible`. The one before, if both are as
/// close.
uint32_t bk_columns_find(
    const bk_reader *reader, bk_line line, uint32_t visible, uint32_t tab_size);

/// The same two for a text that starts where some letters are, with some blanks before it that are
/// not in it, as a row of a view. A byte past its end counts as its end.
uint32_t bk_columns_visible_at(
    const bk_letters *start, uint32_t column, uint32_t blanks, uint32_t tab_size);
uint32_t bk_columns_find_at(
    const bk_letters *start, uint32_t bytes, uint32_t blanks, uint32_t visible, uint32_t tab_size);

/// How far a text was counted, to go on from there.
typedef struct bk_columns_walk {
    uint32_t bytes; // From its start.
    uint32_t visible;
    bk_grapheme state; // After the letters before.
} bk_columns_walk;

/// At the start of a text, with some blanks before it.
bk_columns_walk bk_columns_walk_start(uint32_t blanks);

/// Goes on to a byte that is not before, and answers its visible column. `letters` start where the
/// walk is.
uint32_t bk_columns_walk_to(
    bk_columns_walk *walk, const bk_letters *letters, uint32_t column, uint32_t tab_size);

/// Goes on to the byte that is closest to a visible column that is not before, in a text of so many
/// bytes. Only for a walk that did nothing else.
uint32_t bk_columns_walk_find(bk_columns_walk *walk, const bk_letters *letters, uint32_t bytes,
    uint32_t visible, uint32_t tab_size);

/// The next stop of a tab after a visible column, also when it is already on one.
uint32_t bk_columns_tab_after(uint32_t visible, uint32_t tab_size);

/// The stop of a tab before a visible column. Zero is the first one.
uint32_t bk_columns_tab_before(uint32_t visible, uint32_t tab_size);
