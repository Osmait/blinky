// A text inside of a document, cut in many pieces, for the tests that look for patterns.
#pragma once

#include "rules/pattern_match.h"

#include <stdbool.h>
#include <stdint.h>

#define PIECES_TEXT_BYTES_MAX 4096U

/// Puts it between other letters, in pieces of up to `piece_letters`. Valid until the next one.
/// False if a document cannot have it: there the line breaks are only `\n`.
bool pieces_put(const uint8_t *text, uint32_t size, uint32_t piece_letters, bk_pattern_text *put);
