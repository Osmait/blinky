// What is done in a large file, whose pages have some bytes: what counts is how many there are.
#include "growth.h"

#include "blinky.h"
#include "blinky_large.h"
#include "large/open.h"
#include "large/structs.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define PAGE_BYTES 64U

typedef struct large_file {
    app_memory memory;
    blk_large *large;
    uint8_t *bytes;
    uint64_t count;
} large_file;

static blk_result file_read(
    void *context, uint64_t byte, uint8_t *buffer, uint64_t bytes, uint64_t *read_bytes) {
    const large_file *self = context;
    const uint64_t left = byte < self->count ? self->count - byte : 0;
    *read_bytes = bytes < left ? bytes : left;
    if (*read_bytes > 0) memcpy(buffer, &self->bytes[byte], (size_t)*read_bytes);
    return BLK_OK;
}

// Each page is a line with one `x`.
static void file_open(large_file *self, uint32_t pages) {
    *self = (large_file){.count = (uint64_t)pages * PAGE_BYTES};
    self->bytes = malloc((size_t)self->count);
    TEST_CHECK(self->bytes != NULL);
    memset(self->bytes, 'a', (size_t)self->count);
    for (uint64_t page = 0; page < pages; page += 1) {
        self->bytes[page * PAGE_BYTES] = 'x';
        self->bytes[(page * PAGE_BYTES) + PAGE_BYTES - 1U] = '\n';
    }
    const blk_large_options options = {
        .size = sizeof(options),
        .allocator = app_allocator(&self->memory),
        .read = file_read,
        .read_context = self,
        .file_bytes = self->count,
    };
    const bk_large_limits limits = {
        .page_bytes = PAGE_BYTES,
        .window_bytes = 8U * PAGE_BYTES,
        .pages_max = 4U * pages,
        .anchors_max = 64,
        .blocks_max = 4U * pages,
        .records_max = 4U * pages,
        .undo_text_max = 256U * pages,
        .document_more = 1U << 16U,
    };
    TEST_CHECK(bk_large_open(&options, &limits, &self->large) == BLK_OK);
}

static void file_close(large_file *self) {
    TEST_CHECK(blk_large_destroy(self->large) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
    free(self->bytes);
}

// Steps of undo in the first page. They are not letters, or many would be one step.
static void file_type(const large_file *self, uint32_t steps) {
    uint64_t place = 0;
    TEST_CHECK(blk_large_show(self->large, 0, &place) == BLK_OK);
    for (uint32_t step = 0; step < steps; step += 1) {
        const blk_edit edit = {.start = 0,
            .end = step % 2U,
            .text = (const uint8_t *)"-",
            .text_bytes = 1U - (step % 2U)};
        const blk_command command = {
            .size = sizeof(command), .flags = BLK_COMMAND_FORGETS, .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(blk_large_document(self->large), &command, NULL) == BLK_OK);
        TEST_CHECK(blk_large_edited(self->large, 0) == BLK_OK);
    }
}

static void file_erase(const large_file *self, uint64_t start, uint64_t end) {
    blk_large_erased erased = {.size = sizeof(erased), .start = start, .end = end};
    blk_result result = BLK_OK;
    while (result == BLK_OK) result = blk_large_erase(self->large, &erased);
    TEST_CHECK(result == BLK_NOTHING_TO_DO);
}

static blk_large_info file_info(const large_file *self) {
    blk_large_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_large_info_get(self->large, &info) == BLK_OK);
    return info;
}

void growth_large_saved(growth_world *world, const growth_row *row) {
    (void)row;
    large_file file;
    file_open(&file, world->size);
    file_type(&file, world->size);
    const uint64_t half = file.count / 2U;
    file_erase(&file, half, file.count);
    growth_work_start();
    TEST_CHECK(blk_large_saved(file.large, file_info(&file).edits) == BLK_OK);
    file.count = half;
    file_close(&file);
}

// Replaces a text that each page has one of, from some page on.
static void file_replace(
    const large_file *self, uint64_t from, blk_piece text, blk_piece other, uint64_t count) {
    blk_large_find *find = NULL;
    TEST_CHECK(blk_large_find_create(self->large, &find) == BLK_OK);
    const blk_large_find_options options = {.size = sizeof(options),
        .pattern = text.text,
        .pattern_bytes = text.text_bytes,
        .pages = 4};
    blk_large_replaced replaced = {.size = sizeof(replaced), .next = from * PAGE_BYTES};
    blk_result result = BLK_OK;
    while (result == BLK_OK) {
        result = blk_large_replace(find, &options, other.text, other.text_bytes, &replaced);
    }
    TEST_CHECK(result == BLK_NOTHING_TO_DO && replaced.count == count);
    TEST_CHECK(blk_large_find_destroy(find) == BLK_OK);
}

// Pages that have nothing now, from the third one on, and undo has forgotten why. Growing takes
// them out of the end of the file.
void growth_large_grown(growth_world *world, const growth_row *row) {
    (void)row;
    large_file file;
    file_open(&file, world->size);
    const blk_piece page = {.text = file.bytes, .text_bytes = PAGE_BYTES};
    const uint64_t count = file.count;
    file_replace(&file, 2, page, (blk_piece){.text = NULL}, world->size - 2U);
    file.count = file_info(&file).bytes;
    TEST_CHECK(file.count == 2ULL * PAGE_BYTES);
    TEST_CHECK(blk_large_saved(file.large, file_info(&file).edits) == BLK_OK);
    file_type(&file, 4U * world->size);
    growth_work_start();
    file.count = count;
    TEST_CHECK(blk_large_file_set(file.large, file.count, 0) == BLK_OK);
    file_close(&file);
}

void growth_large_replaced(growth_world *world, const growth_row *row) {
    (void)row;
    large_file file;
    file_open(&file, world->size);
    const blk_piece text = {.text = (const uint8_t *)"x", .text_bytes = 1};
    const blk_piece other = {.text = (const uint8_t *)"y", .text_bytes = 1};
    growth_work_start();
    file_replace(&file, 0, text, other, world->size);
    file_close(&file);
}

// One step more in each deletion, and all of the oldest ones go away.
void growth_large_erased(growth_world *world, const growth_row *row) {
    (void)row;
    large_file file;
    file_open(&file, world->size);
    file_type(&file, 4U * world->size);
    growth_work_start();
    file_erase(&file, PAGE_BYTES, file.count - PAGE_BYTES);
    file_close(&file);
}

// The same letter in all of the file, and half of it is the text: it matches at each byte of the
// first half, one over another. From there backwards, the last one is the one before.
void growth_large_back(growth_world *world, const growth_row *row) {
    (void)row;
    large_file file = {.count = world->size};
    file.bytes = malloc((size_t)file.count);
    TEST_CHECK(file.bytes != NULL);
    memset(file.bytes, 'a', (size_t)file.count);
    const blk_large_options options = {
        .size = sizeof(options),
        .allocator = app_allocator(&file.memory),
        .read = file_read,
        .read_context = &file,
        .file_bytes = file.count,
    };
    TEST_CHECK(blk_large_create(&options, &file.large) == BLK_OK);
    blk_large_find *find = NULL;
    TEST_CHECK(blk_large_find_create(file.large, &find) == BLK_OK);
    const uint64_t half = file.count / 2U;
    const blk_large_find_options wanted = {.size = sizeof(wanted),
        .flags = BLK_LARGE_FIND_BACK,
        .pattern = file.bytes,
        .pattern_bytes = half,
        .from = half,
        .pages = 4};
    blk_large_found found = {.size = sizeof(found)};
    growth_work_start();
    TEST_CHECK(blk_large_find_next(find, &wanted, &found) == BLK_OK);
    TEST_CHECK(found.start == half - 1U && found.end == file.count - 1U);
    TEST_CHECK(blk_large_find_destroy(find) == BLK_OK);
    file_close(&file);
}
