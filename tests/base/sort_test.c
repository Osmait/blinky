#include "base/sort.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>

#define COUNT_MAX 200U

typedef struct list {
    uint32_t items[COUNT_MAX];
    uint32_t swaps;
} list;

static bool list_is_after(const void *context, uint32_t a, uint32_t b) {
    const list *self = context;
    return self->items[a] > self->items[b];
}

static void list_swap(void *context, uint32_t a, uint32_t b) {
    list *self = context;
    const uint32_t kept = self->items[a];
    self->items[a] = self->items[b];
    self->items[b] = kept;
    self->swaps += 1U;
}

// Every length, with numbers that repeat, against how many times each number was there.
static void any_list(void) {
    uint32_t seed = 1;
    for (uint32_t count = 0; count <= COUNT_MAX; count += 1U) {
        list self = {.swaps = 0};
        uint32_t before[16] = {0};
        for (uint32_t index = 0; index < count; index += 1U) {
            seed = (seed * 1103515245U) + 12345U;
            self.items[index] = (seed >> 16U) % 16U;
            before[self.items[index]] += 1U;
        }
        const bk_sort_by by = {.is_after = list_is_after, .swap = list_swap, .context = &self};
        bk_sort(&by, count);
        for (uint32_t index = 1; index < count; index += 1U) {
            TEST_CHECK(self.items[index - 1U] <= self.items[index]);
        }
        for (uint32_t index = 0; index < count; index += 1U) before[self.items[index]] -= 1U;
        for (uint32_t index = 0; index < 16U; index += 1U) TEST_CHECK(before[index] == 0);
    }
}

static void a_sorted_list_is_left_alone(void) {
    list self = {.swaps = 0};
    for (uint32_t index = 0; index < COUNT_MAX; index += 1U) self.items[index] = index / 3U;
    const bk_sort_by by = {.is_after = list_is_after, .swap = list_swap, .context = &self};
    bk_sort(&by, COUNT_MAX);
    TEST_CHECK(self.swaps == 0);
}

int main(void) {
    const test_case cases[] = {
        TEST_CASE(any_list),
        TEST_CASE(a_sorted_list_is_left_alone),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
