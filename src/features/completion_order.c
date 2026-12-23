#include "features/completion_order.h"

#include "base/assert.h"
#include "base/memory.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ORDER_BITS 11U // Of the part of a key that is looked at each time.
#define ORDER_WAYS (1U << ORDER_BITS)
#define ORDER_KEY_BITS 64U

// Joins `items[from..middle]` and `items[middle..end]`, each one in order.
static void order_join(const bk_completion_order *by, uint32_t *items, uint32_t *spare,
    uint32_t from, uint32_t middle, uint32_t end) {
    BK_ASSERT(from < middle);
    BK_ASSERT(middle < end);
    if (!by->is_after(by->context, items[middle - 1U], items[middle])) return;
    const uint32_t left_count = middle - from;
    bk_memory_copy(spare, &items[from], (uint64_t)left_count * sizeof(items[0]));
    uint32_t left = 0;
    uint32_t right = middle;
    uint32_t to = from;
    while (left < left_count && right < end) {
        const bool is_right = by->is_after(by->context, spare[left], items[right]);
        items[to] = is_right ? items[right] : spare[left];
        right += is_right ? 1U : 0U;
        left += is_right ? 0U : 1U;
        to += 1U;
    }
    // What is left of the right part is in its place.
    bk_memory_copy(&items[to], &spare[left], (uint64_t)(left_count - left) * sizeof(items[0]));
}

void bk_completion_order_join(
    const bk_completion_order *by, uint32_t *items, uint32_t *spare, uint32_t count) {
    BK_ASSERT(by->is_after != NULL);
    BK_ASSERT(items != spare || count == 0);
    for (uint64_t size = 1; size < count; size *= 2U) {
        for (uint64_t from = 0; from + size < count; from += 2U * size) {
            const uint64_t end = from + (2U * size);
            order_join(by, items, spare, (uint32_t)from, (uint32_t)(from + size),
                end < count ? (uint32_t)end : count);
        }
    }
}

uint32_t *bk_completion_order_keys(
    const uint64_t *keys, uint32_t *items, uint32_t *spare, uint32_t count) {
    BK_ASSERT(items != spare || count == 0);
    BK_ASSERT(keys != NULL || count == 0);
    uint64_t different = 0;
    for (uint32_t at = 1; at < count; at += 1U) different |= keys[items[at]] ^ keys[items[0]];
    uint32_t *from = items;
    uint32_t *to = spare;
    // From the part that says less to the one that says more. Each part keeps the order of the
    // ones before it, and one that is the same in all of them is not looked at.
    for (uint32_t shift = 0; shift < ORDER_KEY_BITS; shift += ORDER_BITS) {
        if (((different >> shift) & (ORDER_WAYS - 1U)) == 0) continue;
        uint32_t places[ORDER_WAYS] = {0};
        for (uint32_t at = 0; at < count; at += 1U) {
            places[(keys[from[at]] >> shift) & (ORDER_WAYS - 1U)] += 1U;
        }
        uint32_t place = 0;
        for (uint32_t way = 0; way < ORDER_WAYS; way += 1U) {
            const uint32_t size = places[way];
            places[way] = place;
            place += size;
        }
        BK_ASSERT(place == count);
        for (uint32_t at = 0; at < count; at += 1U) {
            const uint32_t way = (uint32_t)(keys[from[at]] >> shift) & (ORDER_WAYS - 1U);
            to[places[way]] = from[at];
            places[way] += 1U;
        }
        uint32_t *other = from;
        from = to;
        to = other;
    }
    return from;
}
