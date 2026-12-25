// What UAX #9 needs to know of each letter: its class, and the other bracket of its pair.
#pragma once

#include "files.h"

#include <stdint.h>

/// Reads `DerivedBidiClass.txt` and `BidiBrackets.txt`, and stops if `UnicodeData.txt` does not say
/// the same.
void bidi_read(const char *folder);

/// The `bk_bidi_class` of a code point.
uint16_t bidi_class_of(uint32_t point);

void bidi_output_brackets(output *to);
