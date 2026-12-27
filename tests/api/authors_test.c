// The door for several people in one text, from the outside.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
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

// An author that has no room for more, or not always.
typedef struct tight {
    blk_result answer;
    uint64_t missing_bytes; // Of the document, for undo.
    uint32_t count;
} tight;

static blk_result tight_fits(void *context, const blk_edit *edits, uint32_t count,
    uint32_t more_edits, uint64_t more_written, uint64_t more_deleted) {
    const tight *self = context;
    TEST_CHECK(edits != NULL || count == 0);
    TEST_CHECK(count + more_edits > 0 && more_written + more_deleted < 64);
    return self->answer;
}

static uint32_t tight_change(
    void *context, uint64_t start, uint64_t end, uint64_t written_bytes, uint32_t starts) {
    tight *self = context;
    TEST_CHECK(start <= end && starts <= 1);
    const uint32_t before = self->count;
    self->count += (uint32_t)(end - start + written_bytes);
    return before;
}

static blk_result tight_undo(
    void *context, uint32_t first, uint32_t end, uint32_t flags, uint64_t *missing_bytes) {
    const tight *self = context;
    TEST_CHECK(first < end && flags <= 7U);
    *missing_bytes = self->missing_bytes;
    return self->answer;
}

static void refused_by(blk_editor *editor, uint32_t kind, uint32_t limit, uint64_t missing) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .text = kind == BLK_DO_TYPE ? (const uint8_t *)"b" : NULL,
        .text_bytes = kind == BLK_DO_TYPE ? 1U : 0U};
    blk_editor_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_editor_do(editor, &command, &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.limit_full == limit);
    TEST_CHECK(answer.missing_bytes == missing);
    TEST_CHECK(answer.is_edited == 0);
}

static void test_an_author_without_room_is_the_limit(void) {
    app_memory memory = {.alive = 0};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&(blk_document_options){.size = sizeof(blk_document_options),
                                       .allocator = app_allocator(&memory),
                                       .text_bytes_max = 4096},
                   &document) == BLK_OK);
    blk_editor *editor = NULL;
    TEST_CHECK(blk_editor_create(&(blk_editor_options){.size = sizeof(blk_editor_options),
                                     .allocator = app_allocator(&memory),
                                     .cursors_max = 2,
                                     .document = document},
                   &editor) == BLK_OK);
    tight self = {.answer = BLK_OK};
    const blk_author author = {.size = sizeof(author),
        .context = &self,
        .fits = tight_fits,
        .change = tight_change,
        .undo = tight_undo};
    TEST_CHECK(blk_document_author_set(document, &author) == BLK_OK);
    TEST_CHECK(write(document, 0, 0, "a", 0) == BLK_OK);
    self.answer = BLK_LIMIT_REACHED;
    refused_by(editor, BLK_DO_TYPE, BLK_FULL_AUTHOR, 0);
    refused_by(editor, BLK_DO_UNDO, BLK_FULL_AUTHOR, 0);
    // The author has room, and the text of the document has not.
    self.missing_bytes = 100;
    refused_by(editor, BLK_DO_UNDO, BLK_FULL_TEXT, 100);
    const blk_edit edit = {.start = 0, .end = 1};
    blk_editor_answer answer = {.size = sizeof(answer)};
    TEST_CHECK(blk_editor_edit(editor, &edit, 1, &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.limit_full == BLK_FULL_AUTHOR && answer.missing_bytes == 0);
    text_is(document, "a");

    TEST_CHECK(blk_document_author_set(document, NULL) == BLK_OK);
    blk_editor_destroy(editor);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

static blk_result command_of(blk_editor *editor, uint32_t kind) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .text = kind == BLK_DO_TYPE ? (const uint8_t *)"b" : NULL,
        .text_bytes = kind == BLK_DO_TYPE ? 1U : 0U};
    return blk_editor_do(editor, &command, NULL);
}

// Whatever an author answers, the app gets a refusal, and the text and the undo stay.
static void test_any_answer_of_an_author_is_a_refusal(void) {
    app_memory memory = {.alive = 0};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&(blk_document_options){.size = sizeof(blk_document_options),
                                       .allocator = app_allocator(&memory),
                                       .text_bytes_max = 4096},
                   &document) == BLK_OK);
    blk_editor *editor = NULL;
    TEST_CHECK(blk_editor_create(&(blk_editor_options){.size = sizeof(blk_editor_options),
                                     .allocator = app_allocator(&memory),
                                     .document = document},
                   &editor) == BLK_OK);
    tight self = {.answer = BLK_OK};
    const blk_author author = {.size = sizeof(author),
        .context = &self,
        .fits = tight_fits,
        .change = tight_change,
        .undo = tight_undo};
    TEST_CHECK(blk_document_author_set(document, &author) == BLK_OK);
    TEST_CHECK(write(document, 0, 0, "ab", 0) == BLK_OK);
    TEST_CHECK(write(document, 2, 2, "c", 0) == BLK_OK);
    TEST_CHECK(blk_document_undo(document, NULL) == BLK_OK); // This author changes nothing.
    // All of them, and numbers that no version has.
    for (blk_result answer = -12; answer <= 2; answer += 1) {
        if (answer == BLK_OK) continue;
        self.answer = answer;
        const bool is_known = answer == BLK_BUSY || answer == BLK_INVALID ||
                              answer == BLK_SNAPSHOT_HOLDS_MEMORY;
        const blk_result edited = is_known ? answer : BLK_LIMIT_REACHED;
        const blk_result undone = answer == BLK_NOTHING_TO_DO ? answer : edited;
        blk_answer given = {.size = sizeof(given)};
        const blk_edit edit = {.start = 0, .end = 1};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(document, &command, &given) == edited);
        TEST_CHECK(blk_document_edit_room(document, &command, 2, 5, &given) == edited);
        self.missing_bytes = 9;
        const uint64_t missing_bytes = answer == BLK_NOTHING_TO_DO ? 0 : 9;
        for (uint32_t is_redo = 0; is_redo < 2; is_redo += 1) {
            TEST_CHECK(blk_document_undo_room(document, is_redo, &given) == undone);
            TEST_CHECK(given.missing_bytes == missing_bytes);
        }
        TEST_CHECK(blk_document_undo(document, &given) == undone);
        TEST_CHECK(given.missing_bytes == missing_bytes);
        TEST_CHECK(blk_document_redo(document, &given) == undone);
        TEST_CHECK(command_of(editor, BLK_DO_TYPE) == edited);
        TEST_CHECK(command_of(editor, BLK_DO_LINE_BREAK) == edited);
        TEST_CHECK(command_of(editor, BLK_DO_DELETE_LINES) == edited);
        TEST_CHECK(command_of(editor, BLK_DO_UNDO) == undone);
        TEST_CHECK(command_of(editor, BLK_DO_REDO) == undone);
        text_is(document, "abc");
    }
    self.answer = BLK_OK;
    TEST_CHECK(blk_document_redo(document, NULL) == BLK_OK);
    TEST_CHECK(blk_document_undo(document, NULL) == BLK_OK);
    TEST_CHECK(blk_document_undo(document, NULL) == BLK_OK);
    TEST_CHECK(blk_document_undo(document, NULL) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_document_author_set(document, NULL) == BLK_OK);
    blk_editor_destroy(editor);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

static uint32_t content_of(const blk_document *document) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(document, &info) == BLK_OK);
    return info.content;
}

// What others did may not be seen here. A command without edits says it, and then no number of the
// text comes back, as its text may be another one.
static void test_others_who_change_nothing_are_told(void) {
    app_memory memory = {.alive = 0};
    blk_document *document = NULL;
    TEST_CHECK(blk_document_create(&(blk_document_options){.size = sizeof(blk_document_options),
                                       .allocator = app_allocator(&memory),
                                       .text_bytes_max = 4096},
                   &document) == BLK_OK);
    const blk_command nothing = {.size = sizeof(nothing), .flags = BLK_COMMAND_OF_OTHERS};
    TEST_CHECK(blk_document_edit(document, &nothing, NULL) == BLK_INVALID);
    tight self = {.answer = BLK_OK};
    const blk_author author = {.size = sizeof(author),
        .context = &self,
        .fits = tight_fits,
        .change = tight_change,
        .undo = tight_undo};
    TEST_CHECK(blk_document_author_set(document, &author) == BLK_OK);
    const uint32_t first = content_of(document);
    TEST_CHECK(write(document, 0, 0, "a", 0) == BLK_OK);
    const uint32_t second = content_of(document);
    TEST_CHECK(blk_document_undo(document, NULL) == BLK_OK);
    TEST_CHECK(content_of(document) == first);
    TEST_CHECK(blk_document_edit(document, &nothing, NULL) == BLK_OK);
    TEST_CHECK(content_of(document) == first);
    TEST_CHECK(blk_document_redo(document, NULL) == BLK_OK);
    TEST_CHECK(content_of(document) != second);
    const uint32_t third = content_of(document);
    TEST_CHECK(blk_document_undo(document, NULL) == BLK_OK);
    TEST_CHECK(content_of(document) != first);
    TEST_CHECK(blk_document_redo(document, NULL) == BLK_OK);
    TEST_CHECK(content_of(document) == third); // Nobody else did anything since then.
    TEST_CHECK(blk_document_author_set(document, NULL) == BLK_OK);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    TEST_CHECK(memory.alive == 0);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(test_only_what_the_person_wrote_is_undone),
        TEST_CASE(test_an_author_without_room_is_the_limit),
        TEST_CASE(test_any_answer_of_an_author_is_a_refusal),
        TEST_CASE(test_others_who_change_nothing_are_told)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
