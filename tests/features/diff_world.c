#include "features/diff_world.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "features/diff_align.h"
#include "features/diff_lines.h"
#include "features/diff_side.h"
#include "features/diff_slice.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WORLD_BYTES (1U << 21U)

static bk_diff_list world_list(bk_arena *arena) {
    return (bk_diff_list){
        .items = bk_arena_take(
            arena, (uint64_t)WORLD_ITEMS_MAX * sizeof(bk_diff_pair), alignof(bk_diff_pair)),
        .max = WORLD_ITEMS_MAX};
}

diff_world world_open(const char *original, const char *modified) {
    diff_world world = {.steps = {.left = UINT64_MAX}};
    world.memory = aligned_alloc(64, WORLD_BYTES);
    TEST_CHECK(world.memory != NULL);
    world.arena = bk_arena_open(world.memory, WORLD_BYTES);
    // The documents keep where it is, and this object moves.
    world.app = bk_arena_take(&world.arena, sizeof(app_memory), alignof(app_memory));
    *world.app = (app_memory){0};
    const char *const texts[BK_DIFF_SIDES] = {original, modified};
    bk_reader readers[BK_DIFF_SIDES];
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        world.documents[side] = app_document(world.app, texts[side], 1U << 16U);
        readers[side] = bk_document_reader(world.documents[side]);
        world.slices[side] = bk_diff_slice_create(&world.arena, WORLD_ITEMS_MAX, WORLD_ITEMS_MAX);
    }
    world.lines = bk_diff_lines_create(&world.arena, WORLD_ITEMS_MAX);
    bk_diff_slot *slots = bk_arena_take(&world.arena,
        (uint64_t)bk_diff_lines_slots(WORLD_ITEMS_MAX) * sizeof(bk_diff_slot),
        alignof(bk_diff_slot));
    bk_diff_lines_open(&world.lines, &readers[0], &readers[1], slots);
    uint32_t work = UINT32_MAX;
    TEST_CHECK(bk_diff_lines_run(&world.lines, &work));
    world.align.snakes_max = WORLD_ITEMS_MAX;
    world.align.desk.size_bytes = bk_diff_align_bytes(WORLD_ITEMS_MAX, WORLD_ITEMS_MAX);
    world.align.desk.memory = bk_arena_take(
        &world.arena, world.align.desk.size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
    world.list = world_list(&world.arena);
    world.made = world_list(&world.arena);
    const bk_diff_pair whole = {
        {{.end = world.lines.texts[0].count}, {.end = world.lines.texts[1].count}}};
    world_slices(&world, BK_DIFF_SLICE_TO_END, &whole, false);
    return world;
}

void world_close(diff_world *world) {
    TEST_CHECK(bk_document_destroy(world->documents[0]) == BK_OK);
    TEST_CHECK(bk_document_destroy(world->documents[1]) == BK_OK);
    TEST_CHECK(world->app->alive == 0);
    bk_memory_allow(world->arena.memory, world->arena.size_bytes);
    free(world->memory);
}

void world_slices(
    diff_world *world, bk_diff_slice_kind kind, const bk_diff_pair *lines, bool is_trimmed) {
    for (uint32_t side = 0; side < BK_DIFF_SIDES; side += 1) {
        TEST_CHECK(bk_diff_slice_open(
            &world->slices[side], &world->lines.texts[side], kind, lines->of[side], is_trimmed));
    }
}

void world_sides(const diff_world *world, bk_diff_side *sides) {
    sides[0] = bk_diff_slice_side(&world->slices[0]);
    sides[1] = bk_diff_slice_side(&world->slices[1]);
}

// Lists ------------------------------------------------------------------------------------------

static uint32_t number_read(const char **from, char after) {
    char *end = NULL;
    const unsigned long number = strtoul(*from, &end, 10);
    TEST_CHECK(end != *from);
    TEST_CHECK(*end == after || (after == ' ' && *end == 0));
    *from = *end == 0 ? end : end + 1;
    return (uint32_t)number;
}

void list_read(bk_diff_list *list, const char *written) {
    list->count = 0;
    const char *from = written;
    while (*from != 0) {
        bk_diff_pair pair = {0};
        pair.of[0].start = number_read(&from, '-');
        pair.of[0].end = number_read(&from, ':');
        pair.of[1].start = number_read(&from, '-');
        pair.of[1].end = number_read(&from, ' ');
        TEST_CHECK(bk_diff_list_add(list, &pair));
    }
}

void list_check(const bk_diff_list *list, const char *written, const char *file, uint32_t line) {
    static char text[1U << 14U];
    uint32_t size = 0;
    text[0] = 0;
    for (uint32_t at = 0; at < list->count; at += 1) {
        const bk_diff_range *of = list->items[at].of;
        TEST_CHECK(size < sizeof(text) - 64U);
        size += (uint32_t)snprintf(&text[size], 64, "%s%u-%u:%u-%u", at > 0 ? " " : "", of[0].start,
            of[0].end, of[1].start, of[1].end);
    }
    if (strcmp(text, written) != 0) test_fail(text, file, line);
}
