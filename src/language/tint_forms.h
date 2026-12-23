// The arithmetic of a tint, with the same operations as `color.ts` of Monaco, so that each number
// is rounded as there.
#pragma once

#include "language/tints.h"

#include <stdint.h>

typedef struct bk_tint_hsl {
    uint32_t hue;        // Degrees, up to 360.
    uint32_t saturation; // In thousandths.
    uint32_t lightness;
} bk_tint_hsl;

bk_tint bk_tint_of_hsl(const bk_tint_hsl *hsl, uint32_t alpha);
bk_tint_hsl bk_tint_to_hsl(const bk_tint *tint);

/// Up to one, in thousandths.
uint32_t bk_tint_thousandths(double part);
