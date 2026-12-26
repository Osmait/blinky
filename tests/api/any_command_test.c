// The fuzzers can give each command that there is, and the common ones more often.
#include "api/any_command.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "api/objects.h"
#include "test.h"

#include <stdint.h>

#define BYTE_VALUES 256U
#define KINDS (BK_API_DO_LAST + 1U)

/// How many of the 65,536 pairs of bytes give each command.
static void each_command_comes(const any_commands *commands) {
    uint32_t times[KINDS] = {0};
    for (uint32_t first = 0; first < BYTE_VALUES; first += 1) {
        for (uint32_t second = 0; second < BYTE_VALUES; second += 1) {
            const uint32_t kind = any_command(commands, first, second);
            TEST_CHECK(kind < KINDS);
            times[kind] += 1;
        }
    }
    uint32_t least = UINT32_MAX;
    for (uint32_t kind = 0; kind < KINDS; kind += 1) {
        TEST_CHECK(times[kind] > 0);
        if (times[kind] < least) least = times[kind];
    }
    for (uint32_t index = 0; index < commands->kinds_count; index += 1) {
        TEST_CHECK(times[commands->kinds[index]] > least * 2U);
    }
}

static void the_editor_gets_each_command(void) {
    each_command_comes(&any_commands_of_editor);
}

static void the_proposals_get_each_command(void) {
    each_command_comes(&any_commands_of_proposals);
}

static void the_view_gets_each_command(void) {
    each_command_comes(&any_commands_of_view);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_editor_gets_each_command),
        TEST_CASE(the_proposals_get_each_command),
        TEST_CASE(the_view_gets_each_command),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
