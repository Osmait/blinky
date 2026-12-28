#include "edit/snippet.h"

#include "base/result.h"
#include "edit/snippet_parse.h"
#include "edit/snippet_room.h"
#include "edit/snippet_template.h"
#include "test.h"

#include <stddef.h>
#include <stdint.h>

static const bk_snippet_limits large = {.markers_max = 1024, .text_bytes_max = 4096};
static const bk_snippet_final plain = {.is_inserted = false, .is_enforced = false};

// `Snippet order for placeholders, #28185` of Monaco: the final one is the last.
static void order(void) {
    TEST_CHECK(bk_placeholder_compare(10, 2) == 1);
    TEST_CHECK(bk_placeholder_compare(2, 10) == -1);
    TEST_CHECK(bk_placeholder_compare(0, 2) == 1);
    TEST_CHECK(bk_placeholder_compare(2, 0) == -1);
    TEST_CHECK(bk_placeholder_compare(0, 0) == 0);
    TEST_CHECK(bk_placeholder_compare(7, 7) == 0);
}

// Two texts that touch are one, and without copying if they touch in the room too.
static void texts_join(void) {
    bk_snippet_room *room = snippet_room_open(large);
    const uint32_t root = bk_marker_add(room, BK_MARKER_ROOT);
    const bk_slice one = bk_snippet_put(room, snippet_name("one"));
    const bk_slice two = bk_snippet_put(room, snippet_name("two"));
    bk_marker_append_text(room, root, one);
    bk_marker_append_text(room, root, two);
    TEST_CHECK(room->text_count == 6);
    TEST_CHECK(room->markers[root].count == 1);
    const uint32_t more = bk_marker_add(room, BK_MARKER_TEXT);
    room->markers[more].text = one;
    bk_marker_append(room, root, more);
    TEST_CHECK(room->markers[root].count == 1);
    TEST_CHECK(snippet_is(room, root, "onetwoone"));
    snippet_check(room, root);
}

// `TextmateSnippet#replace 1/2` and `2/2` of Monaco.
static void replaces(void) {
    bk_snippet_room *room = snippet_room_open(large);
    const uint32_t root = bk_snippet_parse(room, snippet_name("aaa${1:bbb${2:ccc}}$0"), plain);
    const uint32_t second = snippet_marker(room, root, BK_MARKER_PLACEHOLDER, 1);
    const uint32_t nested = bk_snippet_parse(room, snippet_name("ddd$1eee$0"), plain);
    bk_marker_replace_all(room, second, nested);
    TEST_CHECK(snippet_is(room, root, "aaabbbdddeee"));
    TEST_CHECK(snippet_template_is(room, root, "aaa${1:bbbddd$1eee$0}$0"));
    TEST_CHECK(room->markers[nested].count == 0);
    snippet_check(room, root);
    const uint32_t inner = snippet_marker(room, root, BK_MARKER_PLACEHOLDER, 1);
    TEST_CHECK(room->markers[inner].parent == snippet_marker(room, root, BK_MARKER_PLACEHOLDER, 0));
    TEST_CHECK(snippet_offset(room, root, inner) == 9);
}

// What was replaced comes back: in the middle, at the end, and one inside of another.
static void puts_back(void) {
    bk_snippet_room *room = snippet_room_open(large);
    const uint32_t root = bk_snippet_parse(room, snippet_name("a${1:b}c${2:d}"), plain);
    const uint32_t first = snippet_marker(room, root, BK_MARKER_PLACEHOLDER, 0);
    const uint32_t second = snippet_marker(room, root, BK_MARKER_PLACEHOLDER, 1);
    uint32_t cells[3];
    cells[0] = bk_marker_replace_all(
        room, first, bk_snippet_parse(room, snippet_name("x${3:y}z${4:w}"), plain));
    const uint32_t nested = snippet_marker(room, root, BK_MARKER_PLACEHOLDER, 1);
    cells[1] = bk_marker_replace_all(
        room, nested, bk_snippet_parse(room, snippet_name("k${5:l}${6:m}"), plain));
    cells[2] = bk_marker_replace_all(
        room, second, bk_snippet_parse(room, snippet_name("e${7:f}g"), plain));
    TEST_CHECK(snippet_is(room, root, "axyzklmcefg"));
    snippet_check(room, root);
    bk_marker_put_back(room, second, cells[2]);
    snippet_check(room, root);
    bk_marker_put_back(room, nested, cells[1]);
    snippet_check(room, root);
    TEST_CHECK(snippet_is(room, root, "axyzwcd"));
    bk_marker_put_back(room, first, cells[0]);
    snippet_check(room, root);
    TEST_CHECK(snippet_template_is(room, root, "a${1:b}c${2:d}"));
}

// A copy has nothing of the first one.
static void copies(void) {
    bk_snippet_room *room = snippet_room_open(large);
    const uint32_t root = bk_snippet_parse(room, snippet_name("${1:a${2|x,y|}${v:b}}"), plain);
    const uint32_t first = snippet_marker(room, root, BK_MARKER_PLACEHOLDER, 0);
    const uint32_t copy = bk_marker_clone(room, first);
    bk_marker_text_set(room, snippet_marker(room, copy, BK_MARKER_VARIABLE, 0),
        bk_snippet_put(room, snippet_name("other")));
    TEST_CHECK(snippet_is(room, first, "axb"));
    TEST_CHECK(snippet_is(room, copy, "axother"));
    TEST_CHECK(bk_marker_choice(room, snippet_marker(room, copy, BK_MARKER_PLACEHOLDER, 1)) !=
               BK_MARKER_NONE);
    TEST_CHECK(bk_marker_choice(room, copy) == BK_MARKER_NONE);
}

static void first_reason_stays(void) {
    bk_snippet_room *room = snippet_room_open((bk_snippet_limits){2, 4});
    TEST_CHECK(bk_snippet_reserve(room, 5) == NULL);
    TEST_CHECK(room->result == BK_LIMIT_REACHED);
    bk_snippet_fail(room, BK_UNSUPPORTED);
    TEST_CHECK(room->result == BK_LIMIT_REACHED);
    TEST_CHECK(bk_snippet_reserve(room, 1) == NULL);
    bk_snippet_room_clear(room);
    TEST_CHECK(bk_snippet_reserve(room, 4) != NULL);
}

int main(void) {
    const test_case cases[] = {TEST_CASE(order), TEST_CASE(texts_join), TEST_CASE(replaces),
        TEST_CASE(puts_back), TEST_CASE(copies), TEST_CASE(first_reason_stays)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
