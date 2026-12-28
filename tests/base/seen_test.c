#include "base/seen.h"

#include "test.h"

#include <stdbool.h>
#include <stdint.h>

static void a_mark_is_only_of_its_situation(void) {
    BK_SEEN(CURSORS_JOINED);
#ifdef BLK_SEEN
    for (uint32_t index = 0; index < BK_SITUATIONS_COUNT; index += 1) {
        const bool is_seen = atomic_load_explicit(&bk_seen[index], memory_order_relaxed);
        TEST_CHECK(is_seen == (index == BK_SITUATION_CURSORS_JOINED));
    }
#endif
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(a_mark_is_only_of_its_situation)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
