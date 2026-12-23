// The places and the decorations that Blinky and Monaco are both measured with, for E6 of PLAN.md.
// The same text gives the same ones.
#pragma once

#include "corpus.h"
#include "text/document.h"

#include <stdint.h>

#define DATA_PLACES 2000U
#define DATA_MARKS 10000U
#define DATA_SHARE 1000000U

typedef struct data_place {
    uint32_t byte;
    uint32_t share; // Of `DATA_SHARE`, for a scroll.
} data_place;

/// A piece of one line.
typedef struct data_mark {
    uint32_t start;
    uint32_t end;
} data_mark;

/// Leaves only the first lines, if `lines` is not zero.
void data_lines_cut(corpus *text, uint32_t lines);

/// `DATA_PLACES` by chance.
void data_places(const bk_document *document, data_place *places);

/// Two lists of `DATA_MARKS`, one after the other.
void data_marks(const bk_document *document, data_mark *marks);
