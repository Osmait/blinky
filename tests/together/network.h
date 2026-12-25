// Several copies of a document, and a network that is late, repeats, loses and changes the order.
// What happens is said by some bytes: a test gives random ones, and a fuzzer its own. After each
// step, each copy has the text that `letters_model.h` says.
#pragma once

#include <stdint.h>

/// Runs all of it to the end, when all the copies are equal.
void network_run(const uint8_t *data, uint32_t size);
