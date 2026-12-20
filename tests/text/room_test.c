#include "text/room.h"

#include "base/result.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/document_check.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/snapshot.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static blk_result add(blk_document *document, uint32_t size, bool forgets, blk_answer *answer) {
    static uint8_t text[4096];
    for (uint32_t at = 0; at < sizeof(text); at += 1) text[at] = 'a';
    TEST_CHECK(size <= sizeof(text));
    const blk_edit edit = {.text = text, .text_bytes = size};
    const blk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = forgets};
    return blk_document_edit(document, &batch, answer);
}

// Section 4 of the plan: what happens when the text and its undo are full.
static void a_full_document_says_what_is_missing(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = app_document(&memory, "", 4096);
    blk_answer answer;
    TEST_CHECK(add(document, 3000, false, &answer) == BLK_OK);
    TEST_CHECK(!answer.is_almost_full);
    TEST_CHECK(add(document, 500, false, &answer) == BLK_OK);
    TEST_CHECK(answer.is_almost_full);
    app_edit(document, 0, 1000, ""); // The undo holds it now.

    TEST_CHECK(add(document, 596, false, &answer) == BLK_OK);
    TEST_CHECK(add(document, 1, false, &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes == 1);
    TEST_CHECK(answer.forgotten_records == 0);
    // A key forgets the oldest undo, and says so.
    TEST_CHECK(add(document, 1, true, &answer) == BLK_OK);
    TEST_CHECK(answer.forgotten_records > 0);
    // The text alone does not fit, and then not even a key enters.
    TEST_CHECK(add(document, 1000, true, &answer) == BLK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes == 1);
    TEST_CHECK(blk_document_reserve(document, 65536) == BLK_OK);
    TEST_CHECK(add(document, 1000, true, &answer) == BLK_OK);
    document_check(document);
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

static void a_snapshot_that_nobody_releases_stops_the_edits(void) {
    app_memory memory = {.allocations = 0};
    blk_document *document = app_document(&memory, "abc", 4096);
    blk_snapshot *snapshot = NULL;
    blk_answer answer;
    blk_result result = BLK_OK;
    for (uint32_t step = 0; step < 100000 && result == BLK_OK; step += 1) {
        // One in each version, and only the first one is kept.
        blk_snapshot *next = blk_snapshot_take(document);
        TEST_CHECK(next != NULL);
        if (snapshot == NULL) {
            snapshot = next;
        } else {
            blk_snapshot_release(next);
        }
        const blk_edit edit = {.end = 3, .text = (const uint8_t *)"xyz", .text_bytes = 3};
        const blk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = true};
        result = blk_document_edit(document, &batch, &answer);
    }
    TEST_CHECK(result == BLK_SNAPSHOT_HOLDS_MEMORY);
    document_check(document);
    blk_snapshot_release(snapshot);
    app_edit(document, 0, 3, "end");
    const blk_reader reader = blk_document_reader(document);
    app_text_check(&reader, "end");
    TEST_CHECK(blk_document_destroy(document) == BLK_OK);
}

// With a snapshot, the nodes of both versions are alive at once.
static void a_batch_next_to_a_snapshot_has_nodes_or_is_refused(void) {
    uint32_t refused = 0;
    for (uint32_t pieces = 1; pieces < 400; pieces += 3) {
        app_memory memory = {.allocations = 0};
        blk_document *document = app_document(&memory, "", 4096);
        for (uint32_t at = 0; at < pieces; at += 1)
            app_edit(document, 0, 0, at % 2U == 0 ? "a" : "b");
        blk_snapshot *snapshot = blk_snapshot_take(document);
        blk_edit edits[90];
        uint32_t count = 0;
        for (uint32_t at = 0; at < pieces && count < 90; at += 1 + (pieces / 90U)) {
            edits[count] = (blk_edit){
                .start = at, .end = at, .text = (const uint8_t *)"x", .text_bytes = 1};
            count += 1;
        }
        const blk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
        blk_answer answer;
        const blk_result result = blk_document_edit(document, &batch, &answer);
        TEST_CHECK(result == BLK_OK || result == BLK_SNAPSHOT_HOLDS_MEMORY);
        refused += result == BLK_OK ? 0U : 1U;
        document_check(document);
        blk_snapshot_release(snapshot);
        TEST_CHECK(blk_document_destroy(document) == BLK_OK);
    }
    TEST_CHECK(refused > 0);
    TEST_CHECK(refused < 133);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_full_document_says_what_is_missing),
        TEST_CASE(a_batch_next_to_a_snapshot_has_nodes_or_is_refused),
        TEST_CASE(a_snapshot_that_nobody_releases_stops_the_edits),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
