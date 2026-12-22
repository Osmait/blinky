// A text that gives its letters one at a time, and is not the one of a document.
#pragma once

#include "text/letters.h"

/// Its only text, of number 7, has to live as long as the source. There is one at a time.
const bk_letters_source *spelled_source(const char *text);
