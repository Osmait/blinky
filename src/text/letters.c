#include "text/letters.h"

#include "base/assert.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

ed_letters ed_letters_open(const ed_reader *reader, ed_byte place) {
    ED_ASSERT(reader != NULL);
    ED_ASSERT(ed_reader_is_place(reader, place.at));
    return (ed_letters){.reader = reader, .chunk_start = place.at, .place = place};
}

// `ed_utf8_point` reads four bytes, and the piece may end before.
static uint32_t letters_point(const uint8_t *text, uint32_t rest_bytes) {
    const uint32_t size_bytes = ed_utf8_letter_bytes(text, rest_bytes);
    ED_ASSERT(size_bytes > 0);
    ED_ASSERT(size_bytes <= ED_UTF8_LETTER_BYTES_MAX);
    uint8_t letter[ED_UTF8_LETTER_BYTES_MAX] = {0};
    for (uint32_t at = 0; at < size_bytes; at += 1) letter[at] = text[at];
    return ed_utf8_point(letter);
}

bool ed_letters_next(ed_letters *letters, uint32_t *point) {
    ED_ASSERT(letters->place.at >= letters->chunk_start);
    ED_ASSERT(letters->place.at - letters->chunk_start <= letters->chunk_bytes);
    if (letters->place.at - letters->chunk_start == letters->chunk_bytes) {
        const ed_chunk chunk = ed_reader_chunk_after(letters->reader, letters->place);
        if (chunk.size_bytes == 0) return false;
        letters->chunk = chunk.text;
        letters->chunk_start = letters->place.at;
        letters->chunk_bytes = chunk.size_bytes;
    }
    const uint32_t at = letters->place.at - letters->chunk_start;
    const uint8_t *text = &letters->chunk[at];
    if (text[0] < 0x80) {
        *point = text[0];
        letters->place.at += 1;
        return true;
    }
    const uint32_t rest_bytes = letters->chunk_bytes - at;
    *point = letters_point(text, rest_bytes);
    letters->place.at += ed_utf8_letter_bytes(text, rest_bytes);
    return true;
}

bool ed_letters_back(ed_letters *letters, uint32_t *point) {
    ED_ASSERT(letters->place.at >= letters->chunk_start);
    ED_ASSERT(letters->place.at - letters->chunk_start <= letters->chunk_bytes);
    if (letters->place.at == letters->chunk_start) {
        const ed_chunk chunk = ed_reader_chunk_before(letters->reader, letters->place);
        if (chunk.size_bytes == 0) return false;
        ED_ASSERT(chunk.size_bytes <= letters->place.at);
        letters->chunk = chunk.text;
        letters->chunk_start = letters->place.at - chunk.size_bytes;
        letters->chunk_bytes = chunk.size_bytes;
    }
    const uint32_t end = letters->place.at - letters->chunk_start;
    uint32_t at = end - 1U;
    for (uint32_t step = 1; step < ED_UTF8_LETTER_BYTES_MAX; step += 1) {
        if (!ed_utf8_is_tail(letters->chunk[at])) break;
        ED_ASSERT(at > 0); // A piece never starts inside a letter.
        at -= 1;
    }
    *point = letters_point(&letters->chunk[at], end - at);
    letters->place.at -= end - at;
    return true;
}
