// A pattern that an app runs by itself, with only `blinky.h`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct pattern_world {
    app_memory memory;
    blk_document *document;
    blk_pattern *pattern;
    blk_range groups[BLK_PATTERN_GROUPS_MAX];
    uint32_t count;
} pattern_world;

static void world_open(pattern_world *world, const char *text) {
    *world = (pattern_world){0};
    const blk_allocator allocator = app_allocator(&world->memory);
    const blk_document_options options = {.size = sizeof(options),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text),
        .text_bytes_max = 1024};
    TEST_CHECK(blk_document_create(&options, &world->document) == BLK_OK);
    TEST_CHECK(blk_pattern_create(&allocator, &world->pattern) == BLK_OK);
}

static void world_close(pattern_world *world) {
    blk_pattern_destroy(world->pattern);
    blk_document_destroy(world->document);
    TEST_CHECK(world->memory.alive == 0);
}

static blk_result world_set(pattern_world *world, const char *source, uint32_t flags) {
    return blk_pattern_set(world->pattern, (const uint8_t *)source, strlen(source), flags);
}

static blk_result world_find(pattern_world *world, uint64_t from) {
    return blk_pattern_find(
        world->pattern, blk_document_text(world->document), from, world->groups, &world->count);
}

static void world_is(const pattern_world *world, uint32_t group, uint64_t start, uint64_t end) {
    TEST_CHECK(group < world->count);
    TEST_CHECK(world->groups[group].start == start);
    TEST_CHECK(world->groups[group].end == end);
}

static void it_finds_from_a_place(void) {
    static pattern_world world;
    world_open(&world, "one two\nOne three");
    TEST_CHECK(world_set(&world, "(o)(x)?ne", 0) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    TEST_CHECK(world.count == 3);
    world_is(&world, 0, 0, 3);
    world_is(&world, 1, 0, 1);
    world_is(&world, 2, UINT64_MAX, UINT64_MAX);
    TEST_CHECK(world_find(&world, 1) == BLK_NOTHING_TO_DO);
    TEST_CHECK(world.count == 0);
    TEST_CHECK(world_set(&world, "^one$|^one", BLK_PATTERN_IGNORES_CASE) == BLK_OK);
    TEST_CHECK(world_find(&world, 1) == BLK_NOTHING_TO_DO);
    const uint32_t lines = BLK_PATTERN_IGNORES_CASE | BLK_PATTERN_LINES;
    TEST_CHECK(world_set(&world, "^one", lines) == BLK_OK);
    TEST_CHECK(world_find(&world, 1) == BLK_OK);
    world_is(&world, 0, 8, 11);
    // What is before the place can be seen, and the end of the text is a place.
    TEST_CHECK(world_set(&world, "(?<=ee)", 0) == BLK_OK);
    TEST_CHECK(world_find(&world, 17) == BLK_OK);
    world_is(&world, 0, 17, 17);
    TEST_CHECK(world_set(&world, "o.O", BLK_PATTERN_DOT_ALL) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    world_is(&world, 0, 6, 9);
    world_close(&world);
}

// `e` and U+0301 are one letter, and so are two emoji that are joined.
static void it_may_take_whole_letters(void) {
    static pattern_world world;
    world_open(&world, "ae\xCC\x81o \xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7");
    const uint32_t flags = BLK_PATTERN_UNICODE | BLK_PATTERN_WHOLE_LETTERS;
    TEST_CHECK(world_set(&world, "[e]", flags) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    world_is(&world, 0, 1, 4);
    TEST_CHECK(world_find(&world, 4) == BLK_NOTHING_TO_DO);
    TEST_CHECK(world_set(&world, "e", flags) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_NOTHING_TO_DO);
    TEST_CHECK(world_set(&world, "e", BLK_PATTERN_UNICODE) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    // Giving letters back, and looking at the ones before.
    TEST_CHECK(world_set(&world, "([^]+)[^]o", flags) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    world_is(&world, 1, 0, 1);
    TEST_CHECK(world_set(&world, "(?<=[e])o", flags) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    world_is(&world, 0, 4, 5);
    TEST_CHECK(world_set(&world, ".$", flags) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    world_is(&world, 0, 6, 17);
    world_close(&world);
}

static void what_is_asked_is_checked(void) {
    static pattern_world world;
    world_open(&world, "a\xC3\xB1o");
    TEST_CHECK(world_find(&world, 0) == BLK_INVALID); // There is no pattern yet.
    TEST_CHECK(world_set(&world, "", 0) == BLK_INVALID);
    TEST_CHECK(world_set(&world, "a", 16) == BLK_UNSUPPORTED);
    TEST_CHECK(world_set(&world, "\xC3", 0) == BLK_INVALID);
    TEST_CHECK(world_set(&world, "a", 0) == BLK_OK);
    TEST_CHECK(world_find(&world, 0) == BLK_OK);
    TEST_CHECK(world_find(&world, 2) == BLK_INVALID); // Inside of a letter.
    TEST_CHECK(world_find(&world, 5) == BLK_INVALID);
    TEST_CHECK(world_set(&world, "(", 0) == BLK_INVALID);
    TEST_CHECK(world_find(&world, 0) == BLK_INVALID); // Nor after one that is wrong.
    static char large[(1U << 16U) + 2U];
    memset(large, 'a', sizeof(large) - 1U);
    TEST_CHECK(world_set(&world, large, 0) == BLK_LIMIT_REACHED);
    blk_allocator allocator = app_allocator(&world.memory);
    blk_pattern *other = NULL;
    world.memory.fails_at = world.memory.allocations + 1U;
    TEST_CHECK(blk_pattern_create(&allocator, &other) == BLK_OUT_OF_MEMORY);
    world.memory.fails_at = 0;
    allocator.release = NULL;
    TEST_CHECK(blk_pattern_create(&allocator, &other) == BLK_INVALID);
    blk_pattern_destroy(NULL);
    world_close(&world);
}

static void a_letter_has_columns(void) {
    TEST_CHECK(blk_letter_columns('a') == 1);
    TEST_CHECK(blk_letter_columns(0xF1U) == 1);
    TEST_CHECK(blk_letter_columns(0x4E2DU) == 2);
    TEST_CHECK(blk_letter_columns(0xFF21U) == 2);
    TEST_CHECK(blk_letter_columns(0x1F600U) == 2);
    TEST_CHECK(blk_letter_columns(UINT32_MAX) == 1);
}

int main(void) {
    it_finds_from_a_place();
    it_may_take_whole_letters();
    what_is_asked_is_checked();
    a_letter_has_columns();
    return 0;
}
