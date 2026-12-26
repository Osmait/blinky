// The part of `blinky.h` about reading a text: places, saving and searching.
#include "blinky.h"

#include "api/convert.h"
#include "base/app_structs.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "text/blocks.h"
#include "text/breaks.h"
#include "text/graphemes.h"
#include "text/guess.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/saving.h"
#include "text/search.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

blk_place blk_text_end(const blk_text *text) {
    BK_ASSERT(text != NULL);
    const bk_tree_sums end = bk_reader_end(bk_api_reader(text));
    return bk_api_place(&end);
}

// Reading bytes is the only thing that may start inside of a letter.
static bool byte_is_inside(const bk_reader *reader, uint64_t byte) {
    BK_ASSERT(reader->nodes != NULL);
    return byte <= bk_reader_end(reader).of[BK_SUM_BYTES];
}

blk_result blk_text_chunk(
    const blk_text *text, uint64_t byte, const uint8_t **letters, uint64_t *letters_bytes) {
    BK_ASSERT(text != NULL);
    const bk_reader *reader = bk_api_reader(text);
    BK_ASSERT(letters != NULL);
    BK_ASSERT(letters_bytes != NULL);
    if (!byte_is_inside(reader, byte)) return BLK_INVALID;
    const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){(uint32_t)byte});
    *letters = chunk.text;
    *letters_bytes = chunk.size_bytes;
    return BLK_OK;
}

blk_result blk_text_read(const blk_text *text, uint64_t byte, uint8_t *buffer,
    uint64_t buffer_bytes, uint64_t *copied_bytes) {
    BK_ASSERT(text != NULL);
    const bk_reader *reader = bk_api_reader(text);
    BK_ASSERT(buffer != NULL || buffer_bytes == 0);
    BK_ASSERT(copied_bytes != NULL);
    if (!byte_is_inside(reader, byte)) return BLK_INVALID;
    *copied_bytes = bk_reader_copy(reader, (bk_byte){(uint32_t)byte}, buffer, buffer_bytes);
    return BLK_OK;
}

uint32_t blk_text_has_unusual_breaks(const blk_text *text) {
    BK_ASSERT(text != NULL);
    uint64_t at = 0;
    const bool has = bk_breaks_next(bk_api_reader(text), &at);
    BK_ASSERT(has || at == bk_reader_end(bk_api_reader(text)).of[BK_SUM_BYTES]);
    return has ? 1U : 0U;
}

void blk_text_guess_indentation(
    const blk_text *text, uint32_t *tab_size, uint32_t *inserts_spaces) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(tab_size != NULL);
    BK_ASSERT(inserts_spaces != NULL);
    const bk_guess usual = {.tab_size = *tab_size, .is_inserting_spaces = *inserts_spaces != 0};
    const bk_guess guess = bk_guess_indentation(bk_api_reader(text), usual);
    *tab_size = guess.tab_size;
    *inserts_spaces = guess.is_inserting_spaces ? 1U : 0U;
}

blk_result blk_text_place(const blk_text *text, uint64_t byte, blk_place *place) {
    BK_ASSERT(text != NULL);
    const bk_reader *reader = bk_api_reader(text);
    BK_ASSERT(place != NULL);
    if (!bk_reader_is_place(reader, byte)) return BLK_INVALID;
    const bk_tree_sums sums = bk_reader_place(reader, (bk_byte){(uint32_t)byte});
    *place = bk_api_place(&sums);
    return BLK_OK;
}

blk_result blk_text_line(
    const blk_text *text, uint64_t line, uint64_t *start_byte, uint64_t *end_byte) {
    BK_ASSERT(text != NULL);
    const bk_reader *reader = bk_api_reader(text);
    BK_ASSERT(start_byte != NULL);
    BK_ASSERT(end_byte != NULL);
    if (line >= bk_line_count(reader)) return BLK_INVALID;
    const bk_line_bytes found = bk_reader_line(reader, (bk_line){(uint32_t)line});
    *start_byte = found.start;
    *end_byte = found.end;
    return BLK_OK;
}

// Positions --------------------------------------------------------------------------------------

// What does not fit in 32 bits is after the end anyway.
static uint32_t column_near(uint64_t value) {
    return value > UINT32_MAX ? UINT32_MAX : (uint32_t)value;
}

static bk_position position_inside(blk_position position) {
    return (bk_position){
        .line = {column_near(position.line)}, .column = column_near(position.column)};
}

static bk_encoding encoding_inside(uint32_t encoding) {
    BK_ASSERT(encoding <= BLK_ENCODING_UTF32);
    if (encoding == BLK_ENCODING_UTF8) return BK_ENCODING_UTF8;
    return encoding == BLK_ENCODING_UTF16 ? BK_ENCODING_UTF16 : BK_ENCODING_UTF32;
}

blk_result blk_text_position_find(
    const blk_text *text, blk_position position, uint32_t encoding, uint64_t *byte) {
    BK_ASSERT(text != NULL);
    const bk_reader *reader = bk_api_reader(text);
    BK_ASSERT(byte != NULL);
    if (encoding > BLK_ENCODING_UTF32) return BLK_UNSUPPORTED;
    const bk_tree_sums place = bk_position_find(
        reader, position_inside(position), encoding_inside(encoding));
    *byte = place.of[BK_SUM_BYTES];
    return BLK_OK;
}

blk_result blk_text_position_of(
    const blk_text *text, uint64_t byte, uint32_t encoding, blk_position *position) {
    BK_ASSERT(text != NULL);
    const bk_reader *reader = bk_api_reader(text);
    BK_ASSERT(position != NULL);
    if (encoding > BLK_ENCODING_UTF32) return BLK_UNSUPPORTED;
    if (!bk_reader_is_place(reader, byte)) return BLK_INVALID;
    const bk_tree_sums place = bk_reader_place(reader, (bk_byte){(uint32_t)byte});
    const bk_position found = bk_position_of(reader, &place, encoding_inside(encoding));
    *position = (blk_position){.line = found.line.at, .column = found.column};
    return BLK_OK;
}

blk_result blk_text_range_find(const blk_text *text, blk_position first, blk_position last,
    uint32_t encoding, uint64_t *start_byte, uint64_t *end_byte) {
    BK_ASSERT(text != NULL);
    const bk_reader *reader = bk_api_reader(text);
    BK_ASSERT(start_byte != NULL);
    BK_ASSERT(end_byte != NULL);
    if (encoding > BLK_ENCODING_UTF32) return BLK_UNSUPPORTED;
    const bk_range range = {.start = position_inside(first), .end = position_inside(last)};
    const bk_places places = bk_range_find(reader, &range, encoding_inside(encoding));
    *start_byte = places.start.of[BK_SUM_BYTES];
    *end_byte = places.end.of[BK_SUM_BYTES];
    return BLK_OK;
}

// A cursor that comes from outside may be in the middle of a grapheme. It goes to its start first.
blk_result blk_text_grapheme_after(const blk_text *text, uint64_t byte, uint64_t *after) {
    BK_ASSERT(text != NULL);
    const bk_reader *reader = bk_api_reader(text);
    BK_ASSERT(after != NULL);
    if (!bk_reader_is_place(reader, byte)) return BLK_INVALID;
    const bk_byte start = bk_grapheme_start(reader, (bk_byte){(uint32_t)byte});
    *after = bk_grapheme_after(reader, start).at;
    return BLK_OK;
}

blk_result blk_text_grapheme_before(const blk_text *text, uint64_t byte, uint64_t *before) {
    BK_ASSERT(text != NULL);
    const bk_reader *reader = bk_api_reader(text);
    BK_ASSERT(before != NULL);
    if (!bk_reader_is_place(reader, byte)) return BLK_INVALID;
    const bk_byte start = bk_grapheme_start(reader, (bk_byte){(uint32_t)byte});
    *before = start.at < byte ? start.at : bk_grapheme_before(reader, start).at;
    return BLK_OK;
}

// Saving -----------------------------------------------------------------------------------------

#define SAVE_STAGE_START 0U
#define SAVE_STAGE_TEXT 1U
#define SAVE_STAGE_HALF 2U // Between `\r` and `\n`.

static bool byte_is_newline(const bk_reader *reader, uint64_t byte) {
    BK_ASSERT(reader->nodes != NULL);
    BK_ASSERT(byte <= UINT32_MAX);
    BK_ASSERT(reader->places.of != NULL);
    const bk_chunk chunk = bk_reader_chunk_after(reader, (bk_byte){(uint32_t)byte});
    return chunk.size_bytes > 0 && chunk.text[0] == '\n';
}

blk_result blk_text_save(const blk_text *text, blk_save *save, uint8_t *buffer,
    uint64_t buffer_bytes, uint64_t *written_bytes) {
    BK_ASSERT(text != NULL);
    const bk_reader *reader = bk_api_reader(text);
    BK_ASSERT(written_bytes != NULL);
    BK_ASSERT(buffer != NULL || buffer_bytes == 0);
    blk_save own;
    const blk_result known = bk_app_save_read(&own, save);
    if (known != BLK_OK) return known;
    if (own.newline > BLK_NEWLINE_CRLF) return BLK_UNSUPPORTED;
    if ((own.flags & ~BLK_SAVE_MARK) != 0 || own.stage > SAVE_STAGE_HALF) return BLK_UNSUPPORTED;
    if (!byte_is_inside(reader, own.byte)) return BLK_INVALID;
    if (own.stage == SAVE_STAGE_HALF && !byte_is_newline(reader, own.byte)) return BLK_INVALID;
    bk_saving saving = {
        .at = {(uint32_t)own.byte},
        .is_pair = own.newline == BLK_NEWLINE_CRLF,
        .has_mark = own.stage == SAVE_STAGE_START && (own.flags & BLK_SAVE_MARK) != 0,
        .is_half = own.stage == SAVE_STAGE_HALF,
    };
    // With less room than the mark it would never end.
    if (saving.has_mark && buffer_bytes < 4) return BLK_INVALID;
    *written_bytes = bk_saving_write(&saving, reader, buffer, buffer_bytes);
    own.byte = saving.at.at;
    if (*written_bytes > 0) own.stage = saving.is_half ? SAVE_STAGE_HALF : SAVE_STAGE_TEXT;
    bk_app_save_write(save, &own);
    return BLK_OK;
}

// Searching --------------------------------------------------------------------------------------

_Static_assert(sizeof(bk_search) <= sizeof(blk_search), "the app gives enough memory");
_Static_assert(_Alignof(bk_search) <= _Alignof(blk_search), "and in a good place");

blk_result blk_search_open(
    const blk_text *text, const blk_search_options *options, blk_search *search) {
    BK_ASSERT(text != NULL);
    const bk_reader *reader = bk_api_reader(text);
    BK_ASSERT(options != NULL);
    BK_ASSERT(search != NULL);
    blk_search_options own;
    const blk_result known = bk_app_search_options_read(&own, options);
    if (known != BLK_OK) return known;
    if ((own.flags & ~(BLK_SEARCH_IGNORES_CASE | BLK_SEARCH_APART)) != 0) return BLK_UNSUPPORTED;
    if (own.pattern == NULL || own.end > UINT32_MAX) return BLK_INVALID;
    if (own.start > own.end) return BLK_INVALID;
    if (own.pattern_bytes > UINT32_MAX || own.separators_bytes > UINT32_MAX) {
        return BLK_LIMIT_REACHED;
    }
    const bk_search_options inside = {
        .pattern = own.pattern,
        .pattern_bytes = (uint32_t)own.pattern_bytes,
        .ignores_case = (own.flags & BLK_SEARCH_IGNORES_CASE) != 0,
        .separators = own.separators,
        .separators_bytes = own.separators == NULL ? 0 : (uint32_t)own.separators_bytes,
        .start = {(uint32_t)own.start},
        .end = {(uint32_t)own.end},
        .is_start_apart = (own.flags & BLK_SEARCH_APART) != 0,
        .is_end_apart = (own.flags & BLK_SEARCH_APART) != 0,
    };
    bk_search opened;
    const blk_result result = bk_api_result(bk_search_open(reader, &inside, &opened));
    if (result == BLK_OK) bk_memory_copy(search->inside, &opened, sizeof(opened));
    return result;
}

uint32_t blk_search_next(blk_search *search, uint32_t work_bytes, blk_match *match) {
    BK_ASSERT(search != NULL);
    BK_ASSERT(match != NULL);
    bk_search inside;
    bk_memory_copy(&inside, search->inside, sizeof(inside));
    bk_match found = {.start = {0}};
    const bk_search_state state = bk_search_next(&inside, work_bytes, &found);
    bk_memory_copy(search->inside, &inside, sizeof(inside));
    if (state == BK_SEARCH_END) return BLK_SEARCH_END;
    if (state == BK_SEARCH_MORE) return BLK_SEARCH_MORE;
    *match = (blk_match){.start = found.start.at, .end = found.end.at};
    return BLK_SEARCH_FOUND;
}
