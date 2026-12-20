// Drives a pool and a slow, simple model with the same actions, and compares them after each one.
// The tests give it random bytes with a fixed seed, and the fuzzer gives it its own.
#pragma once

#include <stdint.h>

void pool_model_run(const uint8_t *actions, uint32_t action_count);
