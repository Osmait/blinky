// Text that somebody adds to a line without writing it: inlay hints, ghost text, inline values. The
// injected text of Monaco. Each one is before or after a mark, so it follows the text.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "text/marks.h"
#include "view/line_rows.h"

#include <stdbool.h>
#include <stdint.h>

/// A longer one is refused. It is one part of a line, and not a text.
#define BK_HINT_BYTES_MAX 65535U

/// One of a line, in `bk_hints_line`.
typedef struct bk_hint_place {
    uint32_t at; // A byte of the text.
    uint32_t index;
} bk_hint_place;

typedef struct bk_hint_entry {
    uint32_t at; // Where its text starts.
    uint32_t bytes;
    uint32_t width; // If it is not zero, it is this wide and is never cut.
    uint16_t stops;
    bool is_after; // It goes at the end of its mark, and not at its start.
    uint64_t turn; // Which one came first, for the ones in one place.
} bk_hint_entry;

typedef struct bk_hints {
    bk_marks marks;
    bk_hint_entry *entries; // One for each mark, with its index.
    bk_hint_place *line;    // The ones of a line, the last time that somebody asked.
    uint8_t *text;
    uint32_t text_max;
    uint32_t text_end;  // From here on, nothing is used.
    uint32_t text_used; // What is before it and still in use, with a header for each one.
    uint64_t turns;
} bk_hints;

typedef struct bk_hint_options {
    bk_mark_options mark; // `value` is of the app. Bytes of the text: nobody checks them here.
    bool is_after;
    bk_hint_stops stops;
    const uint8_t *text; // Valid UTF-8 without line breaks. It is copied.
    uint32_t text_bytes;
    uint32_t width; // Zero if it is as wide as its letters. With no letters, it is not zero.
} bk_hint_options;

bk_hints bk_hints_create(bk_arena *arena, uint32_t hints_max, uint32_t text_max);

/// `BK_LIMIT_REACHED` if there is no room for one more or for its text, and `BK_INVALID` if it is
/// not a text of one line, or has neither letters nor width.
bk_result bk_hints_add(bk_hints *hints, const bk_hint_options *options, bk_mark *added);
void bk_hints_remove(bk_hints *hints, bk_mark hint);
void bk_hints_clear(bk_hints *hints);

/// The ones in a range of the text, with both ends, in the order that they are seen. Valid until
/// somebody asks again or the hints change.
uint32_t bk_hints_find(bk_hints *hints, bk_mark_range range, const bk_hint_place **found);

/// What one of them says. Its text is valid until a hint is added.
const bk_hint_entry *bk_hints_entry(const bk_hints *hints, uint32_t index);
const uint8_t *bk_hints_text(const bk_hints *hints, uint32_t index);
/// The `value` of its mark: how the app paints it.
uint32_t bk_hints_look(const bk_hints *hints, uint32_t index);
