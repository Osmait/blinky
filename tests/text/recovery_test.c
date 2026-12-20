#include "text/recovery.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/document_check.h"
#include "text/reader.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LINES 2000U

static void lines_write(char *text, uint32_t count) {
    static const char line[] = "12345678\xC3\xB1";
    for (uint32_t at = 0; at < count * 10U; at += 1) text[at] = line[at % 10U];
}

// Half of the lines go away, so every block is half empty.
static ed_document *document_with_holes(app_memory *memory) {
    static char text[(LINES * 10U) + 1U];
    lines_write(text, LINES);
    ed_document *document = app_document(memory, text, 24000);
    for (uint32_t line = 0; line < LINES / 2U; line += 1) {
        app_edit(document, line * 10U, (line * 10U) + 10U, "");
    }
    return document;
}

static void a_whole_recovery_changes_no_letter(void) {
    app_memory memory = {.allocations = 0};
    ed_document *document = document_with_holes(&memory);
    TEST_CHECK(document->recovery.cycles > 0); // The edits made some by themselves.
    const uint64_t freed = document->blocks.freed_bytes;
    while (document->recovery.phase != ED_RECOVERY_NONE) {
        TEST_CHECK(ed_recovery_step(document));
        document_check(document);
    }
    while (ed_dying_step(document)) document_check(document);
    while (ed_recovery_start(document, false)) {
        const uint64_t cycles = document->recovery.cycles;
        while (document->recovery.cycles == cycles) {
            TEST_CHECK(ed_recovery_step(document));
            document_check(document);
        }
        (void)ed_blocks_collect(&document->blocks, UINT64_MAX, 100);
        if (ed_blocks_garbage(&document->blocks) < 4096) break;
    }
    TEST_CHECK(document->blocks.freed_bytes > freed);
    const ed_reader reader = ed_document_reader(document);
    static char expected[(LINES * 5U) + 1U];
    lines_write(expected, LINES / 2U);
    app_text_check(&reader, expected);
    TEST_CHECK(ed_document_destroy(document) == ED_OK);
}

// An edit over the place where the recovery goes: what comes after must still be seen, and no
// letter cut. The place itself moves a little before the edit, so the edit is wide.
static void an_edit_over_the_place_of_the_recovery(void) {
    for (uint32_t step_count = 1; step_count < 40; step_count += 1) {
        app_memory memory = {.allocations = 0};
        ed_document *document = document_with_holes(&memory);
        while (document->recovery.phase != ED_RECOVERY_TEXT) {
            if (document->recovery.phase == ED_RECOVERY_NONE) {
                TEST_CHECK(ed_recovery_start(document, true));
            }
            TEST_CHECK(ed_recovery_step(document));
        }
        for (uint32_t step = 0; step < step_count; step += 1) {
            if (document->recovery.phase != ED_RECOVERY_TEXT) break;
            TEST_CHECK(ed_recovery_step(document));
        }
        const ed_reader reader = ed_document_reader(document);
        const uint32_t size = ed_reader_end(&reader).of[ED_SUM_BYTES];
        const uint32_t start = document->recovery.byte / 10U * 10U;
        const uint32_t end = start + 4000U < size ? start + 4000U : size;
        app_edit(document, start, end, step_count % 2U == 0 ? "" : "\xF0\x9F\x98\x80");
        document_check(document);
        for (uint32_t step = 0; step < 1000; step += 1) {
            if (document->recovery.phase == ED_RECOVERY_NONE) break;
            TEST_CHECK(ed_recovery_step(document));
        }
        document_check(document);
        TEST_CHECK(ed_document_destroy(document) == ED_OK);
    }
}

// Each edit fits in the last block, and takes the room that the recovery was going to use.
static void edits_do_not_take_the_room_of_the_recovery(void) {
    static char text[1025];
    for (uint32_t part = 1; part < 5; part += 1) {
        app_memory memory = {.allocations = 0};
        ed_document *document = document_with_holes(&memory);
        for (uint32_t step = 0; step < 4000; step += 1) {
            const uint32_t size = ed_blocks_tail_room(&document->blocks) * part / 4U;
            (void)memset(text, 'a', size);
            text[size] = '\0';
            const uint32_t start = step * 10U % 5000U;
            app_edit(document, start, start + (size / 10U * 10U), text);
        }
        document_check(document);
        TEST_CHECK(ed_document_destroy(document) == ED_OK);
    }
}

static void joining_gives_nodes_back(void) {
    app_memory memory = {.allocations = 0};
    ed_document *document = app_document(&memory, "", 60000);
    for (uint32_t step = 0; step < 900; step += 1) app_edit(document, 0, 0, "ab");
    while (document->recovery.phase != ED_RECOVERY_NONE) TEST_CHECK(ed_recovery_step(document));
    const uint32_t free = document->nodes.count_free;
    TEST_CHECK(ed_recovery_start(document, true));
    while (document->recovery.phase != ED_RECOVERY_NONE) TEST_CHECK(ed_recovery_step(document));
    while (ed_dying_step(document)) {
    }
    ed_tree_nodes_reclaim(&document->nodes, 1000);
    TEST_CHECK(document->nodes.count_free > free);
    document_check(document);
    TEST_CHECK(ed_document_destroy(document) == ED_OK);
}

static void start_twice(void) {
    app_memory memory = {.allocations = 0};
    ed_document *document = app_document(&memory, "abc", 4096);
    (void)ed_recovery_start(document, true);
    (void)ed_recovery_start(document, true);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(start_twice, "phase == ED_RECOVERY_NONE");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_whole_recovery_changes_no_letter),
        TEST_CASE(an_edit_over_the_place_of_the_recovery),
        TEST_CASE(edits_do_not_take_the_room_of_the_recovery),
        TEST_CASE(joining_gives_nodes_back),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
