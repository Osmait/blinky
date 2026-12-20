#include "text/snapshot.h"

#include "blinky.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/document_check.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/room.h"

#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define READERS 3U
#define EDITS 4000U

static void a_snapshot_does_not_change(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "one two", 4096);
    bk_snapshot *snapshot = bk_snapshot_take(document);
    app_edit(document, 0, 7, "three");
    for (uint32_t step = 0; step < 1000; step += 1) app_edit(document, 0, 5, "seven");
    TEST_CHECK(bk_document_reserve(document, 50000) == BK_OK);
    app_text_check(bk_snapshot_reader(snapshot), "one two");
    const bk_reader reader = bk_document_reader(document);
    app_text_check(&reader, "seven");
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_BUSY);
    bk_snapshot_release(snapshot);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void there_is_a_limit_of_snapshots(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "one", 4096);
    bk_snapshot *snapshots[BK_SNAPSHOTS_MAX];
    for (uint32_t index = 0; index < BK_SNAPSHOTS_MAX; index += 1) {
        snapshots[index] = bk_snapshot_take(document);
        TEST_CHECK(snapshots[index] != NULL);
    }
    TEST_CHECK(bk_snapshot_take(document) == NULL);
    bk_snapshot_retain(snapshots[3]);
    bk_snapshot_release(snapshots[3]);
    TEST_CHECK(bk_snapshot_take(document) == NULL);
    bk_snapshot_release(snapshots[3]);
    snapshots[3] = bk_snapshot_take(document);
    TEST_CHECK(snapshots[3] != NULL);
    for (uint32_t index = 0; index < BK_SNAPSHOTS_MAX; index += 1) {
        bk_snapshot_release(snapshots[index]);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

typedef struct shared {
    _Atomic(bk_snapshot *) offered; // Whoever takes it releases it.
    _Atomic bool is_over;
    _Atomic uint32_t read_count;
} shared;

static void *read_snapshots(void *context) {
    shared *with = context;
    while (!atomic_load(&with->is_over)) {
        bk_snapshot *snapshot = atomic_exchange(&with->offered, NULL);
        if (snapshot == NULL) continue;
        // Every version has only whole lines of `x`, and the number of lines says which one it is.
        const bk_reader *reader = bk_snapshot_reader(snapshot);
        const bk_tree_sums end = bk_reader_end(reader);
        uint32_t breaks = 0;
        uint32_t byte = 0;
        while (byte < end.of[BK_SUM_BYTES]) {
            const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){byte});
            for (uint32_t at = 0; at < chunk.size_bytes; at += 1) {
                TEST_CHECK(chunk.text[at] == 'x' || chunk.text[at] == '\n');
                breaks += chunk.text[at] == '\n' ? 1U : 0U;
            }
            byte += chunk.size_bytes;
        }
        TEST_CHECK(breaks == end.of[BK_SUM_BREAKS]);
        atomic_fetch_add(&with->read_count, 1);
        bk_snapshot_release(snapshot);
    }
    return NULL;
}

// A thread that is reading may hold the memory for a moment.
static void edit_when_possible(bk_document *document, uint32_t start, uint32_t end) {
    const blk_edit edit = {
        .start = start, .end = end, .text = (const uint8_t *)"xx\nx", .text_bytes = 4};
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .forgets = true};
    bk_answer answer;
    bk_result result = BK_SNAPSHOT_HOLDS_MEMORY;
    while (result == BK_SNAPSHOT_HOLDS_MEMORY) {
        result = bk_document_edit(document, &batch, &answer);
        if (result != BK_OK) (void)sched_yield();
    }
    TEST_CHECK(result == BK_OK);
}

static void threads_read_while_another_one_writes(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "xxxx\n", 60000);
    static shared with;
    // glibc keeps this type in a header that nobody may include.
    // NOLINTNEXTLINE(misc-include-cleaner)
    pthread_t threads[READERS];
    for (uint32_t index = 0; index < READERS; index += 1) {
        TEST_CHECK(pthread_create(&threads[index], NULL, read_snapshots, &with) == 0);
    }
    test_random random = {.state = 5};
    for (uint32_t step = 0; step < EDITS; step += 1) {
        const bk_reader reader = bk_document_reader(document);
        const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
        const uint32_t start = test_random_next(&random) % (size + 1U);
        const uint32_t end = size > 20000U ? size : start;
        edit_when_possible(document, start, end);
        bk_snapshot *snapshot = bk_snapshot_take(document);
        if (snapshot == NULL) continue;
        snapshot = atomic_exchange(&with.offered, snapshot);
        if (snapshot != NULL) bk_snapshot_release(snapshot);
    }
    atomic_store(&with.is_over, true);
    for (uint32_t index = 0; index < READERS; index += 1) {
        TEST_CHECK(pthread_join(threads[index], NULL) == 0);
    }
    bk_snapshot *last = atomic_exchange(&with.offered, NULL);
    if (last != NULL) bk_snapshot_release(last);
    TEST_CHECK(atomic_load(&with.read_count) > 0);
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void release_twice(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "one", 4096);
    bk_snapshot *snapshot = bk_snapshot_take(document);
    bk_snapshot_release(snapshot);
    bk_snapshot_release(snapshot);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(release_twice, "before > 0");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_snapshot_does_not_change),
        TEST_CASE(there_is_a_limit_of_snapshots),
        TEST_CASE(misuse_stops_the_program), // It forks, so it goes before the threads.
        TEST_CASE(threads_read_while_another_one_writes),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
