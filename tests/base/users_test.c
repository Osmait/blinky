#include "base/users.h"

#include "test.h"

#include <stddef.h>

static void somebody_uses_one_thing_at_a_time(void) {
    bk_users first;
    bk_users second;
    bk_users_open(&first);
    bk_users_open(&second);
    bk_users *used = NULL;
    bk_users_use(&used, NULL);
    TEST_CHECK(used == NULL);
    bk_users_use(&used, &first);
    TEST_CHECK(used == &first && bk_users_has_any(&first) && !bk_users_has_any(&second));
    bk_users_use(&used, &first); // The same one again.
    TEST_CHECK(used == &first && bk_users_has_any(&first));
    bk_users_use(&used, &second);
    TEST_CHECK(used == &second && !bk_users_has_any(&first) && bk_users_has_any(&second));
    bk_users_use(&used, NULL);
    TEST_CHECK(used == NULL && !bk_users_has_any(&second));
}

static void it_is_free_when_the_last_one_leaves(void) {
    bk_users thing;
    bk_users_open(&thing);
    bk_users *users[3] = {NULL};
    for (size_t index = 0; index < 3; index += 1) bk_users_use(&users[index], &thing);
    for (size_t index = 0; index < 3; index += 1) {
        TEST_CHECK(bk_users_has_any(&thing));
        bk_users_use(&users[index], NULL);
    }
    TEST_CHECK(!bk_users_has_any(&thing));
}

static void leave_without_using(void) {
    bk_users thing;
    bk_users_open(&thing);
    bk_users *used = &thing;
    bk_users_use(&used, NULL);
}

static void leaving_without_using_stops(void) {
    TEST_CHECK_ASSERTS(leave_without_using, "count > 0");
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(somebody_uses_one_thing_at_a_time),
        TEST_CASE(it_is_free_when_the_last_one_leaves),
        TEST_CASE(leaving_without_using_stops),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
