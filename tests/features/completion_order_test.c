#include "features/completion_order.h"

#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ITEMS_MAX 3000U

static uint64_t keys[ITEMS_MAX];
static uint32_t items[ITEMS_MAX];
static uint32_t spare[ITEMS_MAX];

static bool is_after(const void *context, uint32_t a, uint32_t b) {
    TEST_CHECK(context == keys);
    return keys[a] > keys[b];
}

// Every number once, by its key, and by itself if the key is the same.
static void is_in_order(const uint32_t *list, uint32_t count) {
    for (uint32_t at = 0; at < count; at += 1) TEST_CHECK(list[at] < count);
    for (uint32_t at = 1; at < count; at += 1) {
        const uint64_t before = keys[list[at - 1U]];
        const uint64_t after = keys[list[at]];
        TEST_CHECK(before < after || (before == after && list[at - 1U] < list[at]));
    }
}

static void fill(test_random *random, uint32_t count, uint64_t mask) {
    for (uint32_t at = 0; at < count; at += 1) {
        const uint64_t high = test_random_next(random);
        keys[at] = ((high << 32U) | test_random_next(random)) & mask;
        items[at] = at;
    }
}

static void both_ways_and_any_size(void) {
    static const uint64_t masks[] = {UINT64_MAX, 0, 3, 0xFFF, UINT64_C(0xF000000000000000),
        UINT64_C(0xF00000000000000F), UINT64_C(0x7FF) << 11U};
    static const uint32_t counts[] = {0, 1, 2, 3, 7, 64, 65, 1000, ITEMS_MAX};
    test_random random = {.state = 7};
    const bk_completion_order by = {.is_after = is_after, .context = keys};
    for (size_t mask = 0; mask < sizeof(masks) / sizeof(masks[0]); mask += 1) {
        for (size_t size = 0; size < sizeof(counts) / sizeof(counts[0]); size += 1) {
            fill(&random, counts[size], masks[mask]);
            is_in_order(bk_completion_order_keys(keys, items, spare, counts[size]), counts[size]);
            fill(&random, counts[size], masks[mask]);
            bk_completion_order_join(&by, items, spare, counts[size]);
            is_in_order(items, counts[size]);
        }
    }
}

static uint32_t looks;

static bool is_after_counted(const void *context, uint32_t a, uint32_t b) {
    looks += 1;
    return is_after(context, a, b);
}

static void what_is_in_order_costs_little(void) {
    const bk_completion_order by = {.is_after = is_after_counted, .context = keys};
    for (uint32_t at = 0; at < ITEMS_MAX; at += 1) {
        keys[at] = at;
        items[at] = at;
    }
    looks = 0;
    bk_completion_order_join(&by, items, spare, ITEMS_MAX);
    TEST_CHECK(looks < ITEMS_MAX);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(both_ways_and_any_size),
        TEST_CASE(what_is_in_order_costs_little),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
