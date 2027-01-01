// A document of the bridge: its room, its marks, its snapshots, its thread and its end.
#include "bridge/bridge.h"
#include "help.h"
#include "test.h"

#include <blinky.h>

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void edits_and_their_undo(void) {
    blk_bridge_document *document = document_of("\xC3\xB1 one", "c", BLK_BRIDGE_COUNTS_POINTS);
    enter(document);
    const blk_piece two = piece_of("two\xF0\x9F\x98\x80");
    blk_edit edits[] = {{.start = 0, .end = 1},
        {.start = 2, .end = 5, .text = two.text, .text_bytes = two.text_bytes}};
    TEST_CHECK(blk_bridge_document_edit(document, edits, 2) == BLK_OK);
    text_is(document, " two\xF0\x9F\x98\x80");
    blk_bridge_bytes changes = {.used = 0};
    TEST_CHECK(blk_bridge_document_changes(document, &changes) == BLK_OK);
    TEST_CHECK(changes.used == 2U * sizeof(blk_change));
    blk_bridge_bytes_free(&changes);
    TEST_CHECK(blk_bridge_document_undo(document, false) == BLK_OK);
    text_is(document, "\xC3\xB1 one");
    TEST_CHECK(blk_bridge_document_undo(document, false) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_bridge_document_undo(document, true) == BLK_OK);
    blk_edit past = {.start = 5, .end = 9};
    TEST_CHECK(blk_bridge_document_edit(document, &past, 1) == BLK_INVALID);
    text_is(document, " two\xF0\x9F\x98\x80");
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    memory_is_back();
}

// Many times what it was opened with.
static void it_grows_by_itself(void) {
    enum { STEP = 1U << 20U };
    static uint8_t much[STEP];
    (void)memset(much, 'a', sizeof(much));
    blk_bridge_document *document = document_of("", "c", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    for (uint32_t step = 0; step < 12U; step += 1) {
        blk_edit edit = {.text = much, .text_bytes = STEP};
        TEST_CHECK(blk_bridge_document_edit(document, &edit, 1) == BLK_OK);
    }
    const blk_bridge_text text = blk_bridge_document_text(document);
    TEST_CHECK(blk_text_end(text.text).byte == 12U * (uint64_t)STEP);
    // Without memory it says so, and the text is as it was.
    blk_bridge_memory_limit(blk_bridge_memory_taken());
    blk_result result = BLK_OK;
    for (uint32_t step = 0; step < 200U && result == BLK_OK; step += 1) {
        blk_edit edit = {.text = much, .text_bytes = STEP};
        result = blk_bridge_document_edit(document, &edit, 1);
    }
    blk_bridge_memory_limit(UINT64_MAX);
    TEST_CHECK(result == BLK_OUT_OF_MEMORY);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    memory_is_back();
}

// Each block that opening asks for may be the one that there is no memory for.
static void opening_without_memory_leaves_nothing(void) {
    blk_bridge_document *document = document_of("one", "c", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    const uint64_t before = blk_bridge_memory_taken();
    const blk_bridge_document_options options = {.text = piece_of("one"), .cursors_max = 100};
    // The limit goes up until all of it fits, in steps that are less than its smallest parts.
    uint64_t limit = 0;
    blk_result result = BLK_OUT_OF_MEMORY;
    while (result != BLK_OK) {
        blk_bridge_memory_limit(before + limit);
        result = blk_bridge_document_open(&options, &document);
        TEST_CHECK(result == BLK_OK || result == BLK_OUT_OF_MEMORY);
        TEST_CHECK(result == BLK_OK || blk_bridge_memory_taken() == before);
        limit = limit < 4096U ? limit + 64U : limit + limit / 16U;
    }
    blk_bridge_memory_limit(UINT64_MAX);
    blk_bridge_document_leave(document);
    memory_is_back();
}

static void marks_follow_the_text(void) {
    blk_bridge_document *document = document_of("\xC3\xB1 one", "c", BLK_BRIDGE_COUNTS_POINTS);
    enter(document);
    const blk_decoration_options options = {.size = sizeof(options),
        .start = 2,
        .end = 5,
        .decoration = {.look = 7, .paint = BLK_PAINT_BACK, .owner = 3}};
    blk_mark mark = {.index = 0};
    TEST_CHECK(blk_bridge_mark_add(document, &options, &mark) == BLK_OK);
    const blk_piece text = piece_of("\xF0\x9F\x98\x80");
    blk_edit edit = {.text = text.text, .text_bytes = text.text_bytes};
    TEST_CHECK(blk_bridge_document_edit(document, &edit, 1) == BLK_OK);
    blk_range places = {.start = 0};
    TEST_CHECK(blk_bridge_mark_get(document, mark, &places) == BLK_OK);
    TEST_CHECK(places.start == 3U && places.end == 6U);
    TEST_CHECK(blk_bridge_mark_remove(document, mark) == BLK_OK);
    TEST_CHECK(blk_bridge_mark_get(document, mark, &places) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_bridge_mark_add(document, &options, &mark) == BLK_OK);
    blk_bridge_marks_clear(document, 3);
    TEST_CHECK(blk_bridge_mark_remove(document, mark) == BLK_NOTHING_TO_DO);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

static void it_is_busy_while_something_is_alive(void) {
    blk_bridge_document *document = document_of("one", "c", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    blk_bridge_snapshot *snapshot = NULL;
    TEST_CHECK(blk_bridge_snapshot_take(document, &snapshot) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_BUSY);
    blk_bridge_snapshot_leave(snapshot);
    blk_bridge_editor *editor = editor_of(document);
    blk_bridge_view *view = view_of(editor);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_BUSY);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_BUSY);
    blk_bridge_view_close(view);
    TEST_CHECK(blk_bridge_editor_close(editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    memory_is_back();
}

typedef struct visit {
    blk_bridge_document *document;
    blk_bridge_snapshot *snapshot;
    blk_result entered;
    blk_result adopted;
    uint64_t snapshot_bytes;
} visit;

static void *visit_run(void *context) {
    visit *self = context;
    self->entered = blk_bridge_enter(self->document);
    // A snapshot is of any thread.
    const blk_bridge_text text = blk_bridge_snapshot_text(self->snapshot);
    self->snapshot_bytes = blk_text_end(text.text).byte;
    blk_bridge_snapshot_leave(self->snapshot);
    self->adopted = blk_bridge_document_adopt(self->document);
    if (self->adopted == BLK_OK && blk_bridge_enter(self->document) == BLK_OK) {
        text_is(self->document, "one two");
        blk_bridge_exit(self->document);
    }
    return NULL;
}

static visit visit_from_another_thread(blk_bridge_document *document) {
    visit self = {.document = document};
    TEST_CHECK(blk_bridge_snapshot_take(document, &self.snapshot) == BLK_OK);
    const blk_piece more = piece_of(" two");
    blk_edit edit = {.start = 3, .end = 3, .text = more.text, .text_bytes = more.text_bytes};
    TEST_CHECK(blk_bridge_document_edit(document, &edit, 1) == BLK_OK);
    return self;
}

static void another_thread_is_refused(void) {
    blk_bridge_document *document = document_of("one", "c", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    visit self = visit_from_another_thread(document);
    // Another header of libc gives this type before `pthread.h` does.
    // NOLINTNEXTLINE(misc-include-cleaner)
    pthread_t thread;
    // While somebody is inside, nobody takes it.
    TEST_CHECK(pthread_create(&thread, NULL, visit_run, &self) == 0);
    TEST_CHECK(pthread_join(thread, NULL) == 0);
    TEST_CHECK(self.entered == BLK_BRIDGE_OTHER_THREAD && self.adopted == BLK_BUSY);
    TEST_CHECK(self.snapshot_bytes == 3U);
    TEST_CHECK(blk_bridge_document_undo(document, false) == BLK_OK);
    self = visit_from_another_thread(document);
    blk_bridge_exit(document);
    TEST_CHECK(pthread_create(&thread, NULL, visit_run, &self) == 0);
    TEST_CHECK(pthread_join(thread, NULL) == 0);
    TEST_CHECK(self.entered == BLK_BRIDGE_OTHER_THREAD && self.adopted == BLK_OK);
    TEST_CHECK(blk_bridge_enter(document) == BLK_BRIDGE_OTHER_THREAD);
    TEST_CHECK(blk_bridge_document_adopt(document) == BLK_OK);
    enter(document);
    TEST_CHECK(blk_bridge_enter(document) == BLK_BUSY);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    memory_is_back();
}

typedef struct writer {
    blk_bridge_document *document;
    blk_bridge_editor *editor;
    uint32_t refused;
} writer;

#define WRITERS 4U
#define WRITTEN 300U // Of each one.

static void *writer_run(void *context) {
    writer *self = context;
    for (uint32_t written = 0; written < WRITTEN;) {
        const blk_result result = blk_bridge_enter(self->document);
        TEST_CHECK(result == BLK_OK || result == BLK_BUSY);
        if (result == BLK_BUSY) {
            self->refused += 1U;
            continue;
        }
        TEST_CHECK(run(self->editor, BLK_DO_TYPE, "x") == BLK_OK);
        TEST_CHECK(blk_bridge_enter(self->document) == BLK_BUSY);
        blk_bridge_exit(self->document);
        written += 1U;
    }
    return NULL;
}

// No thread is the one of the document, and nothing that they write at once is lost.
static void any_thread_one_at_a_time(void) {
    blk_bridge_document *document = shared_document_of("", "c", BLK_BRIDGE_COUNTS_BYTES);
    enter(document);
    writer writers[WRITERS] = {{.document = document, .editor = editor_of(document)}};
    // As in `another_thread_is_refused`.
    // NOLINTNEXTLINE(misc-include-cleaner)
    pthread_t threads[WRITERS];
    for (uint32_t index = 1; index < WRITERS; index += 1) writers[index] = writers[0];
    for (uint32_t index = 0; index < WRITERS; index += 1) {
        TEST_CHECK(pthread_create(&threads[index], NULL, writer_run, &writers[index]) == 0);
    }
    // Until here all of them are refused, as this one is inside.
    blk_bridge_exit(document);
    for (uint32_t index = 0; index < WRITERS; index += 1) {
        TEST_CHECK(pthread_join(threads[index], NULL) == 0);
    }
    enter(document);
    const blk_bridge_text text = blk_bridge_document_text(document);
    TEST_CHECK(blk_text_end(text.text).byte == (uint64_t)WRITERS * WRITTEN);
    TEST_CHECK(blk_bridge_editor_close(writers[0].editor) == BLK_OK);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
    memory_is_back();
}

static void a_file_that_is_not_utf8(void) {
    blk_bridge_document *document = document_of(
        "a\xFF\r\nb\r\n", "plaintext", BLK_BRIDGE_COUNTS_POINTS);
    enter(document);
    TEST_CHECK(blk_bridge_document_replaced_invalid(document));
    text_is(document, "a\xEF\xBF\xBD\nb\n");
    const blk_document_info info = blk_bridge_document_info(document);
    TEST_CHECK(info.newline == BLK_NEWLINE_CRLF);
    const blk_bridge_text text = blk_bridge_document_text(document);
    blk_bridge_bytes file = {.used = 0};
    TEST_CHECK(blk_bridge_text_save(&text, info.newline, true, &file) == BLK_OK);
    const char expected[] = "\xEF\xBB\xBF"
                            "a\xEF\xBF\xBD\r\nb\r\n";
    TEST_CHECK(file.used == sizeof(expected) - 1U);
    TEST_CHECK(memcmp(file.items, expected, sizeof(expected) - 1U) == 0);
    blk_bridge_bytes_free(&file);
    TEST_CHECK(blk_bridge_document_newline_set(document, BLK_NEWLINE_LF) == BLK_OK);
    TEST_CHECK(blk_bridge_document_newline_set(document, BLK_NEWLINE_LF) == BLK_OK);
    TEST_CHECK(blk_bridge_document_info(document).newline == BLK_NEWLINE_LF);
    TEST_CHECK(blk_bridge_document_close(document) == BLK_OK);
}

static void languages_have_names(void) {
    TEST_CHECK(blk_bridge_languages_count() > 80U);
    const uint32_t rust = blk_bridge_language_of_file(piece_of("src/main.rs"), piece_of(""));
    TEST_CHECK(rust == blk_bridge_language_find(piece_of("rust")) && rust != BLK_LANGUAGE_UNKNOWN);
    TEST_CHECK(blk_bridge_language_name(rust).text_bytes == 4U);
    TEST_CHECK(blk_bridge_language_find(piece_of("nothing")) == BLK_LANGUAGE_UNKNOWN);
    const blk_piece none = blk_bridge_language_name(BLK_LANGUAGE_UNKNOWN);
    TEST_CHECK(none.text_bytes == strlen("plaintext"));
    TEST_CHECK(memcmp(none.text, "plaintext", strlen("plaintext")) == 0);
}

int main(void) {
    const test_case cases[] = {TEST_CASE(edits_and_their_undo), TEST_CASE(it_grows_by_itself),
        TEST_CASE(opening_without_memory_leaves_nothing), TEST_CASE(marks_follow_the_text),
        TEST_CASE(it_is_busy_while_something_is_alive), TEST_CASE(another_thread_is_refused),
        TEST_CASE(any_thread_one_at_a_time), TEST_CASE(a_file_that_is_not_utf8),
        TEST_CASE(languages_have_names)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
