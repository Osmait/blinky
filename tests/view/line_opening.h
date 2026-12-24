// How a line starts, for the tests that have no view that knows where the line is.
#pragma once

#include "text/reader.h"
#include "view/hints.h"
#include "view/line_walk.h"

/// `hints` finds the ones of the line, and they stay in the source.
bk_line_source line_opening(
    const bk_line_rules *rules, const bk_reader *reader, bk_hints *hints, bk_line line);
