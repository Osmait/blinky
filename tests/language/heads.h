// How each line of a text starts, reading all of it, and the two languages that the tests of folds
// use: C# and Python, which has the same marks and gives blank lines to what is above them.
#pragma once

#include "language/indents.h"
#include "rules/grammar.h"
#include "text/document.h"

#include <stdint.h>

#define HEADS_CSHARP 0U
#define HEADS_PYTHON 1U
#define HEADS_PLAIN 2U // None at all.

/// Both languages. They stay until the end of the program.
const bk_languages *heads_languages(void);

bk_indents_rules heads_rules(uint32_t language, uint32_t tab_size);

/// Of every line. Answers how many there are, up to `max`.
uint32_t heads_read(
    const bk_document *document, const bk_indents_rules *rules, bk_head *heads, uint32_t max);

/// The whole text, which is valid until the next call.
const uint8_t *heads_text(const bk_document *document, uint32_t *size);
