// The heap of the web module against a slow and simple model: who has each unit of its memory. Each
// two bytes are one action, so the same model serves a random test and a fuzzer.
#pragma once

#include <stdint.h>

void web_heap_model_run(const uint8_t *actions, uint32_t count);
