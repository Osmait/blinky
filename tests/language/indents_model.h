// How each line starts, reading every line of the text again after each step. Bytes decide what
// happens.
#pragma once

#include <stdint.h>

void indents_model_run(const uint8_t *actions, uint32_t action_bytes);
