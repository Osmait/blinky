// The boxes of an edit, painted in a grid of letters, and compared with a grid that is made by
// going over the text letter by letter. Every letter has one width, and no row wraps.
#pragma once

#include <stdint.h>

/// A text, some edits, some folded lines and a screen, made from any bytes.
void edit_boxes_model_play(const uint8_t *data, uint32_t size_bytes);
