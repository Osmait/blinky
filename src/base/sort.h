// Sorting in place, with n log n steps for any order: a heap sort.
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_sort_by {
    /// Whether the item at `a` goes after the one at `b`. Two items that are the same for it end in
    /// any order, so whoever cares compares something else too.
    bool (*is_after)(const void *context, uint32_t a, uint32_t b);
    void (*swap)(void *context, uint32_t a, uint32_t b);
    void *context;
} bk_sort_by;

void bk_sort(const bk_sort_by *by, uint32_t count);
