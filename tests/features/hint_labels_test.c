#include "features/hint_labels.h"

#include "blinky.h"
#include "test.h"

#include <stdint.h>
#include <string.h>

static blk_hint_label label(const char *text, uint32_t line, uint32_t hint) {
    return (blk_hint_label){.text = {.text = (const uint8_t *)text, .text_bytes = strlen(text)},
        .line = line,
        .hint = hint,
        .room = BLK_HINT_ROOM_ANY};
}

static void shown_is(const blk_hint_label *one, uint32_t shown, uint32_t bytes, uint32_t units) {
    TEST_CHECK(one->shown == shown);
    TEST_CHECK(one->shown_bytes == bytes);
    TEST_CHECK(one->shown_units == units);
}

static void up_to_a_maximum(void) {
    // The third one starts another line, so it has all of the room.
    blk_hint_label labels[] = {
        label(": int", 1, 0), label("name:", 1, 1), label("x", 1, 2), label(": string", 2, 0)};
    bk_hint_labels_fit(labels, 4, 8);
    shown_is(&labels[0], BLK_HINT_LABEL_WHOLE, 5, 5);
    shown_is(&labels[1], BLK_HINT_LABEL_CUT, 3, 4);
    shown_is(&labels[2], BLK_HINT_LABEL_HIDDEN, 0, 0);
    shown_is(&labels[3], BLK_HINT_LABEL_WHOLE, 8, 8);
    bk_hint_labels_fit(labels, 4, 0);
    shown_is(&labels[2], BLK_HINT_LABEL_WHOLE, 1, 1);
}

static void the_parts_of_a_hint(void) {
    blk_hint_label labels[] = {label("Map<", 1, 0), label("String", 1, 0), label(">", 1, 0)};
    bk_hint_labels_fit(labels, 3, 6);
    shown_is(&labels[0], BLK_HINT_LABEL_WHOLE, 4, 4);
    shown_is(&labels[1], BLK_HINT_LABEL_CUT, 2, 3);
    shown_is(&labels[2], BLK_HINT_LABEL_HIDDEN, 0, 0);
}

static void letters_of_two_units(void) {
    blk_hint_label labels[] = {label("a\xF0\x9F\x98\x80z", 1, 0)};
    bk_hint_labels_fit(labels, 1, 2); // Half of the face would fit.
    shown_is(&labels[0], BLK_HINT_LABEL_CUT, 1, 2);
    bk_hint_labels_fit(labels, 1, 3);
    shown_is(&labels[0], BLK_HINT_LABEL_CUT, 5, 4);
}

static void with_the_room_of_before(void) {
    blk_hint_label labels[] = {label("abcdef", 1, 0), label("gh", 1, 1), label("i", 1, 2)};
    const uint32_t had[] = {4, 5};
    bk_hint_labels_keep(labels, 3, had, 2);
    bk_hint_labels_fit(labels, 3, 0);
    shown_is(&labels[0], BLK_HINT_LABEL_CUT, 3, 4);
    TEST_CHECK(labels[0].pad == 0);
    shown_is(&labels[1], BLK_HINT_LABEL_WHOLE, 2, 2);
    TEST_CHECK(labels[1].pad == 3);
    shown_is(&labels[2], BLK_HINT_LABEL_CUT, 0, 1);
}

static void what_is_left_over(void) {
    blk_hint_label labels[] = {label("ab", 1, 0), label("cd", 1, 0)};
    const uint32_t had[] = {4, 5, 1};
    bk_hint_labels_keep(labels, 2, had, 3);
    TEST_CHECK(labels[0].room == 10 && labels[1].room == 10);
    bk_hint_labels_fit(labels, 2, 0);
    TEST_CHECK(labels[0].pad == 0);
    TEST_CHECK(labels[1].pad == 6);
    bk_hint_labels_keep(labels, 0, had, 3);
}

// An app may give the `room` of the label of before, which has no limit in most of them.
static void had_without_a_limit(void) {
    blk_hint_label labels[] = {label("ab", 1, 0), label("cd", 1, 0), label("ef", 1, 1)};
    const uint32_t had[] = {BLK_HINT_ROOM_ANY, BLK_HINT_ROOM_ANY, BLK_HINT_ROOM_ANY};
    for (uint32_t count = 1; count <= 3U; count += 1) {
        bk_hint_labels_keep(labels, 3, had, count);
        TEST_CHECK(labels[0].room == BLK_HINT_ROOM_ANY - 1U);
        TEST_CHECK(labels[1].room == BLK_HINT_ROOM_ANY - 1U);
        TEST_CHECK(labels[2].room == (count == 1U ? 0 : BLK_HINT_ROOM_ANY - 1U));
        bk_hint_labels_fit(labels, 3, 0);
        shown_is(&labels[0], BLK_HINT_LABEL_WHOLE, 2, 2);
        shown_is(&labels[1], BLK_HINT_LABEL_WHOLE, 2, 2);
        TEST_CHECK(labels[1].pad == BLK_HINT_ROOM_ANY - 5U);
    }
}

static void what_is_not_in_order(void) {
    blk_hint_label labels[] = {label("a", 2, 0), label("b", 1, 0)};
    TEST_CHECK(!bk_hint_labels_are_good(labels, 2));
    labels[1].line = 2;
    labels[0].hint = 1;
    TEST_CHECK(!bk_hint_labels_are_good(labels, 2));
    labels[1].hint = 1;
    TEST_CHECK(bk_hint_labels_are_good(labels, 2));
}

// The hints of a line are never longer than what they may be. The ones with a room are not wider
// than it, but for the letter that says that there is more when nothing was left, as in Monaco.
static void by_chance(void) {
    test_random random = {.state = 20261223};
    for (uint32_t round = 0; round < 20000; round += 1) {
        blk_hint_label labels[8];
        uint32_t hint = 0;
        uint32_t room = BLK_HINT_ROOM_ANY;
        for (uint32_t index = 0; index < 8; index += 1) {
            if (index == 0 || test_random_next(&random) % 2U == 0) {
                hint += 1;
                const uint32_t some = 1U + (uint32_t)(test_random_next(&random) % 12U);
                room = test_random_next(&random) % 2U == 0 ? BLK_HINT_ROOM_ANY : some;
            }
            const uint32_t skipped = (uint32_t)(test_random_next(&random) % 9U);
            labels[index] = label(&"abcdefghi"[skipped], 1, hint);
            labels[index].room = room;
        }
        const uint32_t most = (uint32_t)(test_random_next(&random) % 30U);
        bk_hint_labels_fit(labels, 8, most);
        uint32_t all = 0;
        uint32_t own = 0;
        for (uint32_t index = 0; index < 8; index += 1) {
            if (index == 0 || labels[index].hint != labels[index - 1U].hint) own = 0;
            own += labels[index].shown_units + labels[index].pad;
            all += labels[index].shown_bytes;
            const uint32_t limit = labels[index].room;
            TEST_CHECK(limit == BLK_HINT_ROOM_ANY || own <= limit + 1U);
        }
        TEST_CHECK(most == 0 || all <= most);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(up_to_a_maximum),
        TEST_CASE(the_parts_of_a_hint),
        TEST_CASE(letters_of_two_units),
        TEST_CASE(with_the_room_of_before),
        TEST_CASE(what_is_left_over),
        TEST_CASE(had_without_a_limit),
        TEST_CASE(what_is_not_in_order),
        TEST_CASE(by_chance),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
