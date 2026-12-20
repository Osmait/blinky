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
static ed_byte grapheme_safe(const ed_reader *reader, ed_byte place) {
    ED_ASSERT(place.at > 0);
    ed_letters letters = ed_letters_open(reader, place);
    uint32_t second = 0;
    const bool has_second = ed_letters_back(&letters, &second);
    ED_ASSERT(has_second);
    while (place.at - letters.place.at < ED_GRAPHEME_LOOK_BYTES_MAX) {
        const ed_byte between = letters.place;
        uint32_t first = 0;
        if (!ed_letters_back(&letters, &first)) return between;
        if (ed_grapheme_is_apart(first, second)) return between;
        second = first;
    }
    ED_ASSERT(letters.place.at < place.at);
    return letters.place;
}

ed_byte ed_grapheme_start(const ed_reader *reader, ed_byte place) {
    const uint32_t size_bytes = ed_reader_end(reader).of[ED_SUM_BYTES];
    ED_ASSERT(place.at <= size_bytes);
    if (place.at == 0 || place.at == size_bytes) return place;
    ed_letters letters = ed_letters_open(reader, grapheme_safe(reader, place));
    ed_grapheme state = {.has_last = false};
    ed_byte start = letters.place;
    ED_ASSERT(start.at < place.at);
    // Also the letter after the place: it says whether the place is between two graphemes.
    while (letters.place.at <= place.at) {
        const ed_byte before = letters.place;
        uint32_t point = 0;
        if (!ed_letters_next(&letters, &point)) break;
        if (ed_grapheme_next(&state, point)) start = before;
    }
    return start;
}

ed_byte ed_grapheme_after(const ed_reader *reader, ed_byte place) {
    ED_ASSERT(place.at <= ed_reader_end(reader).of[ED_SUM_BYTES]);
    ed_letters letters = ed_letters_open(reader, place);
    ed_grapheme state = {.has_last = false};
    while (letters.place.at - place.at < ED_GRAPHEME_LOOK_BYTES_MAX) {
        const ed_byte before = letters.place;
        uint32_t point = 0;
        if (!ed_letters_next(&letters, &point)) return before;
        if (ed_grapheme_next(&state, point)) return before;
    }
    ED_ASSERT(letters.place.at > place.at);
    return letters.place;
}

ed_byte ed_grapheme_before(const ed_reader *reader, ed_byte place) {
    if (place.at == 0) return place;
    ed_letters letters = ed_letters_open(reader, place);
    uint32_t point = 0;
    const bool has_one = ed_letters_back(&letters, &point);
    ED_ASSERT(has_one);
    ED_ASSERT(letters.place.at < place.at);
    const ed_byte start = ed_grapheme_start(reader, letters.place);
    ED_ASSERT(start.at < place.at);
    return start;
}
