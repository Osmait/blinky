#include "known.h"

#include "test.h"

#include <stddef.h>
#include <string.h>

static void a_case_has_the_reason_above_it(void) {
    TEST_CHECK(strcmp(known_why("one"), "it waits") == 0);
    TEST_CHECK(strcmp(known_why("two: a space, and a [bracket]"), "it waits") == 0);
    TEST_CHECK(strcmp(known_why("three"), "it is so on purpose") == 0);
    TEST_CHECK(known_why("on") == NULL);
    TEST_CHECK(known_why("[it waits]") == NULL);
    TEST_CHECK(known_why("") == NULL);
}

static void a_list_is_right_both_ways(void) {
    TEST_CHECK(known_unseen() == 3);
    TEST_CHECK(known_check("one", true));
    TEST_CHECK(!known_check("one", false)); // It has to leave the list.
    TEST_CHECK(!known_check("four", true)); // Nobody said why.
    TEST_CHECK(known_check("four", false));
    TEST_CHECK(known_unseen() == 2);
    TEST_CHECK(known_is("three"));
    TEST_CHECK(!known_is("four"));
    TEST_CHECK(known_unseen() == 1);
}

int main(void) {
    known_read(TEST_SOURCE_FOLDER "/tests/samples/known.txt");
    a_case_has_the_reason_above_it();
    a_list_is_right_both_ways();
    return 0;
}
