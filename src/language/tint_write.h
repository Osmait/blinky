// Writes a tint as Monaco offers it, to change the one that is in the text.
#pragma once

#include "language/tints.h"

#include <stdint.h>

/// More than the longest one has.
#define BK_TINT_TEXT_MAX 32U

typedef enum bk_tint_form {
    BK_TINT_RGB,
    BK_TINT_HSL,
    BK_TINT_HEX,
} bk_tint_form;

/// Writes one, without a zero at the end, and answers how many bytes it has. The alpha is only
/// there if it is not whole.
uint32_t bk_tint_write(const bk_tint *tint, bk_tint_form form, char text[BK_TINT_TEXT_MAX]);
