// The lines that an edit changes, compared with cutting the text line by line. Then it asks how the
// edit is shown, and checks what is true of any answer.
#pragma once

#include <stdint.h>

/// A text and some edits made from any bytes.
void edit_lines_model_play(const uint8_t *data, uint32_t size_bytes);
