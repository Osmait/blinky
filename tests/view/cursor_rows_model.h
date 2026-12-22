// Two views of one document with the same rows, and an editor in each one. In the first, every line
// is measured before each command; in the second, nobody measures anything. Both editors must have
// the same cursors. Bytes decide what happens.
#pragma once

#include <stdint.h>

void cursor_rows_model_run(const uint8_t *actions, uint32_t action_bytes);
