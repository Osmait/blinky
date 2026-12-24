// What Monaco does not have: rounds, limits, and what happens in the middle of a job. The sessions
// of `finding_replay` say the rest.
#include "features/finding.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "edit/editor.h"
#include "edit/editor_world.h"
#include "features/matches.h"
#include "rules/pattern_parse.h"
#include "test.h"
#include "text/app.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct box {
    editor_world world;
    bk_finding finding;
} box;

static const bk_finding_options usual = {.text_bytes_max = 32,
    .matches_max = 8,
    .shown_max = 8,
    .scopes_max = 2,
    .edits_max = 4,
    .written_bytes_max = 64,
    .selections_max = 4,
    .ways_max = 256,
    .marks_words = 256,
    .pattern = {
        .nodes_max = 64, .ops_max = 64, .sets_max = 8, .ranges_max = 64, .drafts_max = 1024}};

static box *box_open(const char *text, const bk_finding_options *options) {
    static box self;
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[1U << 17U];
    editor_world_open(&self.world, text, 8, 256);
    bk_memory_allow(memory, sizeof(memory)); // The one before left it closed.
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    self.finding = bk_finding_create(&arena, options);
    TEST_CHECK(bk_finding_open(&self.finding, &self.world.editor) == BK_OK);
    return &self;
}

static void box_close(box *self) {
    bk_finding_close(&self->finding);
    editor_world_close(&self->world);
}

static void box_wait(box *self) {
    uint32_t calls = 0;
    while (bk_finding_step(&self->finding, 8)) {
        calls += 1;
        TEST_CHECK(calls < 100000);
    }
}

static bk_result box_ask(box *self, const char *text, const char *replacement) {
    const bk_finding_asked asked = {.text = (const uint8_t *)text,
        .text_bytes = (uint32_t)strlen(text),
        .replacement = (const uint8_t *)replacement,
        .replacement_bytes = (uint32_t)strlen(replacement),
        .is_regex = true,
        .is_looping = true};
    return bk_finding_change(&self->finding, &asked, false);
}

static void replacing_all_in_rounds_is_one_undo(void) {
    // The room is for one edit, for a few, or for fewer letters than edits.
    static const uint32_t limits[][2] = {{1, 64}, {3, 64}, {4, 5}};
    for (uint32_t index = 0; index < sizeof(limits) / sizeof(limits[0]); index += 1) {
        bk_finding_options options = usual;
        options.edits_max = limits[index][0];
        options.written_bytes_max = limits[index][1];
        box *self = box_open("a1 b22 c333\nd4 e55\n66", &options);
        TEST_CHECK(box_ask(self, "\\d+", "<$0>") == BK_OK);
        box_wait(self);
        TEST_CHECK(self->finding.count == 6);
        TEST_CHECK(bk_finding_do(&self->finding, BK_FINDING_REPLACE_ALL, 0) == BK_OK);
        box_wait(self);
        TEST_CHECK(self->finding.result == BK_OK);
        TEST_CHECK(self->finding.count == 6);
        editor_world_text(&self->world, "a<1> b<22> c<333>\nd<4> e<55>\n<66>");
        const bk_do undo = {.kind = BK_DO_UNDO};
        TEST_CHECK(bk_editor_do(&self->world.editor, &undo).result == BK_OK);
        editor_world_text(&self->world, "a1 b22 c333\nd4 e55\n66");
        box_close(self);
    }
}

static void what_touches_is_one_edit_also_between_rounds(void) {
    static const uint32_t rooms[] = {4, 9, 64};
    for (uint32_t index = 0; index < sizeof(rooms) / sizeof(rooms[0]); index += 1) {
        bk_finding_options options = usual;
        options.written_bytes_max = rooms[index];
        box *self = box_open("aaaaa b aa", &options);
        TEST_CHECK(box_ask(self, "a", "xyz") == BK_OK);
        box_wait(self);
        TEST_CHECK(bk_finding_do(&self->finding, BK_FINDING_REPLACE_ALL, 0) == BK_OK);
        box_wait(self);
        TEST_CHECK(self->finding.result == BK_OK);
        editor_world_text(&self->world, "xyzxyzxyzxyzxyz b xyzxyz");
        box_close(self);
    }
}

static void nobody_edits_while_all_is_replaced(void) {
    box *self = box_open("one one one", &usual);
    TEST_CHECK(box_ask(self, "one", "two") == BK_OK);
    box_wait(self);
    TEST_CHECK(bk_finding_do(&self->finding, BK_FINDING_REPLACE_ALL, 0) == BK_OK);
    const bk_do type = {.kind = BK_DO_TYPE, .text = (const uint8_t *)"x", .text_bytes = 1};
    TEST_CHECK(bk_editor_do(&self->world.editor, &type).result == BK_BUSY);
    TEST_CHECK(bk_finding_do(&self->finding, BK_FINDING_NEXT, 0) == BK_BUSY);
    TEST_CHECK(box_ask(self, "o", "") == BK_BUSY);
    box_wait(self);
    editor_world_text(&self->world, "two two two");
    TEST_CHECK(bk_editor_do(&self->world.editor, &type).result == BK_OK);
    editor_world_text(&self->world, "xtwo two two");
    // Closing in the middle leaves the document free.
    TEST_CHECK(box_ask(self, "two", "three") == BK_OK);
    box_wait(self);
    TEST_CHECK(bk_finding_do(&self->finding, BK_FINDING_REPLACE_ALL, 0) == BK_OK);
    bk_finding_close(&self->finding);
    TEST_CHECK(bk_editor_do(&self->world.editor, &type).result == BK_OK);
    editor_world_text(&self->world, "xxtwo two two");
    editor_world_close(&self->world);
}

static void an_edit_in_the_middle_searches_again(void) {
    static char text[512];
    (void)memset(text, 'o', sizeof(text) - 1U); // Each letter may be the start of a match.
    static const char start[] = {'o', 'n', 'e', ' ', 'o', 'n', 'e', ' ', 'o', 'n', 'e', ' '};
    (void)memcpy(text, start, sizeof(start));
    box *self = box_open(text, &usual);
    TEST_CHECK(box_ask(self, "o.e", "") == BK_OK);
    TEST_CHECK(bk_finding_step(&self->finding, 1));
    app_edit(self->world.document, 0, 4, "");
    box_wait(self);
    TEST_CHECK(self->finding.count == 2);
    TEST_CHECK(bk_matches_at(&self->finding.matches, 1).start.at == 4);
    // And what looks for a match leaves it.
    TEST_CHECK(bk_finding_do(&self->finding, BK_FINDING_SELECT_ALL, 0) == BK_OK);
    app_edit(self->world.document, 0, 0, "z");
    TEST_CHECK(!bk_finding_step(&self->finding, 1000));
    TEST_CHECK(self->finding.result == BK_BUSY);
    box_close(self);
}

static void what_does_not_fit_is_said(void) {
    bk_finding_options options = usual;
    options.written_bytes_max = 3;
    options.selections_max = 2;
    box *self = box_open("one one one one", &options);
    TEST_CHECK(box_ask(self, "0123456789012345678901234567890123", "") == BK_LIMIT_REACHED);
    TEST_CHECK(box_ask(self, "one", "four") == BK_OK);
    box_wait(self);
    TEST_CHECK(self->finding.count == 4);
    TEST_CHECK(bk_finding_do(&self->finding, BK_FINDING_REPLACE_ALL, 0) == BK_OK);
    box_wait(self);
    TEST_CHECK(self->finding.result == BK_LIMIT_REACHED);
    editor_world_text(&self->world, "one one one one");
    TEST_CHECK(bk_finding_do(&self->finding, BK_FINDING_SELECT_ALL, 0) == BK_OK);
    box_wait(self);
    TEST_CHECK(self->finding.result == BK_OK);
    TEST_CHECK(self->finding.left_out == 2);
    editor_world_check(&self->world, 1, editor_world_range(0, 4, 0, 7));
    box_close(self);
    // Two parts have more matches than there is room for.
    options = usual;
    options.matches_max = 2;
    options.shown_max = 3;
    self = box_open("one one one\none one one", &options);
    TEST_CHECK(box_ask(self, "one", "") == BK_OK);
    const bk_match scopes[] = {{.start = {0}, .end = {11}}, {.start = {12}, .end = {23}}};
    TEST_CHECK(bk_finding_scopes_set(&self->finding, scopes, 2, false) == BK_OK);
    box_wait(self);
    TEST_CHECK(self->finding.count == 3);
    TEST_CHECK(self->finding.is_cut);
    const bk_match wrong = {.start = {3}, .end = {99}};
    TEST_CHECK(bk_finding_scopes_set(&self->finding, &wrong, 1, false) == BK_INVALID);
    box_close(self);
}

static void a_wrong_pattern_finds_nothing(void) {
    box *self = box_open("one (one", &usual);
    TEST_CHECK(box_ask(self, "(one", "") == BK_OK);
    box_wait(self);
    TEST_CHECK(self->finding.error != BK_PATTERN_GOOD);
    TEST_CHECK(self->finding.count == 0);
    TEST_CHECK(bk_finding_do(&self->finding, BK_FINDING_NEXT, 0) == BK_OK);
    TEST_CHECK(box_ask(self, "\\(one", "") == BK_OK);
    box_wait(self);
    TEST_CHECK(self->finding.error == BK_PATTERN_GOOD);
    TEST_CHECK(self->finding.count == 1);
    const bk_finding_asked bad = {.text = (const uint8_t *)"\xFF", .text_bytes = 1};
    TEST_CHECK(bk_finding_change(&self->finding, &bad, false) == BK_INVALID);
    TEST_CHECK(self->finding.count == 1);
    box_close(self);
}

static void a_document_to_read_is_not_replaced(void) {
    box *self = box_open("one one", &usual);
    TEST_CHECK(box_ask(self, "one", "two") == BK_OK);
    box_wait(self);
    self->world.editor.settings.is_read_only = true;
    TEST_CHECK(bk_finding_do(&self->finding, BK_FINDING_REPLACE, 0) == BK_NOTHING_TO_DO);
    TEST_CHECK(bk_finding_do(&self->finding, BK_FINDING_REPLACE_ALL, 0) == BK_NOTHING_TO_DO);
    TEST_CHECK(bk_finding_do(&self->finding, BK_FINDING_NEXT, 0) == BK_OK);
    editor_world_check(&self->world, 0, editor_world_range(0, 0, 0, 3));
    editor_world_text(&self->world, "one one");
    box_close(self);
}

// The lines without an answer are of the last time that it went over the text (#122).
static void lines_left_are_counted_once(void) {
    static const char text[] = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\nab one";
    static const bk_finding_command commands[] = {BK_FINDING_SELECT_ALL, BK_FINDING_SELECT_ALL,
        BK_FINDING_SELECT_ALL, BK_FINDING_SEARCH, BK_FINDING_SELECT_ALL};
    box *self = box_open(text, &usual);
    TEST_CHECK(box_ask(self, "(a*)*\\1c|one", "") == BK_OK);
    while (bk_finding_step(&self->finding, 100000)) continue;
    TEST_CHECK(self->finding.count == 1);
    TEST_CHECK(self->finding.lines_left == 1);
    for (uint32_t index = 0; index < sizeof(commands) / sizeof(commands[0]); index += 1) {
        TEST_CHECK(bk_finding_do(&self->finding, commands[index], 0) == BK_OK);
        while (bk_finding_step(&self->finding, 100000)) continue;
        TEST_CHECK(self->finding.lines_left == 1);
    }
    self->finding.is_cut = true;
    self->finding.left_out = 1;
    bk_finding_close(&self->finding);
    TEST_CHECK(bk_finding_open(&self->finding, &self->world.editor) == BK_OK);
    TEST_CHECK(self->finding.lines_left == 0);
    TEST_CHECK(self->finding.left_out == 0);
    TEST_CHECK(!self->finding.is_cut);
    box_close(self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(replacing_all_in_rounds_is_one_undo),
        TEST_CASE(what_touches_is_one_edit_also_between_rounds),
        TEST_CASE(nobody_edits_while_all_is_replaced),
        TEST_CASE(an_edit_in_the_middle_searches_again),
        TEST_CASE(what_does_not_fit_is_said),
        TEST_CASE(a_wrong_pattern_finds_nothing),
        TEST_CASE(a_document_to_read_is_not_replaced),
        TEST_CASE(lines_left_are_counted_once),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
