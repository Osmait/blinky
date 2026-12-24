// Breaks a rule on purpose. `cmake/developer.cmake` checks that it is rejected.
// The place of a mark is read after the mark was given back.
#include "base/arena.h"
#include "base/result.h"
#include "text/marks.h"

#include <stdalign.h>
#include <stdint.h>

int main(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[256];
    bk_arena arena = bk_arena_open(block, sizeof(block));
    bk_marks marks = bk_marks_create(&arena, 2);
    const bk_mark_options options = {.range = {.start = 1, .end = 2}};
    bk_mark mark;
    if (bk_marks_add(&marks, &options, &mark) != BK_OK) return 1;
    const volatile bk_mark_node *node = &marks.nodes[mark.index];
    bk_marks_remove(&marks, mark);
    return (int)node->start;
}
