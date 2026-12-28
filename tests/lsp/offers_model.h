// What a server registers and takes back, against a list that is searched from its start each time.
// What happens is said by some bytes: a test gives random ones, and a fuzzer its own.
#pragma once

#include <stddef.h>
#include <stdint.h>

/// After each message, the client has what the list has, in the same order.
void offers_model_run(const uint8_t *data, size_t size);
