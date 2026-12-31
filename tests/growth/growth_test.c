// Everything that the table does costs what it says when the text gets four times as large.
//
// Usage: growth_test [PART PARTS] | growth_test --say [NAME] | growth_test --wrong
#include "growth.h"

#include "blinky.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// More than what the core does at once: 1,024 lines to indent, or 1,000 to colour in a frame. With
// less, the small text would leave nothing for later and the large one would.
#define SIZE 2000U
#define TIMES 4U
// Below it a difference is of some step here or there, and not of what grows.
#define WORK_SMALL 3000U
// What is left for later may start at some size, so it may cost this more for each line, about as
// much as reading and folding it again.
#define WORK_LATER 1000U
// What one call that was told to read 1,000 lines may take, however few the small text left. For
// the same work gcc counts from 2.1 to 2.8 times as many pieces of code as clang, which joins some
// of them before.
#ifdef __clang__
#define WORK_CALL 8000000U
#else
#define WORK_CALL 20000000U
#endif
// What it takes to sort all the cursors three times: to go over them, to join them and to show
// them.
#define WORK_SORT 45000000U
#define NAME_MAX 120U

// What an app sees of all that a row may change. The numbers of a row that changes nothing are the
// ones of a command that had nothing to do, and guard nothing.
typedef struct seen {
    uint64_t version;    // Of the text.
    uint64_t selections; // Where each one is.
    blk_view_info view;  // The scroll, and the rows and the width of the text.
} seen;

typedef struct cost {
    uint64_t action;
    uint64_t undo;
    uint64_t rest;
    uint64_t longest; // Of the calls that were told how many lines to read, before any frame.
    bool is_changed;
} cost;

static void row_run(growth_world *world, const growth_row *row) {
    if (row->run != NULL) {
        row->run(world, row);
        return;
    }
    const blk_editor_command command = {.size = sizeof(command),
        .kind = row->command,
        .flags = row->flags,
        .way = row->way,
        .text = (const uint8_t *)row->letters,
        .text_bytes = row->letters == NULL ? 0 : strlen(row->letters)};
    const blk_result result = blk_editor_do(world->editor, &command, NULL);
    if (result != BLK_OK) (void)fprintf(stderr, "%s: %s\n", row->name, blk_result_name(result));
    TEST_CHECK(result == BLK_OK);
}

static seen seen_of(const growth_world *world) {
    seen now = {.view = {.size = sizeof(now.view)}};
    blk_document_info document = {.size = sizeof(document)};
    TEST_CHECK(blk_document_info_get(world->document, &document) == BLK_OK);
    now.version = document.version;
    const uint32_t count = blk_editor_selections(world->editor, NULL, 0);
    blk_selection *selections = malloc(count * sizeof(blk_selection));
    TEST_CHECK(selections != NULL);
    TEST_CHECK(blk_editor_selections(world->editor, selections, count) == count);
    now.selections = count;
    for (uint32_t index = 0; index < count; index += 1) {
        now.selections = (now.selections * 31U) + selections[index].anchor;
        now.selections = (now.selections * 31U) + selections[index].cursor;
    }
    free(selections);
    TEST_CHECK(blk_view_info_get(world->view, &now.view) == BLK_OK);
    return now;
}

static bool has_changed(const seen *before, const seen *after) {
    const blk_view_info *old = &before->view;
    const blk_view_info *now = &after->view;
    return before->version != after->version || before->selections != after->selections ||
           old->scroll_top != now->scroll_top || old->scroll_left != now->scroll_left ||
           old->rows_count != now->rows_count;
}

static cost cost_of(const growth_row *row, uint32_t size) {
    growth_world world;
    growth_world_open(&world, row, size);
    if (row->prepare != NULL) {
        row->prepare(&world, row);
        (void)growth_rest(&world);
        growth_frame(&world);
        (void)growth_rest(&world);
    }
    cost found;
    const seen before = seen_of(&world);
    growth_work_start();
    row_run(&world, row);
    growth_frame(&world);
    found.action = growth_work();
    const seen after = seen_of(&world);
    found.is_changed = has_changed(&before, &after);
    growth_work_start();
    (void)growth_rest(&world);
    found.rest = growth_work();
    growth_work_start();
    // Nothing to do is right for what does not edit.
    const blk_result undone = blk_document_undo(world.document, NULL);
    TEST_CHECK(undone == BLK_OK || undone == BLK_NOTHING_TO_DO);
    growth_frame(&world);
    found.undo = growth_work();
    (void)growth_rest(&world);
    // An app may do some of it before the next frame, which would leave less.
    const blk_result again = blk_document_redo(world.document, NULL);
    TEST_CHECK(again == BLK_OK || again == BLK_NOTHING_TO_DO);
    found.longest = growth_rest(&world);
    growth_world_close(&world);
    return found;
}

static bool is_within(growth_limit limit, uint64_t small, uint64_t large) {
    if (large <= WORK_SMALL) return true;
    // A quarter more in both: what is sorted, and the levels of a tree.
    if (limit == GROWTH_AS_MUCH) return large <= (small * TIMES * 5U / 4U) + WORK_SMALL;
    return large <= (small * 5U / 4U) + WORK_SMALL;
}

static bool is_within_later(growth_limit limit, uint64_t small, uint64_t large) {
    const uint64_t more = limit == GROWTH_AS_MUCH ? (uint64_t)SIZE * TIMES * WORK_LATER : 0;
    return is_within(limit, small, large > more ? large - more : 0);
}

// Whether no call does more than it was told. A line has no limit, so a text of only one says
// nothing of it.
static bool is_within_call(const growth_row *row, uint64_t small, uint64_t large) {
    const bool has_lines = row->text <= GROWTH_NEST || row->text == GROWTH_TAGS ||
                           row->text == GROWTH_QUOTES || row->text == GROWTH_BLOCKS;
    if (!has_lines || row->has_long_lines || large <= WORK_CALL) return true;
    return is_within(GROWTH_HARDLY, small, large);
}

static double ratio_of(uint64_t small, uint64_t large) {
    return (double)large / (double)(small > 0 ? small : 1U);
}

static void cost_say(const char *name, bool is_right, const cost *small, const cost *large) {
    (void)printf("%s\n    %s %10llu x%-6.1f undo %10llu x%-6.1f rest %10llu x%-6.1f "
                 "its longest call %10llu x%-6.1f\n",
        name, is_right ? "  " : "NO", (unsigned long long)large->action,
        ratio_of(small->action, large->action), (unsigned long long)large->undo,
        ratio_of(small->undo, large->undo), (unsigned long long)large->rest,
        ratio_of(small->rest, large->rest), (unsigned long long)large->longest,
        ratio_of(small->longest, large->longest));
}

static bool cost_check(const growth_row *row, const cost *small, const cost *large) {
    return is_within(row->limit, small->action, large->action) &&
           is_within(row->limit, small->undo, large->undo) &&
           is_within_later(row->limit_rest, small->rest, large->rest) &&
           is_within_call(row, small->longest, large->longest);
}

/// The same cursors as they go in the text, and in another order: it may cost sorting them, and no
/// more than twice. If it does, it has to grow too much too, as in another order other cursors win
/// where two of them edit the same. Growing alone does not say it: a text of five lines has lines
/// that are too long for something only when it is large.
static bool order_check(const growth_row *row, growth_order order, bool is_said) {
    growth_row one = *row;
    one.has_fifths = row->cursors == GROWTH_WORDS && order == GROWTH_DEALT;
    const cost sorted = cost_of(&one, SIZE * TIMES);
    one.order = order;
    const cost other = cost_of(&one, SIZE * TIMES);
    bool is_right = other.action <= (sorted.action * 2U) + WORK_SORT &&
                    other.undo <= (sorted.undo * 2U) + WORK_SMALL &&
                    other.rest <= (sorted.rest * 2U) + WORK_SMALL;
    if (!is_right) {
        const cost small = cost_of(&one, SIZE);
        is_right = cost_check(row, &small, &other);
    }
    if (is_right && !is_said) return true;
    char name[NAME_MAX];
    TEST_CHECK(snprintf(name, sizeof(name), "%s, %s", row->name,
                   order == GROWTH_DEALT ? "dealt" : "backwards") > 0);
    cost_say(name, is_right, &sorted, &other);
    return is_right;
}

static bool row_check(const growth_row *row, bool is_said) {
    const cost small = cost_of(row, SIZE);
    const cost large = cost_of(row, SIZE * TIMES);
    const bool is_said_so = small.is_changed != row->is_still && large.is_changed != row->is_still;
    if (!is_said_so) {
        (void)printf("%s: %s\n", row->name,
            row->is_still ? "it says that it changes nothing, and it does"
                          : "it changes nothing, so it guards nothing: see `is_still`");
    }
    bool is_right = is_said_so && cost_check(row, &small, &large);
    if (!is_right || is_said) cost_say(row->name, is_right, &small, &large);
    const bool has_many = row->cursors == GROWTH_LINES || row->cursors == GROWTH_WORDS;
    if (!has_many || row->is_in_turns) return is_right;
    is_right = order_check(row, GROWTH_BACKWARDS, is_said) && is_right;
    return order_check(row, GROWTH_DEALT, is_said) && is_right;
}

static int wrong_check(void) {
    uint32_t passed = 0;
    for (uint32_t index = 0; index < growth_wrong_count; index += 1) {
        passed += row_check(&growth_wrong[index], false) ? 1U : 0U;
    }
    (void)printf("%u of %u that cost too much were not seen\n", passed, growth_wrong_count);
    return passed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int count, char **arguments) {
    if (count > 1 && strcmp(arguments[1], "--wrong") == 0) return wrong_check();
    const bool is_said = count > 1 && strcmp(arguments[1], "--say") == 0;
    const char *name = is_said && count > 2 ? arguments[2] : NULL;
    const bool has_parts = !is_said && count == 3;
    const uint32_t part = has_parts ? (uint32_t)strtoul(arguments[1], NULL, 10) : 0;
    const uint32_t parts = has_parts ? (uint32_t)strtoul(arguments[2], NULL, 10) : 1;
    TEST_CHECK(part < parts);
    uint32_t wrong = 0;
    for (uint32_t index = part; index < growth_rows_count; index += parts) {
        const growth_row *row = &growth_rows[index];
        if (name != NULL && strstr(row->name, name) == NULL) continue;
        if (!row_check(row, is_said)) wrong += 1;
    }
    if (wrong > 0) {
        (void)printf("%u cost too much more with a text %u times as large\n", wrong, TIMES);
    }
    return wrong == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
