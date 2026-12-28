// Every struct with a `size` that an app gives to the module of large files, and what it may not
// leave out.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_large.h"

#include "api/header_rows.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Several pages, so there is one that nobody has counted. Each line has 8 bytes.
#define FILE_BYTES (1U << 20U)
#define LINE_BYTES 8U
static uint8_t file[FILE_BYTES];

static struct {
    app_memory memory;
    blk_large *large;
    blk_large_find *find;
} world;

static blk_result file_read(
    void *context, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *read_bytes) {
    TEST_CHECK(context == &world);
    const uint64_t left = byte < FILE_BYTES ? FILE_BYTES - byte : 0;
    const uint64_t count = bytes < left ? bytes : left;
    if (count > 0) (void)memcpy(buffer, &file[byte], (size_t)count);
    *read_bytes = count;
    return BLK_OK;
}

static void open(void) {
    static const uint8_t line[] = "one two\n";
    for (uint32_t at = 0; at < FILE_BYTES; at += 1) file[at] = line[at % LINE_BYTES];
    const blk_large_options options = {.size = sizeof(options),
        .allocator = app_allocator(&world.memory),
        .read = file_read,
        .read_context = &world,
        .file_bytes = FILE_BYTES,
        .file_bytes_max = 2 * (uint64_t)FILE_BYTES};
    TEST_CHECK(blk_large_create(&options, &world.large) == BLK_OK);
    TEST_CHECK(blk_large_find_create(world.large, &world.find) == BLK_OK);
}

static void close(void) {
    TEST_CHECK(blk_large_find_destroy(world.find) == BLK_OK);
    TEST_CHECK(blk_large_destroy(world.large) == BLK_OK);
    TEST_CHECK(world.memory.alive == 0);
}

static const header_world module = {.header = "blinky_large.h", .open = open, .close = close};

static blk_large_find_options wanted_of(const char *pattern) {
    return (blk_large_find_options){.size = sizeof(blk_large_find_options),
        .pattern = (const uint8_t *)pattern,
        .pattern_bytes = pattern == NULL ? 3U : strlen(pattern)};
}

static blk_result options_give(void *made) {
    blk_large *large = NULL;
    return blk_large_create(made, &large);
}

static blk_result info_give(void *made) {
    return blk_large_info_get(world.large, made);
}

static blk_result place_give(void *made) {
    return blk_large_place(world.large, 0, made);
}

static blk_result undone_give(void *made) {
    return blk_large_undo(world.large, 0, made);
}

static blk_result erased_give(void *made) {
    return blk_large_erase(world.large, made);
}

static blk_result next_options(void *made) {
    blk_large_found found = {.size = sizeof(found)};
    return blk_large_find_next(world.find, made, &found);
}

static blk_result next_found(void *made) {
    const blk_large_find_options wanted = wanted_of("two");
    return blk_large_find_next(world.find, &wanted, made);
}

static blk_result replace_options(void *made) {
    blk_large_replaced replaced = {.size = sizeof(replaced)};
    return blk_large_replace(world.find, made, file, 1, &replaced);
}

static blk_result replace_replaced(void *made) {
    const blk_large_find_options wanted = wanted_of("two");
    return blk_large_replace(world.find, &wanted, file, 1, made);
}

static blk_result page_give(void *made) {
    return blk_large_ask(world.large, 0, made);
}

static blk_large_page page_asked(void) {
    blk_large_page page = {.size = sizeof(page)};
    TEST_CHECK(blk_large_ask(world.large, 0, &page) == BLK_OK);
    return page;
}

static blk_result count_page(void *made) {
    blk_large_counts counts = {.size = sizeof(counts)};
    return blk_large_count(made, file, &counts);
}

static blk_result count_counts(void *made) {
    const blk_large_page page = page_asked();
    return blk_large_count(&page, file, made);
}

static blk_result counted_give(void *made) {
    return blk_large_counted(world.large, made);
}

static const header_struct structs[] = {
    {"blk_large_create", "options", "blk_large_options", sizeof(blk_large_options), options_give},
    {"blk_large_info_get", "info", "blk_large_info", sizeof(blk_large_info), info_give},
    {"blk_large_place", "info", "blk_large_place_info", sizeof(blk_large_place_info), place_give},
    {"blk_large_undo", "undone", "blk_large_undone", sizeof(blk_large_undone), undone_give},
    {"blk_large_erase", "erased", "blk_large_erased", sizeof(blk_large_erased), erased_give},
    {"blk_large_find_next", "options", "blk_large_find_options", sizeof(blk_large_find_options),
        next_options},
    {"blk_large_find_next", "found", "blk_large_found", sizeof(blk_large_found), next_found},
    {"blk_large_replace", "options", "blk_large_find_options", sizeof(blk_large_find_options),
        replace_options},
    {"blk_large_replace", "replaced", "blk_large_replaced", sizeof(blk_large_replaced),
        replace_replaced},
    {"blk_large_ask", "page", "blk_large_page", sizeof(blk_large_page), page_give},
    {"blk_large_count", "page", "blk_large_page", sizeof(blk_large_page), count_page},
    {"blk_large_count", "counts", "blk_large_counts", sizeof(blk_large_counts), count_counts},
    {"blk_large_counted", "counts", "blk_large_counts", sizeof(blk_large_counts), counted_give},
};

static void every_text_is_in_the_table(void) {
    header_pieces_check(&module, NULL, 0);
}

static void a_struct_of_another_version_is_refused_everywhere(void) {
    header_structs_check(&module, structs, sizeof(structs) / sizeof(structs[0]));
}

static void what_is_not_there_is_refused(void) {
    open();
    blk_large_find_options wanted = wanted_of(NULL);
    blk_large_found found = {.size = sizeof(found)};
    TEST_CHECK(blk_large_find_next(world.find, &wanted, &found) == BLK_INVALID);
    wanted = wanted_of("");
    TEST_CHECK(blk_large_find_next(world.find, &wanted, &found) == BLK_INVALID);
    wanted = wanted_of("two");
    TEST_CHECK(blk_large_find_next(world.find, &wanted, &found) == BLK_OK && found.start == 4);
    blk_large_replaced replaced = {.size = sizeof(replaced)};
    TEST_CHECK(blk_large_replace(world.find, &wanted, NULL, 4, &replaced) == BLK_INVALID);
    const blk_large_page page = page_asked();
    TEST_CHECK(page.read_from < page.read_to);
    blk_large_counts counts = {.size = sizeof(counts)};
    TEST_CHECK(blk_large_count(&page, NULL, &counts) == BLK_INVALID);
    TEST_CHECK(blk_large_count(&page, &file[page.read_from], &counts) == BLK_OK);
    TEST_CHECK(counts.from == page.from && counts.to == page.to);
    TEST_CHECK(counts.lines == (counts.to - counts.from) / LINE_BYTES);
    TEST_CHECK(blk_large_counted(world.large, &counts) == BLK_OK);
    close();
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(every_text_is_in_the_table),
        TEST_CASE(a_struct_of_another_version_is_refused_everywhere),
        TEST_CASE(what_is_not_there_is_refused)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
