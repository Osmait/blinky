#include "text/graphemes.h"

#include "base/assert.h"
#include "base/grapheme.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "text/blocks.h"
#include "text/letters.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// A place before this one where a grapheme starts for sure, or as far as it may look.
static bk_letters grapheme_safe(const bk_letters *place) {
    BK_ASSERT(place->place.at > 0);
    bk_letters letters = *place;
    uint32_t second = 0;
    const bool has_second = bk_letters_back(&letters, &second);
    BK_ASSERT(has_second);
    while (place->place.at - letters.place.at < BK_GRAPHEME_LOOK_BYTES_MAX) {
        bk_letters before = letters;
        uint32_t first = 0;
        if (!bk_letters_back(&before, &first)) break;
        if (bk_grapheme_is_apart(first, second)) break;
        letters = before;
        second = first;
    }
    BK_ASSERT(letters.place.at < place->place.at);
    return letters;
}

bk_byte bk_grapheme_start_at(const bk_letters *place) {
    BK_ASSERT(place != NULL);
    const uint32_t here = place->place.at;
    bk_letters after = *place;
    uint32_t point = 0;
    if (here == 0 || !bk_letters_next(&after, &point)) return place->place;
    bk_letters letters = grapheme_safe(place);
    bk_grapheme state = {.has_last = false};
    bk_byte start = letters.place;
    BK_ASSERT(start.at < here);
    // Also the letter after the place: it says whether the place is between two graphemes.
    while (letters.place.at <= here) {
        const bk_byte before = letters.place;
        if (!bk_letters_next(&letters, &point)) break;
        if (bk_grapheme_next(&state, point)) start = before;
    }
    return start;
}

bk_byte bk_grapheme_after_at(const bk_letters *place) {
    BK_ASSERT(place != NULL);
    const bk_byte here = place->place;
    bk_letters letters = *place;
    bk_grapheme state = {.has_last = false};
    while (letters.place.at - here.at < BK_GRAPHEME_LOOK_BYTES_MAX) {
        const bk_byte before = letters.place;
        uint32_t point = 0;
        if (!bk_letters_next(&letters, &point)) return before;
        if (bk_grapheme_next(&state, point)) return before;
    }
    BK_ASSERT(letters.place.at > here.at);
    return letters.place;
}

bk_byte bk_grapheme_before_at(const bk_letters *place) {
    BK_ASSERT(place != NULL);
    bk_letters letters = *place;
    uint32_t point = 0;
    if (!bk_letters_back(&letters, &point)) return place->place;
    BK_ASSERT(letters.place.at < place->place.at);
    return bk_grapheme_start_at(&letters);
}

bk_byte bk_grapheme_start(const bk_reader *reader, bk_byte place) {
    BK_ASSERT(reader != NULL);
    BK_ASSERT(place.at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    const bk_letters letters = bk_letters_open(reader, place);
    return bk_grapheme_start_at(&letters);
}

bk_byte bk_grapheme_after(const bk_reader *reader, bk_byte place) {
    BK_ASSERT(reader != NULL);
    BK_ASSERT(place.at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    const bk_letters letters = bk_letters_open(reader, place);
    return bk_grapheme_after_at(&letters);
}

bk_byte bk_grapheme_end(const bk_reader *reader, bk_byte place) {
    const bk_byte start = bk_grapheme_start(reader, place);
    bk_byte after = bk_grapheme_after(reader, start);
    BK_ASSERT(start.at <= place.at);
    // From so far, looking forward as much may end at the place, or a letter after it.
    if (place.at - start.at >= BK_GRAPHEME_LOOK_BYTES_MAX / 2U) {
        const uint32_t other = bk_grapheme_after(reader, place).at;
        if (other > after.at) after.at = other;
    }
    BK_ASSERT(after.at > place.at || after.at == bk_reader_end(reader).of[BK_SUM_BYTES]);
    return after;
}

bk_byte bk_grapheme_before(const bk_reader *reader, bk_byte place) {
    BK_ASSERT(reader != NULL);
    BK_ASSERT(place.at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    const bk_letters letters = bk_letters_open(reader, place);
    return bk_grapheme_before_at(&letters);
}
