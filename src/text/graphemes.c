#include "text/graphemes.h"

#include "base/assert.h"
#include "base/grapheme.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "text/blocks.h"
#include "text/letters.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

// A place before this one where a grapheme starts for sure, or as far as it may look.
static blk_byte grapheme_safe(const blk_reader *reader, blk_byte place) {
    BLK_ASSERT(place.at > 0);
    blk_letters letters = blk_letters_open(reader, place);
    uint32_t second = 0;
    const bool has_second = blk_letters_back(&letters, &second);
    BLK_ASSERT(has_second);
    while (place.at - letters.place.at < BLK_GRAPHEME_LOOK_BYTES_MAX) {
        const blk_byte between = letters.place;
        uint32_t first = 0;
        if (!blk_letters_back(&letters, &first)) return between;
        if (blk_grapheme_is_apart(first, second)) return between;
        second = first;
    }
    BLK_ASSERT(letters.place.at < place.at);
    return letters.place;
}

blk_byte blk_grapheme_start(const blk_reader *reader, blk_byte place) {
    const uint32_t size_bytes = blk_reader_end(reader).of[BLK_SUM_BYTES];
    BLK_ASSERT(place.at <= size_bytes);
    if (place.at == 0 || place.at == size_bytes) return place;
    blk_letters letters = blk_letters_open(reader, grapheme_safe(reader, place));
    blk_grapheme state = {.has_last = false};
    blk_byte start = letters.place;
    BLK_ASSERT(start.at < place.at);
    // Also the letter after the place: it says whether the place is between two graphemes.
    while (letters.place.at <= place.at) {
        const blk_byte before = letters.place;
        uint32_t point = 0;
        if (!blk_letters_next(&letters, &point)) break;
        if (blk_grapheme_next(&state, point)) start = before;
    }
    return start;
}

blk_byte blk_grapheme_after(const blk_reader *reader, blk_byte place) {
    BLK_ASSERT(place.at <= blk_reader_end(reader).of[BLK_SUM_BYTES]);
    blk_letters letters = blk_letters_open(reader, place);
    blk_grapheme state = {.has_last = false};
    while (letters.place.at - place.at < BLK_GRAPHEME_LOOK_BYTES_MAX) {
        const blk_byte before = letters.place;
        uint32_t point = 0;
        if (!blk_letters_next(&letters, &point)) return before;
        if (blk_grapheme_next(&state, point)) return before;
    }
    BLK_ASSERT(letters.place.at > place.at);
    return letters.place;
}

blk_byte blk_grapheme_before(const blk_reader *reader, blk_byte place) {
    if (place.at == 0) return place;
    blk_letters letters = blk_letters_open(reader, place);
    uint32_t point = 0;
    const bool has_one = blk_letters_back(&letters, &point);
    BLK_ASSERT(has_one);
    BLK_ASSERT(letters.place.at < place.at);
    const blk_byte start = blk_grapheme_start(reader, letters.place);
    BLK_ASSERT(start.at < place.at);
    return start;
}
