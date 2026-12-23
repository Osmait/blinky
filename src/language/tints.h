// The colours that are written in a text, as `#ff8800` or `hsl(30, 100%, 50%)`: the default ones of
// Monaco. They are called tints here, as in the rest of the core the colours are the ones of the
// letters. `tint_write.h` writes one.
//
// It reads the text once, in steps, and keeps nothing but where it is.
#pragma once

#include "base/units.h"
#include "text/reader.h"

#include <stdint.h>

/// Of a tint without anything of what is under it.
#define BK_TINT_ALPHA_MAX 1000U
/// One with more letters than this, as with many spaces inside, is not seen.
#define BK_TINT_BYTES_MAX 256U

typedef struct bk_tint {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint16_t alpha; // In thousandths, which is what Monaco keeps.
} bk_tint;

typedef struct bk_tint_found {
    uint32_t start; // Bytes of the text.
    uint32_t end;
    bk_tint tint;
} bk_tint_found;

/// Where the reading is. The text is the same until it ends: after an edit, it starts again from
/// the line that changed.
typedef struct bk_tints {
    uint32_t at;     // The next byte to read.
    uint32_t before; // The letter before it, or a line break.
} bk_tints;

typedef enum bk_tints_state {
    BK_TINTS_FOUND,
    BK_TINTS_MORE, // It read `bytes` and there is more text.
    BK_TINTS_DONE, // There are no more up to `to`.
} bk_tints_state;

/// From the start of a line.
bk_tints bk_tints_open(const bk_reader *reader, bk_line line);

/// The next one before `to`, which is the start of a line or the end of the text. `bytes` is how
/// many it may read, and it goes down with what was read.
bk_tints_state bk_tints_next(
    const bk_reader *reader, bk_tints *tints, uint32_t to, uint32_t *bytes, bk_tint_found *found);
