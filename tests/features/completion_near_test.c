// When there are no distances. The ones that there are, against Monaco, are in
// `completion_near_replay`.
#include "features/completion_near.h"

#include "base/arena.h"
#include "base/result.h"
#include "features/completion_list.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define ITEMS_MAX 4U
#define LINE_MAX 16U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[4096];
static bk_completion_list list;
static bk_completion_near near;
static uint8_t line[LINE_MAX];

static bk_name name(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

static void open(uint32_t near_max) {
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    list = bk_completion_list_create(&arena, ITEMS_MAX, 256);
    near = bk_completion_near_create(&arena, near_max);
}

static void add(const char *label, bk_completion_kind kind) {
    const bk_completion_add to = {.source = 0};
    const bk_completion_proposal proposal = {.label = name(label), .kind = kind};
    TEST_CHECK(bk_completion_list_add(&list, &to, &proposal));
}

static const uint32_t *find(const char *text, uint32_t blocks_count) {
    app_memory app = {0};
    bk_document *document = app_document(&app, text, 256);
    const bk_reader reader = bk_document_reader(document);
    const bk_completion_block blocks[] = {
        {.start = 0, .end = (uint32_t)strlen(text)}, {.start = 0, .end = (uint32_t)strlen(text)}};
    const bk_completion_near_ask ask = {.reader = &reader,
        .line = line,
        .line_bytes_max = sizeof(line),
        .blocks = blocks,
        .blocks_count = blocks_count,
        .word = name("w")};
    const uint32_t *distances = bk_completion_near_find(&near, &list, &ask);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
    return distances;
}

static void what_is_around_and_what_is_not(void) {
    open(ITEMS_MAX);
    add("foo", BK_COMPLETION_TEXT);
    add("bar", BK_COMPLETION_TEXT);
    add("foo", BK_COMPLETION_KEYWORD);
    add("w", BK_COMPLETION_TEXT);
    const uint32_t *distances = find("(foo w\nbar)", 2);
    TEST_CHECK(distances != NULL);
    TEST_CHECK(distances[0] == 0);
    TEST_CHECK(distances[1] == BK_COMPLETION_FAR); // The last line is not looked at.
    TEST_CHECK(distances[2] == BK_COMPLETION_FAR);
    TEST_CHECK(distances[3] == BK_COMPLETION_FAR);
}

static void when_there_are_none(void) {
    open(ITEMS_MAX);
    TEST_CHECK(find("(foo\n)", 1) == NULL); // Nothing to look for.
    add("foo", BK_COMPLETION_TEXT);
    TEST_CHECK(find("(foo\n)", 0) == NULL);
    TEST_CHECK(find("(foo\n)", 1) != NULL);
    TEST_CHECK(find("(foo\nabcdefghijklmnop\n)", 1) != NULL);
    TEST_CHECK(find("(foo\nabcdefghijklmnopq\n)", 1) == NULL); // Too long for a line.
    open(1);
    add("foo", BK_COMPLETION_TEXT);
    TEST_CHECK(find("(foo\n)", 1) != NULL);
    add("bar", BK_COMPLETION_TEXT);
    TEST_CHECK(find("(foo\n)", 1) == NULL);
    open(0);
    add("foo", BK_COMPLETION_TEXT);
    TEST_CHECK(find("(foo\n)", 1) == NULL);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(what_is_around_and_what_is_not),
        TEST_CASE(when_there_are_none),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
