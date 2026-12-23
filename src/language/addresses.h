// The addresses that are written in a text, as `https://example.com`: `LinkComputer` of Monaco,
// with its rules for where one ends. It reads the text once, in steps, and keeps nothing but where
// it is.
#pragma once

#include "base/units.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// Bytes of the text.
typedef struct bk_address {
    uint32_t start;
    uint32_t end;
} bk_address;

/// Where the reading is. The text is the same until it ends: after an edit, it starts again from
/// the line that changed.
typedef struct bk_addresses {
    uint32_t at;    // The next byte to read.
    uint32_t start; // Of the link that may be open.
    uint32_t end;   // The same without the points and commas that are last.
    uint32_t state;
    uint32_t before; // The letter before the link, or zero at the start of a line.
    uint8_t last;    // The one before `end`.
    bool has_round;  // It opened one of these inside of the link.
    bool has_square;
    bool has_curly;
    bool is_in_square;
} bk_addresses;

typedef enum bk_addresses_state {
    BK_ADDRESSES_FOUND,
    BK_ADDRESSES_MORE, // It read `bytes` and there is more text.
    BK_ADDRESSES_DONE, // There are no more up to `to`.
} bk_addresses_state;

/// From the start of a line.
bk_addresses bk_addresses_open(const bk_reader *reader, bk_line line);

/// The next link before `to`, which is the start of a line or the end of the text. `bytes` is how
/// many it may read, and it goes down with what was read.
bk_addresses_state bk_addresses_next(
    const bk_reader *reader, bk_addresses *links, uint32_t to, uint32_t *bytes, bk_address *link);
