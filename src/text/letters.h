// Goes over the code points of a text, forwards and backwards. It asks the tree once for each
// piece, and not for each letter. The text may also be of somebody else, as a row of a view, which
// has letters that the document does not have.
#pragma once

#include "base/units.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

/// Who has the letters of some texts, each one with a number, and none of them of the document.
typedef struct bk_letters_source {
    void *context;
    /// Some letters of a text after a byte of it, or before it. None at its end, or at its start.
    bk_chunk (*chunk)(void *context, uint32_t text, uint32_t at, bool is_after);
} bk_letters_source;

/// Valid as long as its reader or its source.
typedef struct bk_letters {
    const bk_reader *reader;
    const bk_letters_source *source; // Instead of the reader, or NULL.
    uint32_t text;                   // Of the source.
    const uint8_t *chunk;
    uint32_t chunk_start; // Where it is in the text.
    uint32_t chunk_bytes;
    bk_byte place; // Always between two letters.
} bk_letters;

/// Starts at a place, for which `bk_reader_is_place` is true.
bk_letters bk_letters_open(const bk_reader *reader, bk_byte place);

/// The same, for who goes from place to place: it only asks the tree if the place is in another
/// piece than the one of `near`.
bk_letters bk_letters_open_near(const bk_reader *reader, bk_byte place, bk_reader_near *near);

/// Starts at a byte of a text of a source. Inside of a letter, it starts at that letter.
bk_letters bk_letters_open_text(const bk_letters_source *source, uint32_t text, bk_byte place);

/// The letter after the place, and moves over it. False at the end, and nothing changes.
bool bk_letters_next(bk_letters *letters, uint32_t *point);

/// The letter before the place, and moves over it. False at the start, and nothing changes.
bool bk_letters_back(bk_letters *letters, uint32_t *point);
