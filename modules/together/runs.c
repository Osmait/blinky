#include "together/runs.h"

#include "base/arena.h"
#include "base/assert.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// An AVL tree with 2^32 nodes has 46 levels at most.
#define DEPTH_MAX 48U

_Static_assert(sizeof(bk_run) == 64, "one line of the cache for each run");

bk_runs bk_runs_create(bk_arena *arena, uint32_t count_max, const uint64_t *numbers) {
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max < BK_RUN_NONE);
    bk_run *all = bk_arena_take(arena, sizeof(bk_run) * (uint64_t)count_max, alignof(bk_run));
    return (bk_runs){.all = all,
        .numbers = numbers,
        .count_max = count_max,
        .roots = {BK_RUN_NONE, BK_RUN_NONE}};
}

bool bk_run_is_seen(const bk_run *run) {
    BK_ASSERT(run->size > 0);
    BK_ASSERT(run->shown <= run->size);
    return run->hiders == 0 && (run->flags & BK_RUN_OFF) == 0;
}

uint32_t bk_runs_free(const bk_runs *runs) {
    BK_ASSERT(runs->all != NULL);
    BK_ASSERT(runs->count <= runs->count_max);
    return runs->count_max - runs->count;
}

// What each one knows of the ones below
// ------------------------------------------------------------

static uint32_t runs_depth(const bk_runs *runs, uint32_t tree, uint32_t run) {
    BK_ASSERT(tree <= BK_RUNS_NAMES);
    if (run == BK_RUN_NONE) return 0;
    BK_ASSERT(run < runs->count);
    return runs->all[run].depth[tree];
}

static uint32_t runs_shown_below(const bk_runs *runs, uint32_t run) {
    BK_ASSERT(runs->count <= runs->count_max);
    if (run == BK_RUN_NONE) return 0;
    BK_ASSERT(run < runs->count);
    return runs->all[run].shown_below;
}

bool bk_rank_is_less(const bk_runs *runs, bk_rank a, bk_rank b) {
    if (a.key != b.key) return a.key < b.key;
    if (a.person == b.person) return false;
    BK_ASSERT(runs->numbers != NULL);
    BK_ASSERT(runs->numbers[a.person] != runs->numbers[b.person]);
    return runs->numbers[a.person] < runs->numbers[b.person];
}

static bk_rank runs_least(const bk_run *run) {
    BK_ASSERT(run->key_least <= run->key);
    BK_ASSERT(run->person_least != BK_PERSON_NONE);
    return (bk_rank){.key = run->key_least, .person = run->person_least};
}

static bk_rank runs_rank(const bk_run *run) {
    BK_ASSERT(run->size > 0);
    BK_ASSERT(run->person != BK_PERSON_NONE);
    return (bk_rank){.key = run->key, .person = run->person};
}

// From the ones just below, which are right.
static void runs_pull(bk_runs *runs, uint32_t tree, uint32_t run) {
    BK_ASSERT(run < runs->count);
    bk_run *self = &runs->all[run];
    const uint32_t below[2] = {self->links[tree].left, self->links[tree].right};
    const uint32_t left = runs_depth(runs, tree, below[0]);
    const uint32_t right = runs_depth(runs, tree, below[1]);
    self->depth[tree] = (uint8_t)((left > right ? left : right) + 1U);
    BK_ASSERT(self->depth[tree] <= DEPTH_MAX);
    if (tree == BK_RUNS_NAMES) return;
    bk_rank least = runs_rank(self);
    self->shown_below = self->shown;
    self->flags &= (uint8_t)~BK_RUN_CHANGED_BELOW;
    for (uint32_t side = 0; side < 2U; side += 1) {
        if (below[side] == BK_RUN_NONE) continue;
        const bk_run *other = &runs->all[below[side]];
        self->shown_below += other->shown_below;
        if ((other->flags & (BK_RUN_CHANGED | BK_RUN_CHANGED_BELOW)) != 0) {
            self->flags |= BK_RUN_CHANGED_BELOW;
        }
        if (bk_rank_is_less(runs, runs_least(other), least)) least = runs_least(other);
    }
    self->key_least = least.key;
    self->person_least = least.person;
}

// What the ones above read of a run, and of all below it.
typedef struct runs_sums {
    uint32_t shown;
    uint32_t key;
    uint16_t person;
    uint8_t depth;
    bool has_changed;
} runs_sums;

static runs_sums runs_sums_of(const bk_runs *runs, uint32_t tree, uint32_t run) {
    BK_ASSERT(run < runs->count);
    const bk_run *self = &runs->all[run];
    if (tree == BK_RUNS_NAMES) return (runs_sums){.depth = self->depth[tree]};
    BK_ASSERT(self->shown_below >= self->shown);
    return (runs_sums){.shown = self->shown_below,
        .key = self->key_least,
        .person = self->person_least,
        .depth = self->depth[tree],
        .has_changed = (self->flags & (BK_RUN_CHANGED | BK_RUN_CHANGED_BELOW)) != 0};
}

static bool runs_sums_are_equal(runs_sums a, runs_sums b) {
    BK_ASSERT(a.depth > 0);
    BK_ASSERT(b.depth > 0);
    return a.shown == b.shown && a.key == b.key && a.person == b.person && a.depth == b.depth &&
           a.has_changed == b.has_changed;
}

// Balance
// ------------------------------------------------------------------------------------------

// `next` takes the place of `old` below another one, or as the root.
static void runs_replace(
    bk_runs *runs, uint32_t tree, uint32_t above, uint32_t old, uint32_t next) {
    BK_ASSERT(next < runs->count);
    BK_ASSERT(tree <= BK_RUNS_NAMES);
    runs->all[next].links[tree].above = above;
    if (above == BK_RUN_NONE) {
        runs->roots[tree] = next;
        return;
    }
    bk_run_links *links = &runs->all[above].links[tree];
    const bool is_left = links->left == old;
    BK_ASSERT(is_left || links->right == old);
    if (is_left) links->left = next;
    if (!is_left) links->right = next;
}

// The one below at the left goes up, or the one at the right.
static uint32_t runs_turn(bk_runs *runs, uint32_t tree, uint32_t run, bool is_left_up) {
    bk_run_links *self = &runs->all[run].links[tree];
    const uint32_t up = is_left_up ? self->left : self->right;
    BK_ASSERT(up < runs->count);
    bk_run_links *other = &runs->all[up].links[tree];
    const uint32_t middle = is_left_up ? other->right : other->left;
    runs_replace(runs, tree, self->above, run, up);
    if (is_left_up) {
        self->left = middle;
        other->right = run;
    } else {
        self->right = middle;
        other->left = run;
    }
    if (middle != BK_RUN_NONE) runs->all[middle].links[tree].above = run;
    self->above = up;
    runs_pull(runs, tree, run);
    runs_pull(runs, tree, up);
    BK_ASSERT(runs->all[up].links[tree].above != up);
    return up;
}

// Answers who is in its place now.
static uint32_t runs_balance(bk_runs *runs, uint32_t tree, uint32_t run) {
    const bk_run_links *links = &runs->all[run].links[tree];
    const uint32_t left = runs_depth(runs, tree, links->left);
    const uint32_t right = runs_depth(runs, tree, links->right);
    BK_ASSERT(left <= right + 2U);
    BK_ASSERT(right <= left + 2U);
    if (left <= right + 1U && right <= left + 1U) {
        runs_pull(runs, tree, run);
        return run;
    }
    const bool is_left = left > right;
    const uint32_t deep = is_left ? links->left : links->right;
    const bk_run_links *inner = &runs->all[deep].links[tree];
    const uint32_t outside = runs_depth(runs, tree, is_left ? inner->left : inner->right);
    const uint32_t inside = runs_depth(runs, tree, is_left ? inner->right : inner->left);
    if (inside > outside) (void)runs_turn(runs, tree, deep, !is_left);
    return runs_turn(runs, tree, run, is_left);
}

// A new leaf, and the ones above it, up to where nothing changes for the ones that are left.
static void runs_pull_up(bk_runs *runs, uint32_t tree, uint32_t leaf) {
    runs_pull(runs, tree, leaf);
    uint32_t run = runs->all[leaf].links[tree].above;
    uint32_t level = 0;
    for (; run != BK_RUN_NONE && level < DEPTH_MAX; level += 1) {
        const runs_sums before = runs_sums_of(runs, tree, run);
        run = runs_balance(runs, tree, run);
        if (runs_sums_are_equal(before, runs_sums_of(runs, tree, run))) return;
        run = runs->all[run].links[tree].above;
    }
    BK_ASSERT(run == BK_RUN_NONE);
}

void bk_runs_refresh(bk_runs *runs, uint32_t run) {
    BK_ASSERT(run < runs->count);
    BK_ASSERT(runs->all[run].shown <= runs->all[run].size);
    // Nobody knows how this one was before, so the one above is always looked at.
    runs_pull(runs, BK_RUNS_TEXT, run);
    run = runs->all[run].links[BK_RUNS_TEXT].above;
    uint32_t level = 0;
    for (; run != BK_RUN_NONE && level < DEPTH_MAX; level += 1) {
        const runs_sums before = runs_sums_of(runs, BK_RUNS_TEXT, run);
        runs_pull(runs, BK_RUNS_TEXT, run);
        if (runs_sums_are_equal(before, runs_sums_of(runs, BK_RUNS_TEXT, run))) return;
        run = runs->all[run].links[BK_RUNS_TEXT].above;
    }
    BK_ASSERT(run == BK_RUN_NONE);
}

// Walks ------------------------------------------------------------------------------------------

// As far as it goes to one side.
static uint32_t runs_end(const bk_runs *runs, uint32_t tree, uint32_t run, bool is_left) {
    BK_ASSERT(run < runs->count);
    for (uint32_t level = 0; level < DEPTH_MAX; level += 1) {
        const bk_run_links *links = &runs->all[run].links[tree];
        const uint32_t below = is_left ? links->left : links->right;
        if (below == BK_RUN_NONE) return run;
        run = below;
    }
    BK_ASSERT(false);
    return BK_RUN_NONE;
}

// The next one to a side, or BK_RUN_NONE.
static uint32_t runs_beside(const bk_runs *runs, uint32_t tree, uint32_t run, bool is_after) {
    BK_ASSERT(tree <= BK_RUNS_NAMES);
    if (run == BK_RUN_NONE) {
        const uint32_t root = runs->roots[tree];
        return root == BK_RUN_NONE ? BK_RUN_NONE : runs_end(runs, tree, root, is_after);
    }
    BK_ASSERT(run < runs->count);
    const bk_run_links *links = &runs->all[run].links[tree];
    const uint32_t below = is_after ? links->right : links->left;
    if (below != BK_RUN_NONE) return runs_end(runs, tree, below, is_after);
    for (uint32_t level = 0; level < DEPTH_MAX; level += 1) {
        const uint32_t above = runs->all[run].links[tree].above;
        if (above == BK_RUN_NONE) return BK_RUN_NONE;
        const bk_run_links *up = &runs->all[above].links[tree];
        if ((is_after ? up->left : up->right) == run) return above;
        run = above;
    }
    BK_ASSERT(false);
    return BK_RUN_NONE;
}

uint32_t bk_runs_next(const bk_runs *runs, uint32_t tree, uint32_t run) {
    BK_ASSERT(run == BK_RUN_NONE || run < runs->count);
    BK_ASSERT(runs->all != NULL);
    return runs_beside(runs, tree, run, true);
}

uint32_t bk_runs_before(const bk_runs *runs, uint32_t tree, uint32_t run) {
    BK_ASSERT(run == BK_RUN_NONE || run < runs->count);
    BK_ASSERT(runs->all != NULL);
    return runs_beside(runs, tree, run, false);
}

// Whether what a walk looks for is in a run, or in one below. `rank` NULL looks for changes.
static bool runs_is_it(const bk_runs *runs, uint32_t run, const bk_rank *rank, bool is_below) {
    BK_ASSERT(run == BK_RUN_NONE || run < runs->count);
    BK_ASSERT(runs->all != NULL);
    if (run == BK_RUN_NONE) return false;
    const bk_run *self = &runs->all[run];
    if (rank == NULL) {
        const uint32_t flags = BK_RUN_CHANGED | (is_below ? BK_RUN_CHANGED_BELOW : 0U);
        return (self->flags & flags) != 0;
    }
    return !bk_rank_is_less(runs, *rank, is_below ? runs_least(self) : runs_rank(self));
}

// The first one below that is what it looks for. There is one.
static uint32_t runs_search_down(const bk_runs *runs, uint32_t run, const bk_rank *rank) {
    BK_ASSERT(runs_is_it(runs, run, rank, true));
    for (uint32_t level = 0; level < DEPTH_MAX; level += 1) {
        const bk_run_links *links = &runs->all[run].links[BK_RUNS_TEXT];
        if (runs_is_it(runs, links->left, rank, true)) {
            run = links->left;
        } else if (runs_is_it(runs, run, rank, false)) {
            return run;
        } else {
            run = links->right;
            BK_ASSERT(runs_is_it(runs, run, rank, true));
        }
    }
    BK_ASSERT(false);
    return BK_RUN_NONE;
}

// The first one after a run that is what it looks for, going up and then down once.
static uint32_t runs_search(const bk_runs *runs, uint32_t run, const bk_rank *rank) {
    BK_ASSERT(run == BK_RUN_NONE || run < runs->count);
    const uint32_t root = runs->roots[BK_RUNS_TEXT];
    if (run == BK_RUN_NONE) {
        return runs_is_it(runs, root, rank, true) ? runs_search_down(runs, root, rank)
                                                  : BK_RUN_NONE;
    }
    const uint32_t right = runs->all[run].links[BK_RUNS_TEXT].right;
    if (runs_is_it(runs, right, rank, true)) return runs_search_down(runs, right, rank);
    for (uint32_t level = 0; level < DEPTH_MAX; level += 1) {
        const uint32_t above = runs->all[run].links[BK_RUNS_TEXT].above;
        if (above == BK_RUN_NONE) return BK_RUN_NONE;
        const bk_run_links *links = &runs->all[above].links[BK_RUNS_TEXT];
        if (links->left == run) {
            if (runs_is_it(runs, above, rank, false)) return above;
            if (runs_is_it(runs, links->right, rank, true)) {
                return runs_search_down(runs, links->right, rank);
            }
        }
        run = above;
    }
    BK_ASSERT(false);
    return BK_RUN_NONE;
}

uint32_t bk_runs_changed_next(const bk_runs *runs, uint32_t run) {
    const uint32_t found = runs_search(runs, run, NULL);
    BK_ASSERT(found == BK_RUN_NONE || found != run);
    BK_ASSERT(found == BK_RUN_NONE || (runs->all[found].flags & BK_RUN_CHANGED) != 0);
    return found;
}

uint32_t bk_runs_not_before(const bk_runs *runs, uint32_t run, bk_rank rank) {
    BK_ASSERT(rank.person != BK_PERSON_NONE);
    BK_ASSERT(rank.key > 0);
    return runs_search(runs, run, &rank);
}

// Finding ----------------------------------------------------------------------------------------

// The last one of a name that is not after another name, or BK_RUN_NONE.
static uint32_t runs_named(const bk_runs *runs, uint16_t person, uint32_t count) {
    BK_ASSERT(person != BK_PERSON_NONE);
    uint32_t run = runs->roots[BK_RUNS_NAMES];
    uint32_t found = BK_RUN_NONE;
    for (uint32_t level = 0; run != BK_RUN_NONE; level += 1) {
        BK_ASSERT(level < DEPTH_MAX);
        const bk_run *self = &runs->all[run];
        const bool is_after = self->person > person ||
                              (self->person == person && self->count > count);
        if (!is_after) found = run;
        run = is_after ? self->links[BK_RUNS_NAMES].left : self->links[BK_RUNS_NAMES].right;
    }
    return found;
}

uint32_t bk_runs_find(const bk_runs *runs, uint16_t person, uint32_t count) {
    const uint32_t found = runs_named(runs, person, count);
    if (found == BK_RUN_NONE) return BK_RUN_NONE;
    const bk_run *run = &runs->all[found];
    BK_ASSERT(run->person < person || run->count <= count);
    BK_ASSERT(run->person <= person);
    return run->person == person && count - run->count < run->size ? found : BK_RUN_NONE;
}

uint32_t bk_runs_shown(const bk_runs *runs) {
    BK_ASSERT(runs->count <= runs->count_max);
    const uint32_t root = runs->roots[BK_RUNS_TEXT];
    BK_ASSERT((root == BK_RUN_NONE) == (runs->count == 0));
    return runs_shown_below(runs, root);
}

uint32_t bk_runs_holding(const bk_runs *runs, uint32_t byte, uint32_t *inside) {
    BK_ASSERT(byte < bk_runs_shown(runs));
    BK_ASSERT(inside != NULL);
    uint32_t run = runs->roots[BK_RUNS_TEXT];
    for (uint32_t level = 0; level < DEPTH_MAX; level += 1) {
        const bk_run *self = &runs->all[run];
        const uint32_t left = runs_shown_below(runs, self->links[BK_RUNS_TEXT].left);
        if (byte < left) {
            run = self->links[BK_RUNS_TEXT].left;
        } else if (byte - left < self->shown) {
            *inside = byte - left;
            return run;
        } else {
            byte -= left + self->shown;
            run = self->links[BK_RUNS_TEXT].right;
        }
    }
    BK_ASSERT(false);
    return BK_RUN_NONE;
}

uint32_t bk_runs_place(const bk_runs *runs, uint32_t run) {
    BK_ASSERT(run < runs->count);
    uint32_t place = runs_shown_below(runs, runs->all[run].links[BK_RUNS_TEXT].left);
    for (uint32_t level = 0; level < DEPTH_MAX; level += 1) {
        const uint32_t above = runs->all[run].links[BK_RUNS_TEXT].above;
        if (above == BK_RUN_NONE) return place;
        const bk_run *up = &runs->all[above];
        if (up->links[BK_RUNS_TEXT].right == run) {
            place += up->shown + runs_shown_below(runs, up->links[BK_RUNS_TEXT].left);
        }
        run = above;
    }
    BK_ASSERT(false);
    return 0;
}

// Changing ---------------------------------------------------------------------------------------

// A leaf just after another one, or the first of all.
static void runs_hang(bk_runs *runs, uint32_t tree, uint32_t before, uint32_t run) {
    BK_ASSERT(run < runs->count);
    BK_ASSERT(before != run);
    runs->all[run].links[tree] = (bk_run_links){
        .left = BK_RUN_NONE, .right = BK_RUN_NONE, .above = BK_RUN_NONE};
    const uint32_t root = runs->roots[tree];
    if (root == BK_RUN_NONE) {
        runs->roots[tree] = run;
        runs_pull(runs, tree, run);
        return;
    }
    uint32_t above = before;
    bool is_left = false;
    if (before == BK_RUN_NONE || runs->all[before].links[tree].right != BK_RUN_NONE) {
        const uint32_t top = before == BK_RUN_NONE ? root : runs->all[before].links[tree].right;
        above = runs_end(runs, tree, top, true);
        is_left = true;
    }
    bk_run_links *links = &runs->all[above].links[tree];
    BK_ASSERT((is_left ? links->left : links->right) == BK_RUN_NONE);
    if (is_left) links->left = run;
    if (!is_left) links->right = run;
    runs->all[run].links[tree].above = above;
    runs_pull_up(runs, tree, run);
}

uint32_t bk_runs_add(bk_runs *runs, uint32_t before, const bk_run *added) {
    BK_ASSERT(runs->count < runs->count_max);
    BK_ASSERT(added->size > 0);
    BK_ASSERT(added->shown <= added->size);
    BK_ASSERT(bk_runs_find(runs, added->person, added->count) == BK_RUN_NONE);
    const uint32_t named = runs_named(runs, added->person, added->count);
    const uint32_t run = runs->count;
    runs->count += 1;
    runs->all[run] = *added;
    runs_hang(runs, BK_RUNS_TEXT, before, run);
    runs_hang(runs, BK_RUNS_NAMES, named, run);
    return run;
}

uint32_t bk_runs_split(bk_runs *runs, uint32_t run, uint32_t at) {
    BK_ASSERT(run < runs->count);
    BK_ASSERT(at > 0);
    BK_ASSERT(at < runs->all[run].size);
    BK_ASSERT(runs->count < runs->count_max);
    bk_run *first = &runs->all[run];
    bk_run second = *first;
    second.key += at;
    second.count += at;
    second.size -= at;
    second.text += at; // Without letters of its own, nobody reads it.
    second.shown = first->shown > at ? first->shown - at : 0U;
    first->size = at;
    if (first->shown > at) first->shown = at;
    const uint32_t added = runs->count;
    runs->count += 1;
    runs->all[added] = second;
    // The second one hangs below the first one, so the way up from it goes by there. If it shows
    // something, all of them change up to the first one, and if not, the first one did not change.
    runs_hang(runs, BK_RUNS_TEXT, run, added);
    runs_hang(runs, BK_RUNS_NAMES, run, added);
    return added;
}
