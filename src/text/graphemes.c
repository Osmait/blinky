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
static bk_byte grapheme_safe(const bk_reader *reader, bk_byte place) {
    BK_ASSERT(place.at > 0);
    bk_letters letters = bk_letters_open(reader, place);
    uint32_t second = 0;
    const bool has_second = bk_letters_back(&letters, &second);
    BK_ASSERT(has_second);
    while (place.at - letters.place.at < BK_GRAPHEME_LOOK_BYTES_MAX) {
        const bk_byte between = letters.place;
        uint32_t first = 0;
        if (!bk_letters_back(&letters, &first)) return between;
        if (bk_grapheme_is_apart(first, second)) return between;
        second = first;
    }
    BK_ASSERT(letters.place.at < place.at);
    return letters.place;
}

bk_byte bk_grapheme_start(const bk_reader *reader, bk_byte place) {
    const uint32_t size_bytes = bk_reader_end(reader).of[BK_SUM_BYTES];
    BK_ASSERT(place.at <= size_bytes);
    if (place.at == 0 || place.at == size_bytes) return place;
    bk_letters letters = bk_letters_open(reader, grapheme_safe(reader, place));
    bk_grapheme state = {.has_last = false};
    bk_byte start = letters.place;
    BK_ASSERT(start.at < place.at);
    // Also the letter after the place: it says whether the place is between two graphemes.
    while (letters.place.at <= place.at) {
        const bk_byte before = letters.place;
        uint32_t point = 0;
        if (!bk_letters_next(&letters, &point)) break;
        if (bk_grapheme_next(&state, point)) start = before;
    }
    return start;
}

bk_byte bk_grapheme_after(const bk_reader *reader, bk_byte place) {
    BK_ASSERT(place.at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    bk_letters letters = bk_letters_open(reader, place);
    bk_grapheme state = {.has_last = false};
    while (letters.place.at - place.at < BK_GRAPHEME_LOOK_BYTES_MAX) {
        const bk_byte before = letters.place;
        uint32_t point = 0;
        if (!bk_letters_next(&letters, &point)) return before;
        if (bk_grapheme_next(&state, point)) return before;
    }
    BK_ASSERT(letters.place.at > place.at);
    return letters.place;
}

bk_byte bk_grapheme_before(const bk_reader *reader, bk_byte place) {
    if (place.at == 0) return place;
    bk_letters letters = bk_letters_open(reader, place);
    uint32_t point = 0;
    const bool has_one = bk_letters_back(&letters, &point);
    BK_ASSERT(has_one);
    BK_ASSERT(letters.place.at < place.at);
    const bk_byte start = bk_grapheme_start(reader, letters.place);
    BK_ASSERT(start.at < place.at);
    return start;
}
