// The stretches against a slow and simple model: the number of the stretch of each place. Each four
// bytes are one action, so the same model serves a random test and a fuzzer.
#pragma once

#include <stdint.h>

void stretches_model_run(const uint8_t *actions, uint32_t action_count);
