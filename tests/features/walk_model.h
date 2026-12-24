// The changes between two sides of letters, with the walk of Monaco as it is written there: all the
// diagonals in every round, and nothing is given back. `src/features/diff_walk.c` leaves out most
// of them, and has to answer the same.
#pragma once

#include <stdint.h>

/// Makes two texts from some bytes, and compares both answers. Ends the program if they are not the
/// same one.
void walk_model_run(const uint8_t *bytes, uint32_t bytes_count);

/// The same with two texts, which are not empty.
void walk_model_check(const uint16_t *original, uint32_t original_count, const uint16_t *modified,
    uint32_t modified_count);
