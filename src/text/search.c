#include "text/search.h"

#include "base/assert.h"
#include "base/bytes.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/letters.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

blk_result blk_search_open(
    const blk_reader *reader, const blk_search_options *options, blk_search *opened) {
    BLK_ASSERT(opened != NULL);
    BLK_ASSERT(options->pattern != NULL || options->pattern_bytes == 0);
    if (options->pattern_bytes == 0) return BLK_INVALID;
    if (!blk_utf8_is_valid(options->pattern, options->pattern_bytes)) return BLK_INVALID;
    if (!blk_utf8_is_valid(options->separators, options->separators_bytes)) return BLK_INVALID;
    if (options->start.at > options->end.at) return BLK_INVALID;
    if (!blk_reader_is_place(reader, options->start.at)) return BLK_INVALID;
    if (!blk_reader_is_place(reader, options->end.at)) return BLK_INVALID;
    *opened = (blk_search){.reader = *reader, .options = *options, .at = options->start.at};
    return BLK_OK;
}

static bool search_is_separator(const blk_search_options *options, uint32_t point) {
    BLK_ASSERT(options->separators != NULL);
    if (point == ' ' || point == '\t' || point == '\n' || point == '\r') return true;
    uint32_t at = 0;
    while (at < options->separators_bytes) {
        const uint32_t rest_bytes = options->separators_bytes - at;
        const uint32_t size_bytes = blk_utf8_letter_bytes(&options->separators[at], rest_bytes);
        BLK_ASSERT(size_bytes > 0);
        uint8_t letter[BLK_UTF8_LETTER_BYTES_MAX] = {0};
        blk_memory_copy(letter, &options->separators[at], size_bytes);
        if (blk_utf8_point(letter) == point) return true;
        at += size_bytes;
    }
    return false;
}

// Whether a word may start or end at a place: one of the two letters next to it is not of a word.
static bool search_is_edge(const blk_search *search, uint32_t byte) {
    const blk_search_options *options = &search->options;
    BLK_ASSERT(byte >= options->start.at);
    BLK_ASSERT(byte <= options->end.at);
    if (options->is_apart && (byte == options->start.at || byte == options->end.at)) return true;
    blk_letters back = blk_letters_open(&search->reader, (blk_byte){byte});
    blk_letters next = back;
    uint32_t point = 0;
    if (!blk_letters_back(&back, &point) || search_is_separator(options, point)) return true;
    return !blk_letters_next(&next, &point) || search_is_separator(options, point);
}

// Compares at a place of the text that may be in several pieces.
static bool search_is_at(const blk_search *search, uint32_t byte) {
    const blk_search_options *options = &search->options;
    BLK_ASSERT(byte <= options->end.at);
    BLK_ASSERT(options->end.at - byte >= options->pattern_bytes);
    uint32_t equal_bytes = 0;
    while (equal_bytes < options->pattern_bytes) {
        const blk_chunk chunk = blk_reader_chunk_after(
            &search->reader, (blk_byte){byte + equal_bytes});
        const uint32_t rest_bytes = options->pattern_bytes - equal_bytes;
        const uint32_t part_bytes = chunk.size_bytes < rest_bytes ? chunk.size_bytes : rest_bytes;
        BLK_ASSERT(part_bytes > 0);
        if (!blk_memory_is_equal(chunk.text, &options->pattern[equal_bytes], part_bytes)) {
            return false;
        }
        equal_bytes += part_bytes;
    }
    return true;
}

// The first place in a piece that could have the pattern, or its end. `chunk` starts at the place
// where the search is, and ends where its range does or before. It adds up what it compared.
static uint32_t search_candidate(const blk_search *search, const blk_chunk *chunk,
    uint64_t work_bytes, uint64_t *compared_bytes) {
    const blk_search_options *options = &search->options;
    const uint32_t distance = options->pattern_bytes - 1U;
    const uint8_t *pattern = options->pattern;
    BLK_ASSERT(chunk->size_bytes > 0);
    BLK_ASSERT(options->pattern_bytes > 0);
    const blk_byte_pair pair = {
        .distance = distance, .first = pattern[0], .last = pattern[distance]};
    const uint32_t count = chunk->size_bytes > distance ? chunk->size_bytes - distance : 0;
    uint32_t at = 0;
    while (at < count) {
        at += blk_bytes_find_pair(&chunk->text[at], count - at, &pair);
        if (at == count) break;
        if (blk_memory_is_equal(&chunk->text[at], pattern, options->pattern_bytes)) return at;
        // A text that almost has the pattern in every place costs much more than its size.
        *compared_bytes += options->pattern_bytes;
        if (*compared_bytes > work_bytes) return at;
        at += 1;
    }
    // In these ones the pattern ends in another piece.
    while (at < chunk->size_bytes && chunk->text[at] != pattern[0]) at += 1;
    return at;
}

blk_search_state blk_search_next(blk_search *search, uint32_t work_bytes, blk_match *match) {
    const blk_search_options *options = &search->options;
    BLK_ASSERT(match != NULL);
    BLK_ASSERT(search->at <= options->end.at);
    uint64_t done_bytes = 0;
    do {
        const uint32_t rest_bytes = options->end.at - search->at;
        if (rest_bytes < options->pattern_bytes) return BLK_SEARCH_END;
        blk_chunk chunk = blk_reader_chunk_after(&search->reader, (blk_byte){search->at});
        if (chunk.size_bytes > rest_bytes) chunk.size_bytes = rest_bytes;
        const uint32_t left_bytes = work_bytes - (uint32_t)done_bytes;
        // The pattern has to fit, or a short piece of work would never go over it.
        if (chunk.size_bytes > options->pattern_bytes &&
            chunk.size_bytes - options->pattern_bytes > left_bytes) {
            chunk.size_bytes = left_bytes + options->pattern_bytes;
        }
        const uint32_t skipped_bytes = search_candidate(search, &chunk, work_bytes, &done_bytes);
        search->at += skipped_bytes;
        done_bytes += skipped_bytes;
        if (skipped_bytes == chunk.size_bytes) continue;
        if (options->end.at - search->at < options->pattern_bytes) return BLK_SEARCH_END;
        done_bytes += options->pattern_bytes;
        if (!search_is_at(search, search->at)) {
            search->at += 1;
            continue;
        }
        const uint32_t start = search->at;
        search->at += options->pattern_bytes;
        if (options->separators != NULL) {
            if (!search_is_edge(search, start) || !search_is_edge(search, search->at)) continue;
        }
        *match = (blk_match){.start = {start}, .end = {search->at}};
        return BLK_SEARCH_FOUND;
    } while (done_bytes < work_bytes);
    return BLK_SEARCH_MORE;
}
