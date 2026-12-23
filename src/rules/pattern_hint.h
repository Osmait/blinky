// What every match of a pattern has, so that a search can leave behind most of a text without
// running the pattern. `docs/budgets/find.md` says how it is used.
#pragma once

#include "rules/pattern.h"
#include "rules/pattern_parse.h"

/// The hint of the pattern that was just compiled in the workshop. The pattern gives the same
/// matches with it.
bk_pattern_hint bk_pattern_hint_find(const bk_pattern_workshop *shop, const bk_pattern *pattern);
