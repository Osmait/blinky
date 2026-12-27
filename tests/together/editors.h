// Two people with an editor each, who write, undo and select at any moment in one document, and
// somebody who comes at the end. What happens is said by some bytes: a test gives random ones, and
// a fuzzer its own.
#pragma once

#include <stdint.h>

/// Runs all of it to the end, when all have the same text.
void editors_run(const uint8_t *data, uint32_t size);
