// Each frame of a view against the text read byte by byte, and against the same frame made from
// nothing. Bytes decide what happens.
#pragma once

#include <stdint.h>

void frame_model_run(const uint8_t *actions, uint32_t action_bytes);
