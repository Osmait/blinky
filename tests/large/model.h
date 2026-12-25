// A large file against a slow and simple model, which has all of its text in memory. Each byte is
// a part of one action, so the same model serves a random test and a fuzzer.
#pragma once

#include <stdint.h>

void large_model_run(const uint8_t *actions, uint32_t action_count);
