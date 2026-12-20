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

static ed_result add(ed_document *document, uint32_t size, bool forgets, ed_answer *answer) {
    static uint8_t text[4096];
    for (uint32_t at = 0; at < sizeof(text); at += 1) text[at] = 'a';
    TEST_CHECK(size <= sizeof(text));
    const ed_edit edit = {.text = text, .text_bytes = size};
    const ed_edit_batch batch = {.edits = &edit, .count = 1, .forgets = forgets};
    return ed_document_edit(document, &batch, answer);
}

// Section 4 of the plan: what happens when the text and its undo are full.
static void a_full_document_says_what_is_missing(void) {
    app_memory memory = {.allocations = 0};
    ed_document *document = app_document(&memory, "", 4096);
    ed_answer answer;
    TEST_CHECK(add(document, 3000, false, &answer) == ED_OK);
    TEST_CHECK(!answer.is_almost_full);
    TEST_CHECK(add(document, 500, false, &answer) == ED_OK);
    TEST_CHECK(answer.is_almost_full);
    app_edit(document, 0, 1000, ""); // The undo holds it now.

    TEST_CHECK(add(document, 596, false, &answer) == ED_OK);
    TEST_CHECK(add(document, 1, false, &answer) == ED_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes == 1);
    TEST_CHECK(answer.forgotten_records == 0);
    // A key forgets the oldest undo, and says so.
    TEST_CHECK(add(document, 1, true, &answer) == ED_OK);
    TEST_CHECK(answer.forgotten_records > 0);
    // The text alone does not fit, and then not even a key enters.
    TEST_CHECK(add(document, 1000, true, &answer) == ED_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes == 1);
    TEST_CHECK(ed_document_reserve(document, 65536) == ED_OK);
    TEST_CHECK(add(document, 1000, true, &answer) == ED_OK);
    document_check(document);
    TEST_CHECK(ed_document_destroy(document) == ED_OK);
}

static void a_snapshot_that_nobody_releases_stops_the_edits(void) {
    app_memory memory = {.allocations = 0};
    ed_document *document = app_document(&memory, "abc", 4096);
    ed_snapshot *snapshot = NULL;
    ed_answer answer;
    ed_result result = ED_OK;
    for (uint32_t step = 0; step < 100000 && result == ED_OK; step += 1) {
        // One in each version, and only the first one is kept.
        ed_snapshot *next = ed_snapshot_take(document);
        TEST_CHECK(next != NULL);
        if (snapshot == NULL) {
            snapshot = next;
        } else {
            ed_snapshot_release(next);
        }
        const ed_edit edit = {.end = 3, .text = (const uint8_t *)"xyz", .text_bytes = 3};
        const ed_edit_batch batch = {.edits = &edit, .count = 1, .forgets = true};
        result = ed_document_edit(document, &batch, &answer);
    }
    TEST_CHECK(result == ED_SNAPSHOT_HOLDS_MEMORY);
    document_check(document);
    ed_snapshot_release(snapshot);
    app_edit(document, 0, 3, "end");
    const ed_reader reader = ed_document_reader(document);
    app_text_check(&reader, "end");
    TEST_CHECK(ed_document_destroy(document) == ED_OK);
}

// With a snapshot, the nodes of both versions are alive at once.
static void a_batch_next_to_a_snapshot_has_nodes_or_is_refused(void) {
    uint32_t refused = 0;
    for (uint32_t pieces = 1; pieces < 400; pieces += 3) {
        app_memory memory = {.allocations = 0};
        ed_document *document = app_document(&memory, "", 4096);
        for (uint32_t at = 0; at < pieces; at += 1)
            app_edit(document, 0, 0, at % 2U == 0 ? "a" : "b");
        ed_snapshot *snapshot = ed_snapshot_take(document);
        ed_edit edits[90];
        uint32_t count = 0;
        for (uint32_t at = 0; at < pieces && count < 90; at += 1 + (pieces / 90U)) {
            edits[count] = (ed_edit){
                .start = at, .end = at, .text = (const uint8_t *)"x", .text_bytes = 1};
            count += 1;
        }
        const ed_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
        ed_answer answer;
        const ed_result result = ed_document_edit(document, &batch, &answer);
        TEST_CHECK(result == ED_OK || result == ED_SNAPSHOT_HOLDS_MEMORY);
        refused += result == ED_OK ? 0U : 1U;
        document_check(document);
        ed_snapshot_release(snapshot);
        TEST_CHECK(ed_document_destroy(document) == ED_OK);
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
