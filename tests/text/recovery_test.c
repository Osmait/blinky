#include "text/recovery.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/document_check.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/room.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LINES 2000U
#define KEYS_TEXT_BYTES (1U << 20U)

static void lines_write(char *text, uint32_t count) {
    static const char line[] = "12345678\xC3\xB1";
    for (uint32_t at = 0; at < count * 10U; at += 1) text[at] = line[at % 10U];
}

// Half of the lines go away, so every block is half empty.
static bk_document *document_with_holes(app_memory *memory) {
    static char text[(LINES * 10U) + 1U];
    lines_write(text, LINES);
    bk_document *document = app_document(memory, text, 24000);
    for (uint32_t line = 0; line < LINES / 2U; line += 1) {
        app_edit(document, line * 10U, (line * 10U) + 10U, "");
    }
    return document;
}

static void a_whole_recovery_changes_no_letter(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = document_with_holes(&memory);
    TEST_CHECK(document->recovery.cycles > 0); // The edits made some by themselves.
    const uint64_t freed = document->blocks.freed_bytes;
    while (document->recovery.phase != BK_RECOVERY_NONE) {
        TEST_CHECK(bk_recovery_step(document));
        document_check(document);
    }
    while (bk_dying_step(document)) document_check(document);
    while (bk_recovery_start(document, false)) {
        const uint64_t cycles = document->recovery.cycles;
        while (document->recovery.cycles == cycles) {
            TEST_CHECK(bk_recovery_step(document));
            document_check(document);
        }
        (void)bk_blocks_collect(&document->blocks, UINT64_MAX, 100);
        if (bk_blocks_garbage(&document->blocks) < 4096) break;
    }
    TEST_CHECK(document->blocks.freed_bytes > freed);
    const bk_reader reader = bk_document_reader(document);
    static char expected[(LINES * 5U) + 1U];
    lines_write(expected, LINES / 2U);
    app_text_check(&reader, expected);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// An edit over the place where the recovery goes: what comes after must still be seen, and no
// letter cut. The place moves a little before the edit, so the edit is wide. Each length of the new
// text would leave a wrong place at another byte of a line, and one of them is inside a letter.
static void an_edit_over_the_place_of_the_recovery(void) {
    for (uint32_t step_count = 1; step_count < 60; step_count += 1) {
        app_memory memory = {.allocations = 0};
        bk_document *document = document_with_holes(&memory);
        while (document->recovery.phase != BK_RECOVERY_TEXT) {
            if (document->recovery.phase == BK_RECOVERY_NONE) {
                TEST_CHECK(bk_recovery_start(document, true));
            }
            TEST_CHECK(bk_recovery_step(document));
        }
        for (uint32_t step = 0; step < step_count; step += 1) {
            if (document->recovery.phase != BK_RECOVERY_TEXT) break;
            TEST_CHECK(bk_recovery_step(document));
        }
        const bk_reader reader = bk_document_reader(document);
        const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
        const uint32_t start = document->recovery.byte / 10U * 10U;
        const uint32_t end = start + 4000U < size ? start + 4000U : size;
        app_edit(document, start, end, &"aaaaaaaaa"[step_count % 10U]);
        document_check(document);
        for (uint32_t step = 0; step < 1000; step += 1) {
            if (document->recovery.phase == BK_RECOVERY_NONE) break;
            TEST_CHECK(bk_recovery_step(document));
        }
        document_check(document);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

// Each edit takes room that the recovery was going to use: what is left of the last block, or whole
// blocks.
static void edits_do_not_take_the_room_of_the_recovery(void) {
    static char text[8193];
    for (uint32_t part = 1; part < 12; part += 1) {
        app_memory memory = {.allocations = 0};
        bk_document *document = document_with_holes(&memory);
        for (uint32_t step = 0; step < 1000; step += 1) {
            uint32_t size = bk_blocks_tail_room(&document->blocks) * part / 4U;
            if (part >= 5) size = (part - 4U) * 1000U;
            (void)memset(text, 'a', size);
            text[size] = '\0';
            const uint32_t start = step * 10U % 2000U;
            app_edit(document, start, start + (size / 10U * 10U), text);
        }
        document_check(document);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

// Where the place of the recovery goes when something changes. It does not go round again, so what
// changed behind it has to be seen: a wrong place leaves text in a block that goes away.
static void the_place_follows_the_changes(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcdefgh", 4096);
    app_edit(document, 0, 1, "");
    app_edit(document, 3, 4, "");
    bk_recovery *recovery = &document->recovery;
    const bk_change change = {
        .start = {.of = {20}}, .end_old = {.of = {30}}, .end_new = {.of = {25}}};
    static const uint32_t places[][2] = {
        {0, 0}, {20, 20}, {21, 20}, {29, 20}, {30, 25}, {31, 26}, {90, 85}};
    for (uint32_t index = 0; index < sizeof(places) / sizeof(places[0]); index += 1) {
        *recovery = (bk_recovery){.phase = BK_RECOVERY_TEXT, .byte = places[index][0]};
        bk_recovery_follow(document, &change);
        TEST_CHECK(recovery->byte == places[index][1]);
    }
    // In the records, a change of the text only moves the place of the text.
    for (uint32_t index = 0; index < sizeof(places) / sizeof(places[0]); index += 1) {
        *recovery = (bk_recovery){
            .phase = BK_RECOVERY_RECORDS, .record = 1, .byte = 29, .text_byte = places[index][0]};
        bk_recovery_follow(document, &change);
        TEST_CHECK(recovery->byte == 29);
        TEST_CHECK(recovery->text_byte == places[index][1]);
    }
    // A record that changed is seen again, and so is what it left in the text.
    for (uint32_t record = 0; record < 2; record += 1) {
        *recovery = (bk_recovery){
            .phase = BK_RECOVERY_RECORDS, .record = 1, .byte = 29, .text_byte = 90};
        bk_recovery_follow_record(document, record, &change);
        TEST_CHECK(recovery->record == record);
        TEST_CHECK(recovery->byte == 0);
        TEST_CHECK(recovery->text_byte == 20);
    }
    *recovery = (bk_recovery){.phase = BK_RECOVERY_RECORDS, .record = 0, .byte = 29};
    bk_recovery_follow_record(document, 1, &change);
    TEST_CHECK(recovery->record == 0);
    TEST_CHECK(recovery->byte == 29);

    // A new record takes the place of the one that it was looking at, or of one before it.
    for (uint32_t record = 0; record < 2; record += 1) {
        *recovery = (bk_recovery){.phase = BK_RECOVERY_RECORDS, .record = 1, .byte = 29};
        bk_recovery_follow_added(document, record);
        TEST_CHECK(recovery->record == record);
        TEST_CHECK(recovery->byte == 0);
    }
    *recovery = (bk_recovery){.phase = BK_RECOVERY_RECORDS, .record = 0, .byte = 29};
    bk_recovery_follow_added(document, 1);
    TEST_CHECK(recovery->byte == 29);
    *recovery = (bk_recovery){.phase = BK_RECOVERY_RECORDS, .record = 1, .byte = 29};
    bk_recovery_follow_removed_first(document);
    TEST_CHECK(recovery->record == 0);
    TEST_CHECK(recovery->byte == 29);
    bk_recovery_follow_removed_first(document);
    TEST_CHECK(recovery->record == 0);
    TEST_CHECK(recovery->byte == 0);
    // In the text, the first record that changed is the one to go back to.
    *recovery = (bk_recovery){.phase = BK_RECOVERY_TEXT, .record = 2, .byte = 29};
    bk_recovery_follow_added(document, 1);
    TEST_CHECK(recovery->record == 1);
    TEST_CHECK(recovery->byte == 29);
    bk_recovery_follow_removed_first(document);
    TEST_CHECK(recovery->record == 0);
    TEST_CHECK(recovery->byte == 29);
    *recovery = (bk_recovery){.phase = BK_RECOVERY_TEXT, .record = 2, .byte = 29};
    bk_recovery_follow_record(document, 0, &change);
    TEST_CHECK(recovery->record == 0);
    TEST_CHECK(recovery->byte == 20);
    *recovery = (bk_recovery){.phase = BK_RECOVERY_NONE};
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void joining_gives_nodes_back(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "", 60000);
    for (uint32_t step = 0; step < 900; step += 1) app_edit(document, 0, 0, "ab");
    while (document->recovery.phase != BK_RECOVERY_NONE) TEST_CHECK(bk_recovery_step(document));
    const uint32_t free = document->nodes.count_free;
    TEST_CHECK(bk_recovery_start(document, true));
    while (document->recovery.phase != BK_RECOVERY_NONE) TEST_CHECK(bk_recovery_step(document));
    while (bk_dying_step(document)) {
    }
    bk_tree_nodes_reclaim(&document->nodes, 1000);
    TEST_CHECK(document->nodes.count_free > free);
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Somebody types each letter in another place, so pieces and nodes run out again and again. All
// that work has to be shared among the keys, and no one can wait for the rest.
static void no_key_waits_for_a_whole_recovery(void) {
    static char text[KEYS_TEXT_BYTES + 1U];
    (void)memset(text, 'a', KEYS_TEXT_BYTES);
    test_random random = {.state = 3};
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, KEYS_TEXT_BYTES / 8U * 9U);
    const bk_blocks *blocks = &document->blocks;
    uint64_t cycles = 0;
    for (uint32_t key = 0; key < 60000; key += 1) {
        const uint64_t written = blocks->written_bytes + blocks->freed_bytes;
        const uint32_t place = test_random_next(&random) % KEYS_TEXT_BYTES;
        app_edit(document, place, place + (key % 2U), key % 2U == 0 ? "b" : "");
        // Four steps when it is late, and each one copies 4 KiB at most.
        TEST_CHECK(blocks->written_bytes + blocks->freed_bytes - written <= (4U * 4096U) + 1U);
        cycles = document->recovery.cycles;
    }
    TEST_CHECK(cycles > 10);
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Pieces of other sizes go in random places of a text whose blocks are as small as they can be, so
// nodes are what runs out. One edit does not go over all of the text many times to win a few: the
// oldest undo has them.
static void an_edit_does_not_wait_for_many_recoveries(void) {
    static char text[KEYS_TEXT_BYTES + 1U];
    (void)memset(text, 'a', KEYS_TEXT_BYTES);
    static char piece[151];
    (void)memset(piece, 'b', 150);
    test_random random = {.state = 5};
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "", 4096);
    TEST_CHECK(
        bk_document_reserve(document, (uint64_t)KEYS_TEXT_BYTES + (KEYS_TEXT_BYTES / 8U)) == BK_OK);
    app_edit(document, 0, 0, text);
    uint64_t cycles_most = 0;
    for (uint32_t step = 0; step < 4000; step += 1) {
        const uint64_t cycles = document->recovery.cycles;
        const uint32_t start = test_random_next(&random) % (KEYS_TEXT_BYTES - 150U);
        const blk_edit edit = {
            .start = start, .end = start + 150U, .text = (const uint8_t *)piece, .text_bytes = 150};
        const bk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = true};
        bk_answer answer;
        TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
        const uint64_t more = document->recovery.cycles - cycles;
        if (more > cycles_most) cycles_most = more;
    }
    TEST_CHECK(document->recovery.cycles > 10);
    TEST_CHECK(cycles_most <= 2);
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void start_twice(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abc", 4096);
    (void)bk_recovery_start(document, true);
    (void)bk_recovery_start(document, true);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(start_twice, "phase == BK_RECOVERY_NONE");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_whole_recovery_changes_no_letter),
        TEST_CASE(an_edit_over_the_place_of_the_recovery),
        TEST_CASE(edits_do_not_take_the_room_of_the_recovery),
        TEST_CASE(the_place_follows_the_changes),
        TEST_CASE(joining_gives_nodes_back),
        TEST_CASE(no_key_waits_for_a_whole_recovery),
        TEST_CASE(an_edit_does_not_wait_for_many_recoveries),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
