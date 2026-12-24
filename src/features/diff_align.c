#include "features/diff_align.h"

#include "base/arena.h"
#include "base/assert.h"
#include "features/diff_side.h"
#include "features/diff_table.h"
#include "features/diff_walk.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

uint64_t bk_diff_align_bytes(uint32_t items_max, uint32_t snakes_max) {
    bk_arena table = bk_arena_measure();
    bk_arena walk = bk_arena_measure();
    (void)bk_diff_table_create(&table);
    (void)bk_diff_walk_create(&walk, items_max, snakes_max);
    BK_ASSERT(table.used_bytes > 0);
    BK_ASSERT(walk.used_bytes > 0);
    return table.used_bytes > walk.used_bytes ? table.used_bytes : walk.used_bytes;
}

void bk_diff_align_open(
    bk_diff_align *align, const bk_diff_side *sides, bool may_use_table, bk_diff_steps *steps) {
    BK_ASSERT(align->desk.memory != NULL);
    BK_ASSERT(align->snakes_max > 0);
    align->sides[0] = sides[0];
    align->sides[1] = sides[1];
    align->answer = BK_DIFF_FOUND;
    align->has_table = may_use_table && bk_diff_table_fits(sides);
    // With nothing in a side, the only change is everything, and nobody looks at the steps.
    if (sides[0].count == 0 || sides[1].count == 0) return;
    bk_arena arena = bk_arena_open(align->desk.memory, align->desk.size_bytes);
    if (align->has_table) {
        align->table = bk_diff_table_create(&arena);
        align->answer = bk_diff_table_open(&align->table, sides, steps);
        return;
    }
    const uint32_t items = sides[0].count > sides[1].count ? sides[0].count : sides[1].count;
    // No more snakes than pairs of items.
    const uint64_t pairs = (uint64_t)sides[0].count * sides[1].count;
    const uint32_t snakes = pairs < align->snakes_max ? (uint32_t)pairs : align->snakes_max;
    align->walk = bk_diff_walk_create(&arena, items, snakes);
    bk_diff_walk_open(&align->walk, sides, steps);
    align->answer = BK_DIFF_MORE;
}

bk_diff_answer bk_diff_align_run(
    bk_diff_align *align, bk_diff_steps *steps, uint32_t *work, bk_diff_list *found) {
    BK_ASSERT(found->max > 0);
    BK_ASSERT(align->snakes_max > 0);
    bool has_changes = false;
    if (align->answer == BK_DIFF_MORE) {
        align->answer = align->has_table
                            ? bk_diff_table_run(&align->table, align->sides, work, found)
                            : bk_diff_walk_run(&align->walk, align->sides, steps, work, found);
        if (align->answer == BK_DIFF_MORE) return BK_DIFF_MORE;
        // The walk writes changes also when it has no memory for more.
        const bool is_cut = !align->has_table &&
                            (align->answer == BK_DIFF_FULL || align->walk.origin[0] > 0);
        has_changes = align->answer == BK_DIFF_FOUND || is_cut;
    }
    if (!has_changes) {
        found->items[0] = bk_diff_pair_whole(align->sides);
        found->count = 1;
    }
    return align->answer;
}
