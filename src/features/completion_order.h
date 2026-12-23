// Puts numbers of items in order. What is the same stays as it was.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// Whether the item `a`, that goes before, has to go after `b`.
typedef struct bk_completion_order {
    bool (*is_after)(const void *context, uint32_t a, uint32_t b);
    const void *context;
} bk_completion_order;

/// Joins parts that are in order, so a list that already is costs one look at each item. `spare` is
/// as large as `items`.
void bk_completion_order_join(
    const bk_completion_order *by, uint32_t *items, uint32_t *spare, uint32_t count);

/// By a number that each item has, from the lowest to the highest. It gives back which one of the
/// two lists has the answer.
uint32_t *bk_completion_order_keys(
    const uint64_t *keys, uint32_t *items, uint32_t *spare, uint32_t count);
