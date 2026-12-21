// The value after a text, as `BasicInplaceReplace` of Monaco: one more or one less than a number,
// or the next word of a small set, such as `true` and `false`.

#pragma once

#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_NEXT_VALUE_MAX 96U // Bytes of the value that comes out.

/// Writes the value after `text`, or before it if not `is_next`, and answers its bytes. Zero if
/// the text is no value. Numbers are decimal digits and not a `double`: `docs/DIVERGENCES.md`.
uint32_t bk_next_value(bk_name text, bool is_next, uint8_t value[BK_NEXT_VALUE_MAX]);
