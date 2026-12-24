#include "base/stretches_model.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/stretches.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

#define MODEL_COUNT_MAX 7U
#define MODEL_PLACES_MAX 96U
#define MODEL_BLOCK_BYTES 128U

typedef struct model {
    uint32_t total;
    uint32_t last;                    // The number that was given last.
    uint32_t place[MODEL_PLACES_MAX]; // Its stretch, or zero.
} model;

// The stretches of the model, in order.
static uint32_t model_list(const model *self, bk_stretch *list) {
    uint32_t count = 0;
    for (uint32_t at = 0; at < self->total; at += 1) {
        if (self->place[at] == 0) continue;
        const bool is_first = at == 0 || self->place[at - 1U] != self->place[at];
        if (is_first) {
            list[count] = (bk_stretch){.start = at};
            count += 1;
        }
        list[count - 1U].end = at + 1U;
    }
    return count;
}

static void model_put(model *self, bk_stretch stretch) {
    self->last += 1;
    for (uint32_t at = stretch.start; at < stretch.end; at += 1) self->place[at] = self->last;
}

static void model_change(model *self, bk_stretch places, uint32_t count) {
    const model old = *self;
    self->total = old.total - (places.end - places.start) + count;
    // One that is cut in two is two.
    const bool is_cut = places.start > 0 && places.end < old.total &&
                        old.place[places.start - 1U] == old.place[places.end];
    const uint32_t cut = is_cut ? old.place[places.end] : 0;
    self->last += 1;
    for (uint32_t at = 0; at < count; at += 1) self->place[places.start + at] = 0;
    for (uint32_t at = places.end; at < old.total; at += 1) {
        const uint32_t own = old.place[at];
        self->place[at - places.end + places.start + count] = own != 0 && own == cut ? self->last
                                                                                     : own;
    }
}

static void model_check(const model *self, const bk_stretches *stretches) {
    static bk_stretch list[MODEL_PLACES_MAX];
    const uint32_t count = model_list(self, list);
    TEST_CHECK(stretches->total == self->total);
    TEST_CHECK(bk_stretches_count(stretches) == count);
    TEST_CHECK(bk_stretches_is_full(stretches) == (count == MODEL_COUNT_MAX));
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_stretch own = bk_stretches_at(stretches, index);
        TEST_CHECK(own.start == list[index].start);
        TEST_CHECK(own.end == list[index].end);
    }
    for (uint32_t at = 0; at < self->total; at += 1) {
        TEST_CHECK(bk_stretches_has(stretches, at) == (self->place[at] != 0));
    }
}

// Nothing goes out of them, and each one starts and ends where one did.
static void model_squeeze(model *self, bk_stretches *stretches) {
    static bk_stretch list[MODEL_PLACES_MAX];
    const model old = *self;
    bk_stretches_squeeze(stretches);
    const uint32_t count = bk_stretches_count(stretches);
    TEST_CHECK(count <= MODEL_COUNT_MAX - 1U - (MODEL_COUNT_MAX / 4U));
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_stretch own = bk_stretches_at(stretches, index);
        TEST_CHECK(old.place[own.start] != 0);
        TEST_CHECK(own.start == 0 || old.place[own.start - 1U] != old.place[own.start]);
        TEST_CHECK(old.place[own.end - 1U] != 0);
        model_put(self, own);
    }
    const uint32_t kept = model_list(self, list);
    TEST_CHECK(kept == count);
}

static void model_add(model *self, bk_stretches *stretches, bk_stretch places, bool joins) {
    bk_stretch own = places;
    if (own.start == own.end) return;
    if (!joins) {
        for (uint32_t at = own.start; at < own.end; at += 1) {
            if (self->place[at] != 0) return;
        }
        bk_stretches_add(stretches, places);
        model_put(self, own);
        return;
    }
    static bk_stretch list[MODEL_PLACES_MAX];
    const uint32_t count = model_list(self, list);
    // The ones that touch the first ones touch it too.
    for (uint32_t index = 0; index < count; index += 1) {
        if (list[index].end < own.start || list[index].start > own.end) continue;
        if (list[index].start < own.start) own.start = list[index].start;
    }
    for (uint32_t index = 0; index < count; index += 1) {
        if (list[index].end < own.start || list[index].start > own.end) continue;
        if (list[index].end > own.end) own.end = list[index].end;
    }
    bk_stretches_join(stretches, places);
    model_put(self, own);
}

static void model_ends(model *self, bk_stretches *stretches, uint32_t action, uint32_t place) {
    static bk_stretch list[MODEL_PLACES_MAX];
    const uint32_t count = model_list(self, list);
    if (action == 0) {
        bk_stretches_cut(stretches, place);
        for (uint32_t at = place; at < self->total; at += 1) self->place[at] = 0;
        return;
    }
    if (count == 0) return;
    if (action == 1) {
        const bk_stretch last = bk_stretches_take_last(stretches);
        TEST_CHECK(last.start == list[count - 1U].start && last.end == list[count - 1U].end);
        for (uint32_t at = last.start; at < last.end; at += 1) self->place[at] = 0;
        return;
    }
    const bk_stretch first = list[0];
    const uint32_t from = first.start + (place % (first.end - first.start + 1U));
    bk_stretches_first_from(stretches, from);
    for (uint32_t at = first.start; at < from; at += 1) self->place[at] = 0;
}

void stretches_model_run(const uint8_t *actions, uint32_t action_count) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t block[MODEL_BLOCK_BYTES];
    static model self;
    bk_arena arena = bk_arena_open(block, MODEL_BLOCK_BYTES);
    bk_stretches stretches = bk_stretches_create(&arena, MODEL_COUNT_MAX);
    bk_arena_seal(&arena);
    self = (model){.total = MODEL_PLACES_MAX / 2U};
    bk_stretches_clear(&stretches, self.total);
    for (uint32_t step = 0; step + 4U <= action_count; step += 4U) {
        const uint8_t *action = &actions[step];
        const uint32_t start = action[1] % (self.total + 1U);
        // Most are short.
        const uint32_t wide = action[2] % (action[2] >= 224U ? 64U : 8U);
        const uint32_t end = start + wide < self.total ? start + wide : self.total;
        const bk_stretch places = {.start = start, .end = end};
        if (bk_stretches_is_full(&stretches)) model_squeeze(&self, &stretches);
        const uint32_t kind = action[0] % 12U;
        if (kind < 5U) {
            uint32_t count = action[3] % 8U;
            const uint32_t room = MODEL_PLACES_MAX - (self.total - (end - start));
            if (count > room) count = room;
            bk_stretches_change(&stretches, places, count);
            model_change(&self, places, count);
        } else if (kind < 9U) {
            model_add(&self, &stretches, places, kind < 7U);
        } else {
            model_ends(&self, &stretches, kind - 9U, start);
        }
        model_check(&self, &stretches);
    }
    bk_memory_allow(arena.memory, arena.size_bytes);
}
