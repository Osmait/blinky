// What a long step of undo needs, with random documents that are almost full. A person holds a key
// or plays a macro, and each command goes on with the step until one does not fit.
#include "text/room.h"

#include "base/result.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/document_check.h"
#include "text/edit.h"
#include "text/history.h"
#include "text/reader.h"
#include "text/snapshot.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TEXT_BYTES_MAX 100000U
#define EDITS_MAX 40U
#define MORE_MAX 256U
#define STEP_EDITS_MAX 1800U

static uint32_t any(test_random *random, uint32_t end) {
    TEST_CHECK(end > 0);
    return test_random_next(random) % end;
}

// Lines of 41 bytes.
static bk_document *document_of(
    app_memory *memory, uint32_t text_bytes, uint32_t text_bytes_max, uint32_t edits_max) {
    static uint8_t text[TEXT_BYTES_MAX];
    TEST_CHECK(text_bytes <= TEXT_BYTES_MAX);
    for (uint32_t at = 0; at < text_bytes; at += 1) text[at] = at % 41U == 40U ? '\n' : 'a';
    const bk_document_options options = {.allocator = app_allocator(memory),
        .limits = {.text_bytes_max = text_bytes_max,
            .undo_records_max = 65536,
            .edits_max = edits_max,
            .anchors_max = 256},
        .text = text,
        .text_bytes = text_bytes};
    bk_document *document = NULL;
    TEST_CHECK(bk_document_create(&options, &document) == BK_OK);
    return document;
}

static uint32_t size_of(const bk_document *document) {
    const bk_reader reader = bk_document_reader(document);
    return bk_reader_end(&reader).of[BK_SUM_BYTES];
}

// An edit after a byte, that takes out some bytes, or writes some, or both.
static blk_edit any_edit(test_random *random, uint32_t start, uint32_t end) {
    static const uint8_t letters[] = "wwwwwwwwwwww";
    const uint32_t left = end - start;
    uint32_t removed = any(random, 3) == 0 ? 0 : any(random, 20);
    if (removed > left) removed = left;
    const uint32_t written = removed == 0 ? 1U + any(random, 8) : any(random, 8);
    return (blk_edit){
        .start = start, .end = start + removed, .text = letters, .text_bytes = written};
}

// Single edits go on with one step until one does not fit. Then the step is undone (#256).
static void step_is_undone(uint32_t seed) {
    test_random random = {.state = seed};
    app_memory memory = {.allocations = 0};
    const uint32_t size = 50000U + any(&random, 50000);
    const uint32_t size_max = size + any(&random, size);
    bk_document *document = document_of(&memory, size, size_max, 1);
    bk_answer answer;
    bk_result result = BK_OK;
    uint32_t edits = 0;
    while (result == BK_OK) {
        const uint32_t end = size_of(document);
        const blk_edit edit = any_edit(&random, any(&random, end), end);
        const bk_edit_batch batch = {.edits = &edit, .count = 1, .continues = edits > 0};
        result = bk_document_edit(document, &batch, &answer);
        if (result == BK_OK) edits += 1;
    }
    TEST_CHECK(result == BK_LIMIT_REACHED);
    TEST_CHECK(edits > 0);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    TEST_CHECK(size_of(document) == size);
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void a_step_that_was_written_is_undone(void) {
    for (uint32_t seed = 1; seed < 20; seed += 1) step_is_undone(seed);
}

// Some commands of their own, each one with some edits.
static void commands_make(bk_document *document, test_random *random, uint32_t edits_max) {
    for (uint32_t command = 5U + any(random, 60); command > 0; command -= 1) {
        blk_edit edits[EDITS_MAX];
        const uint32_t wanted = 1U + any(random, edits_max);
        const uint32_t end = size_of(document);
        uint32_t count = 0;
        uint32_t at = any(random, (2U * end / wanted) + 1U);
        while (count < wanted && at <= end) {
            edits[count] = any_edit(random, at, end);
            at = (uint32_t)edits[count].end + 1U + any(random, (2U * end / wanted) + 1U);
            count += 1;
        }
        if (count == 0) continue;
        const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
        bk_answer answer;
        TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
        bk_document_group_close(document);
    }
}

// Many cursors hold Delete, and all of it is one step. When a key does not fit, nothing of before
// was forgotten for it (#261).
static void refused_key_forgets_nothing(uint32_t seed) {
    test_random random = {.state = seed};
    app_memory memory = {.allocations = 0};
    bk_document *document = document_of(&memory, 5000, 10000, 20);
    commands_make(document, &random, 20);
    const uint32_t cursors = 10U + any(&random, 11);
    const uint32_t apart = size_of(document) / cursors;
    bk_answer answer;
    for (uint32_t key = 0; key + 2U < apart; key += 1) {
        blk_edit edits[EDITS_MAX];
        for (uint32_t cursor = 0; cursor < cursors; cursor += 1) {
            const uint64_t start = (uint64_t)cursor * (apart - key);
            edits[cursor] = (blk_edit){.start = start, .end = start + 1U};
        }
        const bk_edit_batch batch = {
            .edits = edits, .count = cursors, .continues = key > 0, .forgets = true};
        const uint32_t count = document->history.undo_count;
        if (bk_document_edit(document, &batch, &answer) == BK_OK) continue;
        TEST_CHECK(answer.missing_bytes > 0);
        TEST_CHECK(answer.forgotten_records == 0);
        TEST_CHECK(document->history.undo_count == count);
        break;
    }
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void a_key_that_is_refused_forgets_nothing(void) {
    for (uint32_t seed = 270; seed < 295; seed += 1) refused_key_forgets_nothing(seed);
}

// Next to a snapshot, an app asks for as many edits as there is room for, and does them. Each edit
// copies what the snapshot reads, and still none is refused (#370).
static void promise_next_to_a_snapshot(uint32_t seed) {
    test_random random = {.state = seed};
    app_memory memory = {.allocations = 0};
    const uint32_t size = 10000U + any(&random, 40000);
    bk_document *document = document_of(&memory, size, 2U * size, 20);
    bk_snapshot *snapshot = NULL;
    uint32_t edits = 0;
    uint32_t more = MORE_MAX;
    while (more > 0) {
        if (snapshot == NULL) snapshot = bk_snapshot_take(document);
        uint32_t end = size_of(document);
        blk_edit edit = any_edit(&random, any(&random, end), end);
        bk_edit_batch batch = {.edits = &edit, .count = 1, .continues = edits > 0};
        bk_answer answer;
        if (bk_document_edit_room(document, &batch, more, 8U * more, &answer) != BK_OK) {
            more /= 2U;
            continue;
        }
        for (uint32_t index = 0; index <= more; index += 1) {
            TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
            batch.continues = true;
            edits += 1;
            end = size_of(document);
            edit = any_edit(&random, any(&random, end), end);
        }
        bk_snapshot_release(snapshot);
        snapshot = NULL;
    }
    TEST_CHECK(edits > 100);
    if (snapshot != NULL) bk_snapshot_release(snapshot);
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void a_promise_next_to_a_snapshot_holds(void) {
    for (uint32_t seed = 1; seed < 20; seed += 1) promise_next_to_a_snapshot(seed);
}

// Four commands in one step, with many edits that take out more than they write.
static void long_step_make(bk_document *document, test_random *random) {
    for (uint32_t command = 0; command < 4U; command += 1) {
        static blk_edit edits[STEP_EDITS_MAX];
        const uint32_t end = size_of(document);
        const uint32_t apart = end / (300U + any(random, STEP_EDITS_MAX - 300U));
        uint32_t count = 0;
        for (uint32_t at = 0; at < end && count < STEP_EDITS_MAX; count += 1) {
            const uint32_t removed = any(random, end - at < 8U ? end - at : 8U);
            edits[count] = (blk_edit){.start = at,
                .end = at + removed,
                .text = (const uint8_t *)"www",
                .text_bytes = removed == 0 ? 1U : any(random, 4)};
            at += removed + 1U + any(random, (2U * (apart > 4U ? apart - 4U : 0)) + 1U);
        }
        const bk_edit_batch batch = {.edits = edits, .count = count, .continues = command > 0};
        bk_answer answer;
        TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
    }
}

// The step is undone while somebody reads the text of before it, as an app that saves. If it does
// not fit, one reserve of what the answer says is enough, whatever the undo gives up (#453).
static bool step_next_to_a_snapshot_is_undone(uint32_t seed) {
    test_random random = {.state = seed};
    app_memory memory = {.allocations = 0};
    const uint32_t size = 2000U + any(&random, 40000);
    const uint32_t size_max = size + 100000U + any(&random, 400000);
    bk_document *document = document_of(&memory, size, size_max, STEP_EDITS_MAX);
    bk_snapshot *snapshot = bk_snapshot_take(document);
    long_step_make(document, &random);
    bk_answer answer;
    bk_result result = bk_document_undo(document, &answer);
    const bool is_refused = result == BK_SNAPSHOT_HOLDS_MEMORY;
    if (is_refused) {
        TEST_CHECK(answer.missing_bytes > 0);
        TEST_CHECK(bk_document_reserve(document, answer.missing_bytes) == BK_OK);
        result = bk_document_undo(document, &answer);
    }
    TEST_CHECK(result == BK_OK);
    TEST_CHECK(size_of(document) == size);
    document_check(document);
    bk_snapshot_release(snapshot);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return is_refused;
}

static void one_reserve_is_enough_for_an_undo(void) {
    // In these the first thing that the undo tries would not fit without the snapshot either.
    static const uint32_t seeds[] = {179, 219, 325, 339};
    uint32_t refused = 0;
    for (uint32_t index = 0; index < 4; index += 1) {
        TEST_CHECK(step_next_to_a_snapshot_is_undone(seeds[index]));
    }
    for (uint32_t seed = 1; seed <= 20; seed += 1) {
        refused += step_next_to_a_snapshot_is_undone(seed) ? 1U : 0U;
    }
    TEST_CHECK(refused > 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_step_that_was_written_is_undone),
        TEST_CASE(a_key_that_is_refused_forgets_nothing),
        TEST_CASE(a_promise_next_to_a_snapshot_holds),
        TEST_CASE(one_reserve_is_enough_for_an_undo),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
