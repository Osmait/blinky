// Two apps with the same text. One starts with little room and without colours or widths, and does
// only what `blk_editor_command_next` says. The other one, the model, has everything before each
// command, types each letter apart, and ends by hand what stays open. After each command, the text
// and the cursors are the same.
#pragma once

#include <stdint.h>

/// Runs what some bytes say over both. The answer has a bit for each BLK_NEXT_ that was seen.
uint32_t command_next_model_run(const uint8_t *data, uint32_t size_bytes);
