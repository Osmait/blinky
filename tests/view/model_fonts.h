// The app that measures letters, for the models: from a number it says how wide each one is.
#pragma once

#include "view/projection.h"
#include "view/widths.h"

#include <stdbool.h>
#include <stdint.h>

#define MODEL_NARROW 16U

/// How wide a letter is in some fonts.
uint32_t model_fonts_width(uint32_t fonts, const bk_letter_width *letter);

/// Gives the widths that are missing, some at once. False if nothing is missing, so what the
/// projection said is right.
bool model_fonts_give(bk_projection *projection, uint32_t fonts);
