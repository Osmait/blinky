#include "text/followers.h"

#include "base/result.h"
#include "base/tree_nodes.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct listener {
    uint32_t *turn; // Shared, to know who was first.
    uint32_t turn_last;
    uint32_t leaves;
    uint32_t follows;
    uint32_t finishes;
    uint32_t bytes_before;
    uint32_t bytes_after;
} listener;

static void listener_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool moves_all) {
    listener *self = context;
    TEST_CHECK(self->leaves == self->follows);
    TEST_CHECK(!moves_all);
    self->leaves += 1;
    self->bytes_before = bk_reader_end(reader).of[BK_SUM_BYTES];
    TEST_CHECK(change->end_old.of[BK_SUM_BYTES] <= self->bytes_before);
}

static void listener_follow(void *context, const bk_reader *reader, const bk_change *change) {
    listener *self = context;
    self->follows += 1;
    TEST_CHECK(self->leaves == self->follows);
    self->bytes_after = bk_reader_end(reader).of[BK_SUM_BYTES];
    TEST_CHECK(change->end_new.of[BK_SUM_BYTES] <= self->bytes_after);
    *self->turn += 1;
    self->turn_last = *self->turn;
}

static void listener_finish(void *context, const bk_reader *reader) {
    listener *self = context;
    // Every change was heard, and no other one is on its way.
    TEST_CHECK(self->leaves == self->follows);
    TEST_CHECK(bk_reader_end(reader).of[BK_SUM_BYTES] == self->bytes_after);
    self->finishes += 1;
}

static bk_follower follower_of(listener *context) {
    return (bk_follower){.context = context, .leave = listener_leave, .follow = listener_follow};
}

static void the_end_of_a_command_is_heard_once(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcd", 4096);
    uint32_t turn = 0;
    listener first = {.turn = &turn};
    listener second = {.turn = &turn}; // It does not ask for it.
    bk_follower follower = follower_of(&first);
    follower.finish = listener_finish;
    TEST_CHECK(bk_followers_add(document, &follower) == BK_OK);
    follower = follower_of(&second);
    TEST_CHECK(bk_followers_add(document, &follower) == BK_OK);

    const uint8_t text[] = "x";
    const blk_edit edits[] = {{.start = 0, .end = 1, .text = text, .text_bytes = 1},
        {.start = 1, .end = 1, .text = text, .text_bytes = 1},
        {.start = 4, .end = 4, .text = text, .text_bytes = 1}};
    bk_answer answer;
    TEST_CHECK(
        bk_document_edit(document, &(bk_edit_batch){.edits = edits, .count = 3}, &answer) == BK_OK);
    TEST_CHECK(first.follows == 3 && first.finishes == 1);
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    TEST_CHECK(first.follows == 6 && first.finishes == 2);
    TEST_CHECK(bk_document_redo(document, &answer) == BK_OK);
    TEST_CHECK(first.follows == 9 && first.finishes == 3);
    // Nothing was done.
    TEST_CHECK(bk_document_redo(document, &answer) == BK_NOTHING_TO_DO);
    TEST_CHECK(bk_document_edit(document, &(bk_edit_batch){.count = 0}, &answer) == BK_OK);
    TEST_CHECK(first.finishes == 3);
    TEST_CHECK(second.follows == 9 && second.finishes == 0);
    bk_followers_remove(document, &first);
    TEST_CHECK(bk_document_destroy(document) == BK_BUSY); // One is still there.
    bk_followers_remove(document, &second);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void every_change_is_heard_before_and_after(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcd", 4096);
    uint32_t turn = 0;
    listener first = {.turn = &turn};
    listener second = {.turn = &turn};
    const bk_follower followers[] = {follower_of(&first), follower_of(&second)};
    TEST_CHECK(bk_followers_add(document, &followers[0]) == BK_OK);
    TEST_CHECK(bk_followers_add(document, &followers[1]) == BK_OK);

    app_edit(document, 1, 3, "xyz");
    TEST_CHECK(first.follows == 1);
    TEST_CHECK(first.bytes_before == 4);
    TEST_CHECK(first.bytes_after == 5);
    TEST_CHECK(first.turn_last == 1);
    TEST_CHECK(second.turn_last == 2);

    bk_answer answer;
    TEST_CHECK(bk_document_undo(document, &answer) == BK_OK);
    TEST_CHECK(first.follows == 2);
    TEST_CHECK(first.bytes_before == 5);
    TEST_CHECK(first.bytes_after == 4);

    bk_followers_remove(document, &first);
    TEST_CHECK(bk_document_redo(document, &answer) == BK_OK);
    TEST_CHECK(first.follows == 2);
    TEST_CHECK(second.follows == 3);
    bk_followers_remove(document, &second);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void there_is_a_limit(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcd", 4096);
    uint32_t turn = 0;
    listener listeners[BK_FOLLOWERS_MAX + 1U] = {{.turn = &turn}};
    for (uint32_t index = 0; index <= BK_FOLLOWERS_MAX; index += 1) {
        const bk_follower follower = follower_of(&listeners[index]);
        const bk_result expected = index < BK_FOLLOWERS_MAX ? BK_OK : BK_LIMIT_REACHED;
        TEST_CHECK(bk_followers_add(document, &follower) == expected);
    }
    bk_followers_remove(document, &listeners[7]);
    const bk_follower last = follower_of(&listeners[BK_FOLLOWERS_MAX]);
    TEST_CHECK(bk_followers_add(document, &last) == BK_OK);
    for (uint32_t index = 0; index <= BK_FOLLOWERS_MAX; index += 1) {
        TEST_CHECK(bk_document_destroy(document) == BK_BUSY);
        if (index != 7) bk_followers_remove(document, &listeners[index]);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

// The ones of the core itself come after the others, take none of their places, and do not keep a
// document from going.
static void own_ones_are_not_counted(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcd", 4096);
    uint32_t turn = 0;
    listener owns[3] = {{.turn = &turn}, {.turn = &turn}, {.turn = &turn}};
    bk_follower_own own[3];
    for (uint32_t index = 0; index < 3U; index += 1) {
        own[index] = (bk_follower_own){.follower = follower_of(&owns[index])};
        own[index].follower.finish = index == 0 ? listener_finish : NULL;
        bk_followers_own_add(document, &own[index]);
    }
    app_edit(document, 1, 3, "xyz");
    TEST_CHECK(owns[0].follows == 1 && owns[0].finishes == 1);
    TEST_CHECK(owns[2].bytes_before == 4 && owns[2].bytes_after == 5);
    listener others[BK_FOLLOWERS_MAX] = {{.turn = &turn}};
    for (uint32_t index = 0; index < BK_FOLLOWERS_MAX; index += 1) {
        others[index] = (listener){.turn = &turn};
        const bk_follower follower = follower_of(&others[index]);
        TEST_CHECK(bk_followers_add(document, &follower) == BK_OK);
    }
    bk_followers_own_remove(document, &own[1]);
    turn = 0;
    app_edit(document, 0, 0, "x");
    TEST_CHECK(owns[0].follows == 2 && owns[1].follows == 1 && owns[2].follows == 2);
    TEST_CHECK(others[BK_FOLLOWERS_MAX - 1U].turn_last == BK_FOLLOWERS_MAX);
    TEST_CHECK(owns[0].turn_last > BK_FOLLOWERS_MAX && owns[2].turn_last > BK_FOLLOWERS_MAX);
    for (uint32_t index = 0; index < BK_FOLLOWERS_MAX; index += 1) {
        bk_followers_remove(document, &others[index]);
    }
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void add_the_same_twice(void) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, "abcd", 4096);
    uint32_t turn = 0;
    listener context = {.turn = &turn};
    const bk_follower follower = follower_of(&context);
    TEST_CHECK(bk_followers_add(document, &follower) == BK_OK);
    TEST_CHECK(bk_followers_add(document, &follower) == BK_OK);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(add_the_same_twice, "followers->of[index].context != follower->context");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_change_is_heard_before_and_after),
        TEST_CASE(the_end_of_a_command_is_heard_once),
        TEST_CASE(there_is_a_limit),
        TEST_CASE(own_ones_are_not_counted),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
