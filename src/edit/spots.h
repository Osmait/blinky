// Goes between the places of a text and the spots of the editor: a line, and a byte of it.
#pragma once

#include "edit/cursor.h"
#include "text/reader.h"

#include <stdint.h>

/// The byte of a spot, whose column is one of its line.
uint64_t bk_spot_byte(const bk_reader *reader, bk_spot spot);

/// The spot of a byte, which is not in the middle of a letter.
bk_spot bk_spot_at(const bk_reader *reader, uint64_t byte);

/// The same spot with its column in units of UTF-16.
bk_spot bk_spot_in_units(const bk_reader *reader, bk_spot spot);
