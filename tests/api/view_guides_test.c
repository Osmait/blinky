// The guides of a view, as an app sees them. `guides_replay` compares them with Monaco.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/brackets_world.h"
#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GUIDES_MAX 32U
#define ALL (BLK_GUIDES_INDENTS | BLK_GUIDES_PAIRS | BLK_GUIDES_ACROSS | BLK_GUIDES_LIGHT_PAIR)

static brackets_world self;
static blk_document_indents *indents;
static blk_guide found[GUIDES_MAX];

static void world_open(const char *text) {
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, text);
    const blk_document_indents_options options = {.size = sizeof(options),
        .language = BLK_LANGUAGE_UNKNOWN,
        .allocator = app_allocator(&self.world.memory),
        .document = self.world.document};
    TEST_CHECK(blk_document_indents_create(&options, &indents) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(self.world.editor, indents) == BLK_OK);
    TEST_CHECK(blk_document_indents_run(indents, 1000) == 1);
}

static void world_close(void) {
    TEST_CHECK(blk_editor_indents_set(self.world.editor, NULL) == BLK_OK);
    blk_document_indents_destroy(indents);
    brackets_world_close(&self);
}

static blk_guides asked(uint32_t flags) {
    return (blk_guides){.size = sizeof(blk_guides),
        .flags = flags,
        .rows_count = 8,
        .guides = found,
        .guides_max = GUIDES_MAX};
}

static void both_kinds(void) {
    world_open("x({\n    a;\n    b\n});");
    view_world_cursor(&self.world, 6);
    blk_guides guides = asked(ALL);
    TEST_CHECK(blk_view_guides(self.world.view, &guides) == BLK_OK);
    // Of `{` in the lines 0, 1 and 2, and across to it in the first one. It takes the place of the
    // ones of the indentation.
    TEST_CHECK(guides.guides_count > 3 && guides.has_more == 0 && guides.is_guess == 0);
    uint32_t across = 0;
    for (uint32_t at = 0; at < guides.guides_count; at += 1) {
        TEST_CHECK(found[at].kind != BLK_GUIDE_INDENT);
        if (found[at].kind == BLK_GUIDE_BOTTOM) across += 1;
        TEST_CHECK(at == 0 || found[at].row >= found[at - 1U].row);
    }
    TEST_CHECK(across > 0);
    guides = asked(BLK_GUIDES_INDENTS | BLK_GUIDES_LIGHT_INDENT);
    TEST_CHECK(blk_view_guides(self.world.view, &guides) == BLK_OK);
    TEST_CHECK(guides.guides_count == 2 && found[0].row == 1 && found[1].row == 2);
    TEST_CHECK(found[0].kind == BLK_GUIDE_INDENT && found[0].is_active == 1 && found[0].x == 0);
    guides = asked(0);
    TEST_CHECK(blk_view_guides(self.world.view, &guides) == BLK_OK && guides.guides_count == 0);
    guides = asked(ALL);
    guides.guides_max = 1;
    TEST_CHECK(blk_view_guides(self.world.view, &guides) == BLK_OK);
    TEST_CHECK(guides.guides_count == 1 && guides.has_more == 1);
    world_close();
}

// Every letter of this text is alone in its run, so a line from right to left is the same one in a
// mirror, and so are its guides.
static void lines_from_right_to_left(void) {
    world_open("x({\n    a;\n    b\n});");
    view_world_cursor(&self.world, 6);
    blk_guides guides = asked(ALL);
    TEST_CHECK(blk_view_guides(self.world.view, &guides) == BLK_OK && guides.guides_count > 3);
    blk_guide plain[GUIDES_MAX];
    const uint32_t count = guides.guides_count;
    for (uint32_t at = 0; at < count; at += 1) {
        plain[at] = found[at];
    }
    blk_view_destroy(self.world.view);
    blk_view_options options = view_world_options(&self.world);
    options.bidi_bytes_max = 1000;
    self.world.settings.direction = BLK_DIRECTION_FROM_RIGHT;
    TEST_CHECK(blk_view_create(&options, &self.world.view) == BLK_OK);
    const uint64_t right = (uint64_t)(self.world.settings.width - self.world.settings.bar_width) *
                           self.world.settings.units;
    guides = asked(ALL);
    TEST_CHECK(blk_view_guides(self.world.view, &guides) == BLK_OK);
    TEST_CHECK(guides.guides_count == count && guides.has_more == 0 && guides.is_guess == 0);
    uint32_t across = 0;
    for (uint32_t at = 0; at < count; at += 1) {
        const bool is_across = plain[at].kind != BLK_GUIDE_PAIR;
        TEST_CHECK(found[at].row == plain[at].row && found[at].kind == plain[at].kind);
        TEST_CHECK(found[at].level == plain[at].level && found[at].width == plain[at].width);
        // One down is a line, and it is on the side where its column starts.
        TEST_CHECK(found[at].x + plain[at].x + (is_across ? plain[at].width : 0) == right);
        if (is_across) across += 1;
    }
    TEST_CHECK(across > 0 && across < count);
    world_close();
}

static void an_editor_without_them(void) {
    world_open("{\n    a\n}");
    TEST_CHECK(blk_editor_indents_set(self.world.editor, NULL) == BLK_OK);
    blk_guides guides = asked(BLK_GUIDES_INDENTS | BLK_GUIDES_LIGHT_BOTH);
    TEST_CHECK(blk_view_guides(self.world.view, &guides) == BLK_OK && guides.guides_count == 0);
    world_close();
}

static void questions_that_are_wrong(void) {
    world_open("{\n    a\n}");
    const blk_guides good = asked(ALL);
    blk_guides wrong[5];
    for (uint32_t at = 0; at < 5; at += 1) {
        wrong[at] = good;
    }
    wrong[0].size -= 1;
    wrong[1].flags = 512;
    wrong[2].guides = NULL;
    wrong[3].rows_count = 0;
    wrong[4].rows_count = 33; // More than `rows_max`.
    for (uint32_t at = 0; at < 5; at += 1) {
        const blk_result expected = at == 1 ? BLK_UNSUPPORTED : BLK_INVALID;
        TEST_CHECK(blk_view_guides(self.world.view, &wrong[at]) == expected);
    }
    world_close();
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(both_kinds),
        TEST_CASE(lines_from_right_to_left),
        TEST_CASE(an_editor_without_them),
        TEST_CASE(questions_that_are_wrong),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
