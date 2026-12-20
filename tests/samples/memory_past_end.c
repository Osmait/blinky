// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
// Writing one byte after the end of a piece of an arena.
#include "base/arena.h"
#include "base/pool.h"
#include "base/result.h"

#include <stdalign.h>
#include <stdint.h>

int main(void) {
    static alignas(BLK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[256];
    blk_arena arena = blk_arena_open(block, sizeof(block));
    volatile uint8_t *first = blk_arena_take(&arena, 8, 8);
    (void)blk_arena_take(&arena, 8, 8);
    first[8] = 1;
    return 0;
}
