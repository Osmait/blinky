// The grammars and a lexer, for the tests.
#pragma once

#include "rules/grammar.h"
#include "rules/lexer.h"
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
