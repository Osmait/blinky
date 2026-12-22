// Two views of one document with the same rows, and an editor in each one. In the first, every line
// is measured before each command; in the second, nobody measures anything. Both editors must have
// the same cursors. Bytes decide what happens.
//
// After each step: all the cursors are the same, and in the first one the place of each cursor is
// in a row, and that row gives the same place back.
#pragma once

#include "view/model_counts.h"

#include <stdint.h>

void cursor_rows_model_run(const uint8_t *actions, uint32_t action_bytes, model_counts *counts);
