// The order of a line whose letters go in two directions (UAX #9). It gives a level to each letter:
// even goes to the right, and odd to the left. `docs/budgets/bidi.md` says what for.
//
// A line may be cut in parts, as the tokens of a program. A part with a letter from right to left
// is an isolate: what is inside does not change the order of the others.
#pragma once

#include "base/arena.h"

#include <stdbool.h>
#include <stdint.h>

/// `max_depth` of UAX #9: no letter asks for a deeper level.
#define BK_BIDI_DEPTH_MAX 125U

/// `Bidi_Class`, with the names of Unicode.
typedef enum bk_bidi_class {
    BK_BIDI_L,
    BK_BIDI_R,
    BK_BIDI_AL,
    BK_BIDI_EN,
    BK_BIDI_ES,
    BK_BIDI_ET,
    BK_BIDI_AN,
    BK_BIDI_CS,
    BK_BIDI_NSM,
    BK_BIDI_BN,
    BK_BIDI_B,
    BK_BIDI_S,
    BK_BIDI_WS,
    BK_BIDI_ON,
    BK_BIDI_LRE,
    BK_BIDI_LRO,
    BK_BIDI_RLE,
    BK_BIDI_RLO,
    BK_BIDI_PDF,
    BK_BIDI_LRI,
    BK_BIDI_RLI,
    BK_BIDI_FSI,
    BK_BIDI_PDI,
} bk_bidi_class;

#define BK_BIDI_CLASSES 23U

typedef struct bk_bidi_bracket {
    uint32_t key; // The same for the two of a pair.
    bool is_open;
} bk_bidi_bracket;

/// The last line that was resolved. Its arrays have one entry for each byte.
typedef struct bk_bidi {
    uint8_t *classes; // With marks over them.
    uint8_t *levels;
    uint32_t *links; // The next letter of the same sequence.
    uint32_t *pairs; // The other bracket, and what an isolate needs.
    uint32_t bytes_max;
    const uint8_t *text; // Of whoever opened it.
    uint32_t bytes;
    uint32_t base;
    bool is_control_shown;
    bool has_cuts;
    bool has_brackets;
    uint32_t seen; // The classes that its letters had at the start, a bit for each one.
} bk_bidi;

bk_bidi_class bk_bidi_classify(uint32_t point);

/// False if it is not a bracket of a pair.
bool bk_bidi_bracket_find(uint32_t point, bk_bidi_bracket *bracket);

/// Whether a text may have some letter that does not go to the right. Most texts are left behind by
/// their first bytes.
bool bk_bidi_is_needed(const uint8_t *text, uint32_t bytes);

/// Looks for the first strong letter of a line (P2 and P3), that is given in pieces.
typedef struct bk_bidi_seek {
    uint32_t isolates; // That are open.
    bool is_found;
    bool is_from_right;
} bk_bidi_seek;

void bk_bidi_seek_add(bk_bidi_seek *seek, uint32_t point);

/// Over an arena that measures it only counts. Zero bytes take nothing.
bk_bidi bk_bidi_create(bk_arena *arena, uint32_t bytes_max);

/// Starts a line, which is whole letters and stays there while somebody asks about it. The letters
/// that change the order do nothing if they are shown as any other.
void bk_bidi_open(bk_bidi *own, const uint8_t *text, uint32_t bytes, bool is_control_shown);

/// A part starts at a byte. The start of the line does not need one.
void bk_bidi_cut(bk_bidi *own, uint32_t at);

/// Whether a part starts at a byte, or the line starts or ends there.
bool bk_bidi_is_cut(const bk_bidi *own, uint32_t at);

/// Gives a level to everything. `base` is the one of the line: zero, or one from right to left.
void bk_bidi_resolve(bk_bidi *own, uint32_t base);

/// The blanks at the end of a row go with the line (L1). The rows of a line come in any order.
void bk_bidi_row_end(bk_bidi *own, uint32_t start, uint32_t end);

/// The level of the letter that has a byte.
uint32_t bk_bidi_level(const bk_bidi *own, uint32_t at);
