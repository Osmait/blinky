// A person who types with the proposals open, against a slow model that has only a text and one
// cursor. The steps come from bytes made by chance or by a fuzzer.
#pragma once

#include <stdint.h>

void completion_slow_run(const uint8_t *bytes, uint32_t bytes_count);
