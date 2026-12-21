// The indentation that a text already has, as `guessIndentation` of Monaco finds it.
#pragma once

#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_GUESS_LINES_MAX 10000U // It looks at no more lines than these.

typedef struct bk_guess {
    uint32_t tab_size;
    bool is_inserting_spaces;
} bk_guess;

/// The guess for a text, or `usual` for what the text says nothing about. It reads the indentation
/// of each line, and little more.
bk_guess bk_guess_indentation(const bk_reader *reader, bk_guess usual);
