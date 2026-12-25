#include "text/letters.h"

#include "base/assert.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bk_letters bk_letters_open(const bk_reader *reader, bk_byte place) {
    BK_ASSERT(reader != NULL);
    BK_ASSERT(bk_reader_is_place(reader, place.at));
    return (bk_letters){.reader = reader, .chunk_start = place.at, .place = place};
}

bk_letters bk_letters_open_near(const bk_reader *reader, bk_byte place, bk_reader_near *near) {
    BK_ASSERT(reader != NULL);
    BK_ASSERT(near != NULL);
    // Its end is also a place of a piece: the letter before it is there.
    const bool is_in = place.at >= near->start && place.at - near->start <= near->chunk.size_bytes;
    if (!is_in || near->chunk.text == NULL) (void)bk_reader_chunk_near(reader, place, near);
    return (bk_letters){.reader = reader,
        .chunk = near->chunk.text,
        .chunk_start = near->start,
        .chunk_bytes = near->chunk.size_bytes,
        .place = place};
}

bk_letters bk_letters_open_text(const bk_letters_source *source, uint32_t text, bk_byte place) {
    BK_ASSERT(source != NULL);
    BK_ASSERT(source->chunk != NULL);
    for (uint32_t step = 1; step < BK_UTF8_LETTER_BYTES_MAX; step += 1) {
        const bk_chunk chunk = source->chunk(source->context, text, place.at, true);
        if (chunk.size_bytes == 0 || !bk_utf8_is_tail(chunk.text[0])) break;
        place.at -= 1;
    }
    return (bk_letters){.source = source, .text = text, .chunk_start = place.at, .place = place};
}

static bk_chunk letters_chunk(const bk_letters *letters, bool is_after) {
    BK_ASSERT((letters->reader == NULL) != (letters->source == NULL));
    BK_ASSERT(letters->reader == NULL || letters->text == 0);
    if (letters->source != NULL) {
        return letters->source->chunk(
            letters->source->context, letters->text, letters->place.at, is_after);
    }
    if (is_after) return bk_reader_chunk_after(letters->reader, letters->place);
    return bk_reader_chunk_before(letters->reader, letters->place);
}

// `bk_utf8_point` reads four bytes, and the piece may end before.
static uint32_t letters_point(const uint8_t *text, uint32_t size_bytes) {
    BK_ASSERT(size_bytes > 0);
    BK_ASSERT(size_bytes <= BK_UTF8_LETTER_BYTES_MAX);
    uint8_t letter[BK_UTF8_LETTER_BYTES_MAX] = {0};
    for (uint32_t at = 0; at < size_bytes; at += 1) letter[at] = text[at];
    return bk_utf8_point(letter);
}

bool bk_letters_next(bk_letters *letters, uint32_t *point) {
    BK_ASSERT(letters->place.at >= letters->chunk_start);
    BK_ASSERT(letters->place.at - letters->chunk_start <= letters->chunk_bytes);
    if (letters->place.at - letters->chunk_start == letters->chunk_bytes) {
        const bk_chunk chunk = letters_chunk(letters, true);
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
    const uint32_t size_bytes = bk_utf8_letter_bytes(text, rest_bytes);
    *point = letters_point(text, size_bytes);
    letters->place.at += size_bytes;
    return true;
}

bool bk_letters_back(bk_letters *letters, uint32_t *point) {
    BK_ASSERT(letters->place.at >= letters->chunk_start);
    BK_ASSERT(letters->place.at - letters->chunk_start <= letters->chunk_bytes);
    if (letters->place.at == letters->chunk_start) {
        const bk_chunk chunk = letters_chunk(letters, false);
        if (chunk.size_bytes == 0) return false;
        BK_ASSERT(chunk.size_bytes <= letters->place.at);
        letters->chunk = chunk.text;
        letters->chunk_start = letters->place.at - chunk.size_bytes;
        letters->chunk_bytes = chunk.size_bytes;
    }
    const uint32_t end = letters->place.at - letters->chunk_start;
    uint32_t at = end - 1U;
    if (letters->chunk[at] < 0x80) {
        *point = letters->chunk[at];
        letters->place.at -= 1;
        return true;
    }
    for (uint32_t step = 1; step < BK_UTF8_LETTER_BYTES_MAX; step += 1) {
        if (!bk_utf8_is_tail(letters->chunk[at])) break;
        BK_ASSERT(at > 0); // A piece never starts inside a letter.
        at -= 1;
    }
    *point = letters_point(&letters->chunk[at], end - at);
    letters->place.at -= end - at;
    return true;
}
