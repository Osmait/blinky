// What was accepted before, as an app saves it and puts it back.
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static blk_picks_options usual(app_memory *memory) {
    return (blk_picks_options){.size = sizeof(blk_picks_options),
        .selection = BLK_PICKS_RECENT,
        .allocator = app_allocator(memory)};
}

static blk_pick saved(const char *key, const char *insert) {
    return (blk_pick){.key = piece(key), .insert = piece(insert), .kind = BLK_PROPOSAL_FUNCTION};
}

static void saved_and_restored(void) {
    app_memory memory = {.allocations = 0};
    blk_picks_options options = usual(&memory);
    options.picks_max = 3;
    blk_picks *picks = NULL;
    TEST_CHECK(blk_picks_create(&options, &picks) == BLK_OK);
    const blk_pick all[] = {
        saved("zig/a", "a"), saved("zig/z", "z"), saved("zig/b", "bb"), saved("zig/c", "ccc")};
    for (uint32_t index = 0; index < 4U; index += 1) {
        TEST_CHECK(blk_picks_restore(picks, &all[index]) == BLK_OK);
    }
    // One more than there is room for takes the oldest third away.
    TEST_CHECK(blk_picks_count(picks) == 2);
    blk_pick pick;
    TEST_CHECK(blk_picks_get(picks, 0, &pick) == BLK_OK);
    TEST_CHECK(pick.insert.text_bytes == 2 && memcmp(pick.key.text, "zig/b", 5) == 0);
    TEST_CHECK(blk_picks_get(picks, 1, &pick) == BLK_OK);
    TEST_CHECK(pick.kind == BLK_PROPOSAL_FUNCTION && pick.insert.text_bytes == 3);
    TEST_CHECK(blk_picks_get(picks, 2, &pick) == BLK_INVALID);
    // The same way to select keeps them, and another one forgets them.
    TEST_CHECK(blk_picks_selection_set(picks, BLK_PICKS_RECENT) == BLK_OK);
    TEST_CHECK(blk_picks_count(picks) == 2);
    TEST_CHECK(blk_picks_selection_set(picks, BLK_PICKS_RECENT_BY_PREFIX + 1U) == BLK_UNSUPPORTED);
    TEST_CHECK(blk_picks_selection_set(picks, BLK_PICKS_RECENT_BY_PREFIX) == BLK_OK);
    TEST_CHECK(blk_picks_count(picks) == 0);
    blk_picks_destroy(picks);
    TEST_CHECK(memory.alive == 0);
}

// The two that there are, which go away with one and come back with the other.
static void picks_are(const blk_picks *picks, const blk_pick *all, uint32_t count) {
    TEST_CHECK(blk_picks_count(picks) == count);
    for (uint32_t index = 0; index < count; index += 1) {
        blk_pick pick;
        TEST_CHECK(blk_picks_get(picks, index, &pick) == BLK_OK);
        TEST_CHECK(pick.key.text_bytes == all[index].key.text_bytes);
        TEST_CHECK(memcmp(pick.key.text, all[index].key.text, (size_t)pick.key.text_bytes) == 0);
        TEST_CHECK(pick.insert.text_bytes == all[index].insert.text_bytes);
        TEST_CHECK(
            memcmp(pick.insert.text, all[index].insert.text, (size_t)pick.insert.text_bytes) == 0);
    }
}

// The texts of `blk_picks_get` are of its memory, which moves when one changes its place. With them
// nothing changes, and in another one they are as any text (#607).
static void its_own_texts(void) {
    app_memory memory = {.allocations = 0};
    const blk_picks_options options = usual(&memory);
    const blk_pick all[] = {
        saved("c/a", "A"), saved("c/longer", "BB"), saved("c/b", "much longer")};
    blk_picks *picks = NULL;
    blk_picks *other = NULL;
    TEST_CHECK(blk_picks_create(&options, &picks) == BLK_OK);
    TEST_CHECK(blk_picks_create(&options, &other) == BLK_OK);
    for (uint32_t index = 0; index < 3U; index += 1) {
        TEST_CHECK(blk_picks_restore(picks, &all[index]) == BLK_OK);
    }
    for (uint32_t index = 0; index < 3U; index += 1) {
        blk_pick lent;
        TEST_CHECK(blk_picks_get(picks, index, &lent) == BLK_OK);
        TEST_CHECK(blk_picks_restore(picks, &lent) == BLK_INVALID);
        const blk_pick key = {.key = lent.key, .insert = piece("x"), .kind = lent.kind};
        TEST_CHECK(blk_picks_restore(picks, &key) == BLK_INVALID);
        const blk_pick insert = {.key = piece("c/a"), .insert = lent.insert, .kind = lent.kind};
        TEST_CHECK(blk_picks_restore(picks, &insert) == BLK_INVALID);
        picks_are(picks, all, 3);
        TEST_CHECK(blk_picks_restore(other, &lent) == BLK_OK);
        picks_are(other, all, index + 1U);
    }
    // A copy of the first one goes last.
    TEST_CHECK(blk_picks_restore(picks, &all[0]) == BLK_OK);
    const blk_pick after[] = {all[1], all[2], all[0]};
    picks_are(picks, after, 3);
    blk_picks_destroy(other);
    blk_picks_destroy(picks);
}

static void a_file_that_is_wrong(void) {
    app_memory memory = {.allocations = 0};
    const blk_picks_options options = usual(&memory);
    blk_picks *picks = NULL;
    TEST_CHECK(blk_picks_create(&options, &picks) == BLK_OK);
    blk_pick wrong = saved("zig/a", "\xFF");
    TEST_CHECK(blk_picks_restore(picks, &wrong) == BLK_INVALID);
    wrong = saved("\xFF", "a");
    TEST_CHECK(blk_picks_restore(picks, &wrong) == BLK_INVALID);
    wrong = saved("zig/a", "a");
    wrong.kind = BLK_PROPOSAL_KINDS;
    TEST_CHECK(blk_picks_restore(picks, &wrong) == BLK_UNSUPPORTED);
    // One without a language is of nobody.
    wrong = saved("zig", "a");
    TEST_CHECK(blk_picks_restore(picks, &wrong) == BLK_OK);
    TEST_CHECK(blk_picks_count(picks) == 0);
    blk_picks_destroy(picks);
}

static void wrong_options(void) {
    app_memory memory = {.allocations = 0};
    blk_picks *picks = NULL;
    blk_picks_options options = usual(&memory);
    options.picks_max = UINT16_MAX + 1U;
    TEST_CHECK(blk_picks_create(&options, &picks) == BLK_INVALID);
    options = usual(&memory);
    options.selection = BLK_PICKS_RECENT_BY_PREFIX + 1U;
    TEST_CHECK(blk_picks_create(&options, &picks) == BLK_UNSUPPORTED);
    options = usual(&memory);
    options.size = 1;
    TEST_CHECK(blk_picks_create(&options, &picks) == BLK_INVALID);
    options = usual(&memory);
    options.allocator.release = NULL;
    TEST_CHECK(blk_picks_create(&options, &picks) == BLK_INVALID);
    memory.fails_at = 1;
    options = usual(&memory);
    TEST_CHECK(blk_picks_create(&options, &picks) == BLK_OUT_OF_MEMORY);
    TEST_CHECK(memory.alive == 0);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(saved_and_restored),
        TEST_CASE(its_own_texts),
        TEST_CASE(a_file_that_is_wrong),
        TEST_CASE(wrong_options),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
