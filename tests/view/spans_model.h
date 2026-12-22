// The rows of each line in an array, against the tree of spans. Bytes decide what happens.
#pragma once

#include <stdint.h>

/// How many times it had to make room.
uint32_t spans_model_run(const uint8_t *actions, uint32_t action_bytes);
