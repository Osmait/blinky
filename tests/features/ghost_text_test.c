#include "features/ghost_text.h"

#include "base/arena.h"
#include "base/result.h"
#include "base/units.h"
#include "features/letter_diff.h"
#include "rules/grammar.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MEMORY_BYTES (4U << 20U)
#define PARTS_MAX 64U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory[MEMORY_BYTES];

// Where a letter is, which is there.
static uint32_t place_of(const char *text, char letter) {
    const char *at = strchr(text, letter);
    TEST_CHECK(at != NULL);
    return (uint32_t)(at - text);
}

// Writes the text with each part of the ghost text between brackets. What is replaced comes between
// brackets too. NULL in `expected` is no ghost text.
static void ghost_is(
    const char *marked, const char *suggestion, bk_ghost_mode mode, const char *expected) {
    char text[256] = "";
    const uint32_t start = place_of(marked, '[');
    const uint32_t end = place_of(marked, ']') - 1U;
    uint32_t size = 0;
    for (uint32_t index = 0; marked[index] != 0; index += 1) {
        if (index == start || index == end + 1U) continue;
        TEST_CHECK(size + 1U < sizeof(text));
        text[size] = marked[index];
        size += 1;
    }
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    const bk_letter_diff_limits limits = {.letters_max = BK_GHOST_LETTERS_MAX, .rounds_max = 100};
    bk_letter_diff diff = bk_letter_diff_create(&arena, &limits);
    app_memory app = {.allocations = 0};
    bk_document *document = app_document(&app, text, 65536);
    const bk_reader reader = bk_document_reader(document);
    const bk_ghost_question question = {.start = {start},
        .end = {end},
        .text = (const uint8_t *)suggestion,
        .text_bytes = (uint32_t)strlen(suggestion),
        .cursor = BK_INDEX_NONE,
        .mode = mode};
    bk_ghost_part list[PARTS_MAX];
    bk_ghost_parts parts = {.parts = list, .max = PARTS_MAX};
    const bool is_shown = bk_ghost_text(&reader, &question, &diff, &parts);
    TEST_CHECK(is_shown == (expected != NULL));
    char written[512] = "";
    uint32_t at = 0;
    for (uint32_t index = 0; index < parts.count && is_shown; index += 1) {
        const bk_ghost_part *part = &list[index];
        char piece[300];
        (void)snprintf(piece, sizeof(piece), "%.*s[%.*s]", (int)(part->place.at - at), &text[at],
            (int)(part->end - part->start), &suggestion[part->start]);
        test_text_add(written, sizeof(written), piece);
        at = part->place.at;
    }
    test_text_add(written, sizeof(written), &text[at]);
    if (expected != NULL) TEST_CHECK(strcmp(written, expected) == 0);
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

static void ghost_is_in_both(const char *marked, const char *suggestion, const char *expected) {
    ghost_is(marked, suggestion, BK_GHOST_PREFIX, expected);
    ghost_is(marked, suggestion, BK_GHOST_SUBWORD, expected);
}

static void ghost_is_inside(const char *marked, const char *suggestion, const char *expected) {
    ghost_is(marked, suggestion, BK_GHOST_PREFIX, NULL);
    ghost_is(marked, suggestion, BK_GHOST_SUBWORD, expected);
}

// "Basic", "Empty ghost text", "Unsupported Case" and "New Line".
static void basic(void) {
    ghost_is_in_both("[foo]baz", "foobar", "foo[bar]baz");
    ghost_is_in_both("[aaa]aaa", "aaaaaa", "aaa[aaa]aaa");
    ghost_is_in_both("[foo]baz", "boobar", NULL);
    ghost_is_in_both("[foo]foo", "foofoo", "foo[foo]foo");
    ghost_is_in_both("foo[]", "bar\nhello", "foo[bar\nhello]");
    ghost_is_in_both("[foo]", "foo", "foo");
    ghost_is_in_both("fo[o\n]", "x\nbar", NULL);
    ghost_is_in_both("fo[o\n]", "o\nbar", "foo\n[bar]");
}

// "Whitespace (indentation)" and "Whitespace (outside of indentation)".
static void indentation(void) {
    ghost_is_in_both("[ foo]", "foobar", " foo[bar]");
    ghost_is_in_both("[\tfoo]", "foobar", "\tfoo[bar]");
    ghost_is_in_both("[\t foo]", "\tfoobar", "\t foo[bar]");
    ghost_is_inside("[\tfoo]", "\t\tfoobar", "\t[\t]foo[bar]");
    ghost_is_in_both("[\t]", "\t\tfoobar", "\t[\tfoobar]");
    ghost_is_in_both("\t[]", "\t", "\t[\t]");
    ghost_is_in_both("\t[\t]", "", "\t\t");
    ghost_is_in_both("[ ]", "return 1", " [return 1]");
    ghost_is_in_both("bar[ foo]", "foobar", NULL);
    ghost_is_in_both("bar[\tfoo]", "foobar", NULL);
    // The blanks after what is replaced are not of the suggestion. Monaco takes them for its own.
    ghost_is_in_both("[]  })", "    g();\n    h();\n", "[    g();\n    h();\n]  })");
    ghost_is_in_both("[] })", "  }", "[  }] })");
    ghost_is_in_both("  []  a", "  b", "  [  b]  a");
    ghost_is_in_both("[  ]  a", "    b", "  [  b]  a");
    ghost_is_in_both("[ ]  a", "\tb", " [b]  a");
}

// "Multi Part Diffing", 1 and 2, and "Parenthesis Matching".
static void several_parts(void) {
    ghost_is_inside("foo[()]", "(x);", "foo([x])[;]");
    ghost_is_inside("[(y ===)]", "(y === 1) { f(); }", "(y ===[ 1])[ { f(); }]");
    ghost_is_inside("[(y ==)]", "(y === 1) { f(); }", "(y ==[= 1])[ { f(); }]");
    ghost_is_inside("[if () ()]", "if (1 == f()) ()", "if ([1 == f()]) ()");
    ghost_is_inside("[)]", "())", "[(])[)]");
    ghost_is_inside("[))]", "(())", "[((]))");
    ghost_is_inside(
        "[console.log()]", "console.log({ label: \"(\" })", "console.log([{ label: \"(\" }])");
}

static void whole_letters(void) {
    // The first byte of both is the same.
    ghost_is_in_both("[\xC3\xA9]", "\xC3\xA8", NULL);
    ghost_is_in_both("[\xC3\xA9]", "\xC3\xA9\xE6\xBC\xA2", "\xC3\xA9[\xE6\xBC\xA2]");
}

// With more than what it compares there is none, and it does not go out of its memory.
static void too_long(void) {
    static uint8_t text[BK_GHOST_LETTERS_MAX + 2U];
    for (uint32_t index = 0; index < sizeof(text); index += 1) text[index] = 'a';
    bk_arena arena = bk_arena_open(memory, sizeof(memory));
    const bk_letter_diff_limits limits = {.letters_max = BK_GHOST_LETTERS_MAX, .rounds_max = 100};
    bk_letter_diff diff = bk_letter_diff_create(&arena, &limits);
    app_memory app = {.allocations = 0};
    bk_document *document = app_document(&app, "x", 65536);
    const bk_reader reader = bk_document_reader(document);
    bk_ghost_part list[1];
    bk_ghost_parts parts = {.parts = list, .max = 1};
    bk_ghost_question question = {.start = {1},
        .end = {1},
        .text = text,
        .text_bytes = BK_GHOST_LETTERS_MAX,
        .cursor = BK_INDEX_NONE};
    TEST_CHECK(bk_ghost_text(&reader, &question, &diff, &parts));
    TEST_CHECK(parts.count == 1);
    TEST_CHECK(list[0].place.at == 1 && list[0].end == BK_GHOST_LETTERS_MAX);
    question.text_bytes += 1;
    TEST_CHECK(!bk_ghost_text(&reader, &question, &diff, &parts));
    TEST_CHECK(bk_document_destroy(document) == BK_OK);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(basic),
        TEST_CASE(indentation),
        TEST_CASE(several_parts),
        TEST_CASE(whole_letters),
        TEST_CASE(too_long),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
