#include "rules/workshop.h"

#include "base/arena.h"
#include "base/memory.h"
#include "rules/pattern.h"
#include "rules/pattern_build.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "test.h"

#include <stdalign.h>
#include <stdint.h>
#include <string.h>

#define MEMORY_BYTES (2U << 20U)

static void workshop_layout(workshop *self, bk_arena *arena) {
    static const bk_pattern_limits limits = {.nodes_max = 8192,
        .ops_max = 8192,
        .sets_max = 512,
        .ranges_max = 8192,
        .drafts_max = 4096};
    self->shop = bk_pattern_workshop_create(arena, &limits);
    self->room = bk_pattern_room_create(arena, 4096, 8192);
    self->room_small = bk_pattern_room_create(arena, 4096, 1);
}

workshop *workshop_open(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];
    static workshop self;
    bk_arena arena = bk_arena_measure();
    workshop_layout(&self, &arena);
    const uint64_t size = arena.used_bytes;
    TEST_CHECK(size <= sizeof(memory));
    bk_memory_allow(memory, sizeof(memory)); // The one before left it closed.
    (void)memset(memory, 0xAA, sizeof(memory));
    arena = bk_arena_open(memory, size);
    workshop_layout(&self, &arena);
    TEST_CHECK(arena.used_bytes == size);
    return &self;
}

bk_pattern workshop_compile(workshop *self, const char *source, uint32_t flags) {
    bk_pattern made = {.ops_count = 0};
    const uint8_t *text = (const uint8_t *)source;
    const bk_pattern_error error = bk_pattern_compile(
        &self->shop, text, (uint32_t)strlen(source), flags, &made);
    TEST_CHECK(error == BK_PATTERN_GOOD);
    return made;
}
