// Whether the spans of lines are well made, for the tests of who has them.
#pragma once

#include "view/spans.h"

/// Goes over all of them, and ends the test if something is wrong.
void spans_check(const bk_spans *spans);
