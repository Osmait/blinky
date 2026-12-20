#include "text/letters.h"

#include "base/assert.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

blk_letters blk_letters_open(const blk_reader *reader, blk_byte place) {
    BLK_ASSERT(reader != NULL);
    BLK_ASSERT(blk_reader_is_place(reader, place.at));
    return (blk_letters){.reader = reader, .chunk_start = place.at, .place = place};
}

// `blk_utf8_point` reads four bytes, and the piece may end before.
static uint32_t letters_point(const uint8_t *text, uint32_t rest_bytes) {
    const uint32_t size_bytes = blk_utf8_letter_bytes(text, rest_bytes);
    BLK_ASSERT(size_bytes > 0);
    BLK_ASSERT(size_bytes <= BLK_UTF8_LETTER_BYTES_MAX);
    uint8_t letter[BLK_UTF8_LETTER_BYTES_MAX] = {0};
    for (uint32_t at = 0; at < size_bytes; at += 1) letter[at] = text[at];
    return blk_utf8_point(letter);
}

bool blk_letters_next(blk_letters *letters, uint32_t *point) {
    BLK_ASSERT(letters->place.at >= letters->chunk_start);
    BLK_ASSERT(letters->place.at - letters->chunk_start <= letters->chunk_bytes);
    if (letters->place.at - letters->chunk_start == letters->chunk_bytes) {
        const blk_chunk chunk = blk_reader_chunk_after(letters->reader, letters->place);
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
    letters->place.at += blk_utf8_letter_bytes(text, rest_bytes);
    return true;
}

bool blk_letters_back(blk_letters *letters, uint32_t *point) {
    BLK_ASSERT(letters->place.at >= letters->chunk_start);
    BLK_ASSERT(letters->place.at - letters->chunk_start <= letters->chunk_bytes);
    if (letters->place.at == letters->chunk_start) {
        const blk_chunk chunk = blk_reader_chunk_before(letters->reader, letters->place);
        if (chunk.size_bytes == 0) return false;
        BLK_ASSERT(chunk.size_bytes <= letters->place.at);
        letters->chunk = chunk.text;
        letters->chunk_start = letters->place.at - chunk.size_bytes;
        letters->chunk_bytes = chunk.size_bytes;
    }
    const uint32_t end = letters->place.at - letters->chunk_start;
    uint32_t at = end - 1U;
    for (uint32_t step = 1; step < BLK_UTF8_LETTER_BYTES_MAX; step += 1) {
        if (!blk_utf8_is_tail(letters->chunk[at])) break;
        BLK_ASSERT(at > 0); // A piece never starts inside a letter.
        at -= 1;
    }
    *point = letters_point(&letters->chunk[at], end - at);
    letters->place.at -= end - at;
    return true;
}
