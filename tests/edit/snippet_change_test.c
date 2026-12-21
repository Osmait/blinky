#include "edit/snippet_change.h"

#include "base/result.h"
#include "edit/snippet.h"
#include "edit/snippet_parse.h"
#include "edit/snippet_room.h"
#include "rules/names.h"
#include "test.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

static const bk_snippet_limits large = {.markers_max = 1024, .text_bytes_max = 1U << 16U};
static const bk_snippet_final plain = {.is_inserted = false, .is_enforced = false};

static bool slice_is(const bk_snippet_room *room, bk_slice slice, const char *text) {
    TEST_CHECK(room->result == BK_OK);
    const bk_name name = bk_slice_name(room, slice);
    return name.size == strlen(text) && memcmp(name.text, text, name.size) == 0;
}

// The transform of the first placeholder of a template.
static uint32_t transform_of(bk_snippet_room *room, const char *source) {
    const uint32_t root = bk_snippet_parse(room, snippet_name(source), plain);
    const uint32_t place = snippet_marker(room, root, BK_MARKER_PLACEHOLDER, 0);
    TEST_CHECK(room->markers[place].transform != BK_MARKER_NONE);
    return room->markers[place].transform;
}

static void check_change(const char *source, const char *value, const char *expected) {
    bk_snippet_room *room = snippet_room_open(large);
    const uint32_t transform = transform_of(room, source);
    const bk_slice text = bk_snippet_put(room, snippet_name(value));
    TEST_CHECK(slice_is(room, bk_snippet_transform(room, transform, text), expected));
}

// `Snippet optional transforms are not applied correctly when reusing the same variable, #37702`:
// the second time, and in a copy, it gives the same.
static void again(void) {
    bk_snippet_room *room = snippet_room_open(large);
    const uint32_t root = bk_snippet_parse(
        room, snippet_name("${1/^(.)|-(.)/${1:/upcase}${2:/upcase}/gm}"), plain);
    const uint32_t place = snippet_marker(room, root, BK_MARKER_PLACEHOLDER, 0);
    const uint32_t copy = bk_marker_clone(room, place);
    const bk_slice text = bk_snippet_put(room, snippet_name("my-file-name"));
    const uint32_t transforms[] = {room->markers[place].transform, room->markers[copy].transform};
    TEST_CHECK(transforms[0] != transforms[1]); // The copy has lost the flag `m`.
    for (uint32_t turn = 0; turn < 4; turn += 1) {
        const bk_slice made = bk_snippet_transform(room, transforms[turn % 2U], text);
        TEST_CHECK(slice_is(room, made, "MyFileName"));
    }
}

static void matches(void) {
    check_change("${1/(foo)/${1:+FAR}/g}", "foobarfoobar", "FARbarFARbar");
    check_change("${1/(foo)/${1:+FAR}/}", "foobarfoobar", "FARbarfoobar");
    check_change("${1/(foo)/${2:+FAR}/g}", "foobarfoobar", "barbar");
    check_change("${1/(10)/${1:?It is:It is not}/}", "11", "It is not");
    check_change("${1/x*/-/g}", "abc", "-a-b-c-");
    check_change("${1/x*/-/g}", "", "-");
    check_change("${1/a/b/gy}", "aaca", "bbca");
    check_change("${1/$/\\/end/}", "a", "a/end");
    // An empty match never cuts a letter.
    check_change("${1//-/g}", "\xC3\xA9\xE4\xB8\xAD", "-\xC3\xA9-\xE4\xB8\xAD-");
}

// The room has the text only once: a name that takes two steps leaves nothing behind.
static void steps_leave_nothing(void) {
    bk_snippet_room *room = snippet_room_open(large);
    const bk_slice text = bk_snippet_put(room, snippet_name("fooBar-Baz"));
    const uint32_t before = room->text_count;
    const bk_slice made = bk_snippet_shorthand(room, snippet_name("snakecase"), text);
    TEST_CHECK(slice_is(room, made, "foo_bar_baz"));
    TEST_CHECK(room->text_count == before + made.bytes);
    TEST_CHECK(slice_is(room, text, "fooBar-Baz"));
}

// A pattern that would never end, and a text that grows more than the room.
static void too_much(void) {
    static char value[4000];
    bk_snippet_room *room = snippet_room_open(large);
    const uint32_t slow = transform_of(room, "${1/^(a?){30}(a*)*(b|c\\3)$/x/}");
    (void)memset(value, 'a', 60);
    const bk_slice text = bk_snippet_put(room, snippet_name(value));
    (void)bk_snippet_transform(room, slow, text);
    TEST_CHECK(room->result == BK_OK || room->result == BK_LIMIT_REACHED);
    bk_snippet_room_clear(room);
    const uint32_t long_one = transform_of(room, "${1/a/0123456789012345678901234567890123/g}");
    (void)memset(value, 'a', sizeof(value) - 1U);
    (void)bk_snippet_transform(room, long_one, bk_snippet_put(room, snippet_name(value)));
    TEST_CHECK(room->result == BK_LIMIT_REACHED);
}

int main(void) {
    const test_case cases[] = {
        TEST_CASE(again), TEST_CASE(matches), TEST_CASE(steps_leave_nothing), TEST_CASE(too_much)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
