// The lines of two texts, each one with a number for what it says: two lines with the same number
// are equal, and it is not a guess, because the texts are compared.
//
// It reads each text once, a part in each call.
#pragma once

#include "base/arena.h"
#include "features/diff_side.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

#define BK_DIFF_LINES_MAX (1U << 28U)

typedef struct bk_diff_text {
    bk_reader reader; // With a snapshot, valid until it goes.
    bk_diff_line *lines;
    uint32_t count;
} bk_diff_text;

typedef struct bk_diff_slot {
    uint32_t hash;
    uint32_t name; // Zero if nobody is here.
} bk_diff_slot;

/// The line that is being read.
typedef struct bk_diff_reading {
    uint64_t hash_whole;
    uint64_t hash_text;
    uint64_t hash_text_end; // Up to the last letter that is no blank.
    uint32_t text_end_units;
    uint32_t text_start_units;
    uint32_t text_end_bytes;
    bool has_text;
    bk_diff_line line;
} bk_diff_reading;

typedef struct bk_diff_lines {
    bk_diff_text texts[BK_DIFF_SIDES];
    uint32_t lines_max; // Of each text.
    bk_diff_slot *slots;
    uint32_t slots_max; // A power of two.
    uint32_t side;      // The one that is being read. `BK_DIFF_SIDES` at the end.
    uint32_t at;        // Its next byte.
    bk_diff_reading reading;
} bk_diff_lines;

/// The memory for the lines. They stay until the object goes.
bk_diff_lines bk_diff_lines_create(bk_arena *arena, uint32_t lines_max);

/// The table that finds equal lines. Its memory is only used while reading, so others can use it
/// afterwards. The size is for the memory that it needs.
uint32_t bk_diff_lines_slots(uint32_t lines_max);

/// Starts to read. Both texts have to fit.
void bk_diff_lines_open(bk_diff_lines *lines, const bk_reader *original, const bk_reader *modified,
    bk_diff_slot *slots);

/// Reads some bytes. True when there are no more.
bool bk_diff_lines_run(bk_diff_lines *lines, uint32_t *work);

/// Where a line ends, before its line break.
uint32_t bk_diff_text_line_end(const bk_diff_text *text, uint32_t line);

bk_diff_side bk_diff_text_side(const bk_diff_text *text);
