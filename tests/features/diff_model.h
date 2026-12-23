// The difference of any two texts, that come from bytes made by chance or by a fuzzer, with any
// options and any limits. There is no model that says which answer is the best one: Monaco does it
// in `diff_replay`. Here the answer has to be true, and always the same.
#pragma once

#include <stdint.h>

void diff_model_run(const uint8_t *bytes, uint32_t bytes_count);
