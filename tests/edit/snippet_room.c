#include "edit/snippet_room.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "edit/snippet.h"
#include "edit/snippet_template.h"
#include "rules/names.h"
#include "rules/pattern_match.h"
#include "test.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define MEMORY_BYTES (8U << 20U)
#define TEXT_BYTES_MAX (1U << 16U)

static void room_layout(bk_snippet_room *room, bk_pattern_room *patterns, bk_arena *arena,
    const bk_snippet_limits *limits) {
    *room = bk_snippet_room_create(arena, limits);
    *patterns = bk_pattern_room_create(arena, 4096, 8192);
}

bk_snippet_room *snippet_room_open(bk_snippet_limits limits) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];
    static bk_snippet_room room;
    static bk_pattern_room patterns;
    bk_arena arena = bk_arena_measure();
    room_layout(&room, &patterns, &arena, &limits);
    const uint64_t size = arena.used_bytes;
    TEST_CHECK(size <= sizeof(memory));
    bk_memory_allow(memory, sizeof(memory)); // The one before left it closed.
    (void)memset(memory, 0xAA, (size_t)size);
    arena = bk_arena_open(memory, size);
    room_layout(&room, &patterns, &arena, &limits);
    TEST_CHECK(arena.used_bytes == size);
    room.patterns = &patterns;
    return &room;
}

bk_name snippet_name(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

bool snippet_is(const bk_snippet_room *room, uint32_t marker, const char *text) {
    static uint8_t made[TEXT_BYTES_MAX];
    TEST_CHECK(room->result == BK_OK);
    const uint32_t size = bk_snippet_write(room, marker, NULL);
    TEST_CHECK(size <= sizeof(made));
    TEST_CHECK(bk_snippet_write(room, marker, made) == size);
    return size == strlen(text) && memcmp(made, text, size) == 0;
}

bool snippet_template_is(const bk_snippet_room *room, uint32_t root, const char *text) {
    static uint8_t made[TEXT_BYTES_MAX];
    TEST_CHECK(room->result == BK_OK);
    const uint32_t size = bk_snippet_template(room, root, NULL);
    TEST_CHECK(size <= sizeof(made));
    TEST_CHECK(bk_snippet_template(room, root, made) == size);
    return size == strlen(text) && memcmp(made, text, size) == 0;
}

uint32_t snippet_marker(
    const bk_snippet_room *room, uint32_t root, bk_marker_kind kind, uint32_t place) {
    uint32_t at = root;
    for (; at != BK_MARKER_NONE; at = bk_marker_next(room, root, at)) {
        if (room->markers[at].kind != kind) continue;
        if (place == 0) break;
        place -= 1U;
    }
    TEST_CHECK(at != BK_MARKER_NONE);
    return at;
}

void snippet_check(const bk_snippet_room *room, uint32_t root) {
    uint32_t bytes = 0;
    uint32_t at = root;
    for (; at != BK_MARKER_NONE; at = bk_marker_next(room, root, at)) {
        const bk_marker *marker = &room->markers[at];
        uint32_t count = 0;
        uint32_t last = BK_MARKER_NONE;
        for (uint32_t cell = marker->first; cell != BK_MARKER_NONE; cell = room->cells[cell].next) {
            const bk_marker *child = &room->markers[room->cells[cell].marker];
            TEST_CHECK(child->parent == at);
            TEST_CHECK(child->cell == cell);
            last = cell;
            count += 1;
        }
        TEST_CHECK(count == marker->count);
        TEST_CHECK(last == marker->last);
        bytes += bk_marker_own_text(room, at).bytes;
    }
    TEST_CHECK(bytes == bk_snippet_write(room, root, NULL));
}
