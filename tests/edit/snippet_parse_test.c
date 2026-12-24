#include "edit/snippet_parse.h"

#include "base/result.h"
#include "edit/snippet.h"
#include "edit/snippet_room.h"
#include "rules/names.h"
#include "test.h"

#include <stdint.h>
#include <string.h>

static const bk_snippet_limits large = {.markers_max = 32768, .text_bytes_max = 1U << 20U};
static const bk_snippet_final plain = {.is_inserted = false, .is_enforced = false};

// The tokens of a text, each one as a letter.
static void check_tokens(const char *text, const char *expected) {
    static const char letters[] = "$:,{}\\/|1wo+-?";
    const bk_name name = snippet_name(text);
    uint32_t at = 0;
    uint32_t count = 0;
    bk_snippet_token token = bk_snippet_scan(name, at);
    for (; token.kind != BK_SNIPPET_END; token = bk_snippet_scan(name, at)) {
        TEST_CHECK(token.start == at);
        TEST_CHECK(token.bytes > 0);
        TEST_CHECK(count < strlen(expected));
        TEST_CHECK(letters[token.kind] == expected[count]);
        at += token.bytes;
        count += 1;
    }
    TEST_CHECK(at == name.size);
    TEST_CHECK(count == strlen(expected));
}

// `Scanner` of the tests of Monaco.
static void tokens(void) {
    check_tokens("", "");
    check_tokens("abc", "w");
    check_tokens("{{abc}}", "{{w}}");
    check_tokens("abc() ", "wo");
    check_tokens("abc 123", "wo1");
    check_tokens("$foo", "$w");
    check_tokens("$foo_bar", "$w");
    check_tokens("$foo-bar", "$w-w");
    check_tokens("${foo}", "${w}");
    check_tokens("${1223:foo}", "${1:w}");
    check_tokens("\\${}", "\\${}");
    check_tokens("a1 1a |,/+?", "wo1wo|,/+?");
}

// Thousands of variables inside another do not use the stack. Placeholders would be copied inside
// of each other.
static void deep(void) {
    static char text[(5000U * 6U) + 1U];
    bk_snippet_room *room = snippet_room_open(large);
    uint32_t size = 0;
    for (uint32_t at = 0; at < 5000; at += 1, size += 5) (void)memcpy(text + size, "${v:a", 5);
    (void)memset(text + size, '}', 5000);
    text[size + 5000U] = 0;
    const uint32_t root = bk_snippet_parse(room, snippet_name(text), plain);
    TEST_CHECK(room->result == BK_OK);
    snippet_check(room, root);
    TEST_CHECK(bk_snippet_write(room, root, NULL) == 5000);
    // And without their ends all of them are text.
    bk_snippet_room_clear(room);
    text[size] = 0;
    const uint32_t open = bk_snippet_parse(room, snippet_name(text), plain);
    TEST_CHECK(snippet_is(room, open, text));
    TEST_CHECK(room->markers[open].count == 1);
}

// Each number is twice the one after it. Monaco never ends.
static void growth_ends(void) {
    bk_snippet_room *room = snippet_room_open(large);
    static const char text[] = "$1${1:$2$2}${2:$3$3}${3:$4$4}${4:$5$5}${5:$6$6}${6:$7$7}${7:$8$8}"
                               "${8:$9$9}${9:$10$10}${10:$11$11}${11:$12$12}${12:$13$13}"
                               "${13:$14$14}${14:$15$15}${15:$16$16}${16:$17$17}${17:aaaa}";
    (void)bk_snippet_parse(room, snippet_name(text), plain);
    TEST_CHECK(room->result == BK_LIMIT_REACHED);
    bk_snippet_room_clear(room);
    const uint32_t root = bk_snippet_parse(room, snippet_name("${1:a}$1"), plain);
    TEST_CHECK(snippet_is(room, root, "aa"));
}

// Each one that does not close gives what it has to the one around it, which costs steps too.
static void what_never_closes_has_a_limit(void) {
    static char text[80000];
    uint32_t size = 0;
    for (; size + 8U < sizeof(text); size += 7U) (void)memcpy(&text[size], "${1:$2 ", 8);
    bk_snippet_room *room = snippet_room_open(large);
    (void)bk_snippet_parse(room, snippet_name(text), plain);
    TEST_CHECK(room->result == BK_LIMIT_REACHED);
    bk_snippet_room_clear(room);
    text[70] = 0;
    const uint32_t root = bk_snippet_parse(room, snippet_name(text), plain);
    TEST_CHECK(room->result == BK_OK);
    snippet_check(room, root);
}

// With any size the answer is the same, or that it does not fit.
static void small_rooms(void) {
    static const char text[] = "${3:a ${1:b ${2:c}}} $3 $1 ${4|x,y|} ${v/(.)/${1:/upcase}-/g} $9";
    uint32_t fits = 0;
    for (uint32_t markers = 2; markers < 60; markers += 1) {
        for (uint32_t bytes = 60; bytes < 80; bytes += 3) {
            bk_snippet_room *room = snippet_room_open((bk_snippet_limits){markers, bytes});
            const uint32_t root = bk_snippet_parse(
                room, snippet_name(text), (bk_snippet_final){.is_inserted = true});
            if (room->result == BK_OK) {
                snippet_check(room, root);
                TEST_CHECK(snippet_is(room, root, "a b c a b c b c x  "));
                fits += 1;
            }
            TEST_CHECK(room->result == BK_OK || room->result == BK_LIMIT_REACHED);
        }
    }
    TEST_CHECK(fits > 0);
}

static void final_places(void) {
    bk_snippet_room *room = snippet_room_open(large);
    const bk_snippet_final inserted = {.is_inserted = true};
    const bk_snippet_final enforced = {.is_enforced = true};
    TEST_CHECK(snippet_template_is(room, bk_snippet_parse(room, snippet_name("a"), inserted), "a"));
    TEST_CHECK(
        snippet_template_is(room, bk_snippet_parse(room, snippet_name("a"), enforced), "a$0"));
    TEST_CHECK(
        snippet_template_is(room, bk_snippet_parse(room, snippet_name("$1"), inserted), "$1$0"));
    TEST_CHECK(
        snippet_template_is(room, bk_snippet_parse(room, snippet_name("$0a"), enforced), "$0a"));
}

// A template after another one takes the texts of both.
static void after(void) {
    bk_snippet_room *room = snippet_room_open(large);
    const uint32_t root = bk_snippet_parse(room, snippet_name("${1:one}, "), plain);
    TEST_CHECK(bk_snippet_parse_after(room, root, snippet_name("$1 $2")) == 2);
    TEST_CHECK(snippet_template_is(room, root, "${1:one}, ${1:one} $2"));
    snippet_check(room, root);
}

// What JavaScript takes and the engine does not is not written in another way.
static void other_regexes(void) {
    bk_snippet_room *room = snippet_room_open(large);
    (void)bk_snippet_parse(room, snippet_name("${1/a/b/v}"), plain);
    TEST_CHECK(room->result == BK_UNSUPPORTED);
    bk_snippet_room_clear(room);
    (void)bk_snippet_parse(room, snippet_name("${1/[a--b]/x/v}"), plain);
    TEST_CHECK(room->result == BK_UNSUPPORTED);
    bk_snippet_room_clear(room);
    const uint32_t root = bk_snippet_parse(room, snippet_name("${1/(/b/}"), plain);
    TEST_CHECK(snippet_is(room, root, "${1/(/b/}"));
}

int main(void) {
    const test_case cases[] = {TEST_CASE(tokens), TEST_CASE(deep), TEST_CASE(growth_ends),
        TEST_CASE(what_never_closes_has_a_limit), TEST_CASE(small_rooms), TEST_CASE(final_places),
        TEST_CASE(after), TEST_CASE(other_regexes)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
