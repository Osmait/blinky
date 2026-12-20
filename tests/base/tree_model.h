// A text as an array of letters, to compare the tree with it. Bytes decide what happens.
#pragma once

#include <stdint.h>

void tree_model_run(const uint8_t *actions, uint32_t action_bytes);
