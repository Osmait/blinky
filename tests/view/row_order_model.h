// The letters of a row in two directions against a slow and simple model, which has a list with
// each letter and no runs: it turns the list around as L2 of UAX #9 says, and looks for everything
// in it. The bytes choose the text, its hints, its tokens and how it is seen, so the same model
// serves a random test and a fuzzer.
#pragma once

#include <stdint.h>

/// How many rows had two directions, and how many in all.
typedef struct row_order_counts {
    uint64_t rows;
    uint64_t ordered;
    uint64_t from_right;
    uint64_t in_parts; // Of lines that did not fit in the memory.
} row_order_counts;

void row_order_model_run(const uint8_t *actions, uint32_t action_count, row_order_counts *counts);
