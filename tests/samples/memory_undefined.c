// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
// Reading a piece of an arena that nobody wrote.
#include "base/arena.h"

#include <stdalign.h>
#include <stdint.h>

int main(void) {
    static alignas(BLK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[256];
    blk_arena arena = blk_arena_open(block, sizeof(block));
    const uint8_t *letters = blk_arena_take(&arena, 8, 8);
    return letters[0] == 0 ? 0 : 1;
}
