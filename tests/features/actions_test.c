// Also what `codeAction.test.ts` of Monaco has.
#include "features/actions.h"

#include "blinky.h"

#include "base/result.h"
#include "edit/cursor.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static blk_piece piece(const char *text) {
    return (blk_piece){
        .text = (const uint8_t *)text, .text_bytes = text == NULL ? 0 : strlen(text)};
}

static blk_action action(uint32_t id, const char *kind, uint32_t flags) {
    return (blk_action){.kind = piece(kind), .id = id, .flags = flags};
}

static blk_actions_info chosen(
    blk_action *actions, uint32_t count, const char *include, uint32_t flags, const char *exclude) {
    const blk_piece excludes = piece(exclude);
    const blk_actions_filter filter = {.size = sizeof(filter),
        .flags = flags,
        .include = piece(include),
        .excludes = &excludes,
        .excludes_count = exclude == NULL ? 0 : 1U};
    blk_actions_info info = {.count = UINT32_MAX};
    bk_actions_choose(actions, count, &filter, &info);
    return info;
}

static void ids_are(const blk_action *actions, const char *expected) {
    for (uint32_t index = 0; expected[index] != '\0'; index += 1) {
        TEST_CHECK(actions[index].id == (uint32_t)(expected[index] - '0'));
    }
}

static void in_order(void) {
    blk_action by_problem[] = {action(0, "", 0), action(1, "", BLK_ACTION_SOLVES), action(2, "", 0),
        action(3, "", 0), action(4, "", 0), action(5, "", BLK_ACTION_SOLVES)};
    TEST_CHECK(chosen(by_problem, 6, NULL, 0, NULL).count == 6);
    ids_are(by_problem, "150234");
    blk_action mixed[] = {action(0, "x", BLK_ACTION_OF_AI | BLK_ACTION_SOLVES),
        action(1, "x", BLK_ACTION_PREFERRED), action(2, "x", BLK_ACTION_SOLVES),
        action(3, "x", BLK_ACTION_SOLVES | BLK_ACTION_PREFERRED), action(4, "x", 0)};
    const blk_actions_info info = chosen(mixed, 5, NULL, 0, NULL);
    ids_are(mixed, "32140");
    TEST_CHECK(info.has_ai == 1 && info.is_all_ai == 0 && info.has_fix == 0);
}

static void by_kind(void) {
    blk_action all[] = {action(0, "a", 0), action(1, "b", 0), action(2, "a.b", 0), action(3, "", 0),
        action(4, "ab", 0)};
    blk_action some[5];
    memcpy(some, all, sizeof(all));
    TEST_CHECK(chosen(some, 5, "a", 0, NULL).count == 2);
    ids_are(some, "02");
    memcpy(some, all, sizeof(all));
    TEST_CHECK(chosen(some, 5, "a.b", 0, NULL).count == 1);
    ids_are(some, "2");
    memcpy(some, all, sizeof(all));
    TEST_CHECK(chosen(some, 5, "a.b.c", 0, NULL).count == 0);
    memcpy(some, all, sizeof(all));
    TEST_CHECK(chosen(some, 5, "", 0, NULL).count == 4); // Every kind, and it has to have one.
    memcpy(some, all, sizeof(all));
    TEST_CHECK(chosen(some, 5, NULL, 0, "a").count == 3);
    ids_are(some, "134");
}

static void the_ones_of_the_source(void) {
    blk_action two[] = {action(0, "source", 0), action(1, "b", 0)};
    blk_action same[2];
    memcpy(same, two, sizeof(two));
    TEST_CHECK(chosen(same, 2, NULL, 0, NULL).count == 1);
    ids_are(same, "1");
    TEST_CHECK(chosen(two, 2, "source", BLK_ACTIONS_OF_SOURCE, NULL).count == 1);
    ids_are(two, "0");
    // What is asked for is inside of what is left out.
    blk_action three[] = {action(0, "source", 0), action(1, "source.test", 0), action(2, "c", 0)};
    TEST_CHECK(chosen(three, 3, "source.test", BLK_ACTIONS_OF_SOURCE, "source").count == 1);
    ids_are(three, "1");
}

static void what_there_is(void) {
    blk_action fixes[] = {action(0, "quickfix.spelling", BLK_ACTION_PREFERRED),
        action(1, "quickfix", BLK_ACTION_DISABLED), action(2, "refactor", BLK_ACTION_PREFERRED)};
    const blk_actions_info info = chosen(fixes, 3, NULL, 0, NULL);
    TEST_CHECK(info.count == 3 && info.good == 2);
    TEST_CHECK(info.has_fix == 1 && info.has_ai == 0 && info.is_all_ai == 0);
    blk_action off[] = {action(0, "quickfix", BLK_ACTION_PREFERRED | BLK_ACTION_DISABLED)};
    const blk_actions_info none = chosen(off, 1, NULL, 0, NULL);
    TEST_CHECK(none.good == 0 && none.has_fix == 0 && none.is_all_ai == 1);
    blk_action preferred[] = {
        action(0, "quickfix", 0), action(1, "quickfix", BLK_ACTION_PREFERRED)};
    TEST_CHECK(chosen(preferred, 2, NULL, BLK_ACTIONS_PREFERRED, NULL).count == 1);
    ids_are(preferred, "1");
}

static bool may(const char *include, uint32_t flags, const char *exclude, const char *kind) {
    const blk_piece excludes = piece(exclude);
    const blk_actions_filter filter = {.size = sizeof(filter),
        .flags = flags,
        .include = piece(include),
        .excludes = &excludes,
        .excludes_count = exclude == NULL ? 0 : 1U};
    return bk_actions_may_give(&filter, piece(kind));
}

static void whom_to_ask(void) {
    TEST_CHECK(may(NULL, 0, NULL, "refactor"));
    TEST_CHECK(!may("quickfix", 0, NULL, "refactor"));
    TEST_CHECK(!may("refactor", 0, "refactor.sub", "refactor.sub"));
    // It offers more than what is asked for, or less.
    TEST_CHECK(may("refactor.move", 0, NULL, "refactor"));
    TEST_CHECK(may("refactor", 0, NULL, "refactor.move"));
    TEST_CHECK(!may(NULL, 0, NULL, "source.fixAll"));
    TEST_CHECK(may(NULL, BLK_ACTIONS_OF_SOURCE, NULL, "source.fixAll"));
    TEST_CHECK(may(NULL, 0, NULL, "sources"));
}

static bool on_code(const char *text, uint32_t line, uint32_t anchor, uint32_t place) {
    app_memory memory = {.allocations = 0};
    bk_document *document = app_document(&memory, text, 4096);
    const bk_reader reader = bk_document_reader(document);
    const bk_selection selection = {
        .anchor = {.line = {line}, .column = anchor}, .place = {.line = {line}, .column = place}};
    const bool is_on_code = bk_actions_is_on_code(&reader, &selection);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return is_on_code;
}

// `lightbulb.enabled: onCode`.
static void where_a_lamp_is(void) {
    TEST_CHECK(!on_code("", 0, 0, 0));
    TEST_CHECK(!on_code("a\n\nb", 1, 0, 0));
    TEST_CHECK(on_code("ab", 0, 0, 0));
    TEST_CHECK(on_code("ab", 0, 2, 2));
    TEST_CHECK(!on_code(" a", 0, 0, 0));
    TEST_CHECK(on_code(" a", 0, 1, 1));
    TEST_CHECK(!on_code("a ", 0, 2, 2));
    TEST_CHECK(on_code("a  b", 0, 1, 1));
    TEST_CHECK(!on_code("a  b", 0, 2, 2));
    TEST_CHECK(on_code("a  b", 0, 3, 3));
    TEST_CHECK(on_code("    ", 0, 1, 2));
    TEST_CHECK(!on_code("a\xC2\xA0\t", 0, 3, 3)); // A space that does not break is a blank too.
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(in_order),
        TEST_CASE(by_kind),
        TEST_CASE(the_ones_of_the_source),
        TEST_CASE(what_there_is),
        TEST_CASE(whom_to_ask),
        TEST_CASE(where_a_lamp_is),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
