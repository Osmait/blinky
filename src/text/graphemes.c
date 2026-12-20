#include "text/graphemes.h"

#include "base/assert.h"
#include "base/grapheme.h"
#include "base/tree_nodes.h"
#include "text/blocks.h"
#include "text/letters.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stdint.h>

// A place before this one where a grapheme starts for sure, or as far as it may look.
static uint32_t grapheme_safe(const ed_reader *reader, uint32_t byte) {
    ED_ASSERT(byte > 0);
    ed_letters letters = ed_letters_open(reader, byte);
    uint32_t second = 0;
    const bool has_second = ed_letters_back(&letters, &second);
    ED_ASSERT(has_second);
    while (byte - letters.byte < ED_GRAPHEME_LOOK_BYTES_MAX) {
        const uint32_t between = letters.byte;
        uint32_t first = 0;
        if (!ed_letters_back(&letters, &first)) return 0;
        if (ed_grapheme_is_apart(first, second)) return between;
        second = first;
    }
    ED_ASSERT(letters.byte < byte);
    return letters.byte;
}

uint32_t ed_grapheme_start(const ed_reader *reader, uint32_t byte) {
    const uint32_t size_bytes = ed_reader_end(reader).of[ED_SUM_BYTES];
    ED_ASSERT(byte <= size_bytes);
    if (byte == 0 || byte == size_bytes) return byte;
    ed_letters letters = ed_letters_open(reader, grapheme_safe(reader, byte));
    ed_grapheme state = {.has_last = false};
    uint32_t start = letters.byte;
    ED_ASSERT(start < byte);
    // Also the letter after the place: it says whether the place is between two graphemes.
    while (letters.byte <= byte) {
        const uint32_t before = letters.byte;
        uint32_t point = 0;
        if (!ed_letters_next(&letters, &point)) break;
        if (ed_grapheme_next(&state, point)) start = before;
    }
    return start;
}

uint32_t ed_grapheme_after(const ed_reader *reader, uint32_t byte) {
    ED_ASSERT(byte <= ed_reader_end(reader).of[ED_SUM_BYTES]);
    ed_letters letters = ed_letters_open(reader, byte);
    ed_grapheme state = {.has_last = false};
    while (letters.byte - byte < ED_GRAPHEME_LOOK_BYTES_MAX) {
        const uint32_t before = letters.byte;
        uint32_t point = 0;
        if (!ed_letters_next(&letters, &point)) return before;
        if (ed_grapheme_next(&state, point)) return before;
    }
    ED_ASSERT(letters.byte > byte);
    return letters.byte;
}

uint32_t ed_grapheme_before(const ed_reader *reader, uint32_t byte) {
    if (byte == 0) return 0;
    ed_letters letters = ed_letters_open(reader, byte);
    uint32_t point = 0;
    const bool has_one = ed_letters_back(&letters, &point);
    ED_ASSERT(has_one);
    ED_ASSERT(letters.byte < byte);
    const uint32_t start = ed_grapheme_start(reader, letters.byte);
    ED_ASSERT(start < byte);
    return start;
}
