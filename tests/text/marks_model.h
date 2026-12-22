// The marks as a list, moved one by one with the rules of Monaco. Bytes decide what happens.
#pragma once

#include <stdint.h>

void marks_model_run(const uint8_t *actions, uint32_t action_bytes);
