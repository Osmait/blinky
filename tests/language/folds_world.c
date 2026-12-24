#include "language/folds_world.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "language/fold_ranges.h"
#include "language/folds.h"
#include "language/heads.h"
#include "language/indents.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MEMORY_BYTES (1U << 20U)
#define LINE_BYTES 4096U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_world[MEMORY_BYTES];

void folds_world_open(folds_world *world, const char *text, const folds_world_options *options) {
    const bk_indents_limits limits = {.lines_max = options->lines_max,
        .line_bytes_max = BK_HEAD_BLANKS_MAX,
        .pattern_ways_max = 256,
        .pattern_marks_words = 1024};
    const bk_folds_limits folds_limits = {
        .limit_max = options->limit, .kept_max = options->kept_max};
    bk_arena arena = bk_arena_open(memory_of_world, sizeof(memory_of_world));
    *world = (folds_world){.memory = {.allocations = 0}};
    world->document = app_document(&world->memory, text, 1U << 21U);
    world->indents = bk_indents_create(&arena, &limits);
    world->folds = bk_folds_create(&arena, &folds_limits);
    const bk_indents_rules rules = heads_rules(options->language, 4);
    TEST_CHECK(bk_indents_attach(&world->indents, world->document, &rules) == BK_OK);
    const bk_folds_options folds_options = {
        .is_enabled = true, .uses_given = options->uses_given, .limit = options->limit};
    TEST_CHECK(bk_folds_attach(&world->folds, &world->indents, &folds_options) == BK_OK);
}

void folds_world_close(folds_world *world) {
    bk_folds_detach(&world->folds);
    bk_indents_detach(&world->indents);
    TEST_CHECK(bk_document_destroy(world->document) == BK_OK);
    bk_arena arena = bk_arena_open(memory_of_world, sizeof(memory_of_world));
    bk_memory_allow(arena.memory, arena.size_bytes);
}

void folds_world_settle(folds_world *world) {
    const uint32_t line = 0;
    const bk_fold_lines cursor = {.of = &line, .count = 1};
    bk_folds_state state = BK_FOLDS_MORE;
    for (uint32_t step = 0; state == BK_FOLDS_MORE; step += 1) {
        TEST_CHECK(step < 1000);
        state = bk_folds_step(&world->folds, &cursor);
    }
    TEST_CHECK(state == BK_FOLDS_DONE);
}

void folds_world_check(const folds_world *world, const char *expected) {
    static char line[LINE_BYTES];
    uint32_t size = 0;
    const bk_fold_list *shown = &world->folds.shown;
    line[0] = 0;
    for (uint32_t index = 0; index < shown->count; index += 1) {
        const bk_fold_range fold = bk_fold_list_at(shown, index);
        const char *sources[] = {"", "u", "r"};
        const int written = snprintf(&line[size], sizeof(line) - size, "%s%u-%u%s%s",
            index == 0 ? "" : " ", fold.start_line, fold.end_line, sources[fold.source],
            fold.is_collapsed ? "+" : "");
        TEST_CHECK(written > 0 && (uint32_t)written < sizeof(line) - size);
        size += (uint32_t)written;
    }
    if (strcmp(line, expected) == 0) return;
    (void)fprintf(stderr, "there is  %s\nand not  %s\n", line, expected);
    TEST_CHECK(false);
}
