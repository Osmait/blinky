#include "text/room.h"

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
#include "text/history.h"
#include "text/reader.h"
#include "text/snapshot.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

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

#define STEP_BYTES 500000U

// All the text is replaced, and a second command goes on with that step and writes some more. What
// both need is nearly all of the document, but it can grow: so the second one is refused before it
// forgets the first one, or undo would leave a text that nobody wrote (#371).
static void a_step_keeps_its_start_if_the_document_can_grow(void) {
    static const struct {
        uint32_t text;
        uint32_t limit;
        uint32_t first;
        uint32_t second;
        uint32_t edits_max;
        bool is_refused;
    } cases[] = {
        {60000, 100000, 30000, 5000, 1000, false},
        {60000, 100000, 30000, 20000, 1000, true},
        {60000, 100000, 39990, 100, 1000, true},
        {STEP_BYTES, 1000000, 499990, 20, 1000, true},
        {60000, 100000, 30000, 20000, 1, true},
    };
    static char text[STEP_BYTES + 1U]; // The last one ends it.
    static uint8_t other[STEP_BYTES];
    (void)memset(other, 'b', sizeof(other));
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        (void)memset(text, 'a', cases[index].text);
        text[cases[index].text] = 0;
        app_memory memory = {.allocations = 0};
        const bk_document_options options = {.allocator = app_allocator(&memory),
            .limits = {.text_bytes_max = cases[index].limit,
                .undo_records_max = 1024,
                .edits_max = cases[index].edits_max,
                .anchors_max = 16},
            .text = (const uint8_t *)text,
            .text_bytes = cases[index].text};
        bk_document *document = NULL;
        TEST_CHECK(bk_document_create(&options, &document) == BK_OK);
        const blk_edit first = {
            .end = cases[index].text, .text = other, .text_bytes = cases[index].first};
        const bk_edit_batch all = {.edits = &first, .count = 1, .forgets = true};
        bk_answer answer;
        TEST_CHECK(bk_document_edit(document, &all, &answer) == BK_OK);
        const blk_edit second = {.text = other, .text_bytes = cases[index].second};
        const bk_edit_batch more = {
            .edits = &second, .count = 1, .continues = true, .forgets = true};
        const bk_result result = bk_document_edit(document, &more, &answer);
        TEST_CHECK(result == (cases[index].is_refused ? BK_LIMIT_REACHED : BK_OK));
        TEST_CHECK(answer.forgotten_records == 0);
        if (result != BK_OK) {
            TEST_CHECK(bk_document_reserve(document, answer.missing_bytes) == BK_OK);
            TEST_CHECK(bk_document_edit(document, &more, &answer) == BK_OK);
            TEST_CHECK(answer.forgotten_records == 0);
        }
        document_check(document);
        TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
        const bk_reader reader = bk_document_reader(document);
        app_text_check(&reader, text);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
}

#define OLD_BYTES 300000U
#define OLD_CUTS 20U

// Four spaces in many places of the text, or a letter. The spaces go in twice, so the ones of a
// place are two pieces, and to redo them takes a tree for each place.
static void insert_many(bk_document *document, uint32_t count, bool is_letter) {
    static blk_edit edits[2000];
    TEST_CHECK(count <= sizeof(edits) / sizeof(edits[0]));
    const bk_reader reader = bk_document_reader(document);
    const uint32_t apart = bk_reader_end(&reader).of[BK_SUM_BYTES] / count;
    for (uint32_t index = 0; index < count; index += 1) {
        const uint64_t at = (uint64_t)apart * index;
        edits[index] = (blk_edit){.start = at,
            .end = at,
            .text = (const uint8_t *)(is_letter ? "z" : "  "),
            .text_bytes = is_letter ? 1U : 2U};
    }
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    bk_answer answer;
    TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
    TEST_CHECK(answer.forgotten_records == 0);
    if (is_letter) return;
    for (uint32_t index = 0; index < count; index += 1) {
        edits[index].start += 2ULL * (index + 1U);
        edits[index].end = edits[index].start;
    }
    const uint32_t records = document->history.undo_count;
    const bk_edit_batch more = {.edits = edits, .count = count, .continues = true, .forgets = true};
    TEST_CHECK(bk_document_edit(document, &more, &answer) == BK_OK);
    TEST_CHECK(answer.forgotten_records == 0);
    TEST_CHECK(document->history.undo_count == records);
}

// With few nodes, either the last command can be redone or the older ones can be undone. The older
// ones win.
static void undo_forgets_no_older_step_to_be_redone(void) {
    static char text[OLD_BYTES + 1U]; // The last one ends it.
    for (uint32_t at = 0; at < OLD_BYTES; at += 1) text[at] = at % 50U == 49U ? '\n' : 'x';
    bool has_lost_redo = false;
    for (uint32_t count = 1500; count <= 1600; count += 20) {
        app_memory memory = {.allocations = 0};
        const bk_document_options options = {.allocator = app_allocator(&memory),
            .limits = {.text_bytes_max = UINT64_C(2) * OLD_BYTES,
                .undo_records_max = 65536,
                .edits_max = 1000,
                .anchors_max = 256},
            .text = (const uint8_t *)text,
            .text_bytes = OLD_BYTES};
        bk_document *document = NULL;
        TEST_CHECK(bk_document_create(&options, &document) == BK_OK);
        insert_many(document, 900, true);
        for (uint32_t cut = 0; cut < OLD_CUTS; cut += 1) {
            const bk_reader reader = bk_document_reader(document);
            const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES] - (OLD_BYTES / 40U);
            const uint32_t start = cut * 1037389U % size;
            app_edit(document, start, start + (OLD_BYTES / 40U), "");
        }
        insert_many(document, count, false);
        bk_answer answer;
        TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
        TEST_CHECK(answer.forgotten_records == 0 || answer.forgotten_records == count);
        if (answer.forgotten_records > 0) has_lost_redo = true;
        for (uint32_t step = 0; step < OLD_CUTS + 1U; step += 1) {
            TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
        }
        const bk_reader reader = bk_document_reader(document);
        app_text_check(&reader, text);
        document_check(document);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
    TEST_CHECK(has_lost_redo);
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

#define PASTE_BYTES 8000000U

// How many times an edit asks for more, if the app does what each answer says.
static uint32_t edit_reserves(bk_document *document, const blk_edit *edit) {
    const bk_edit_batch batch = {.edits = edit, .count = 1, .forgets = true};
    bk_answer answer;
    uint32_t reserves = 0;
    while (bk_document_edit(document, &batch, &answer) != BK_OK) {
        TEST_CHECK(answer.missing_bytes > 0);
        TEST_CHECK(bk_document_reserve(document, answer.missing_bytes) == BK_OK);
        reserves += 1;
        TEST_CHECK(reserves < 8U);
    }
    return reserves;
}

// The same for a paste. The text is replaced twice before, so what a snapshot of the first one
// holds is not in the undo any more.
static uint32_t paste_reserves(uint32_t text, uint32_t limit, uint32_t paste, bool has_snapshot) {
    static uint8_t bytes[PASTE_BYTES];
    (void)memset(bytes, 'a', sizeof(bytes));
    app_memory memory = {.allocations = 0};
    const bk_document_options options = {.allocator = app_allocator(&memory),
        .limits = {.text_bytes_max = limit,
            .undo_records_max = 1024,
            .edits_max = 1000,
            .anchors_max = 16},
        .text = bytes,
        .text_bytes = text};
    bk_document *document = NULL;
    TEST_CHECK(bk_document_create(&options, &document) == BK_OK);
    bk_snapshot *snapshot = has_snapshot ? bk_snapshot_take(document) : NULL;
    const blk_edit other = {.end = text, .text = bytes, .text_bytes = text};
    for (uint32_t turn = 0; turn < 2U; turn += 1) (void)edit_reserves(document, &other);
    const blk_edit edit = {.text = bytes, .text_bytes = paste};
    const uint32_t reserves = edit_reserves(document, &edit);
    document_check(document);
    if (snapshot != NULL) bk_snapshot_release(snapshot);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return reserves;
}

// What an answer asks for is enough also while a snapshot is held, as when the app saves (#372). An
// app that tries only once more would lose the paste.
static void one_reserve_is_enough_next_to_a_snapshot(void) {
    static const struct {
        uint32_t text;
        uint32_t limit;
        uint32_t paste;
    } cases[] = {{30000, 65536, 200000}, {30000, 65536, 110000}, {450000, 1048576, 1500000},
        {2000000, 4194304, PASTE_BYTES}};
    for (uint32_t index = 0; index < 2U * (sizeof(cases) / sizeof(cases[0])); index += 1) {
        const uint32_t text = cases[index / 2U].text;
        const uint32_t limit = cases[index / 2U].limit;
        const uint32_t paste = cases[index / 2U].paste;
        TEST_CHECK(paste_reserves(text, limit, paste, index % 2U == 1U) == 1U);
    }
}

// The same after any edits, and with snapshots that come and go.
static void one_reserve_is_enough_after_any_edits(void) {
    static uint8_t bytes[300000];
    (void)memset(bytes, 'b', sizeof(bytes));
    test_random random = {.state = 372};
    uint32_t asked = 0;
    for (uint32_t turn = 0; turn < 400U; turn += 1) {
        app_memory memory = {.allocations = 0};
        const uint32_t limit = 4096U << (test_random_next(&random) % 6U);
        bk_document *document = app_document(&memory, "", limit);
        bk_snapshot *held[3] = {NULL};
        for (uint32_t step = 0; step < 60U; step += 1) {
            const bk_reader reader = bk_document_reader(document);
            const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
            const uint32_t which = test_random_next(&random) % 9U;
            if (which < 3U && held[which] != NULL) bk_snapshot_release(held[which]);
            if (which < 3U) held[which] = bk_snapshot_take(document);
            const uint32_t start = test_random_next(&random) % (size + 1U);
            const uint32_t much = test_random_next(&random) % 4U == 0 ? size : 9U;
            const uint32_t left = size - start < much ? size - start : much;
            const blk_edit edit = {.start = start,
                .end = start + left,
                .text = bytes,
                .text_bytes = test_random_next(&random) % (which == 8U ? 2U * limit : limit / 8U)};
            const uint32_t reserves = edit_reserves(document, &edit);
            TEST_CHECK(reserves <= 1U);
            asked += reserves;
            if (document->regions_count > 20U) break;
        }
        document_check(document);
        for (uint32_t index = 0; index < 3U; index += 1) {
            if (held[index] != NULL) bk_snapshot_release(held[index]);
        }
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
    TEST_CHECK(asked > 400U);
}

#define MANY 20000U

// What each edit takes out is one piece, which needs no tree of its own. So a command with an edit
// in each line of a large text asks for less than half of what it would need with a tree for each
// one.
static void many_small_replacements_ask_for_no_trees(void) {
    static uint8_t text[MANY * 16U];
    static blk_edit edits[MANY];
    for (uint32_t at = 0; at < sizeof(text); at += 1) {
        text[at] = (uint8_t)"one line of 15.\n"[at % 16U];
    }
    for (uint32_t index = 0; index < MANY; index += 1) {
        const uint64_t start = 16ULL * index;
        edits[index] = (blk_edit){
            .start = start, .end = start + 3U, .text = (const uint8_t *)"two", .text_bytes = 3};
    }
    app_memory memory = {.allocations = 0};
    const bk_document_options options = {.allocator = app_allocator(&memory),
        .limits = {.text_bytes_max = 1U << 20U,
            .undo_records_max = MANY,
            .edits_max = 1000,
            .anchors_max = 256},
        .text = text,
        .text_bytes = sizeof(text)};
    bk_document *document = NULL;
    TEST_CHECK(bk_document_create(&options, &document) == BK_OK);
    bk_answer answer;

    const bk_edit_batch many = {.edits = edits, .count = MANY};
    const uint64_t most = (uint64_t)MANY * BK_DOCUMENT_NODE_BYTES * 6U / 10U;
    TEST_CHECK(bk_document_edit_room(document, &many, 0, 0, &answer) == BK_LIMIT_REACHED);
    TEST_CHECK(answer.missing_bytes < most);
    TEST_CHECK(bk_document_reserve(document, answer.missing_bytes) == BK_OK);
    TEST_CHECK(bk_document_edit(document, &many, &answer) == BK_OK);
    document_check(document);
    for (uint32_t turn = 0; turn < 4; turn += 1) {
        const bool is_redo = turn % 2U == 1U;
        const bk_result room = bk_document_undo_room(document, is_redo, &answer);
        TEST_CHECK(room == BK_OK || answer.missing_bytes < most);
        if (room != BK_OK) {
            TEST_CHECK(bk_document_reserve(document, answer.missing_bytes) == BK_OK);
        }
        TEST_CHECK((is_redo ? bk_document_redo(document, &answer)
                            : bk_document_undo(document, &answer)) == BK_OK);
        TEST_CHECK(answer.forgotten_records == 0);
        document_check(document);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

#define TREES_APART 1271U
#define TREE_BYTES 516U // More than what a record keeps without a tree.
#define WORDS (3U * 195U)

static bk_result go_on(bk_document *document, uint32_t start, uint32_t end, bool is_first) {
    const bool writes = start == end;
    const blk_edit edit = {.start = start,
        .end = end,
        .text = (const uint8_t *)"word",
        .text_bytes = writes ? 4U : 0U};
    const bk_edit_batch batch = {.edits = &edit, .count = 1, .continues = !is_first};
    bk_answer answer;
    return bk_document_edit(document, &batch, &answer);
}

// Three words in each paragraph, after the bytes that were taken out of it.
static uint32_t word_place(uint32_t word) {
    const uint32_t paragraph = word / 3U;
    return (paragraph * (TREES_APART - TREE_BYTES)) + 184U + (word % 3U * 37U);
}

// The step first keeps trees, and then it writes words and takes them out. Its undo puts the words
// back first, and the nodes of the trees are free only at the end. In a document that is nearly
// full, it ran out of them in the middle.
static uint32_t undo_after_trees(uint32_t trees) {
    static uint8_t text[508000];
    for (uint32_t at = 0; at < sizeof(text); at += 1) {
        text[at] = (uint8_t)"abcdefghij klmnop qrst\n"[at % 23U];
    }
    app_memory memory = {.allocations = 0};
    const bk_document_options options = {.allocator = app_allocator(&memory),
        .limits = {.text_bytes_max = sizeof(text) + 27416U,
            .undo_records_max = 65536,
            .edits_max = 115,
            .anchors_max = 256},
        .text = text,
        .text_bytes = sizeof(text)};
    bk_document *document = NULL;
    TEST_CHECK(bk_document_create(&options, &document) == BK_OK);
    bk_result result = BK_OK;
    for (uint32_t at = 0; at < trees && result == BK_OK; at += 1) {
        const uint32_t start = at * (TREES_APART - TREE_BYTES);
        result = go_on(document, start, start + TREE_BYTES, at == 0);
    }
    TEST_CHECK(document->history.trees > 300);
    const uint32_t records = document->history.undo_count;
    for (uint32_t step = 0; step < 4U * WORDS && result == BK_OK; step += 1) {
        const uint32_t start = word_place(WORDS - 1U - (step % WORDS));
        const bool writes = step / WORDS % 2U == 0;
        // The words before it are there: all of them are taken out from the last one.
        const uint32_t shift = writes ? 0 : 4U * (WORDS - 1U - (step % WORDS));
        result = go_on(document, start + shift, start + shift + (writes ? 0U : 4U), false);
    }
    const uint32_t words = document->history.undo_count - records;
    // Either an edit was refused, or all of them can be undone.
    TEST_CHECK(result == BK_OK || result == BK_LIMIT_REACHED);
    bk_answer answer;
    if (bk_document_undo(document, &answer) == BK_LIMIT_REACHED) {
        TEST_CHECK(bk_document_reserve(document, answer.missing_bytes) == BK_OK);
        TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    }
    static uint8_t back[sizeof(text)];
    const bk_reader reader = bk_document_reader(document);
    TEST_CHECK(bk_reader_end(&reader).of[BK_SUM_BYTES] == sizeof(text));
    TEST_CHECK(bk_reader_copy(&reader, (bk_byte){0}, back, sizeof(back)) == sizeof(back));
    TEST_CHECK(memcmp(back, text, sizeof(back)) == 0);
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return words;
}

// With as many trees as there may be, and with some less, which leaves room for words too.
static void undo_has_nodes_until_its_end(void) {
    (void)undo_after_trees(355);
    TEST_CHECK(undo_after_trees(310) > 100);
}

static blk_edit any_three(const bk_document *document, test_random *random, uint8_t *letters) {
    const bk_reader reader = bk_document_reader(document);
    const uint32_t size = bk_reader_end(&reader).of[BK_SUM_BYTES];
    for (uint32_t at = 0; at < 3; at += 1) {
        letters[at] = (uint8_t)('a' + (test_random_next(random) % 26U));
    }
    const uint32_t start = test_random_next(random) % (size - 2U);
    return (blk_edit){.start = start, .end = start + 3U, .text = letters, .text_bytes = 3};
}

// An app asks for a command and for some more after it, and does them, until the answer is no. A
// document that is nearly full said yes, and refused the last one.
static void what_was_promised_fits(uint32_t seed, uint32_t more) {
    static uint8_t text[10000];
    for (uint32_t at = 0; at < sizeof(text); at += 1) text[at] = at % 40U == 39U ? '\n' : 'x';
    app_memory memory = {.allocations = 0};
    const bk_document_options options = {.allocator = app_allocator(&memory),
        .limits = {.text_bytes_max = 32768,
            .undo_records_max = 65536,
            .edits_max = 1000,
            .anchors_max = 256},
        .text = text,
        .text_bytes = sizeof(text)};
    bk_document *document = NULL;
    TEST_CHECK(bk_document_create(&options, &document) == BK_OK);
    test_random random = {.state = seed};
    uint8_t letters[3];
    bk_answer answer;
    uint32_t rounds = 0;
    while (true) {
        blk_edit edit = any_three(document, &random, letters);
        bk_edit_batch batch = {.edits = &edit, .count = 1};
        const bk_result room = bk_document_edit_room(document, &batch, more, 3U * more, &answer);
        if (room != BK_OK) {
            TEST_CHECK(room == BK_LIMIT_REACHED);
            break;
        }
        TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
        batch.continues = true;
        for (uint32_t index = 0; index < more; index += 1) {
            edit = any_three(document, &random, letters);
            TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
        }
        rounds += 1;
    }
    TEST_CHECK(rounds > 100);
    document_check(document);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void a_promise_holds_until_its_last_edit(void) {
    what_was_promised_fits(2, 1);
    what_was_promised_fits(2, 8);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(a_full_document_says_what_is_missing),
        TEST_CASE(a_step_keeps_its_start_if_the_document_can_grow),
        TEST_CASE(undo_is_worth_more_than_redo),
        TEST_CASE(undo_forgets_no_older_step_to_be_redone),
        TEST_CASE(a_batch_next_to_a_snapshot_has_nodes_or_is_refused),
        TEST_CASE(a_snapshot_that_nobody_releases_stops_the_edits),
        TEST_CASE(what_does_not_fit_forgets_nothing),
        TEST_CASE(a_snapshot_is_only_to_blame_when_it_is),
        TEST_CASE(a_document_grows_by_what_it_asks),
        TEST_CASE(one_reserve_is_enough_next_to_a_snapshot),
        TEST_CASE(one_reserve_is_enough_after_any_edits),
        TEST_CASE(many_small_replacements_ask_for_no_trees),
        TEST_CASE(undo_has_nodes_until_its_end),
        TEST_CASE(a_promise_holds_until_its_last_edit),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
