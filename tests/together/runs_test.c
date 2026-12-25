// The runs against an array with one letter in each place, which is searched from its start.
#include "together/runs.h"

#include "base/arena.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LETTERS_MAX 4000U
#define RUNS_MAX 4000U
#define PEOPLE 4U
#define ROUNDS 60U
#define STEPS 150U

typedef struct letter {
    uint32_t key;
    uint32_t count;
    uint16_t person;
    bool is_shown;
    bool is_changed;
} letter;

typedef struct world {
    bk_runs runs;
    void *memory;
    letter letters[LETTERS_MAX];
    uint32_t count;
    uint32_t next[PEOPLE]; // How much each one did.
    test_random random;
} world;

static const uint64_t numbers[PEOPLE] = {70, 5, UINT64_MAX, 9};

static uint32_t world_random(world *self, uint32_t end) {
    TEST_CHECK(end > 0);
    return test_random_next(&self->random) % end;
}

static void world_open(world *self, uint64_t seed) {
    memset(self, 0, sizeof(*self));
    self->random.state = seed;
    bk_arena arena = bk_arena_measure();
    (void)bk_runs_create(&arena, RUNS_MAX, numbers);
    const uint64_t bytes = (arena.used_bytes + 63U) / 64U * 64U;
    self->memory = aligned_alloc(64, bytes);
    TEST_CHECK(self->memory != NULL);
    arena = bk_arena_open(self->memory, bytes);
    self->runs = bk_runs_create(&arena, RUNS_MAX, numbers);
}

static void world_close(world *self) {
    // The arena forbade it.
    bk_arena arena = bk_arena_open(self->memory, 64);
    (void)bk_arena_take(&arena, 1, 1);
    free(self->memory);
}

static bool letter_is_less(const letter *a, uint32_t key, uint16_t person) {
    if (a->key != key) return a->key < key;
    return numbers[a->person] < numbers[person];
}

// Some letters after the one at `after`, or first of all with UINT32_MAX, by the rule and one by
// one.
static uint32_t model_write(world *self, uint32_t after, const letter *first, uint32_t size) {
    uint32_t at = after == UINT32_MAX ? 0 : after + 1U;
    while (at < self->count && !letter_is_less(&self->letters[at], first->key, first->person)) {
        at += 1;
    }
    memmove(&self->letters[at + size], &self->letters[at],
        (self->count - at) * sizeof(self->letters[0]));
    for (uint32_t index = 0; index < size; index += 1) {
        self->letters[at + index] = *first;
        self->letters[at + index].key += index;
        self->letters[at + index].count += index;
    }
    self->count += size;
    return at;
}

static void world_write(world *self) {
    const uint32_t size = 1U + world_random(self, 6);
    if (self->count + size > LETTERS_MAX || bk_runs_free(&self->runs) < 2) return;
    const uint32_t after = world_random(self, 5) == 0 || self->count == 0
                               ? UINT32_MAX
                               : world_random(self, self->count);
    const uint16_t person = (uint16_t)world_random(self, PEOPLE);
    letter first = {.key = 1U + world_random(self, 3),
        .count = self->next[person],
        .person = person,
        .is_shown = world_random(self, 2) == 0};
    first.is_changed = !first.is_shown;
    uint32_t before = BK_RUN_NONE;
    if (after != UINT32_MAX) {
        const letter *written = &self->letters[after];
        first.key += written->key;
        before = bk_runs_find(&self->runs, written->person, written->count);
        const uint32_t at = written->count - self->runs.all[before].count + 1U;
        if (at < self->runs.all[before].size) (void)bk_runs_split(&self->runs, before, at);
    }
    const bk_rank rank = {.key = first.key, .person = person};
    const uint32_t next = bk_runs_not_before(&self->runs, before, rank);
    if (next != BK_RUN_NONE && self->runs.all[next].key == rank.key &&
        self->runs.all[next].person == person) {
        return; // Two letters of one person with the same key: nobody writes them.
    }
    (void)bk_runs_add(&self->runs, bk_runs_before(&self->runs, BK_RUNS_TEXT, next),
        &(bk_run){.key = first.key,
            .count = first.count,
            .size = size,
            .shown = first.is_shown ? size : 0U,
            .person = person,
            .flags = first.is_changed ? BK_RUN_CHANGED : 0U});
    (void)model_write(self, after, &first, size);
    self->next[person] += size + world_random(self, 3);
}

// Shows or hides the end of a run, after cutting it.
static void world_show(world *self) {
    if (self->count == 0 || bk_runs_free(&self->runs) == 0) return;
    const uint32_t from = world_random(self, self->count);
    uint32_t run = bk_runs_find(&self->runs, self->letters[from].person, self->letters[from].count);
    TEST_CHECK(run != BK_RUN_NONE);
    const uint32_t at = self->letters[from].count - self->runs.all[run].count;
    if (at > 0) run = bk_runs_split(&self->runs, run, at);
    bk_run *cut = &self->runs.all[run];
    const bool is_shown = world_random(self, 2) == 0;
    const bool is_changed = world_random(self, 4) == 0;
    cut->shown = is_shown ? cut->size : 0U;
    cut->flags = is_changed ? BK_RUN_CHANGED : 0U;
    bk_runs_refresh(&self->runs, run);
    for (uint32_t index = 0; index < cut->size; index += 1) {
        self->letters[from + index].is_shown = is_shown;
        self->letters[from + index].is_changed = is_changed;
    }
}

static uint32_t check_depth(const bk_runs *runs, uint32_t tree, uint32_t run) {
    return run == BK_RUN_NONE ? 0 : runs->all[run].depth[tree];
}

static void check_balance(const bk_runs *runs) {
    for (uint32_t run = 0; run < runs->count; run += 1) {
        for (uint32_t tree = 0; tree < 2; tree += 1) {
            const uint32_t left = check_depth(runs, tree, runs->all[run].links[tree].left);
            const uint32_t right = check_depth(runs, tree, runs->all[run].links[tree].right);
            TEST_CHECK(left <= right + 1U);
            TEST_CHECK(right <= left + 1U);
            TEST_CHECK(runs->all[run].depth[tree] == (left > right ? left : right) + 1U);
        }
    }
}

static void check_letters(const world *self) {
    const bk_runs *runs = &self->runs;
    uint32_t at = 0;
    uint32_t place = 0;
    uint32_t changed = BK_RUN_NONE;
    uint32_t last = BK_RUN_NONE;
    for (uint32_t run = bk_runs_next(runs, BK_RUNS_TEXT, BK_RUN_NONE); run != BK_RUN_NONE;
        run = bk_runs_next(runs, BK_RUNS_TEXT, run)) {
        const bk_run *one = &runs->all[run];
        TEST_CHECK(bk_runs_place(runs, run) == place);
        TEST_CHECK(bk_runs_before(runs, BK_RUNS_TEXT, run) == last);
        if ((one->flags & BK_RUN_CHANGED) != 0) {
            changed = bk_runs_changed_next(runs, changed);
            TEST_CHECK(changed == run);
        }
        for (uint32_t index = 0; index < one->size; index += 1, at += 1) {
            TEST_CHECK(at < self->count);
            const letter *same = &self->letters[at];
            TEST_CHECK(same->key == one->key + index);
            TEST_CHECK(same->count == one->count + index);
            TEST_CHECK(same->person == one->person);
            TEST_CHECK(same->is_shown == (index < one->shown));
            TEST_CHECK(same->is_changed == ((one->flags & BK_RUN_CHANGED) != 0));
            if (!same->is_shown) continue;
            uint32_t inside = 0;
            TEST_CHECK(bk_runs_holding(runs, place, &inside) == run);
            TEST_CHECK(inside == index);
            place += 1;
        }
        last = run;
    }
    TEST_CHECK(at == self->count);
    TEST_CHECK(place == bk_runs_shown(runs));
    TEST_CHECK(bk_runs_changed_next(runs, changed) == BK_RUN_NONE);
    TEST_CHECK(bk_runs_before(runs, BK_RUNS_TEXT, BK_RUN_NONE) == last);
}

static void check_names(world *self) {
    const uint16_t person = (uint16_t)world_random(self, PEOPLE);
    const uint32_t count = world_random(self, self->next[person] + 3U);
    const letter *found = NULL;
    const letter *from = NULL;
    for (uint32_t index = 0; index < self->count; index += 1) {
        const letter *one = &self->letters[index];
        if (one->person != person || one->count < count) continue;
        if (one->count == count) found = one;
        if (from == NULL || one->count < from->count) from = one;
    }
    const uint32_t run = bk_runs_find(&self->runs, person, count);
    TEST_CHECK((run != BK_RUN_NONE) == (found != NULL));
    const uint32_t after = bk_runs_find_from(&self->runs, person, count);
    TEST_CHECK((after != BK_RUN_NONE) == (from != NULL));
    if (run != BK_RUN_NONE) TEST_CHECK(after == run);
    if (after == BK_RUN_NONE) return;
    const bk_run *one = &self->runs.all[after];
    TEST_CHECK(one->person == person);
    TEST_CHECK(from->count >= one->count);
    TEST_CHECK(from->count - one->count < one->size);
}

static void test_runs_are_the_letters(void) {
    static world self;
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        world_open(&self, 1000U + round);
        for (uint32_t step = 0; step < STEPS; step += 1) {
            if (world_random(&self, 3) > 0) {
                world_write(&self);
            } else {
                world_show(&self);
            }
            check_letters(&self);
            check_names(&self);
        }
        check_balance(&self.runs);
        world_close(&self);
    }
}

// In order, which is the worst for a tree that nobody balances.
static void test_long_rows_stay_balanced(void) {
    static world self;
    world_open(&self, 1);
    uint32_t last = BK_RUN_NONE;
    for (uint32_t index = 0; index < RUNS_MAX; index += 1) {
        const bool is_back = index % 2U == 1U && index > RUNS_MAX / 2U;
        last = bk_runs_add(&self.runs, is_back ? BK_RUN_NONE : last,
            &(bk_run){.key = index + 1U, .count = 2U * index, .size = 1, .shown = 1});
    }
    check_balance(&self.runs);
    TEST_CHECK(self.runs.all[self.runs.roots[BK_RUNS_TEXT]].depth[BK_RUNS_TEXT] <= 17);
    TEST_CHECK(bk_runs_free(&self.runs) == 0);
    TEST_CHECK(bk_runs_shown(&self.runs) == RUNS_MAX);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_runs_are_the_letters),
        TEST_CASE(test_long_rows_stay_balanced),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
