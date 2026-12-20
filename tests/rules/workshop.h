// A workshop and a room to try patterns, for the tests.
#pragma once

#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"

#include <stdint.h>

typedef struct workshop {
    bk_pattern_workshop shop;
    bk_pattern_room room;
    bk_pattern_room room_small; // Without place for marks.
} workshop;

/// The only one, with everything undefined inside.
workshop *workshop_open(void);

/// Compiles a pattern that has to be good. Valid until the next one.
bk_pattern workshop_compile(workshop *self, const char *source, uint32_t flags);
