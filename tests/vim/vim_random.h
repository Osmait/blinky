// Keys at random, in a document that has little room and in another with a lot of it.
#pragma once

#include <stdint.h>

/// Each byte is one or more keys. After them both documents are the same, the cursor is on a
/// letter, and what is undone gives every text again. Ends the test if not.
void vim_random_run(const uint8_t *data, uint32_t size);
