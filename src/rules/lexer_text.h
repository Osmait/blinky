// The parts of a grammar that depend on what matched: texts with `$` inside, guards, and patterns
// that are made while colouring.
#pragma once

#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"

#include <stdbool.h>
#include <stdint.h>

/// What a rule matched, and where.
typedef struct bk_lexer_match {
    uint32_t language;
    uint32_t state_name;
    const uint8_t *text; // From where the rule started.
    uint32_t text_bytes;
    uint32_t groups;
    uint32_t places[2U * BK_PATTERN_GROUPS_MAX];
    bk_name whole; // Or the group that has its own action.
    bool is_end;   // Nothing is left in the line.
} bk_lexer_match;

bk_name bk_lexer_group(const bk_lexer_match *match, uint32_t group);

/// Writes a text in `lexer->scratch`, with every `$` replaced. The answer points there. False if it
/// does not fit.
bool bk_lexer_replace(
    bk_lexer *lexer, const bk_lexer_match *match, uint32_t name, bk_name *replaced);

/// The pattern of a rule that has the name of the state inside. NULL if it is wrong or too large.
const bk_pattern *bk_lexer_late_rule(
    bk_lexer *lexer, uint32_t language, uint32_t rule, bool is_inside, uint32_t state_name);

/// Goes over the cases of an action until one that has none. NULL if there were no steps left.
const bk_action *bk_lexer_decide(
    bk_lexer *lexer, const bk_lexer_match *match, const bk_action *action);
