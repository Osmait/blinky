#include "edit/snippet_template.h"

#include "edit/snippet.h"
#include "edit/snippet_parse.h"
#include "edit/snippet_room.h"
#include "rules/names.h"
#include "test.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

static const bk_snippet_limits large = {.markers_max = 1024, .text_bytes_max = 1U << 16U};
static const bk_snippet_final plain = {.is_inserted = false, .is_enforced = false};

static void check_again(const char *source, const char *expected) {
    bk_snippet_room *room = snippet_room_open(large);
    const uint32_t root = bk_snippet_parse(room, snippet_name(source), plain);
    TEST_CHECK(snippet_template_is(room, root, expected));
}

// `Variable transformation doesn't work if undefined variables are used in the same snippet
// #51769`, and the shapes of a format.
static void transforms(void) {
    check_again("${v/foo/bar/gi}", "${v/foo/bar/ig}");
    check_again("${v/foo/${1:/upcase}_/g}", "${v/foo/${1:/upcase}_/g}");
    check_again(
        "${v/a/$1${2:+x}${3:-y}${4:?x:y}${5:z}/m}", "${v/a/${1}${2:+x}${3:-y}${4:?x:y}${5:-z}/}");
}

// `RegExp.source`: a slash gets its backslash back, but not in a class.
static void regexes(void) {
    check_again("${1//x/}", "${1/(?:)/x/}");
    check_again("${1/a\\/b/x/}", "${1/a\\/b/x/}");
    check_again("${1/[\\/]/x/}", "${1/[/]/x/}");
    check_again("${1/a\nb/x/}", "${1/a\\nb/x/}");
    check_again("${1/a\\\nb/x/}", "${1/a\\nb/x/}");
}

static void escapes(void) {
    uint8_t made[32];
    const bk_name text = snippet_name("a$b}c\\d{e");
    const char expected[] = "a\\$b\\}c\\\\d{e";
    TEST_CHECK(bk_snippet_escape(text, NULL) == strlen(expected));
    TEST_CHECK(bk_snippet_escape(text, made) == strlen(expected));
    TEST_CHECK(memcmp(made, expected, strlen(expected)) == 0);
}

int main(void) {
    const test_case cases[] = {TEST_CASE(transforms), TEST_CASE(regexes), TEST_CASE(escapes)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
