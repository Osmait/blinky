// Every text and every struct with a `size` that an app gives to the module of several people.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_together.h"

#include "api/header_rows.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static struct {
    app_memory memory;
    blk_document *document;
    blk_together *together;
    uint8_t message[BLK_TOGETHER_MESSAGE_BYTES_MIN];
    uint64_t size;
} world;

static blk_result together_open(const blk_together_limits *limits, blk_together **together) {
    const blk_together_options options = {.size = sizeof(options),
        .allocator = app_allocator(&world.memory),
        .document = world.document,
        .limits = limits,
        .person = 7};
    return blk_together_create(&options, together);
}

static void open(void) {
    const blk_document_options options = {
        .size = sizeof(options), .allocator = app_allocator(&world.memory), .text_bytes_max = 4096};
    TEST_CHECK(blk_document_create(&options, &world.document) == BLK_OK);
    TEST_CHECK(together_open(NULL, &world.together) == BLK_OK);
}

static void close(void) {
    TEST_CHECK(blk_together_destroy(world.together) == BLK_OK);
    TEST_CHECK(blk_document_destroy(world.document) == BLK_OK);
    TEST_CHECK(world.memory.alive == 0);
}

static const header_world module = {.header = "blinky_together.h", .open = open, .close = close};

static blk_result missing_seen(blk_piece piece) {
    uint64_t from = 0;
    const blk_result result = blk_together_missing(
        world.together, piece, &from, world.message, sizeof(world.message), &world.size);
    return result == BLK_NOTHING_TO_DO ? BLK_OK : result;
}

// What was seen is bytes, and an empty one is somebody who has nothing.
static const header_piece pieces[] = {
    {"blk_together_missing", "seen", "", missing_seen, HEADER_LETTERS},
};

static blk_result options_give(void *made) {
    blk_together *together = NULL;
    return blk_together_create(made, &together);
}

static blk_result limits_give(void *made) {
    blk_together *together = NULL;
    TEST_CHECK(blk_together_destroy(world.together) == BLK_OK);
    const blk_result result = together_open(made, &together);
    TEST_CHECK(together_open(NULL, &world.together) == BLK_OK);
    return result;
}

static blk_result reserve_give(void *made) {
    return blk_together_reserve(world.together, made);
}

static blk_result info_give(void *made) {
    return blk_together_info_get(world.together, made);
}

static blk_result step_give(void *made) {
    return blk_together_step(world.together, 0, made);
}

static blk_result cursors_give(void *made) {
    return blk_together_cursors_write(
        world.together, made, world.message, sizeof(world.message), &world.size);
}

static blk_result present_give(void *made) {
    return blk_together_present_get(world.together, 0, made);
}

static const header_struct structs[] = {
    {"blk_together_options", "limits", "blk_together_limits", sizeof(blk_together_limits),
        limits_give},
    {"blk_together_create", "options", "blk_together_options", sizeof(blk_together_options),
        options_give},
    {"blk_together_reserve", "limits", "blk_together_limits", sizeof(blk_together_limits),
        reserve_give},
    {"blk_together_info_get", "info", "blk_together_info", sizeof(blk_together_info), info_give},
    {"blk_together_step", "answer", "blk_together_answer", sizeof(blk_together_answer), step_give},
    {"blk_together_cursors_write", "cursors", "blk_together_cursors", sizeof(blk_together_cursors),
        cursors_give},
    {"blk_together_present_get", "present", "blk_together_present", sizeof(blk_together_present),
        present_give},
};

static void a_wrong_text_is_refused_everywhere(void) {
    header_pieces_check(&module, pieces, sizeof(pieces) / sizeof(pieces[0]));
}

static void a_struct_of_another_version_is_refused_everywhere(void) {
    header_structs_check(&module, structs, sizeof(structs) / sizeof(structs[0]));
}

static void what_is_not_there_is_refused(void) {
    open();
    const uint64_t room = sizeof(world.message);
    const blk_piece nothing = {.text = NULL};
    uint64_t from = 0;
    TEST_CHECK(blk_together_missing(
                   world.together, nothing, NULL, world.message, room, &world.size) == BLK_INVALID);
    TEST_CHECK(blk_together_missing(world.together, nothing, &from, NULL, room, &world.size) ==
               BLK_INVALID);
    blk_together_cursors cursors = {.size = sizeof(cursors)};
    TEST_CHECK(blk_together_cursors_write(world.together, &cursors, NULL, room, &world.size) ==
               BLK_INVALID);
    TEST_CHECK(blk_together_cursors_write(
                   world.together, &cursors, world.message, room, &world.size) == BLK_OK);
    cursors.count = 1;
    TEST_CHECK(blk_together_cursors_write(
                   world.together, &cursors, world.message, room, &world.size) == BLK_INVALID);
    cursors.count = 0;
    cursors.name_bytes = 4;
    TEST_CHECK(blk_together_cursors_write(
                   world.together, &cursors, world.message, room, &world.size) == BLK_INVALID);
    close();
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_wrong_text_is_refused_everywhere),
        TEST_CASE(a_struct_of_another_version_is_refused_everywhere),
        TEST_CASE(what_is_not_there_is_refused)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
