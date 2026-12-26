#include "api/any_command.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "api/objects.h"
#include "test.h"

#include <stdint.h>

#define BYTE_VALUES 256U

_Static_assert(BK_API_DO_LAST < BYTE_VALUES, "a byte does not say which command it is");

/// The ones that look at the brackets, and the growing, have something to do only in some places.
const any_commands any_commands_of_editor = {.often = 32,
    .kinds_count = 6,
    .kinds = {BLK_DO_BRACKET_JUMP, BLK_DO_BRACKET_JUMP + 1U, BLK_DO_BRACKET_JUMP + 2U,
        BLK_DO_BRACKET_JUMP + 3U, BLK_DO_GROW, BLK_DO_SHRINK}};

const any_commands any_commands_of_proposals = {.often = 200,
    .kinds_count = 8,
    .kinds = {BLK_DO_TYPE, BLK_DO_TYPE, BLK_DO_DELETE_LEFT, BLK_DO_LEFT, BLK_DO_RIGHT, BLK_DO_UNDO,
        BLK_DO_REDO, BLK_DO_ADD_DOWN}};

const any_commands any_commands_of_view = {.often = 160,
    .kinds_count = 8,
    .kinds = {BLK_DO_TYPE, BLK_DO_DOWN, BLK_DO_DOWN + 1U, BLK_DO_END, BLK_DO_BOTTOM, BLK_DO_TOP,
        BLK_DO_UNDO, BLK_DO_REDO}};

uint32_t any_command(const any_commands *self, uint32_t first, uint32_t second) {
    TEST_CHECK(first < BYTE_VALUES && second < BYTE_VALUES);
    if (first < self->often) return self->kinds[first % self->kinds_count];
    return second % (BK_API_DO_LAST + 1U);
}
