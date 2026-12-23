// What `lsp/glob.h` promises that no test of Monaco asks.
#define BLK_UNSTABLE
#include "lsp/glob.h"

#include "blinky.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static bool matches(const char *pattern, const char *path) {
    return bk_lsp_glob_matches(piece(pattern), piece(path));
}

static void the_usual_ones(void) {
    TEST_CHECK(matches("**/*.{ts,js}", "/a/b/c.js"));
    TEST_CHECK(!matches("**/*.{ts,js}", "/a/b/c.jsx"));
    TEST_CHECK(matches("example.[0-9]", "example.7"));
    TEST_CHECK(!matches("example.[!0-9]", "example.7"));
    TEST_CHECK(matches("a/**", "a") && matches("a/**", "a/b/c") && !matches("a/**", "ab"));
    TEST_CHECK(matches(" *.c ", "a.c"));
}

static void letters_of_more_bytes(void) {
    TEST_CHECK(matches("?.c", "\xF0\x9F\x98\x80.c"));
    TEST_CHECK(matches("[\xC3\xA0-\xC3\xBC]", "\xC3\xB1"));
    TEST_CHECK(!matches("[\xC3\xA0-\xC3\xBC]", "n"));
    // What is no text is for nobody.
    TEST_CHECK(!matches("*", "\xC3") && !matches("\xC3*", "a"));
}

static void what_makes_no_sense(void) {
    TEST_CHECK(!matches("", "") && !matches("  ", "a"));
    TEST_CHECK(!matches("{a,b", "a") && !matches("[a", "a"));
}

static void the_limits(void) {
    static char pattern[2U * BK_LSP_GLOB_PARTS_MAX];
    (void)memset(pattern, 'a', sizeof(pattern) - 1U);
    // One part more says that it ends.
    pattern[BK_LSP_GLOB_PARTS_MAX - 1U] = '\0';
    TEST_CHECK(matches(pattern, pattern));
    pattern[BK_LSP_GLOB_PARTS_MAX - 1U] = 'a';
    pattern[BK_LSP_GLOB_PARTS_MAX] = '\0';
    TEST_CHECK(!matches(pattern, pattern));
    // The worst for who tries each way: it ends at once.
    static char path[4096];
    (void)memset(path, 'a', sizeof(path) - 1U);
    for (size_t at = 0; at < 200; at += 1) pattern[at] = at % 2U == 0 ? '*' : 'a';
    pattern[200] = 'b';
    pattern[201] = '\0';
    TEST_CHECK(!matches(pattern, path));
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_usual_ones),
        TEST_CASE(letters_of_more_bytes),
        TEST_CASE(what_makes_no_sense),
        TEST_CASE(the_limits),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
