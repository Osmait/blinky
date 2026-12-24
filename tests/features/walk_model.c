#include "features/walk_model.h"

#include "base/arena.h"
#include "base/memory.h"
#include "features/diff_side.h"
#include "features/diff_table.h"
#include "features/diff_walk.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MODEL_LETTERS_MAX 256U
#define MODEL_KNOWN_FIRST 10U

// The model --------------------------------------------------------------------------------------

typedef struct model_snake {
    uint32_t of[BK_DIFF_SIDES];
    uint32_t count;
    uint32_t before; // Zero if none, and one more than its place if not.
} model_snake;

// A list with places from zero up and from -1 down, that doubles when it is written outside.
typedef struct model_list {
    uint32_t *items[2];
    uint32_t known[2];
} model_list;

typedef struct walk_model {
    const bk_diff_side *sides;
    model_list reach;
    model_list paths;
    model_snake *snakes;
    uint32_t snakes_count;
    uint32_t snakes_room;
    uint64_t steps;
} walk_model;

static model_list model_list_open(void) {
    model_list list = {.known = {0, 0}};
    for (uint32_t sign = 0; sign < 2U; sign += 1) {
        list.known[sign] = MODEL_KNOWN_FIRST;
        list.items[sign] = calloc(MODEL_KNOWN_FIRST, sizeof(uint32_t));
        TEST_CHECK(list.items[sign] != NULL);
    }
    return list;
}

static void model_list_close(const model_list *list) {
    free(list->items[0]);
    free(list->items[1]);
}

// False if it is outside.
static bool model_get(const model_list *list, int64_t place, uint32_t *item) {
    const uint32_t sign = place < 0 ? 1U : 0U;
    const uint32_t at = (uint32_t)(place < 0 ? -place - 1 : place);
    *item = 0;
    if (at >= list->known[sign]) return false;
    *item = list->items[sign][at];
    return true;
}

static void model_set(model_list *list, int64_t place, uint32_t item) {
    const uint32_t sign = place < 0 ? 1U : 0U;
    const uint32_t at = (uint32_t)(place < 0 ? -place - 1 : place);
    const uint32_t known = list->known[sign];
    if (at >= known) {
        uint32_t *grown = realloc(list->items[sign], 2U * sizeof(uint32_t) * known);
        TEST_CHECK(grown != NULL);
        memset(&grown[known], 0, sizeof(uint32_t) * known);
        list->items[sign] = grown;
        list->known[sign] = 2U * known;
    }
    list->items[sign][at] = item;
}

static uint32_t model_slide(walk_model *model, uint32_t first, int64_t second) {
    const bk_diff_side *sides = model->sides;
    uint32_t count = 0;
    if (second < 0) {
        model->steps += first < sides[0].count ? 1U : 0U;
        return 0;
    }
    while (first + count < sides[0].count && second + count < sides[1].count) {
        model->steps += 1;
        if (sides[0].letters[first + count] != sides[1].letters[second + count]) break;
        count += 1;
    }
    return count;
}

static uint32_t model_snake_add(walk_model *model, const model_snake *snake) {
    if (model->snakes_count == model->snakes_room) {
        model->snakes_room = (2U * model->snakes_room) + 64U;
        model_snake *grown = realloc(model->snakes, model->snakes_room * sizeof(model_snake));
        TEST_CHECK(grown != NULL);
        model->snakes = grown;
    }
    model->snakes[model->snakes_count] = *snake;
    model->snakes_count += 1;
    return model->snakes_count;
}

// One diagonal of a round. True at the end of both sides.
static bool model_diagonal(walk_model *model, int64_t diagonal, int64_t low, int64_t high) {
    const uint32_t count = model->sides[0].count;
    uint32_t item = 0;
    uint32_t path = 0;
    bool is_known = true;
    int64_t above = -1;
    int64_t left = -1;
    if (diagonal != high) {
        is_known = model_get(&model->reach, diagonal + 1, &item);
        above = item;
    }
    if (diagonal != low) {
        is_known = model_get(&model->reach, diagonal - 1, &item) && is_known;
        left = (int64_t)item + 1;
    }
    int64_t first = above > left ? above : left;
    if (first > count) first = count;
    (void)model_get(&model->paths, is_known && first == above ? diagonal + 1 : diagonal - 1, &path);
    if (!is_known) {
        // What is not a number is written as zero.
        model_set(&model->reach, diagonal, 0);
        model_set(&model->paths, diagonal, path);
        return false;
    }
    const int64_t second = first - diagonal;
    if (second > model->sides[1].count) return false;
    const uint32_t same = model_slide(model, (uint32_t)first, second);
    if (same > 0) {
        const model_snake snake = {
            .of = {(uint32_t)first, (uint32_t)second}, .count = same, .before = path};
        path = model_snake_add(model, &snake);
    }
    model_set(&model->reach, diagonal, (uint32_t)first + same);
    model_set(&model->paths, diagonal, path);
    return first + same == count && second + same == model->sides[1].count;
}

// The last snake of the answer.
static uint32_t model_walk(walk_model *model) {
    uint32_t path = 0;
    const uint32_t same = model_slide(model, 0, 0);
    if (same > 0) path = model_snake_add(model, &(model_snake){.count = same});
    model_set(&model->reach, 0, same);
    model_set(&model->paths, 0, path);
    // There is always another round: both sides are not the same.
    for (uint32_t round = 1;; round += 1) {
        const uint32_t down = model->sides[1].count + (round % 2U);
        const uint32_t up = model->sides[0].count + (round % 2U);
        const int64_t low = -(int64_t)(round < down ? round : down);
        const int64_t high = round < up ? round : up;
        model->steps += ((uint64_t)(high - low) / 2U) + 2U;
        TEST_CHECK(round <= model->sides[0].count + model->sides[1].count + 2U);
        for (int64_t diagonal = low; diagonal <= high; diagonal += 2) {
            if (!model_diagonal(model, diagonal, low, high)) continue;
            (void)model_get(&model->paths, diagonal, &path);
            return path;
        }
    }
}

// Against the core -------------------------------------------------------------------------------

typedef struct walk_room {
    void *memory;
    uint64_t size_bytes;
    uint32_t items_max;
    uint32_t snakes_max;
} walk_room;

// The changes are what is between the snakes.
static void answer_check(const walk_model *model, uint32_t last, const bk_diff_list *found) {
    bk_diff_range end = {model->sides[0].count, model->sides[1].count};
    uint32_t left = found->count;
    uint32_t path = last;
    while (true) {
        const model_snake *snake = path != 0 ? &model->snakes[path - 1U] : NULL;
        const uint32_t first = snake != NULL ? snake->of[0] + snake->count : 0;
        const uint32_t second = snake != NULL ? snake->of[1] + snake->count : 0;
        if (first != end.start || second != end.end) {
            TEST_CHECK(left > 0);
            left -= 1;
            const bk_diff_pair *pair = &found->items[left];
            TEST_CHECK(pair->of[0].start == first);
            TEST_CHECK(pair->of[0].end == end.start);
            TEST_CHECK(pair->of[1].start == second);
            TEST_CHECK(pair->of[1].end == end.end);
        }
        if (snake == NULL) break;
        end = (bk_diff_range){snake->of[0], snake->of[1]};
        path = snake->before;
    }
    TEST_CHECK(left == 0);
}

static void walk_check(
    const walk_room *room, const walk_model *model, uint32_t last, uint32_t rounds_whole) {
    bk_arena arena = bk_arena_open(room->memory, room->size_bytes);
    bk_diff_walk walk = bk_diff_walk_create(&arena, room->items_max, room->snakes_max);
    TEST_CHECK(walk.rounds_whole > 0);
    if (rounds_whole != UINT32_MAX) walk.rounds_whole = rounds_whole;
    bk_diff_list found = {.max = room->items_max + 1U};
    found.items = calloc(found.max, sizeof(bk_diff_pair));
    TEST_CHECK(found.items != NULL);
    bk_diff_steps steps = {.left = UINT64_MAX};
    bk_diff_walk_open(&walk, model->sides, &steps);
    bk_diff_answer answer = BK_DIFF_MORE;
    while (answer == BK_DIFF_MORE) {
        uint32_t work = 1000;
        answer = bk_diff_walk_run(&walk, model->sides, &steps, &work, &found);
    }
    TEST_CHECK(answer == BK_DIFF_FOUND);
    answer_check(model, last, &found);
    const uint64_t used = UINT64_MAX - steps.left + steps.waiting;
    const bool is_whole = walk.round <= walk.rounds_whole;
    TEST_CHECK(is_whole ? used == model->steps : used <= model->steps);
    free(found.items);
    bk_memory_allow(arena.memory, arena.size_bytes);
}

void walk_model_check(const uint16_t *original, uint32_t original_count, const uint16_t *modified,
    uint32_t modified_count) {
    const bk_diff_side sides[BK_DIFF_SIDES] = {{.letters = original, .count = original_count},
        {.letters = modified, .count = modified_count}};
    TEST_CHECK(original_count > 0);
    TEST_CHECK(modified_count > 0);
    if (original_count == modified_count &&
        memcmp(original, modified, original_count * sizeof(uint16_t)) == 0) {
        return;
    }
    walk_model model = {.sides = sides, .reach = model_list_open(), .paths = model_list_open()};
    const uint32_t last = model_walk(&model);
    walk_room room = {
        .items_max = original_count > modified_count ? original_count : modified_count,
        .snakes_max = model.snakes_count + 1U};
    bk_arena measured = bk_arena_measure();
    (void)bk_diff_walk_create(&measured, room.items_max, room.snakes_max);
    room.size_bytes = (measured.used_bytes + 63U) / 64U * 64U;
    room.memory = aligned_alloc(64, (size_t)room.size_bytes);
    TEST_CHECK(room.memory != NULL);
    walk_check(&room, &model, last, UINT32_MAX);
    walk_check(&room, &model, last, 0);
    walk_check(&room, &model, last, (original_count + modified_count) / 4U);
    free(room.memory);
    free(model.snakes);
    model_list_close(&model.reach);
    model_list_close(&model.paths);
}

void walk_model_run(const uint8_t *bytes, uint32_t bytes_count) {
    static uint16_t letters[BK_DIFF_SIDES][MODEL_LETTERS_MAX];
    if (bytes_count < 5U) return;
    // Two sizes, how many different letters there are, and how much of the first text is in the
    // second one.
    const uint32_t original = 1U + (bytes[0] % MODEL_LETTERS_MAX);
    const uint32_t modified = 1U + (bytes[1] % MODEL_LETTERS_MAX);
    const uint32_t kinds = 1U + (bytes[2] % 8U);
    const uint32_t alike = bytes[3];
    const uint32_t moved = bytes[4];
    uint32_t at = 5;
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        const uint32_t count = side == 0 ? original : modified;
        for (uint32_t place = 0; place < count; place += 1) {
            const uint32_t action = at < bytes_count ? bytes[at] : place * alike;
            at += 1;
            letters[side][place] = (uint16_t)('a' + (action % kinds));
            if (side == 1 && action >= alike) {
                letters[1][place] = letters[0][(place + moved) % original];
            }
        }
    }
    walk_model_check(letters[0], original, letters[1], modified);
}
