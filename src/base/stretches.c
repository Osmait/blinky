#include "base/stretches.h"

#include "base/arena.h"
#include "base/assert.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_stretches bk_stretches_create(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(count_max > 1);
    BK_ASSERT(count_max < UINT32_MAX / 2U);
    return (bk_stretches){
        .of = bk_arena_take(arena, (uint64_t)count_max * sizeof(bk_stretch), alignof(bk_stretch)),
        .count_max = count_max,
    };
}

void bk_stretches_clear(bk_stretches *stretches, uint32_t total) {
    BK_ASSERT(stretches->of != NULL);
    BK_ASSERT(stretches->count_max > 1);
    stretches->before = 0;
    stretches->after = 0;
    stretches->total = total;
}

uint32_t bk_stretches_count(const bk_stretches *stretches) {
    BK_ASSERT(stretches->before <= stretches->count_max);
    BK_ASSERT(stretches->after <= stretches->count_max - stretches->before);
    return stretches->before + stretches->after;
}

bool bk_stretches_is_full(const bk_stretches *stretches) {
    BK_ASSERT(stretches->of != NULL);
    return bk_stretches_count(stretches) == stretches->count_max;
}

// From the start or from the end: the other way of saying the same places.
static bk_stretch stretch_turn(const bk_stretches *stretches, bk_stretch stretch) {
    BK_ASSERT(stretch.start <= stretches->total);
    BK_ASSERT(stretch.end <= stretches->total);
    return (bk_stretch){
        .start = stretches->total - stretch.start, .end = stretches->total - stretch.end};
}

bk_stretch bk_stretches_at(const bk_stretches *stretches, uint32_t index) {
    const uint32_t count = bk_stretches_count(stretches);
    BK_ASSERT(index < count);
    if (index < stretches->before) return stretches->of[index];
    const bk_stretch stretch = stretch_turn(
        stretches, stretches->of[stretches->count_max - count + index]);
    BK_ASSERT(stretch.start < stretch.end);
    return stretch;
}

// The first stretch that ends after a place, or how many there are.
static uint32_t stretches_find(const bk_stretches *stretches, uint32_t place) {
    uint32_t low = 0;
    uint32_t high = bk_stretches_count(stretches);
    BK_ASSERT(place <= stretches->total);
    while (low < high) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (bk_stretches_at(stretches, middle).end > place) {
            high = middle;
        } else {
            low = middle + 1U;
        }
    }
    BK_ASSERT(low <= stretches->before + stretches->after);
    return low;
}

bool bk_stretches_has(const bk_stretches *stretches, uint32_t place) {
    BK_ASSERT(place < stretches->total);
    const uint32_t index = stretches_find(stretches, place);
    if (index == bk_stretches_count(stretches)) return false;
    BK_ASSERT(bk_stretches_at(stretches, index).end > place);
    return bk_stretches_at(stretches, index).start <= place;
}

// The hole of the room goes after the stretches that start before a place.
static void stretches_seek(bk_stretches *stretches, uint32_t place) {
    BK_ASSERT(place <= stretches->total);
    BK_ASSERT(bk_stretches_count(stretches) <= stretches->count_max);
    while (stretches->before > 0 && stretches->of[stretches->before - 1U].start >= place) {
        stretches->before -= 1U;
        stretches->after += 1U;
        stretches->of[stretches->count_max - stretches->after] = stretch_turn(
            stretches, stretches->of[stretches->before]);
    }
    while (stretches->after > 0) {
        const bk_stretch next = stretch_turn(
            stretches, stretches->of[stretches->count_max - stretches->after]);
        if (next.start >= place) break;
        stretches->of[stretches->before] = next;
        stretches->before += 1U;
        stretches->after -= 1U;
    }
}

// The first stretch after the hole starts at a place, which may be its end.
static void stretches_next_from(bk_stretches *stretches, uint32_t place) {
    BK_ASSERT(stretches->after > 0);
    bk_stretch *next = &stretches->of[stretches->count_max - stretches->after];
    BK_ASSERT(stretches->total - next->end >= place);
    next->start = stretches->total - place;
    if (next->start == next->end) stretches->after -= 1U;
}

void bk_stretches_change(bk_stretches *stretches, bk_stretch places, uint32_t count) {
    BK_ASSERT(!bk_stretches_is_full(stretches));
    BK_ASSERT(places.start <= places.end);
    BK_ASSERT(places.end <= stretches->total);
    BK_ASSERT(count <= UINT32_MAX - (stretches->total - (places.end - places.start)));
    stretches_seek(stretches, places.start);
    if (stretches->before > 0) {
        bk_stretch *last = &stretches->of[stretches->before - 1U];
        if (last->end > places.end) {
            stretches->after += 1U;
            stretches->of[stretches->count_max - stretches->after] = stretch_turn(
                stretches, (bk_stretch){.start = places.end, .end = last->end});
        }
        if (last->end > places.start) last->end = places.start;
    }
    while (stretches->after > 0) {
        const bk_stretch next = stretch_turn(
            stretches, stretches->of[stretches->count_max - stretches->after]);
        if (next.start >= places.end) break;
        stretches_next_from(stretches, next.end < places.end ? next.end : places.end);
    }
    stretches->total = stretches->total - (places.end - places.start) + count;
}

void bk_stretches_add(bk_stretches *stretches, bk_stretch added) {
    BK_ASSERT(!bk_stretches_is_full(stretches));
    BK_ASSERT(added.start < added.end);
    stretches_seek(stretches, added.start);
    BK_ASSERT(stretches->before == 0 || stretches->of[stretches->before - 1U].end <= added.start);
    BK_ASSERT(
        stretches->after == 0 || bk_stretches_at(stretches, stretches->before).start >= added.end);
    stretches->of[stretches->before] = added;
    stretches->before += 1U;
}

void bk_stretches_join(bk_stretches *stretches, bk_stretch added) {
    BK_ASSERT(!bk_stretches_is_full(stretches));
    BK_ASSERT(added.start < added.end);
    BK_ASSERT(added.end <= stretches->total);
    if (stretches->after > 0) {
        // The end of the text grows with each change, and the hole stays where the change was.
        bk_stretch *last = &stretches->of[stretches->count_max - 1U];
        const bk_stretch now = stretch_turn(stretches, *last);
        if (now.start < added.start && added.start <= now.end) {
            if (added.end > now.end) last->end = stretches->total - added.end;
            return;
        }
    }
    stretches_seek(stretches, added.start);
    if (stretches->before > 0 && stretches->of[stretches->before - 1U].end >= added.start) {
        stretches->before -= 1U;
        added.start = stretches->of[stretches->before].start;
        if (stretches->of[stretches->before].end > added.end)
            added.end = stretches->of[stretches->before].end;
    }
    while (stretches->after > 0) {
        const bk_stretch next = stretch_turn(
            stretches, stretches->of[stretches->count_max - stretches->after]);
        if (next.start > added.end) break;
        if (next.end > added.end) added.end = next.end;
        stretches->after -= 1U;
    }
    stretches->of[stretches->before] = added;
    stretches->before += 1U;
}

void bk_stretches_squeeze(bk_stretches *stretches) {
    stretches_seek(stretches, stretches->total);
    BK_ASSERT(stretches->after == 0);
    BK_ASSERT(stretches->count_max > 1);
    const uint32_t count_max = stretches->count_max - 1U - (stretches->count_max / 4U);
    for (uint64_t gap = 1; stretches->before > count_max; gap *= 2U) {
        uint32_t kept = 0;
        for (uint32_t index = 1; index < stretches->before; index += 1) {
            const bk_stretch next = stretches->of[index];
            if (next.start - stretches->of[kept].end < gap) {
                stretches->of[kept].end = next.end;
            } else {
                kept += 1;
                stretches->of[kept] = next;
            }
        }
        stretches->before = kept + 1U;
    }
}

void bk_stretches_cut(bk_stretches *stretches, uint32_t place) {
    const uint32_t count = bk_stretches_count(stretches);
    BK_ASSERT(place <= stretches->total);
    if (count == 0) return;
    const bk_stretch last = bk_stretches_at(stretches, count - 1U);
    if (last.end <= place) return;
    if (last.start < place) {
        bk_stretch *end = stretches->after > 0 ? &stretches->of[stretches->count_max - 1U]
                                               : &stretches->of[stretches->before - 1U];
        end->end = stretches->after > 0 ? stretches->total - place : place;
        return;
    }
    stretches_seek(stretches, place);
    stretches->after = 0;
    if (stretches->before == 0) return;
    bk_stretch *left = &stretches->of[stretches->before - 1U];
    BK_ASSERT(left->start < place);
    if (left->end > place) left->end = place;
}

void bk_stretches_first_from(bk_stretches *stretches, uint32_t place) {
    BK_ASSERT(bk_stretches_count(stretches) > 0);
    BK_ASSERT(place <= bk_stretches_at(stretches, 0).end);
    stretches_seek(stretches, 0);
    stretches_next_from(stretches, place);
}

bk_stretch bk_stretches_take_last(bk_stretches *stretches) {
    BK_ASSERT(bk_stretches_count(stretches) > 0);
    stretches_seek(stretches, stretches->total);
    BK_ASSERT(stretches->before > 0);
    stretches->before -= 1U;
    return stretches->of[stretches->before];
}
