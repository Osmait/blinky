// The first ones are `find.test.ts` of Monaco, and the scopes the ones of its controller.
#include "features/finding_seed.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/editor_world.h"
#include "features/finding.h"
#include "test.h"
#include "text/marks.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define SEED_MAX 64U

static editor_world world;

// NULL if there is nothing to take.
static void seed_is(const bk_seed_options *options, const char *expected) {
    uint8_t text[SEED_MAX];
    uint32_t bytes = 1;
    const bk_result result = bk_finding_seed(&world.editor, options, text, SEED_MAX, &bytes);
    if (expected == NULL) {
        TEST_CHECK(result == BK_NOTHING_TO_DO);
        TEST_CHECK(bytes == 0);
        return;
    }
    TEST_CHECK(result == BK_OK);
    TEST_CHECK(bytes == strlen(expected));
    TEST_CHECK(memcmp(text, expected, bytes) == 0);
}

static const bk_seed_options single = {.is_multiple = false};
static const bk_seed_options multiple = {.is_multiple = true};

static void search_string_at_position(void) {
    editor_world_open(&world, "ABC DEF\n0123 456", 8, 256);
    seed_is(&single, "ABC");
    editor_world_select(&world, 0, 2, 0, 2);
    seed_is(&single, "ABC");
    editor_world_select(&world, 0, 4, 0, 4);
    seed_is(&single, "DEF");
    const bk_seed_options taken = {.is_only_taken = true};
    seed_is(&taken, NULL);
    editor_world_close(&world);
    editor_world_open(&world, "  ", 8, 256);
    seed_is(&single, NULL);
    editor_world_close(&world);
}

static void search_string_with_selection(void) {
    editor_world_open(&world, "ABC DEF\n0123 456", 8, 256);
    editor_world_select(&world, 0, 0, 0, 1);
    seed_is(&single, "A");
    editor_world_select(&world, 0, 3, 0, 1);
    seed_is(&single, "BC");
    editor_world_select(&world, 0, 1, 0, 6);
    seed_is(&single, "BC DE");
    editor_world_close(&world);
}

static void search_string_with_multiline_selection(void) {
    editor_world_open(&world, "ABC DEF\n0123 456", 8, 256);
    editor_world_select(&world, 0, 0, 1, 0);
    seed_is(&single, NULL);
    seed_is(&multiple, "ABC DEF\n");
    editor_world_select(&world, 0, 0, 1, 3);
    seed_is(&single, NULL);
    editor_world_select(&world, 0, 6, 1, 3);
    seed_is(&single, NULL);
    seed_is(&multiple, "F\n012");
    editor_world_close(&world);
}

static void breaks_and_patterns(void) {
    editor_world_open(&world, "([funny]\n\n([funny]", 8, 256); // issue #38232
    editor_world_select(&world, 0, 0, 0, 8);
    const bk_seed_options funny = {.is_regex = true};
    seed_is(&funny, "\\(\\[funny\\]");
    editor_world_close(&world);
    editor_world_open(&world, "a.b\r\n[c]\r\n{1}|$^\\*+?()", 8, 256);
    editor_world_select(&world, 0, 0, 1, 3);
    seed_is(&multiple, "a.b\n[c]");
    const bk_seed_options regex = {.is_multiple = true, .is_regex = true};
    seed_is(&regex, "a\\.b\n\\[c\\]");
    editor_world_select(&world, 2, 0, 2, 12);
    seed_is(&regex, "\\{1\\}\\|\\$\\^\\\\\\*\\+\\?\\(\\)");
    // It has to fit, also what is added.
    uint8_t text[SEED_MAX];
    uint32_t bytes = 1;
    editor_world_select(&world, 0, 0, 0, 3);
    TEST_CHECK(bk_finding_seed(&world.editor, &regex, text, 3, &bytes) == BK_LIMIT_REACHED);
    TEST_CHECK(bytes == 0);
    TEST_CHECK(bk_finding_seed(&world.editor, &regex, text, 4, &bytes) == BK_OK);
    TEST_CHECK(bk_finding_seed(&world.editor, &regex, text, 1, &bytes) == BK_LIMIT_REACHED);
    TEST_CHECK(bk_finding_seed(&world.editor, &single, NULL, 0, &bytes) == BK_LIMIT_REACHED);
    editor_world_close(&world);
}

static void scope_is(const bk_finding *finding, uint32_t index, uint32_t start, uint32_t end) {
    TEST_CHECK(index < finding->scopes.count);
    const bk_mark_range range = bk_marks_range(
        &finding->scopes, bk_marks_at(&finding->scopes, index));
    TEST_CHECK(range.start == start);
    TEST_CHECK(range.end == end);
}

static void scopes_of_selections(void) {
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[1U << 16U];
    static const bk_finding_options options = {.text_bytes_max = 32,
        .matches_max = 8,
        .shown_max = 8,
        .scopes_max = 2,
        .edits_max = 4,
        .written_bytes_max = 64,
        .selections_max = 4,
        .ways_max = 64,
        .marks_words = 64,
        .pattern = {
            .nodes_max = 64, .ops_max = 64, .sets_max = 8, .ranges_max = 64, .drafts_max = 64}};
    editor_world_open(&world, "var x\nvar y\nvar z", 8, 256);
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    bk_finding finding = bk_finding_create(&arena, &options);
    TEST_CHECK(bk_finding_open(&finding, &world.editor) == BK_OK);
    editor_world_select(&world, 0, 1, 0, 1);
    TEST_CHECK(bk_finding_scopes_take(&finding, false, false) == BK_NOTHING_TO_DO);
    TEST_CHECK(bk_finding_scopes_take(&finding, true, false) == BK_NOTHING_TO_DO);
    const bk_selection two[] = {editor_world_range(0, 0, 1, 0), editor_world_range(1, 0, 1, 3)};
    (void)bk_editor_select(&world.editor, two, 2);
    TEST_CHECK(bk_finding_scopes_take(&finding, false, false) == BK_OK);
    TEST_CHECK(finding.scopes.count == 2);
    // The line where the first one ends has nothing of it.
    scope_is(&finding, 0, 0, 5);
    scope_is(&finding, 1, 6, 9);
    TEST_CHECK(bk_finding_scopes_take(&finding, true, false) == BK_OK);
    scope_is(&finding, 0, 0, 5);
    // Only the line break: it takes its line, and there is nothing if it is trimmed.
    editor_world_select(&world, 0, 5, 1, 0);
    TEST_CHECK(bk_finding_scopes_take(&finding, false, false) == BK_OK);
    TEST_CHECK(finding.scopes.count == 1);
    scope_is(&finding, 0, 0, 5);
    TEST_CHECK(bk_finding_scopes_take(&finding, true, false) == BK_NOTHING_TO_DO);
    TEST_CHECK(finding.scopes.count == 1);
    // The ones without anything count if they are not trimmed.
    const bk_selection three[] = {editor_world_range(0, 0, 0, 0), editor_world_range(1, 2, 1, 1),
        editor_world_range(2, 0, 2, 0)};
    (void)bk_editor_select(&world.editor, three, 3);
    TEST_CHECK(bk_finding_scopes_take(&finding, false, false) == BK_LIMIT_REACHED);
    TEST_CHECK(finding.scopes.count == 1);
    TEST_CHECK(bk_finding_scopes_take(&finding, true, false) == BK_OK);
    TEST_CHECK(finding.scopes.count == 1);
    scope_is(&finding, 0, 7, 8);
    bk_finding_close(&finding);
    bk_memory_allow(memory, sizeof(memory));
    editor_world_close(&world);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(search_string_at_position),
        TEST_CASE(search_string_with_selection),
        TEST_CASE(search_string_with_multiline_selection),
        TEST_CASE(breaks_and_patterns),
        TEST_CASE(scopes_of_selections),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
