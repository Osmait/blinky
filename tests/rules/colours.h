// The grammars and a lexer, for the tests.
#pragma once

#include "rules/grammar.h"
#include "rules/lexer.h"
#include "rules/lexer_line.h"
#include "test.h"
#include "text/app.h"

#include <stdint.h>

/// All the grammars of Monaco.
bk_languages *colours_languages(app_memory *memory);

/// The one with that id, or the end of the test.
uint32_t colours_language(const bk_languages *languages, const char *name);

#define COLOURS_LEXERS 2U

/// An empty lexer. The one that was in that place goes away.
void colours_lexer(
    const bk_languages *languages, const bk_lexer_limits *limits, uint32_t place, bk_lexer *lexer);

/// That `bk_lexer_type_at` has the type of the whole line at each column, whatever columns were
/// asked before: going forward, back, and jumping. `state` is the one before the line.
void colours_columns_check(
    bk_lexer *lexer, uint32_t state, const bk_line_text *line, const bk_line_colours *whole);

/// Cuts a line many times, in places that `random` says, and compares what `bk_lexer_line_keeps`
/// answers with the colours of each whole line. How many cuts changed nothing.
uint32_t colours_cuts_check(
    bk_lexer *lexer, uint32_t state, const bk_line_text *line, test_random *random);
