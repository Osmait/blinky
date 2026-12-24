// Goes between the places of a text and the spots of the editor: a line, and a byte of it.
#pragma once

#include "edit/cursor.h"
#include "text/reader.h"

#include <stdint.h>

/// The byte of a spot, whose column is one of its line.
uint64_t bk_spot_byte(const bk_reader *reader, bk_spot spot);

/// The spot of a byte, which is not in the middle of a letter.
bk_spot bk_spot_at(const bk_reader *reader, uint64_t byte);

/// The last spot of who goes forward from one to another of the same reader. It starts with zeros.
typedef struct bk_spots_walk {
    bk_reader_near near;
    uint64_t byte;
    bk_spot spot;
} bk_spots_walk;

/// As `bk_spot_at`, and with much less work for a byte that is a little after the last one.
bk_spot bk_spot_next(const bk_reader *reader, uint64_t byte, bk_spots_walk *walk);

/// The same spot with its column in units of UTF-16.
bk_spot bk_spot_in_units(const bk_reader *reader, bk_spot spot);
