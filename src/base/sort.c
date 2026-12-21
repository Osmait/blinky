#include "base/sort.h"

#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SORT_DEPTH_MAX 32U

// Takes the item at `root` down to its place in the heap of the first `count`.
static void sort_sift(const bk_sort_by *by, uint32_t root, uint32_t count) {
    BK_ASSERT(root < count);
    BK_ASSERT(count <= INT32_MAX);
    for (uint32_t depth = 0; depth < SORT_DEPTH_MAX; depth += 1U) {
        uint32_t child = (2U * root) + 1U;
        if (child >= count) return;
        if (child + 1U < count && by->is_after(by->context, child + 1U, child)) child += 1U;
        if (!by->is_after(by->context, child, root)) return;
        by->swap(by->context, root, child);
        root = child;
    }
    BK_ASSERT(false);
}

void bk_sort(const bk_sort_by *by, uint32_t count) {
    BK_ASSERT(by->is_after != NULL);
    BK_ASSERT(by->swap != NULL);
    // Most lists come in order.
    uint32_t sorted = count > 0 ? 1U : 0U;
    while (sorted < count && !by->is_after(by->context, sorted - 1U, sorted)) sorted += 1U;
    if (sorted == count) return;
    for (uint32_t root = count / 2U; root > 0; root -= 1U) sort_sift(by, root - 1U, count);
    for (uint32_t end = count; end > 1U; end -= 1U) {
        by->swap(by->context, 0, end - 1U);
        sort_sift(by, 0, end - 1U);
    }
}
