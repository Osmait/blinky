#include "features/diff_walk.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "features/diff_side.h"
#include "features/diff_table.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// How many diagonals Monaco has room for at first. It doubles when one more is written. One that
// is read outside is not a number there, and the diagonal that reads it starts again from zero, so
// its answer is not always the shortest. It happens with sides of 9, 19, 39... items.
#define WALK_KNOWN_FIRST 10U
#define WALK_ITEMS_MAX (1U << 29U)
// Monaco goes over all the diagonals in every round. The first rounds do it too, so in them the
// steps are the same ones, and an answer that is late is the same one. They are 8 million diagonals
// at most. After them the steps are only what is done.
#define WALK_ROUNDS_WHOLE (1U << 12U)
// Farther than any diagonal.
#define DIAGONAL_NONE 0x40000000

typedef struct walk_place {
    uint32_t sign;
    uint32_t at;
} walk_place;

static walk_place walk_find(const bk_diff_walk *walk, int32_t diagonal) {
    const walk_place place = diagonal < 0
                                 ? (walk_place){.sign = 1, .at = (uint32_t)(-(diagonal + 1))}
                                 : (walk_place){.sign = 0, .at = (uint32_t)diagonal};
    BK_ASSERT(place.at < walk->items_max + 2U);
    BK_ASSERT(place.sign < 2U);
    return place;
}

bk_diff_walk bk_diff_walk_create(bk_arena *arena, uint32_t items_max, uint32_t snakes_max) {
    BK_ASSERT(items_max > 0);
    BK_ASSERT(items_max <= WALK_ITEMS_MAX);
    BK_ASSERT(snakes_max > 0);
    bk_diff_walk walk = {
        .items_max = items_max, .snakes_max = snakes_max, .rounds_whole = WALK_ROUNDS_WHOLE};
    const uint64_t size_bytes = ((uint64_t)items_max + 2U) * sizeof(uint32_t);
    for (uint32_t sign = 0; sign < 2U; sign += 1) {
        walk.reach[sign] = bk_arena_take(arena, size_bytes, alignof(uint32_t));
        walk.paths[sign] = bk_arena_take(arena, size_bytes, alignof(uint32_t));
    }
    const uint64_t snakes_bytes = (uint64_t)snakes_max * sizeof(bk_diff_snake);
    walk.snakes = bk_arena_take(arena, snakes_bytes, alignof(bk_diff_snake));
    if (!bk_arena_is_measuring(arena)) bk_memory_forbid(walk.snakes, snakes_bytes);
    return walk;
}

// Snakes -----------------------------------------------------------------------------------------

// Zero if there is no room.
static uint32_t snake_take(bk_diff_walk *walk, const bk_diff_snake *snake) {
    uint32_t taken = walk->snake_free;
    BK_ASSERT(snake->count > 0);
    if (taken != 0) {
        bk_memory_allow(&walk->snakes[taken - 1U], sizeof(bk_diff_snake));
        walk->snake_free = walk->snakes[taken - 1U].before;
    } else {
        if (walk->snakes_used == walk->snakes_max) return 0;
        walk->snakes_used += 1;
        taken = walk->snakes_used;
        bk_memory_allow(&walk->snakes[taken - 1U], sizeof(bk_diff_snake));
    }
    bk_memory_undefined(&walk->snakes[taken - 1U], sizeof(bk_diff_snake));
    walk->snakes[taken - 1U] = *snake;
    if (snake->before != 0) walk->snakes[snake->before - 1U].users += 1;
    BK_ASSERT(taken <= walk->snakes_max);
    return taken;
}

// One user less. The ones that nobody uses any more are free again.
static void snake_drop(bk_diff_walk *walk, uint32_t dropped) {
    uint32_t place = dropped;
    for (uint32_t step = 0; step < walk->snakes_max && place != 0; step += 1) {
        bk_diff_snake *snake = &walk->snakes[place - 1U];
        BK_ASSERT(place <= walk->snakes_used);
        BK_ASSERT(snake->users > 0);
        snake->users -= 1;
        if (snake->users > 0) return;
        const uint32_t before = snake->before;
        snake->before = walk->snake_free;
        walk->snake_free = place;
        bk_memory_forbid(snake, sizeof(*snake));
        place = before;
    }
}

// Diagonals --------------------------------------------------------------------------------------

static void walk_set(bk_diff_walk *walk, int32_t diagonal, uint32_t reach, uint32_t path) {
    const walk_place place = walk_find(walk, diagonal);
    const uint32_t known = walk->known[place.sign];
    if (place.at >= known) {
        BK_ASSERT(place.at < 2U * known); // They grow one by one.
        walk->known[place.sign] = 2U * known;
        const uint32_t room = walk->items_max + 2U;
        const uint32_t end = 2U * known < room ? 2U * known : room;
        const uint64_t size_bytes = (uint64_t)(end - known) * sizeof(uint32_t);
        bk_memory_zero(&walk->reach[place.sign][known], size_bytes);
        bk_memory_zero(&walk->paths[place.sign][known], size_bytes);
    }
    const uint32_t dropped = walk->paths[place.sign][place.at];
    if (path != 0) walk->snakes[path - 1U].users += 1;
    walk->reach[place.sign][place.at] = reach;
    walk->paths[place.sign][place.at] = path;
    BK_ASSERT(path <= walk->snakes_used);
    if (dropped != 0) snake_drop(walk, dropped);
}

// How far a diagonal got. False if Monaco has no number there.
static bool walk_reach(const bk_diff_walk *walk, int32_t diagonal, int64_t *reach) {
    const walk_place place = walk_find(walk, diagonal);
    BK_ASSERT(walk->known[place.sign] >= WALK_KNOWN_FIRST);
    *reach = 0;
    if (place.at >= walk->known[place.sign]) return false;
    *reach = walk->reach[place.sign][place.at];
    BK_ASSERT(*reach <= walk->items_max);
    return true;
}

static uint32_t walk_path(const bk_diff_walk *walk, int32_t diagonal) {
    const walk_place place = walk_find(walk, diagonal);
    BK_ASSERT(place.at < walk->items_max + 2U);
    if (place.at >= walk->known[place.sign]) return 0;
    const uint32_t path = walk->paths[place.sign][place.at];
    BK_ASSERT(path <= walk->snakes_used);
    return path;
}

// Goes over what is the same from a place, and says how much it is. The steps count what was
// compared.
static uint32_t walk_slide(const bk_diff_side *sides, uint32_t at_first, int64_t at_second,
    bk_diff_steps *steps, uint32_t *work) {
    uint32_t count = 0;
    BK_ASSERT(at_first <= sides[0].count);
    BK_ASSERT(at_second <= sides[1].count);
    if (at_second < 0) {
        // Outside, where nothing is the same.
        steps->waiting += at_first < sides[0].count ? 1U : 0U;
        return 0;
    }
    const uint32_t second = (uint32_t)at_second;
    while (at_first + count < sides[0].count && second + count < sides[1].count) {
        steps->waiting += 1;
        if (!bk_diff_is_same(&sides[0], at_first + count, &sides[1], second + count)) break;
        count += 1;
    }
    (void)bk_diff_work_take(work, count + 1U);
    return count;
}

// Starts, or starts again after a cut, with what is left of both sides.
static void walk_begin(bk_diff_walk *walk, const bk_diff_side *sides, bk_diff_steps *steps) {
    BK_ASSERT(sides[0].count > 0);
    BK_ASSERT(sides[1].count > 0);
    BK_ASSERT(sides[0].count <= walk->items_max);
    BK_ASSERT(sides[1].count <= walk->items_max);
    bk_memory_forbid(walk->snakes, (uint64_t)walk->snakes_used * sizeof(bk_diff_snake));
    walk->snakes_used = 0;
    walk->snake_free = 0;
    walk->round = 0;
    walk->low = 0;
    walk->high = 0;
    walk->next = 1;
    walk->last = 0;
    walk->ended[0] = -DIAGONAL_NONE;
    walk->ended[1] = DIAGONAL_NONE;
    walk->limits[0] = -DIAGONAL_NONE;
    walk->limits[1] = DIAGONAL_NONE;
    const uint32_t room = walk->items_max + 2U;
    const uint32_t first = WALK_KNOWN_FIRST < room ? WALK_KNOWN_FIRST : room;
    for (uint32_t sign = 0; sign < 2U; sign += 1) {
        walk->known[sign] = WALK_KNOWN_FIRST;
        bk_memory_zero(walk->reach[sign], (uint64_t)first * sizeof(uint32_t));
        bk_memory_zero(walk->paths[sign], (uint64_t)first * sizeof(uint32_t));
    }
    uint32_t work = UINT32_MAX;
    const uint32_t count = walk_slide(sides, 0, 0, steps, &work);
    if (count == 0) return;
    walk_set(walk, 0, count, snake_take(walk, &(bk_diff_snake){.count = count}));
}

// Forgets the last snakes of some diagonals that nobody will look at.
static void walk_forget(bk_diff_walk *walk, int32_t first, int32_t last) {
    BK_ASSERT(first >= walk->low - 1);
    BK_ASSERT(last <= walk->high + 1);
    for (int32_t diagonal = first; diagonal <= last; diagonal += 1) {
        const uint32_t dropped = walk_path(walk, diagonal);
        if (dropped == 0) continue;
        const walk_place place = walk_find(walk, diagonal);
        walk->paths[place.sign][place.at] = 0;
        snake_drop(walk, dropped);
    }
}

// Leaves out the diagonals that ended, and the ones that are farther than them from the diagonal of
// both ends.
//
// If a diagonal gets to the end of a side in a round, the one next to it does in the next round,
// and so on up to the one of both ends, where the walk ends if it did not end before. Each one
// takes from its neighbour what it had when it ended, so what a diagonal does after that changes
// nothing.
static void walk_leave_out(bk_diff_walk *walk, const bk_diff_side *sides) {
    // If the second side has an odd number of items, after so many rounds Monaco goes over the same
    // diagonals again. One that ended may read there what is not a number, and start again.
    if (walk->round % 2U == 0 && walk->round == sides[1].count + 1U) {
        walk->ended[0] = walk->limits[0];
        walk->ended[1] = walk->limits[1];
        return;
    }
    if (walk->round <= walk->rounds_whole) return;
    BK_ASSERT(walk->ended[0] >= walk->limits[0]);
    BK_ASSERT(walk->ended[1] <= walk->limits[1]);
    if (walk->ended[0] > walk->limits[0]) {
        const int32_t from = walk->limits[0] > walk->low ? walk->limits[0] : walk->low;
        walk_forget(walk, from, walk->ended[0] - 1);
        walk->limits[0] = walk->ended[0];
    }
    if (walk->ended[1] < walk->limits[1]) {
        const int32_t to = walk->limits[1] < walk->high ? walk->limits[1] : walk->high;
        walk_forget(walk, walk->ended[1] + 1, to);
        walk->limits[1] = walk->ended[1];
    }
}

static bool walk_round(bk_diff_walk *walk, const bk_diff_side *sides, bk_diff_steps *steps) {
    walk->round += 1;
    walk_leave_out(walk, sides);
    const uint32_t odd = walk->round % 2U;
    const uint32_t up = sides[0].count + odd;
    const uint32_t down = sides[1].count + odd;
    walk->low = -(int32_t)(walk->round < down ? walk->round : down);
    walk->high = (int32_t)(walk->round < up ? walk->round : up);
    BK_ASSERT(walk->low < 0);
    BK_ASSERT(walk->high > 0);
    walk->next = walk->low;
    walk->last = walk->high;
    if (walk->next <= walk->limits[0]) {
        const int32_t left_out = walk->limits[0] - walk->next;
        walk->next += ((left_out / 2) + 1) * 2;
    }
    if (walk->last >= walk->limits[1]) walk->last = walk->limits[1] - 1;
    BK_ASSERT(walk->next <= walk->last); // The one of both ends, at least.
    const uint32_t diagonals = (uint32_t)(walk->last - walk->next);
    return bk_diff_steps_take(steps, (uint64_t)(diagonals / 2U) + 2U);
}

// One diagonal, one change farther. BK_DIFF_FOUND if it gets to the end of both sides.
static bk_diff_answer walk_diagonal(
    bk_diff_walk *walk, const bk_diff_side *sides, bk_diff_steps *steps, uint32_t *work) {
    const int32_t diagonal = walk->next;
    BK_ASSERT(diagonal >= walk->low);
    BK_ASSERT(diagonal <= walk->high);
    int64_t above = -1;
    int64_t left = -1;
    bool is_known = true;
    if (diagonal != walk->high) is_known = walk_reach(walk, diagonal + 1, &above);
    if (diagonal != walk->low) {
        is_known = walk_reach(walk, diagonal - 1, &left) && is_known;
        left += 1;
    }
    const int64_t farthest = above > left ? above : left;
    const uint32_t first = farthest < sides[0].count ? (uint32_t)farthest : sides[0].count;
    if (!is_known) {
        walk_set(walk, diagonal, 0, walk_path(walk, diagonal - 1));
        return BK_DIFF_MORE;
    }
    const int64_t second = (int64_t)first - diagonal;
    if (second > sides[1].count) return BK_DIFF_MORE; // It gives nothing, and stays as it was.
    const uint32_t count = walk_slide(sides, first, second, steps, work);
    uint32_t path = walk_path(walk, first == above ? diagonal + 1 : diagonal - 1);
    if (count > 0) {
        const bk_diff_snake snake = {
            .of = {first, (uint32_t)second}, .count = count, .before = path};
        path = snake_take(walk, &snake);
        if (path == 0) return BK_DIFF_FULL;
    }
    walk_set(walk, diagonal, first + count, path);
    const bool is_end = first + count == sides[0].count;
    const bool is_other_end = second + count == sides[1].count;
    if (is_end && is_other_end) return BK_DIFF_FOUND;
    // They come from the lowest one to the highest one.
    if (is_other_end) walk->ended[0] = diagonal;
    if (is_end && diagonal < walk->ended[1]) walk->ended[1] = diagonal;
    return BK_DIFF_MORE;
}

typedef struct walk_gap {
    bk_diff_pair pair;
    uint32_t path; // The snake before it.
    bool is_first; // There is none.
} walk_gap;

// What is between two snakes, from the start of the one after it. It may be empty.
static walk_gap walk_gap_before(const bk_diff_walk *walk, uint32_t path, const uint32_t *end) {
    walk_gap gap = {.path = path, .is_first = path == 0};
    BK_ASSERT(path <= walk->snakes_used);
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const bk_diff_snake *snake = path != 0 ? &walk->snakes[path - 1U] : NULL;
        const uint32_t start = snake != NULL ? snake->of[side] + snake->count : 0;
        BK_ASSERT(start <= end[side]);
        gap.pair.of[side] = (bk_diff_range){
            .start = walk->origin[side] + start, .end = walk->origin[side] + end[side]};
    }
    return gap;
}

// Goes over the changes of a way up to `end`, from the last one to the first one, and says how many
// there are. Writes the ones that fit after the ones of the list, in their order, if it is known
// that there are `count`.
static uint32_t walk_gaps(const bk_diff_walk *walk, uint32_t last, const uint32_t *end,
    uint32_t count, const bk_diff_list *found) {
    uint32_t gaps = 0;
    uint32_t path = last;
    uint32_t next[BK_DIFF_SIDES] = {end[0], end[1]};
    bool is_first = false;
    for (uint32_t step = 0; step <= walk->snakes_max && !is_first; step += 1) {
        const walk_gap gap = walk_gap_before(walk, path, next);
        is_first = gap.is_first;
        if (!bk_diff_range_is_empty(gap.pair.of[0]) || !bk_diff_range_is_empty(gap.pair.of[1])) {
            gaps += 1;
            const uint32_t place = found->count + count - gaps;
            if (count > 0 && place < found->max) found->items[place] = gap.pair;
        }
        if (is_first) break;
        const bk_diff_snake *snake = &walk->snakes[path - 1U];
        next[0] = snake->of[0];
        next[1] = snake->of[1];
        path = snake->before;
    }
    BK_ASSERT(is_first);
    BK_ASSERT(count == 0 || gaps == count);
    return gaps;
}

// Adds the changes of a way up to `end`. If they do not fit, the last one that does goes up to the
// end of both sides, and it is false.
static bool walk_collect(const bk_diff_walk *walk, const bk_diff_side *sides, uint32_t last,
    const uint32_t *end, bk_diff_list *found) {
    const uint32_t count = walk_gaps(walk, last, end, 0, found);
    const uint32_t room = found->max - found->count;
    BK_ASSERT(found->count <= found->max);
    BK_ASSERT(found->max > 0);
    if (count == 0) return true;
    (void)walk_gaps(walk, last, end, count, found);
    found->count += count < room ? count : room;
    if (count <= room) return true;
    found->items[found->count - 1U].of[0].end = sides[0].count;
    found->items[found->count - 1U].of[1].end = sides[1].count;
    return false;
}

// The last snake of the way that got farthest, counting both sides. Zero if no way has one.
static uint32_t walk_farthest(const bk_diff_walk *walk) {
    uint32_t farthest = 0;
    uint64_t most = 0;
    BK_ASSERT(walk->low < 0);
    BK_ASSERT(walk->high > 0);
    for (int32_t diagonal = walk->low; diagonal <= walk->high; diagonal += 1) {
        const uint32_t path = walk_path(walk, diagonal);
        if (path == 0) continue;
        const bk_diff_snake *snake = &walk->snakes[path - 1U];
        const uint64_t reached = (uint64_t)snake->of[0] + snake->of[1] + (2ULL * snake->count);
        if (reached <= most) continue;
        most = reached;
        farthest = path;
    }
    return farthest;
}

static void walk_rest(const bk_diff_walk *walk, const bk_diff_side *sides, bk_diff_side *rest) {
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const uint32_t origin = walk->origin[side];
        BK_ASSERT(origin <= sides[side].count);
        rest[side] = sides[side];
        rest[side].count -= origin;
        if (rest[side].lines != NULL) rest[side].lines += origin;
        if (rest[side].letters != NULL) rest[side].letters += origin;
    }
    BK_ASSERT((rest[0].lines == NULL) == (rest[1].lines == NULL));
}

// There is no room for more snakes: adds the changes up to the farthest one, and starts again after
// it. False if that was the end.
static bool walk_cut_short(
    bk_diff_walk *walk, const bk_diff_side *sides, bk_diff_steps *steps, bk_diff_list *found) {
    const uint32_t farthest = walk_farthest(walk);
    BK_ASSERT(farthest != 0); // Some diagonal has each snake, and there is one at least.
    const bk_diff_snake snake = walk->snakes[farthest - 1U];
    const uint32_t end[BK_DIFF_SIDES] = {snake.of[0] + snake.count, snake.of[1] + snake.count};
    if (!walk_collect(walk, sides, farthest, end, found)) return false;
    walk->origin[0] += end[0];
    walk->origin[1] += end[1];
    bk_diff_side rest[BK_DIFF_SIDES];
    walk_rest(walk, sides, rest);
    if (rest[0].count > 0 && rest[1].count > 0) {
        walk_begin(walk, rest, steps);
        return true;
    }
    // What is left of one side has nothing to be compared with.
    const uint32_t counts[BK_DIFF_SIDES] = {rest[0].count, rest[1].count};
    (void)walk_collect(walk, sides, 0, counts, found);
    return false;
}

void bk_diff_walk_open(bk_diff_walk *walk, const bk_diff_side *sides, bk_diff_steps *steps) {
    BK_ASSERT(sides[0].count > 0);
    BK_ASSERT(sides[1].count > 0);
    walk->origin[0] = 0;
    walk->origin[1] = 0;
    walk_begin(walk, sides, steps);
}

bk_diff_answer bk_diff_walk_run(bk_diff_walk *walk, const bk_diff_side *sides, bk_diff_steps *steps,
    uint32_t *work, bk_diff_list *found) {
    bk_diff_side rest[BK_DIFF_SIDES];
    BK_ASSERT(sides[0].count <= walk->items_max);
    BK_ASSERT(sides[1].count <= walk->items_max);
    walk_rest(walk, sides, rest);
    // A cut has something of each side before it.
    if (walk->origin[0] == 0) found->count = 0;
    while (*work > 0) {
        const uint32_t counts[BK_DIFF_SIDES] = {rest[0].count, rest[1].count};
        if (walk->next > walk->last && !walk_round(walk, rest, steps)) {
            // After a cut, only what is left is one change.
            if (walk->origin[0] > 0) (void)walk_collect(walk, sides, 0, counts, found);
            return BK_DIFF_LATE;
        }
        const bk_diff_answer answer = walk_diagonal(walk, rest, steps, work);
        if (answer == BK_DIFF_FOUND) {
            const uint32_t last = walk_path(walk, walk->next);
            const bool has_all = walk_collect(walk, sides, last, counts, found);
            return has_all && walk->origin[0] == 0 ? BK_DIFF_FOUND : BK_DIFF_FULL;
        }
        (void)bk_diff_work_take(work, 1);
        if (answer == BK_DIFF_FULL) {
            if (!walk_cut_short(walk, sides, steps, found)) return BK_DIFF_FULL;
            walk_rest(walk, sides, rest);
            continue;
        }
        walk->next += 2;
    }
    return BK_DIFF_MORE;
}
