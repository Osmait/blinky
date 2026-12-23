// Given tokens as a colour for each byte of the text, painted again with every edit. Bytes decide
// what happens.
#pragma once

#include <stdint.h>

void given_model_run(const uint8_t *actions, uint32_t action_bytes);
