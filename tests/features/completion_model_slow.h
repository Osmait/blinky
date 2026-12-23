// The list of proposals and its filter against a slow one, which keeps nothing and orders by
// inserting. The steps come from bytes made by chance or by a fuzzer.
#pragma once

#include <stdint.h>

void completion_model_slow_run(const uint8_t *bytes, uint32_t bytes_count);
