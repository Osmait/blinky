// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
// Writing one byte after the end of a piece of an arena.
#include "base/arena.h"
#include "base/pool.h"
#include "base/result.h"

#include <stdalign.h>
#include <stdint.h>

int main(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[256];
    bk_arena arena = bk_arena_open(block, sizeof(block));
    volatile uint8_t *first = bk_arena_take(&arena, 8, 8);
    (void)bk_arena_take(&arena, 8, 8);
    first[8] = 1;
    return 0;
}
