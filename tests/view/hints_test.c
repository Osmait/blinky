#include "view/hints.h"

#include "base/arena.h"
#include "base/result.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define HINTS_MAX 24U
#define TEXT_MAX 512U
#define HINT_TEXT_MAX 60U
#define HEADER_BYTES 8U

static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t memory_of_hints[8192];

typedef struct model_hint {
    bk_mark mark;
    uint32_t turn;
    uint32_t bytes;
    bool is_after;
    uint8_t text[HINT_TEXT_MAX];
} model_hint;

static bk_hints hints_open(uint32_t hints_max, uint32_t text_max) {
    bk_arena arena = bk_arena_open(memory_of_hints, sizeof(memory_of_hints));
    return bk_hints_create(&arena, hints_max, text_max);
}

static bk_result hint_add(bk_hints *hints, uint32_t at, const char *text, bk_mark *added) {
    const bk_hint_options options = {.mark = {.range = {.start = at, .end = at}},
        .text = (const uint8_t *)text,
        .text_bytes = (uint32_t)strlen(text)};
    return bk_hints_add(hints, &options, added);
}

static uint32_t room_of(const model_hint *list, uint32_t count) {
    uint32_t room = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        room += HEADER_BYTES + ((list[index].bytes + 7U) / 8U * 8U);
    }
    return room;
}

// Whether the first one is seen before.
static bool model_is_before(const bk_hints *hints, const model_hint *a, const model_hint *b) {
    const bk_mark_range left = bk_marks_range(&hints->marks, a->mark);
    const bk_mark_range right = bk_marks_range(&hints->marks, b->mark);
    const uint32_t left_at = a->is_after ? left.end : left.start;
    const uint32_t right_at = b->is_after ? right.end : right.start;
    if (left_at != right_at) return left_at < right_at;
    if (a->is_after != b->is_after) return b->is_after;
    return a->turn < b->turn;
}

static const model_hint *model_at(const model_hint *list, uint32_t count, uint32_t index) {
    for (uint32_t at = 0; at < count; at += 1) {
        if (list[at].mark.index == index) return &list[at];
    }
    return NULL;
}

static void hints_check(bk_hints *hints, const model_hint *list, uint32_t count, uint32_t end) {
    const bk_hint_place *found = NULL;
    const uint32_t start = end / 3U;
    const bk_mark_range range = {.start = start, .end = end - start};
    uint32_t expected = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_mark_range own = bk_marks_range(&hints->marks, list[index].mark);
        const uint32_t at = list[index].is_after ? own.end : own.start;
        if (at >= range.start && at <= range.end) expected += 1;
    }
    TEST_CHECK(bk_hints_find(hints, range, &found) == expected);
    const model_hint *before = NULL;
    for (uint32_t index = 0; index < expected; index += 1) {
        const model_hint *own = model_at(list, count, found[index].index);
        TEST_CHECK(own != NULL);
        if (own == NULL) return;
        const bk_mark_range place = bk_marks_range(&hints->marks, own->mark);
        TEST_CHECK(found[index].at == (own->is_after ? place.end : place.start));
        const bk_hint_entry *entry = bk_hints_entry(hints, found[index].index);
        TEST_CHECK(entry->bytes == own->bytes);
        TEST_CHECK(memcmp(bk_hints_text(hints, found[index].index), own->text, own->bytes) == 0);
        if (before != NULL) TEST_CHECK(model_is_before(hints, before, own));
        before = own;
    }
}

static void random_hints_are_as_in_the_list(void) {
    static model_hint list[HINTS_MAX];
    uint32_t refused = 0;
    for (uint32_t seed = 0; seed < 40; seed += 1) {
        test_random random = {.state = seed};
        app_memory memory = {.allocations = 0};
        bk_document *document = app_document(&memory, "a text where they go", 4096);
        bk_hints hints = hints_open(HINTS_MAX, TEXT_MAX);
        TEST_CHECK(bk_marks_attach(&hints.marks, document) == BK_OK);
        uint32_t end = 20;
        uint32_t count = 0;
        uint32_t turn = 0;
        for (uint32_t step = 0; step < 600; step += 1) {
            const uint32_t action = test_random_next(&random) % 8U;
            const uint32_t at = test_random_next(&random) % (end + 1U);
            if (action < 4 && count < HINTS_MAX) {
                model_hint *own = &list[count];
                *own = (model_hint){.turn = turn,
                    .bytes = 1U + (test_random_next(&random) % (HINT_TEXT_MAX - 1U)),
                    .is_after = test_random_next(&random) % 2U == 0};
                turn += 1;
                memset(own->text, (int)('a' + (turn % 26U)), own->bytes);
                const uint32_t far = at + (test_random_next(&random) % (end - at + 1U));
                const bk_hint_options options = {.mark = {.range = {.start = at, .end = far}},
                    .is_after = own->is_after,
                    .text = own->text,
                    .text_bytes = own->bytes};
                const bool fits = room_of(list, count + 1U) <= TEXT_MAX;
                const bk_result result = bk_hints_add(&hints, &options, &own->mark);
                TEST_CHECK(result == (fits ? BK_OK : BK_LIMIT_REACHED));
                count += fits ? 1U : 0U;
                refused += fits ? 0U : 1U;
            } else if (action < 6 && count > 0) {
                const uint32_t index = test_random_next(&random) % count;
                bk_hints_remove(&hints, list[index].mark);
                count -= 1;
                list[index] = list[count];
            } else if (action == 6 && end < 3000) {
                app_edit(document, at, at, "word");
                end += 4;
            } else if (at < end) {
                app_edit(document, at, at + 1U, "");
                end -= 1;
            }
            hints_check(&hints, list, count, end);
        }
        bk_marks_detach(&hints.marks, document);
        TEST_CHECK(bk_document_destroy(document) == BK_OK);
    }
    TEST_CHECK(refused > 0);
}

static void what_is_not_a_hint_is_refused(void) {
    bk_hints hints = hints_open(2, 64);
    bk_mark added;
    TEST_CHECK(hint_add(&hints, 0, "", &added) == BK_INVALID);
    TEST_CHECK(hint_add(&hints, 0, "two\nlines", &added) == BK_INVALID);
    TEST_CHECK(hint_add(&hints, 0, "half \xC3", &added) == BK_INVALID);
    TEST_CHECK(hints.marks.count == 0);
    // Only a width, as the space for a swatch of a colour.
    const bk_hint_options space = {.width = 100};
    TEST_CHECK(bk_hints_add(&hints, &space, &added) == BK_OK);
    TEST_CHECK(bk_hints_entry(&hints, added.index)->width == 100);
    TEST_CHECK(hint_add(&hints, 0, "one", &added) == BK_OK);
    TEST_CHECK(hint_add(&hints, 0, "two", &added) == BK_LIMIT_REACHED);
    bk_hints_clear(&hints);
    TEST_CHECK(hint_add(&hints, 0, "two", &added) == BK_OK);
    TEST_CHECK(memcmp(bk_hints_text(&hints, added.index), "two", 3) == 0);
}

static void remove_one_twice(void) {
    bk_hints hints = hints_open(2, 64);
    bk_mark added;
    TEST_CHECK(hint_add(&hints, 0, "one", &added) == BK_OK);
    bk_hints_remove(&hints, added);
    bk_hints_remove(&hints, added);
}

static void misuse_stops_the_program(void) {
    TEST_CHECK_ASSERTS(remove_one_twice, "bk_marks_is_used");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(random_hints_are_as_in_the_list),
        TEST_CASE(what_is_not_a_hint_is_refused),
        TEST_CASE(misuse_stops_the_program),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
