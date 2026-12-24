// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
// `uint64_t` arrives through another header.
#include "base/arena.h"

uint64_t sample_used(const bk_arena *arena);

uint64_t sample_used(const bk_arena *arena) {
    return arena->used_bytes;
}
