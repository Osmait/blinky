#include "text/room.h"

#include "blinky.h"

#include "base/result.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/document_check.h"
#include "text/edit.h"
#include "text/history.h"
#include "text/reader.h"
#include "text/snapshot.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bk_result add(bk_document *document, uint32_t size, bool forgets, bk_answer *answer) {
    static uint8_t text[4096];
    for (uint32_t at = 0; at < sizeof(text); at += 1) text[at] = 'a';
    TEST_CHECK(size <= sizeof(text));
    const blk_edit edit = {.text = text, .text_bytes = size};
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = forgets};
    return bk_document_edit(document, &batch, answer);
}

// Section 4 of the plan: what happens when the text and its undo are full.
static void a_full_document_says_what_is_missing(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "", 4096);
    bk_answer answer;
    TEST_CHECK(add(document, 3000, false, &answer) == BK_OK);
    TEST_CHECK(!answer.is_almost_full);
    TEST_CHECK(add(document, 500, false, &answer) == BK_OK);
    TEST_CHECK(answer.is_almost_full);
    app_edit(document, 0, 1000, ""); // The undo holds it now.

    TEST_CHECK(add(document, 596, false, &answer) == BK_OK);
    TEST_CHECK(add(document, 1, false, &answer) == BK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes == 65536);
    TEST_CHECK(answer.forgotten_records == 0);
    // A key forgets the oldest undo, and says so.
    TEST_CHECK(add(document, 1, true, &answer) == BK_OK);
    TEST_CHECK(answer.forgotten_records > 0);
    // The text alone does not fit, and then not even a key enters.
    TEST_CHECK(add(document, 1000, true, &answer) == BK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes == 65536);
    TEST_CHECK(bk_document_reserve(document, answer.missing_bytes) == BK_OK);
    TEST_CHECK(add(document, 1000, true, &answer) == BK_OK);
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// A group with many edits in a small text needs nodes and not bytes: its undo a few, and its redo
// one for each edit. Without room for both, the text of before comes back and redo is what goes
// away.
static void undo_is_worth_more_than_redo(void) {
    for (uint32_t has_room = 0; has_room < 2; has_room += 1) {
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, "", 1024);
        bk_answer answer;
        for (uint32_t key = 0; key < 45; key += 1) {
            // At the start and in the middle, so that no edit goes on from another.
            const blk_edit edits[] = {{.text = (const uint8_t *)"aa", .text_bytes = 2},
                {.start = key, .end = key, .text = (const uint8_t *)"bb", .text_bytes = 2}};
            const bk_edit_batch batch = {
                .edits = edits, .count = 2, .continues = key > 0, .forgets = true};
            TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
            TEST_CHECK(answer.forgotten_records == 0);
        }
        if (has_room == 1) TEST_CHECK(bk_document_reserve(document, 1U << 20U) == BK_OK);
        TEST_CHECK(document->history.undo_count == 90);
        TEST_CHECK(bk_document_undo_room(document, true, &answer) == BK_NOTHING_TO_DO);
        const bk_result room = bk_document_undo_room(document, false, &answer);
        TEST_CHECK(room == (has_room == 1 ? BK_OK : BK_LIMIT_REACHED));
        TEST_CHECK((answer.missing_bytes > 0) == (has_room == 0));
        TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
        document_check(document);
        const bk_reader reader = bk_document_reader(document);
        app_text_check(&reader, "");
        TEST_CHECK(answer.missing_bytes == 0);
        TEST_CHECK(answer.forgotten_records == (has_room == 1 ? 0U : 90U));
        const bk_result again = bk_document_redo(document, &answer);
        TEST_CHECK(again == (has_room == 1 ? BK_OK : BK_NOTHING_TO_DO));
        app_edit(document, 0, 0, "x");
        document_check(document);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

static void a_snapshot_that_nobody_releases_stops_the_edits(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abc", 4096);
    bk_snapshot *snapshot = NULL;
    bk_answer answer;
    bk_result result = BK_OK;
    for (uint32_t step = 0; step < 100000 && result == BK_OK; step += 1) {
        // One in each version, and only the first one is kept.
        bk_snapshot *next = bk_snapshot_take(document);
        TEST_CHECK(next != NULL);
        if (snapshot == NULL) {
            snapshot = next;
        } else {
            bk_snapshot_release(next);
        }
        const blk_edit edit = {.end = 3, .text = (const uint8_t *)"xyz", .text_bytes = 3};
        const bk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = true};
        result = bk_document_edit(document, &batch, &answer);
    }
    TEST_CHECK(result == BK_SNAPSHOT_HOLDS_MEMORY);
    document_check(document);
    bk_snapshot_release(snapshot);
    app_edit(document, 0, 3, "end");
    const bk_reader reader = bk_document_reader(document);
    app_text_check(&reader, "end");
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// With a snapshot, the nodes of both versions are alive at once.
static void a_batch_next_to_a_snapshot_has_nodes_or_is_refused(void) {
    uint32_t refused = 0;
    for (uint32_t pieces = 1; pieces < 400; pieces += 3) {
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, "", 4096);
        for (uint32_t at = 0; at < pieces; at += 1)
            app_edit(document, 0, 0, at % 2U == 0 ? "a" : "b");
        bk_snapshot *snapshot = bk_snapshot_take(document);
        blk_edit edits[90];
        uint32_t count = 0;
        for (uint32_t at = 0; at < pieces && count < 90; at += 1 + (pieces / 90U)) {
            edits[count] = (blk_edit){
                .start = at, .end = at, .text = (const uint8_t *)"x", .text_bytes = 1};
            count += 1;
        }
        const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
        bk_answer answer;
        const bk_result result = bk_document_edit(document, &batch, &answer);
        refused += result == BK_SNAPSHOT_HOLDS_MEMORY ? 1U : 0U;
        document_check(document);
        bk_snapshot_release(snapshot);
        // Without it there are nodes, or the answer said that it was not the reason.
        if (result != BK_OK) {
            const bk_result alone = bk_document_edit(document, &batch, &answer);
            TEST_CHECK(alone == (result == BK_LIMIT_REACHED ? BK_LIMIT_REACHED : BK_OK));
        }
        document_check(document);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
    TEST_CHECK(refused > 0);
    TEST_CHECK(refused < 133);
}

static void history_is(const bk_document *document, uint32_t undo, uint32_t redo) {
    TEST_CHECK(document->history.undo_count == undo);
    TEST_CHECK(document->history.redo_end == undo + redo);
}

// To forget something for nothing would be the worst of both.
static void what_does_not_fit_forgets_nothing(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "", 4096);
    bk_answer answer;
    for (uint32_t step = 0; step < 5; step += 1) {
        TEST_CHECK(add(document, 100, true, &answer) == BK_OK);
        bk_document_group_close(document);
    }
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    history_is(document, 4, 1);
    static uint8_t large[8192];
    for (uint32_t at = 0; at < sizeof(large); at += 1) large[at] = 'b';
    const blk_edit edit = {.text = large, .text_bytes = sizeof(large)};
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = true};
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_LIMIT_REACHED);
    TEST_CHECK(answer.forgotten_records == 0);
    history_is(document, 4, 1);

    // The same because of the nodes: thousands of edits that leave a tree each one.
    static blk_edit edits[90];
    for (uint32_t index = 0; index < 90; index += 1) {
        edits[index] = (blk_edit){.start = 4ULL * index,
            .end = 4ULL * index + 3U,
            .text = (const uint8_t *)"xy",
            .text_bytes = 2};
    }
    const bk_edit_batch many = {.edits = edits, .count = 90, .forgets = true};
    TEST_CHECK(bk_document_edit(document, &many, &answer) == BK_LIMIT_REACHED);
    TEST_CHECK(answer.forgotten_records == 0);
    history_is(document, 4, 1);
    TEST_CHECK(bk_document_reserve(document, answer.missing_bytes) == BK_OK);
    TEST_CHECK(bk_document_edit(document, &many, &answer) == BK_OK);
    document_check(document);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// Who waits for a snapshot must get something for it.
static void a_snapshot_is_only_to_blame_when_it_is(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "", 4096);
    bk_answer answer;
    TEST_CHECK(add(document, 400, true, &answer) == BK_OK);
    bk_snapshot *snapshot = bk_snapshot_take(document);
    static blk_edit edits[90];
    for (uint32_t index = 0; index < 90; index += 1) {
        edits[index] = (blk_edit){.start = 4ULL * index,
            .end = 4ULL * index + 3U,
            .text = (const uint8_t *)"xy",
            .text_bytes = 2};
    }
    const bk_edit_batch many = {.edits = edits, .count = 90, .forgets = true};
    TEST_CHECK(bk_document_edit(document, &many, &answer) == BK_LIMIT_REACHED);
    const uint64_t missing = answer.missing_bytes;
    bk_snapshot_release(snapshot);
    TEST_CHECK(bk_document_edit(document, &many, &answer) == BK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes <= missing);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// There are few regions, so what is missing grows with the document.
static void a_document_grows_by_what_it_asks(void) {
    static uint8_t piece[1U << 20U];
    for (uint32_t at = 0; at < sizeof(piece); at += 1) piece[at] = 'a';
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "", 65536);
    uint32_t reserves = 0;
    for (uint32_t step = 0; step < 64; step += 1) {
        const blk_edit edit = {.text = piece, .text_bytes = sizeof(piece)};
        const bk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = true};
        bk_answer answer;
        if (bk_document_edit(document, &batch, &answer) == BK_OK) continue;
        TEST_CHECK(bk_document_reserve(document, answer.missing_bytes) == BK_OK);
        reserves += 1;
        TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
    }
    TEST_CHECK(reserves > 3);
    TEST_CHECK(reserves < 16);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_full_document_says_what_is_missing),
        TEST_CASE(undo_is_worth_more_than_redo),
        TEST_CASE(a_batch_next_to_a_snapshot_has_nodes_or_is_refused),
        TEST_CASE(a_snapshot_that_nobody_releases_stops_the_edits),
        TEST_CASE(what_does_not_fit_forgets_nothing),
        TEST_CASE(a_snapshot_is_only_to_blame_when_it_is),
        TEST_CASE(a_document_grows_by_what_it_asks),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
