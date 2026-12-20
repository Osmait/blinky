// From the tree of a pattern to its program.
#pragma once

#include "base/arena.h"
#include "rules/pattern.h"
#include "rules/pattern_parse.h"

#include <stdint.h>

/// Compiles a pattern in the workshop. `made` is valid until the next one, or until it is copied.
bk_pattern_error bk_pattern_compile(bk_pattern_workshop *shop, const uint8_t *source,
    uint32_t source_bytes, uint32_t flags, bk_pattern *made);

/// The same pattern, in an arena. While the arena measures, only the room that it needs is counted.
bk_pattern bk_pattern_copy(bk_arena *arena, const bk_pattern *pattern);
