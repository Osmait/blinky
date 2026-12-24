#include "language/guides.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "language/heads.h"
#include "language/indents.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define MEMORY_BYTES (1U << 20U)
#define LINES_MAX (1U << 17U)
#define SLOW_LINES_MAX 100U
#define TEXT_BYTES (1U << 19U)

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_guides[MEMORY_BYTES];
static char text[TEXT_BYTES];
static bk_head heads[SLOW_LINES_MAX];
static uint16_t levels[SLOW_LINES_MAX];

typedef struct guides_world {
    app_memory memory;
    bk_document *document;
    bk_indents indents;
    uint32_t lines;
    uint32_t indent_size;
    bool is_off_side;
} guides_world;

static uint32_t pick(test_random *random, uint32_t limit) {
    TEST_CHECK(limit > 0);
    return (test_random_next(random) >> 8U) % limit;
}

static void world_open(guides_world *world, const bk_indents_rules *rules, uint32_t lines_max) {
    const bk_indents_limits limits = {.lines_max = lines_max,
        .line_bytes_max = BK_HEAD_BLANKS_MAX,
        .pattern_ways_max = 256,
        .pattern_marks_words = 1024};
    bk_arena arena = bk_arena_open(memory_of_guides, sizeof(memory_of_guides));
    *world = (guides_world){.memory = {.allocations = 0}, .indent_size = 4};
    world->document = app_document(&world->memory, text, TEXT_BYTES);
    world->indents = bk_indents_create(&arena, &limits);
    world->is_off_side = rules->language == HEADS_PYTHON;
    TEST_CHECK(bk_indents_attach(&world->indents, world->document, rules) == BK_OK);
}

static void world_close(guides_world *world) {
    bk_indents_detach(&world->indents);
    TEST_CHECK(bk_document_destroy(world->document) == BK_OK);
    bk_arena arena = bk_arena_open(memory_of_guides, sizeof(memory_of_guides));
    bk_memory_allow(arena.memory, arena.size_bytes);
}

// How many guides a line has, with nothing remembered from one to the next. -1 out of the text.
static int32_t slow_level(const guides_world *world, int64_t line) {
    if (line < 0 || line >= world->lines) return -1;
    const uint32_t size = world->indent_size;
    const uint32_t depth = heads[line].depth;
    if (heads[line].kind != BK_HEAD_BLANK) return (int32_t)((depth + size - 1U) / size);
    int64_t above = line;
    int64_t below = line;
    while (above >= 0 && heads[above].kind == BK_HEAD_BLANK) above -= 1;
    while (below < world->lines && heads[below].kind == BK_HEAD_BLANK) below += 1;
    if (above < 0 || below == world->lines) return 0;
    const uint32_t depth_above = heads[above].depth;
    const uint32_t depth_below = heads[below].depth;
    if (depth_above < depth_below) return (int32_t)(1U + (depth_above / size));
    if (depth_above == depth_below) return (int32_t)((depth_below + size - 1U) / size);
    if (world->is_off_side) return (int32_t)((depth_below + size - 1U) / size);
    return (int32_t)(1U + (depth_below / size));
}

// `getActiveIndentGuide` as it is written, both ways at once.
static bk_guide_active slow_active(const guides_world *world, const bk_guides_around *around) {
    const int64_t line = around->line;
    bool goes_up = true;
    bool goes_down = true;
    const int32_t first = slow_level(world, line);
    int32_t level = first;
    bk_guide_active active = {.start_line = around->line, .end_line = around->line};
    for (uint32_t away = 1; goes_up || goes_down; away += 1) {
        if (away > 1 && line - away < around->first_line) goes_up = false;
        if (away > 1 && line + away > around->last_line) goes_down = false;
        const int32_t up = goes_up ? slow_level(world, line - away) : -1;
        const int32_t down = goes_down ? slow_level(world, line + away) : -1;
        if (away == 1 && down == first + 1) {
            goes_up = false;
            level = down;
            active = (bk_guide_active){around->line + 1U, around->line + 1U, 0, true};
            continue;
        }
        if (away == 1 && up == first + 1) {
            goes_down = false;
            level = up;
            active = (bk_guide_active){around->line - 1U, around->line - 1U, 0, true};
            continue;
        }
        if (level == 0) break;
        goes_up = goes_up && up >= level;
        goes_down = goes_down && down >= level;
        if (goes_up) active.start_line = around->line - away;
        if (goes_down) active.end_line = around->line + away;
    }
    active.level = (uint32_t)level;
    return active;
}

static void world_check(guides_world *world, test_random *random) {
    const uint32_t first = pick(random, world->lines);
    const uint32_t count = 1U + pick(random, world->lines - first);
    TEST_CHECK(bk_guides_of_lines(&world->indents, world->indent_size, first, count, levels));
    for (uint32_t at = 0; at < count; at += 1) {
        TEST_CHECK(levels[at] == slow_level(world, first + at));
    }
    const bk_guides_around around = {.line = pick(random, world->lines),
        .first_line = pick(random, world->lines),
        .last_line = pick(random, world->lines + 10U)};
    const bk_guide_active slow = slow_active(world, &around);
    const bk_guide_active active = bk_guides_active(&world->indents, world->indent_size, &around);
    TEST_CHECK(active.start_line == slow.start_line);
    TEST_CHECK(active.end_line == slow.end_line);
    TEST_CHECK(active.level == slow.level);
    TEST_CHECK(active.is_complete);
}

static void text_repeat(uint32_t *size, const char *line, uint32_t count) {
    const uint32_t line_bytes = (uint32_t)strlen(line);
    for (uint32_t at = 0; at < count; at += 1) {
        TEST_CHECK(*size + line_bytes < TEXT_BYTES);
        for (uint32_t byte = 0; byte <= line_bytes; byte += 1) text[*size + byte] = line[byte];
        *size += line_bytes;
    }
}

static void test_any_text_has_the_guides_of_monaco(void) {
    static const char *const lines[] = {"\n", "\n", "  \n", "a\n", "  b\n", "    c\n", "    d\n",
        "\te\n", "\t\tf\n", "      g\n", "        h\n", "  #region\n"};
    test_random random = {.state = 11};
    for (uint32_t round = 0; round < 1000; round += 1) {
        uint32_t size = 0;
        const uint32_t count = 1U + pick(&random, 60);
        for (uint32_t line = 0; line < count; line += 1) {
            text_repeat(&size, lines[pick(&random, 12)], 1);
        }
        const bk_indents_rules rules = heads_rules(pick(&random, 3), 1U + pick(&random, 8));
        guides_world world;
        // Sometimes nothing is known, or only the first lines.
        const uint32_t lines_max = 1U + pick(&random, 100);
        world_open(&world, &rules, lines_max);
        world.lines = heads_read(world.document, &rules, heads, SLOW_LINES_MAX);
        world.indent_size = 1U + pick(&random, 8);
        for (uint32_t time = 0; time < 4; time += 1) world_check(&world, &random);
        while (bk_indents_step(&world.indents)) continue;
        for (uint32_t time = 0; time < 8; time += 1) world_check(&world, &random);
        world_close(&world);
    }
}

static void test_the_text_that_is_not_known_is_read_only_a_little(void) {
    uint32_t size = 0;
    text_repeat(&size, "a\n", 1);
    text_repeat(&size, "\n", BK_GUIDES_READS_MAX + 10U);
    text_repeat(&size, "    b\n", BK_GUIDES_READS_MAX + 10U);
    const bk_indents_rules rules = heads_rules(HEADS_PLAIN, 4);
    guides_world world;
    world_open(&world, &rules, LINES_MAX);
    // What is after the blank lines is too far, and with nothing after them they have no guides.
    TEST_CHECK(!bk_guides_of_lines(&world.indents, 4, 1, 3, levels));
    TEST_CHECK(levels[0] == 0);
    const uint32_t last = BK_GUIDES_READS_MAX + 15U;
    bk_guides_around around = {.line = last, .first_line = 0, .last_line = LINES_MAX};
    bk_guide_active active = bk_guides_active(&world.indents, 4, &around);
    TEST_CHECK(!active.is_complete);
    TEST_CHECK(active.level == 1);
    TEST_CHECK(active.start_line > 0);
    while (bk_indents_step(&world.indents)) continue;
    TEST_CHECK(bk_guides_of_lines(&world.indents, 4, 1, 3, levels));
    TEST_CHECK(levels[0] == 1);
    active = bk_guides_active(&world.indents, 4, &around);
    TEST_CHECK(active.is_complete);
    TEST_CHECK(active.start_line == 1);
    TEST_CHECK(active.end_line == (2U * BK_GUIDES_READS_MAX) + 20U);
    // Nobody looks further than the lines that are seen.
    around.first_line = last - 5U;
    around.last_line = last + 7U;
    active = bk_guides_active(&world.indents, 4, &around);
    TEST_CHECK(active.start_line == last - 5U);
    TEST_CHECK(active.end_line == last + 7U);
    world_close(&world);
}

static void test_a_guide_goes_as_far_as_in_monaco(void) {
    uint32_t size = 0;
    text_repeat(&size, " a\n", (2U * BK_GUIDES_AWAY_MAX) + 20U);
    const bk_indents_rules rules = heads_rules(HEADS_PLAIN, 4);
    guides_world world;
    world_open(&world, &rules, LINES_MAX);
    while (bk_indents_step(&world.indents)) continue;
    const uint32_t line = BK_GUIDES_AWAY_MAX + 5U;
    const bk_guides_around around = {.line = line, .last_line = LINES_MAX};
    const bk_guide_active active = bk_guides_active(&world.indents, 4, &around);
    TEST_CHECK(active.start_line == 5);
    TEST_CHECK(active.end_line == line + BK_GUIDES_AWAY_MAX);
    TEST_CHECK(active.is_complete);
    world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(test_any_text_has_the_guides_of_monaco),
        TEST_CASE(test_a_guide_goes_as_far_as_in_monaco),
        TEST_CASE(test_the_text_that_is_not_known_is_read_only_a_little),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
