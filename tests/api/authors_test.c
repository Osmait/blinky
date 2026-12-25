// The door for several people in one text, from the outside.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdint.h>
#include <string.h>

// One word that is written in one place, and nothing else.
typedef struct writer {
    blk_document *document;
    uint32_t count;
    uint32_t start;
    char word[16];
    blk_result answer;
} writer;

static blk_result writer_fits(void *context, const blk_edit *edits, uint32_t count,
    uint32_t more_edits, uint64_t more_written, uint64_t more_deleted) {
    const writer *self = context;
    TEST_CHECK(edits != NULL && count == 1);
    TEST_CHECK(more_edits == 0 && more_written == 0 && more_deleted == 0);
    return self->answer;
}

static uint32_t writer_change(
    void *context, uint64_t start, uint64_t end, uint64_t written_bytes, uint32_t starts) {
    writer *self = context;
    TEST_CHECK(start == end);
    if (starts != 0) self->start = (uint32_t)start;
    const uint32_t before = self->count;
    self->count += (uint32_t)written_bytes;
    return before;
}

static blk_result write(
    blk_document *document, uint64_t start, uint64_t end, const char *text, uint32_t flags) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    return blk_document_edit(document,
        &(blk_command){.size = sizeof(blk_command), .flags = flags, .edits = &edit, .count = 1},
        NULL);
}

static blk_result writer_undo(
    void *context, uint32_t first, uint32_t end, uint32_t flags, uint64_t *missing_bytes) {
    const writer *self = context;
    TEST_CHECK((flags & BLK_AUTHOR_IS_LAST) != 0);
    *missing_bytes = 0;
    if ((flags & BLK_AUTHOR_ONLY_ROOM) != 0) return BLK_OK;
    if ((flags & BLK_AUTHOR_REDO) != 0) {
        return write(self->document, self->start, self->start, self->word, BLK_COMMAND_OF_OTHERS);
    }
    const uint32_t size = end - first;
    return write(self->document, self->start, self->start + size, "", BLK_COMMAND_OF_OTHERS);
}

static void text_is(blk_document *document, const char *expected) {
    uint8_t text[64] = {0};
    const uint64_t size = strlen(expected);
    uint64_t read = 0;
    TEST_CHECK(blk_text_read(blk_document_text(document), 0, text, sizeof(text), &read) == BLK_OK);
    TEST_CHECK(read == size);
    TEST_CHECK(memcmp(text, expected, (size_t)size) == 0);
}

static void test_only_what_the_person_wrote_is_undone(void) {
    app_memory memory = {.alive = 0};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&(blk_document_options){.size = sizeof(blk_document_options),
                                       .allocator = app_allocator(&memory),
                                       .text = (const uint8_t *)"..",
                                       .text_bytes = 2,
                                       .text_bytes_max = 4096},
                   &document) == BLK_OK);
    writer self = {.document = document, .word = "word"};
    blk_author author = {.size = sizeof(author),
        .context = &self,
        .fits = writer_fits,
        .change = writer_change,
        .undo = writer_undo};
    TEST_CHECK(write(document, 0, 0, "a", BLK_COMMAND_OF_OTHERS) == BLK_INVALID);
    author.reserved = 1;
    TEST_CHECK(blk_document_author_set(document, &author) == BLK_UNSUPPORTED);
    author.reserved = 0;
    author.fits = NULL;
    TEST_CHECK(blk_document_author_set(document, &author) == BLK_INVALID);
    author.fits = writer_fits;
    TEST_CHECK(blk_document_author_set(document, &author) == BLK_OK);
    TEST_CHECK(blk_document_destroy(document) == BLK_BUSY);

    TEST_CHECK(write(document, 0, 0, "wo", 0) == BLK_OK);
    TEST_CHECK(write(document, 4, 4, "others", BLK_COMMAND_OF_OTHERS) == BLK_OK);
    TEST_CHECK(write(document, 2, 2, "rd", BLK_COMMAND_CONTINUES) == BLK_OK);
    text_is(document, "word..others");
    self.answer = BLK_LIMIT_REACHED;
    TEST_CHECK(write(document, 0, 0, "no", 0) == BLK_LIMIT_REACHED);
    self.answer = BLK_OK;
    TEST_CHECK(blk_document_undo_room(document, 0, NULL) == BLK_OK);
    TEST_CHECK(blk_document_undo(document, NULL) == BLK_OK);
    text_is(document, "..others");
    TEST_CHECK(blk_document_undo(document, NULL) == BLK_NOTHING_TO_DO);
    TEST_CHECK(write(document, 8, 8, "!", BLK_COMMAND_OF_OTHERS) == BLK_OK);
    TEST_CHECK(blk_document_redo(document, NULL) == BLK_OK);
    text_is(document, "word..others!");

    TEST_CHECK(blk_document_author_set(document, NULL) == BLK_OK);
    TEST_CHECK(blk_document_undo(document, NULL) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(test_only_what_the_person_wrote_is_undone)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
