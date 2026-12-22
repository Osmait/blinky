// Every line wrapped again each time, with its hidden lines in an array, against the projection.
// Bytes decide what happens.
#pragma once

#include <stdint.h>

void projection_model_run(const uint8_t *actions, uint32_t action_bytes);
