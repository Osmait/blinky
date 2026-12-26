#include "features/edit_life.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>

#define NONE UINT32_MAX

static void each_one_ends_once(void) {
    bk_edit_life life = {.id = 0};
    bk_edit_end end = {.id = 0};
    TEST_CHECK(!bk_edit_life_told(&life, &end));
    bk_edit_life_begin(&life, 7, true);
    TEST_CHECK(bk_edit_life_show(&life, 3));
    TEST_CHECK(!bk_edit_life_show(&life, 4));
    // The same one again is not another one.
    bk_edit_life_begin(&life, 7, true);
    TEST_CHECK(!bk_edit_life_show(&life, 4));
    TEST_CHECK(!bk_edit_life_told(&life, &end));
    bk_edit_life_begin(&life, 8, true);
    TEST_CHECK(bk_edit_life_told(&life, &end));
    TEST_CHECK(end.id == 7 && end.next == 8 && end.look == 3 && end.was_shown);
    TEST_CHECK(end.ending == BK_EDIT_IGNORED && !end.was_typed_over);
    // Nobody saw it, so nobody rejects it.
    bk_edit_life_end(&life, BK_EDIT_REJECTED, false);
    bk_edit_life_end(&life, BK_EDIT_REJECTED, false);
    TEST_CHECK(bk_edit_life_told(&life, &end));
    TEST_CHECK(end.id == 8 && end.next == NONE && end.ending == BK_EDIT_IGNORED);
    TEST_CHECK(!end.was_shown);
    TEST_CHECK(!bk_edit_life_told(&life, &end));
    bk_edit_life_begin(&life, 9, true);
    TEST_CHECK(bk_edit_life_show(&life, 1));
    bk_edit_life_end(&life, BK_EDIT_IGNORED, true);
    TEST_CHECK(bk_edit_life_told(&life, &end) && end.was_typed_over);
}

static void nobody_asks(void) {
    bk_edit_life life = {.id = 0};
    bk_edit_end end = {.id = 0};
    for (uint32_t id = 0; id < BK_EDIT_ENDS_MAX + 3U; id += 1) {
        bk_edit_life_begin(&life, id, true);
        bk_edit_life_end(&life, BK_EDIT_IGNORED, false);
    }
    TEST_CHECK(bk_edit_life_told(&life, &end) && end.id == 3 && end.lost == 3);
    TEST_CHECK(bk_edit_life_told(&life, &end) && end.id == 4 && end.lost == 0);
}

static void what_tab_does(void) {
    bk_edit_life life = {.id = 0};
    bk_edit_key_question away = {.version = 5};
    bk_edit_key_question near = {.version = 5, .is_near = true};
    TEST_CHECK(bk_edit_life_key(&life, &near) == BK_EDIT_KEY_NONE);
    bk_edit_life_begin(&life, 1, true);
    TEST_CHECK(bk_edit_life_key(&life, &away) == BK_EDIT_KEY_JUMP);
    TEST_CHECK(bk_edit_life_key(&life, &near) == BK_EDIT_KEY_ACCEPT);
    near.is_indenting = true;
    TEST_CHECK(bk_edit_life_key(&life, &near) == BK_EDIT_KEY_NONE);
    near.is_indenting = false;
    // Behind a mark, the first one goes there and the second one accepts.
    near.is_touched = true;
    TEST_CHECK(bk_edit_life_is_mark(&life, &near));
    TEST_CHECK(bk_edit_life_key(&life, &near) == BK_EDIT_KEY_JUMP);
    life.is_jumped = true;
    TEST_CHECK(!bk_edit_life_is_mark(&life, &near));
    TEST_CHECK(bk_edit_life_key(&life, &near) == BK_EDIT_KEY_ACCEPT);
    // Asking from another place changes nothing (#496). Painting it from there forgets the jump.
    TEST_CHECK(bk_edit_life_key(&life, &away) == BK_EDIT_KEY_JUMP);
    TEST_CHECK(!bk_edit_life_is_mark(&life, &near));
    bk_edit_life_look(&life, &near);
    TEST_CHECK(!bk_edit_life_is_mark(&life, &near));
    bk_edit_life_look(&life, &away);
    TEST_CHECK(bk_edit_life_is_mark(&life, &near));
    // A place is only for going there, and has no mark.
    near.is_place = true;
    TEST_CHECK(!bk_edit_life_is_mark(&life, &near));
    TEST_CHECK(bk_edit_life_key(&life, &near) == BK_EDIT_KEY_JUMP);
}

// After one is accepted the next one needs only one key, if all of it can be seen.
static void one_after_another(void) {
    bk_edit_life life = {.id = 0};
    const bk_edit_key_question away = {.version = 5, .is_indenting = true, .wants_mark = true};
    const bk_edit_key_question later = {.version = 6};
    bk_edit_life_flow(&life, 5);
    bk_edit_life_begin(&life, 1, true);
    TEST_CHECK(bk_edit_life_key(&life, &away) == BK_EDIT_KEY_ACCEPT);
    // It was folded since then.
    bk_edit_key_question hidden = away;
    hidden.is_hidden = true;
    TEST_CHECK(bk_edit_life_key(&life, &hidden) == BK_EDIT_KEY_JUMP);
    bk_edit_life_begin(&life, 2, false);
    TEST_CHECK(bk_edit_life_key(&life, &away) == BK_EDIT_KEY_JUMP);
    bk_edit_life_begin(&life, 3, true);
    TEST_CHECK(bk_edit_life_key(&life, &later) == BK_EDIT_KEY_JUMP);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(each_one_ends_once),
        TEST_CASE(nobody_asks),
        TEST_CASE(what_tab_does),
        TEST_CASE(one_after_another),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
