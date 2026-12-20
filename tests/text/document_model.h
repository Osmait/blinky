// A document as one array of bytes, with every old version copied whole. Bytes decide what happens.
#pragma once

#include <stdint.h>

void document_model_run(const uint8_t *actions, uint32_t action_bytes);
