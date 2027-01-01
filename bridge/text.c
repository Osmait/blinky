// Reading a text, with the places of the language of the app.
#include "bridge.h"

#include <blinky.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define SAVE_BYTES (64U << 10U) // Of each part of a file.
#define SEARCH_BYTES (1U << 20U)

// As `wordSeparators` of Monaco.
static const uint8_t separators[] = "`~!@#$%^&*()-=+[{]}\\|;:'\",.<>/?";

uint64_t blk_bridge_text_place(const blk_bridge_text *self, const blk_place *place) {
    if (self->counts == BLK_BRIDGE_COUNTS_POINTS) return place->point;
    return self->counts == BLK_BRIDGE_COUNTS_UNITS ? place->unit : place->byte;
}

blk_bridge_text blk_bridge_text_of(const blk_text *text, uint32_t counts) {
    blk_bridge_text self = {.text = text, .counts = counts};
    const blk_place end = blk_text_end(text);
    self.is_plain = blk_bridge_text_place(&self, &end) == end.byte;
    return self;
}

blk_result blk_bridge_text_count(const blk_bridge_text *self, uint64_t byte, uint64_t *place) {
    blk_place found = {.byte = 0};
    const blk_result result = blk_text_place(self->text, byte, &found);
    if (result == BLK_OK) *place = blk_bridge_text_place(self, &found);
    return result;
}

// The last line that starts at a place or before it, which is in the text, and where it starts.
static blk_result line_of(const blk_bridge_text *self, uint64_t place, blk_position *position) {
    uint64_t first = 0;
    uint64_t last = blk_text_end(self->text).line;
    uint64_t start_place = 0;
    while (first < last) {
        const uint64_t middle = last - (last - first) / 2U;
        uint64_t start = 0;
        uint64_t end = 0;
        uint64_t start_here = 0;
        blk_result result = blk_text_line(self->text, middle, &start, &end);
        if (result == BLK_OK) result = blk_bridge_text_count(self, start, &start_here);
        if (result != BLK_OK) return result;
        if (start_here > place) {
            last = middle - 1U;
        } else {
            first = middle;
            start_place = start_here;
        }
    }
    *position = (blk_position){.line = first, .column = place - start_place};
    return BLK_OK;
}

blk_result blk_bridge_text_byte(const blk_bridge_text *self, uint64_t place, uint64_t *byte) {
    const blk_place end = blk_text_end(self->text);
    if (place > blk_bridge_text_place(self, &end)) return BLK_INVALID;
    uint64_t found = place;
    if (!self->is_plain) {
        blk_position position = {.line = 0};
        blk_result result = line_of(self, place, &position);
        if (result != BLK_OK) return result;
        const bool is_units = self->counts == BLK_BRIDGE_COUNTS_UNITS;
        const uint32_t encoding = is_units ? BLK_ENCODING_UTF16 : BLK_ENCODING_UTF32;
        result = blk_text_position_find(self->text, position, encoding, &found);
        if (result != BLK_OK) return result;
    }
    // One inside of a letter goes to its start, and an app has to know it.
    uint64_t again = 0;
    const blk_result result = blk_bridge_text_count(self, found, &again);
    if (result != BLK_OK) return result;
    if (again != place) return BLK_INVALID;
    *byte = found;
    return BLK_OK;
}

blk_result blk_bridge_text_position_find(
    const blk_bridge_text *self, blk_position position, uint32_t encoding, uint64_t *place) {
    uint64_t byte = 0;
    blk_position found = {.line = 0};
    blk_result result = blk_text_position_find(self->text, position, encoding, &byte);
    if (result == BLK_OK) result = blk_text_position_of(self->text, byte, encoding, &found);
    if (result != BLK_OK) return result;
    if (found.line != position.line || found.column != position.column) return BLK_INVALID;
    return blk_bridge_text_count(self, byte, place);
}

blk_result blk_bridge_text_range(
    const blk_bridge_text *self, uint64_t start, uint64_t end, blk_range *range) {
    if (start > end) return BLK_INVALID;
    const blk_result result = blk_bridge_text_byte(self, start, &range->start);
    return result == BLK_OK ? blk_bridge_text_byte(self, end, &range->end) : result;
}

void blk_bridge_text_copy(const blk_bridge_text *self, blk_range range, uint8_t *to) {
    uint64_t at = range.start;
    while (at < range.end) {
        uint64_t copied = 0;
        const blk_result result = blk_text_read(
            self->text, at, &to[at - range.start], range.end - at, &copied);
        if (result != BLK_OK || copied == 0) return;
        at += copied;
    }
}

blk_result blk_bridge_text_line(const blk_bridge_text *self, uint64_t line, blk_range *places) {
    blk_range bytes = {.start = 0};
    blk_result result = blk_text_line(self->text, line, &bytes.start, &bytes.end);
    if (result == BLK_OK) result = blk_bridge_text_count(self, bytes.start, &places->start);
    return result == BLK_OK ? blk_bridge_text_count(self, bytes.end, &places->end) : result;
}

static blk_result match_add(
    const blk_bridge_text *self, const blk_match *match, blk_bridge_bytes *found) {
    blk_range places = {.start = 0};
    blk_result result = blk_bridge_text_count(self, match->start, &places.start);
    if (result == BLK_OK) result = blk_bridge_text_count(self, match->end, &places.end);
    if (result != BLK_OK) return result;
    if (!blk_bridge_bytes_grow(found, sizeof(places))) return BLK_OUT_OF_MEMORY;
    (void)memcpy(&found->items[found->used], &places, sizeof(places));
    found->used += sizeof(places);
    return BLK_OK;
}

blk_result blk_bridge_text_search(
    const blk_bridge_text *self, blk_piece pattern, uint32_t flags, blk_bridge_bytes *found) {
    const bool is_whole = (flags & BLK_BRIDGE_SEARCH_WHOLE_WORDS) != 0;
    const blk_search_options options = {.size = sizeof(options),
        .flags = (flags & BLK_BRIDGE_SEARCH_IGNORES_CASE) != 0 ? BLK_SEARCH_IGNORES_CASE : 0U,
        .pattern = pattern.text,
        .pattern_bytes = pattern.text_bytes,
        .separators = is_whole ? separators : NULL,
        .separators_bytes = is_whole ? sizeof(separators) - 1U : 0U,
        .end = blk_text_end(self->text).byte};
    blk_search search;
    blk_result result = blk_search_open(self->text, &options, &search);
    uint32_t state = BLK_SEARCH_MORE;
    while (result == BLK_OK && state != BLK_SEARCH_END) {
        blk_match match = {.start = 0};
        state = blk_search_next(&search, SEARCH_BYTES, &match);
        if (state == BLK_SEARCH_FOUND) result = match_add(self, &match, found);
    }
    return result;
}

blk_result blk_bridge_text_save(
    const blk_bridge_text *self, uint32_t newline, bool has_mark, blk_bridge_bytes *file) {
    blk_save save = {
        .size = sizeof(save), .newline = newline, .flags = has_mark ? BLK_SAVE_MARK : 0U};
    // Nearly always it is all of it, in one block.
    if (!blk_bridge_bytes_grow(file, blk_text_end(self->text).byte + 4U)) return BLK_OUT_OF_MEMORY;
    for (;;) {
        uint64_t written = 0;
        if (!blk_bridge_bytes_grow(file, SAVE_BYTES)) return BLK_OUT_OF_MEMORY;
        const blk_result result = blk_text_save(
            self->text, &save, &file->items[file->used], file->room - file->used, &written);
        if (result != BLK_OK || written == 0) return result;
        file->used += written;
    }
}

// Strings -----------------------------------------------------------------------------------------

// What the first byte of a letter counts. The others count nothing.
static uint32_t byte_count(uint8_t byte, uint32_t counts) {
    if (counts == BLK_BRIDGE_COUNTS_BYTES) return 1;
    if ((byte & 0xC0U) == 0x80U) return 0;
    return counts == BLK_BRIDGE_COUNTS_UNITS && byte >= 0xF0U ? 2U : 1U;
}

uint32_t blk_bridge_count(const uint8_t *text, uint32_t bytes, uint32_t counts) {
    uint32_t count = 0;
    for (uint32_t at = 0; at < bytes; at += 1) count += byte_count(text[at], counts);
    return count;
}

bool blk_bridge_count_byte(blk_piece text, uint32_t counts, uint32_t place, uint32_t *byte) {
    uint32_t count = 0;
    uint32_t at = 0;
    while (at < text.text_bytes && count < place) {
        count += byte_count(text.text[at], counts);
        at += 1;
        // The rest of the same letter.
        while (at < text.text_bytes && byte_count(text.text[at], counts) == 0) at += 1;
    }
    *byte = at;
    return count == place;
}
