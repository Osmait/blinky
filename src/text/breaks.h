// The line breaks of Unicode that no editor shows as one: the separators of lines, U+2028, and of
// paragraphs, U+2029. Monaco calls them unusual line terminators, and offers to remove them.

#pragma once

#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_BREAKS_UNUSUAL_BYTES 3U // Each of them, in UTF-8.

/// The next one from `*at` on, a place of the text. False if there are no more. It reads the text
/// up to it.
bool bk_breaks_next(const bk_reader *reader, uint64_t *at);
