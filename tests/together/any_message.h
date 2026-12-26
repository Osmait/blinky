// Whole messages with any bytes, for one copy of a document whose person also edits and undoes.
// Some bytes say all of it: a test gives the ones that are often wrong, and a fuzzer its own.
#pragma once

#include <stdint.h>

/// Gives all the messages. Nothing that they say may end the program, nor leave something behind.
void any_message_run(const uint8_t *data, uint32_t size);
