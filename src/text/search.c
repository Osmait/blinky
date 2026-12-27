#include "text/search.h"

#include "base/assert.h"
#include "base/bytes.h"
#include "base/fold.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "text/letters.h"
#include "text/reader.h"
#include "text/search_repeat.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What it costs to look at both ends of a word, as so many bytes that are only looked at.
#define WORD_BYTES 1024U
// A pattern is compared in parts of so many bytes, and ignoring the case, letter by letter. Most of
// the places that are compared are another text from the first letters on.
#define PART_BYTES 64U
#define LETTER_BYTES 32U // What a letter costs, as so many bytes that are only looked at.
#define PLACE_BYTES 128U // And stopping at a place, however short the pattern is.
// Comparing long texts that are not a match may take so many times the bytes that it goes over, and
// some more. After that it goes letter by letter for a while, as the rest of the text may be
// another one, where looking for two bytes is much faster.
#define SPARE_TIMES 8U
#define SPARE_BYTES 8192U
#define CAREFUL_BYTES 65536U
#define CAREFUL_TIMES 4U              // Of the pattern, if it is long.
#define PATTERN_BYTES_MAX (1U << 28U) // Ignoring the case, a match may have three times as many.

// How a letter may be written in the text.
typedef struct letter_ways {
    uint32_t bytes_min;
    uint32_t bytes_max;
    uint8_t last[BK_BYTE_WAYS_MAX]; // The last byte of each way. Some may be repeated.
    uint32_t count;
} letter_ways;

_Static_assert(BK_BYTE_WAYS_MAX == BK_FOLD_LETTERS_MAX, "a letter has too many ways");

static void letter_ways_fill(uint32_t point, letter_ways *ways) {
    uint32_t letters[BK_FOLD_LETTERS_MAX];
    ways->count = bk_fold_letters(point, letters);
    ways->bytes_min = BK_UTF8_LETTER_BYTES_MAX;
    ways->bytes_max = 1;
    BK_ASSERT(ways->count <= BK_BYTE_WAYS_MAX);
    for (uint32_t way = 0; way < BK_BYTE_WAYS_MAX; way += 1) {
        const uint32_t letter = letters[way < ways->count ? way : 0];
        const uint32_t size = bk_utf8_point_bytes(letter);
        if (size < ways->bytes_min) ways->bytes_min = size;
        if (size > ways->bytes_max) ways->bytes_max = size;
        ways->last[way] = (uint8_t)(size == 1 ? letter : 0x80U | (letter & 0x3FU));
    }
    BK_ASSERT(ways->bytes_min <= ways->bytes_max);
}

// The first letter, and the last one that is always at the same distance from it.
static void search_plan_folded(bk_search *search) {
    const bk_search_options *options = &search->options;
    BK_ASSERT(options->ignores_case);
    BK_ASSERT(options->pattern_bytes > 0);
    bk_byte_pair *pair = &search->pair;
    uint32_t distance = 0;
    uint32_t ways_max = 1;
    bool is_fixed = true;
    for (uint32_t at = 0; at < options->pattern_bytes;) {
        const uint8_t *letter = &options->pattern[at];
        letter_ways ways;
        letter_ways_fill(bk_utf8_point(letter), &ways);
        search->bytes_min += ways.bytes_min;
        search->bytes_max += ways.bytes_max;
        if (at == 0) {
            ways_max = ways.count;
            bk_memory_copy(pair->first, ways.last, sizeof(pair->first));
            bk_memory_copy(pair->last, ways.last, sizeof(pair->last));
        } else {
            is_fixed = is_fixed && ways.bytes_min == ways.bytes_max;
            distance += ways.bytes_min;
        }
        if (is_fixed && at > 0) {
            if (ways.count > ways_max) ways_max = ways.count;
            pair->distance = distance;
            bk_memory_copy(pair->last, ways.last, sizeof(pair->last));
        }
        at += bk_utf8_letter_bytes(letter, options->pattern_bytes - at);
    }
    pair->ways = ways_max > 2 ? BK_BYTE_WAYS_MAX : ways_max;
    BK_ASSERT(pair->distance < search->bytes_max);
}

static void search_plan(bk_search *search) {
    const bk_search_options *options = &search->options;
    BK_ASSERT(options->pattern_bytes > 0);
    if (options->ignores_case) {
        search_plan_folded(search);
        return;
    }
    const uint32_t distance = options->pattern_bytes - 1U;
    search->bytes_min = options->pattern_bytes;
    search->bytes_max = options->pattern_bytes;
    search->pair = (bk_byte_pair){.distance = distance,
        .ways = 1,
        .first = {options->pattern[0]},
        .last = {options->pattern[distance]}};
    BK_ASSERT(search->pair.distance < search->bytes_max);
}

bk_result bk_search_open(
    const bk_reader *reader, const bk_search_options *options, bk_search *opened) {
    BK_ASSERT(opened != NULL);
    BK_ASSERT(options->pattern != NULL || options->pattern_bytes == 0);
    if (options->pattern_bytes == 0) return BK_INVALID;
    if (options->pattern_bytes > PATTERN_BYTES_MAX) return BK_LIMIT_REACHED;
    if (!bk_utf8_is_valid(options->pattern, options->pattern_bytes)) return BK_INVALID;
    if (!bk_utf8_is_valid(options->separators, options->separators_bytes)) return BK_INVALID;
    if (options->start.at > options->end.at) return BK_INVALID;
    if (!bk_reader_is_place(reader, options->start.at)) return BK_INVALID;
    if (!bk_reader_is_place(reader, options->end.at)) return BK_INVALID;
    *opened = (bk_search){.reader = *reader,
        .options = *options,
        .at = options->start.at,
        .spare_bytes = SPARE_BYTES,
        .walk = {.at = BK_SEARCH_NOWHERE}};
    if (options->separators != NULL) {
        opened->ends = bk_word_ends_of(options->separators, options->separators_bytes);
    }
    search_plan(opened);
    return BK_OK;
}

void bk_search_range_set(bk_search *search, bk_byte start, bk_byte end, bool is_apart) {
    BK_ASSERT(start.at <= end.at);
    BK_ASSERT(bk_reader_is_place(&search->reader, start.at));
    BK_ASSERT(bk_reader_is_place(&search->reader, end.at));
    BK_ASSERT(search->bytes_min > 0);
    search->options.start = start;
    search->options.end = end;
    search->options.is_start_apart = is_apart;
    search->options.is_end_apart = is_apart;
    search->at = start.at;
}

void bk_search_careful(bk_search *search) {
    const bk_search_options *options = &search->options;
    BK_ASSERT(options->pattern_bytes > 0);
    BK_ASSERT(options->pattern_bytes <= PATTERN_BYTES_MAX);
    if (search->repeat.letters == 0) {
        search->repeat = bk_search_repeat_of(
            options->pattern, options->pattern_bytes, options->ignores_case);
    }
    const uint32_t bytes = options->pattern_bytes * CAREFUL_TIMES;
    search->careful_bytes = bytes > CAREFUL_BYTES ? bytes : CAREFUL_BYTES;
    search->spare_bytes = SPARE_BYTES;
}

void bk_search_reader_set(bk_search *search, const bk_reader *reader) {
    BK_ASSERT(search->bytes_min > 0);
    BK_ASSERT(bk_reader_is_place(reader, search->at));
    search->reader = *reader;
    search->near = (bk_reader_near){.start = 0};
}

bk_word_ends bk_word_ends_of(const uint8_t *separators, uint32_t separators_bytes) {
    BK_ASSERT(separators != NULL || separators_bytes == 0);
    BK_ASSERT(' ' < 64);
    bk_word_ends ends = {.separators = separators, .separators_bytes = separators_bytes};
    ends.ascii[0] = (UINT64_C(1) << (uint32_t)' ') | (UINT64_C(1) << (uint32_t)'\t') |
                    (UINT64_C(1) << (uint32_t)'\n') | (UINT64_C(1) << (uint32_t)'\r');
    for (uint32_t at = 0; at < separators_bytes; at += 1) {
        const uint8_t byte = separators[at];
        if (byte < 0x80) ends.ascii[byte >> 6U] |= UINT64_C(1) << (byte & 63U);
    }
    return ends;
}

bool bk_word_ends_has(const bk_word_ends *ends, uint32_t point) {
    BK_ASSERT(ends->separators != NULL || ends->separators_bytes == 0);
    BK_ASSERT(point <= 0x10FFFF);
    if (point < 0x80) return ((ends->ascii[point >> 6U] >> (point & 63U)) & 1U) != 0;
    uint32_t at = 0;
    while (at < ends->separators_bytes) {
        const uint8_t *letter = &ends->separators[at];
        const uint32_t size_bytes = bk_utf8_letter_bytes(letter, ends->separators_bytes - at);
        BK_ASSERT(size_bytes > 0);
        if (size_bytes > 1 && bk_utf8_point(letter) == point) return true;
        at += size_bytes;
    }
    return false;
}

// A line break is the end of a word only outside of the match, as in Monaco.
static bool search_is_separator(const bk_search *search, uint32_t point, bool is_inside) {
    BK_ASSERT(search->options.separators != NULL);
    BK_ASSERT(search->options.pattern != NULL);
    if (is_inside && (point == '\n' || point == '\r')) return false;
    return bk_word_ends_has(&search->ends, point);
}

// Whether a word may start or end at a place: one of the two letters next to it is not of a word.
static bool search_is_edge(bk_search *search, uint32_t byte, bool is_end) {
    const bk_search_options *options = &search->options;
    BK_ASSERT(byte >= options->start.at);
    BK_ASSERT(byte <= options->end.at);
    if (options->is_start_apart && byte == options->start.at) return true;
    if (options->is_end_apart && byte == options->end.at) return true;
    bk_letters back = bk_letters_open_near(&search->reader, (bk_byte){byte}, &search->near);
    bk_letters next = back;
    uint32_t point = 0;
    if (!bk_letters_back(&back, &point)) return true;
    if (search_is_separator(search, point, is_end)) return true;
    return !bk_letters_next(&next, &point) || search_is_separator(search, point, !is_end);
}

// What a call may still do.
typedef struct search_work {
    uint64_t done_bytes;
    uint64_t max_bytes;
    uint64_t stop_bytes;    // The same, or zero to leave the piece before.
    uint32_t matched_bytes; // Of the match that the last piece has whole, or zero.
    uint64_t failed_bytes;  // Compared at places that are not a match, after their first part.
    uint64_t failed_max;
} search_work;

// A place was not a match after some bytes that were. The first part is what looking at any place
// takes.
static void search_failed(search_work *work, uint32_t equal_bytes) {
    BK_ASSERT(work->stop_bytes <= work->max_bytes);
    if (equal_bytes < PART_BYTES) return;
    work->failed_bytes += equal_bytes;
    if (work->failed_bytes > work->failed_max) work->stop_bytes = 0;
    BK_ASSERT(work->failed_bytes >= equal_bytes);
}

// Adds what it compared, and not what it was given: a long pattern is another text in nearly every
// place, and a search that counted all of it would be a thousand calls that do nothing.
static bool search_is_same(
    const uint8_t *text, const uint8_t *pattern, uint32_t size_bytes, search_work *work) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(pattern != NULL);
    for (uint32_t at = 0; at < size_bytes; at += PART_BYTES) {
        const uint32_t rest_bytes = size_bytes - at;
        const uint32_t part_bytes = rest_bytes < PART_BYTES ? rest_bytes : PART_BYTES;
        work->done_bytes += part_bytes;
        if (!bk_memory_is_equal(&text[at], &pattern[at], part_bytes)) {
            search_failed(work, at);
            return false;
        }
    }
    return true;
}

static bool search_is_letter(uint32_t point, uint32_t wanted, search_work *work) {
    BK_ASSERT(work->done_bytes <= UINT64_MAX / 2U);
    BK_ASSERT(LETTER_BYTES <= PLACE_BYTES);
    work->done_bytes += LETTER_BYTES;
    return point == wanted || bk_fold(point) == bk_fold(wanted);
}

// Compares at a place of the text that may be in several pieces. Answers how many bytes the match
// has, or zero if there is none.
static uint32_t search_match_exact(const bk_search *search, uint32_t byte, search_work *work) {
    const bk_search_options *options = &search->options;
    BK_ASSERT(byte <= options->end.at);
    if (options->end.at - byte < options->pattern_bytes) return 0;
    uint32_t equal_bytes = 0;
    bk_reader_near near = search->near;
    while (equal_bytes < options->pattern_bytes) {
        const bk_byte place = {byte + equal_bytes};
        const bk_chunk chunk = bk_reader_chunk_near(&search->reader, place, &near);
        const uint32_t rest_bytes = options->pattern_bytes - equal_bytes;
        const uint32_t part_bytes = chunk.size_bytes < rest_bytes ? chunk.size_bytes : rest_bytes;
        BK_ASSERT(part_bytes > 0);
        const uint8_t *wanted = &options->pattern[equal_bytes];
        if (!search_is_same(chunk.text, wanted, part_bytes, work)) return 0;
        equal_bytes += part_bytes;
    }
    return equal_bytes;
}

static uint32_t search_match_folded(const bk_search *search, uint32_t byte, search_work *work) {
    const bk_search_options *options = &search->options;
    BK_ASSERT(byte <= options->end.at);
    BK_ASSERT(options->ignores_case);
    bk_reader_near near = search->near;
    bk_letters letters = bk_letters_open_near(&search->reader, (bk_byte){byte}, &near);
    uint32_t at = 0;
    while (at < options->pattern_bytes) {
        const uint32_t wanted = bk_utf8_point(&options->pattern[at]);
        uint32_t point = 0;
        if (!bk_letters_next(&letters, &point) || letters.place.at > options->end.at) return 0;
        if (!search_is_letter(point, wanted, work)) {
            search_failed(work, at);
            return 0;
        }
        at += bk_utf8_point_bytes(wanted);
    }
    return letters.place.at - byte;
}

// Whether a piece can have the pattern at a place, as far as the piece goes. `matched_bytes` is the
// size of the match if the piece has all of it, or else zero.
static bool chunk_may_match(
    const bk_search *search, const bk_chunk *chunk, uint32_t start, search_work *work) {
    const bk_search_options *options = &search->options;
    BK_ASSERT(start < chunk->size_bytes);
    uint32_t rest_bytes = chunk->size_bytes - start;
    work->matched_bytes = 0;
    if (!options->ignores_case) {
        if (rest_bytes > options->pattern_bytes) rest_bytes = options->pattern_bytes;
        if (!search_is_same(&chunk->text[start], options->pattern, rest_bytes, work)) return false;
        if (rest_bytes == options->pattern_bytes) work->matched_bytes = rest_bytes;
        return true;
    }
    const uint8_t *text = &chunk->text[start];
    uint32_t at = 0;
    while (at < options->pattern_bytes && rest_bytes > 0) {
        const uint32_t wanted = bk_utf8_point(&options->pattern[at]);
        const uint32_t point = bk_utf8_point(text);
        if (!search_is_letter(point, wanted, work)) {
            search_failed(work, at);
            return false;
        }
        const uint32_t size_bytes = bk_utf8_point_bytes(point);
        BK_ASSERT(size_bytes <= rest_bytes);
        text += size_bytes;
        rest_bytes -= size_bytes;
        at += bk_utf8_point_bytes(wanted);
    }
    if (at == options->pattern_bytes) {
        work->matched_bytes = chunk->size_bytes - start - rest_bytes;
    }
    return true;
}

// Where the letter starts that has the byte of a candidate.
static uint32_t chunk_letter_start(const bk_chunk *chunk, uint32_t at) {
    BK_ASSERT(at < chunk->size_bytes);
    uint32_t start = at;
    while (start > 0 && bk_utf8_is_tail(chunk->text[start])) start -= 1;
    BK_ASSERT(at - start < BK_UTF8_LETTER_BYTES_MAX);
    return start;
}

// The first place that could have the pattern among the `end` first ones, or `end`. It adds up what
// it compared, and stops if that is too much: then the place is only where to go on.
static uint32_t search_candidate(const bk_search *search, const bk_chunk *chunk,
    const bk_byte_pair *pair, uint32_t from, uint32_t end, search_work *work) {
    BK_ASSERT(from <= end);
    BK_ASSERT(end + pair->distance <= chunk->size_bytes);
    uint32_t at = from;
    while (at < end) {
        at += bk_bytes_find_pair(&chunk->text[at], end - at, pair);
        if (at == end) break;
        const uint32_t start = chunk_letter_start(chunk, at);
        work->done_bytes += PLACE_BYTES;
        if (chunk_may_match(search, chunk, start, work)) return start;
        at = start + bk_utf8_letter_bytes(&chunk->text[start], chunk->size_bytes - start);
        if (work->done_bytes > work->stop_bytes) break;
    }
    return at;
}

// Goes over a piece, from where the search is, and answers how much it can skip.
static uint32_t search_skip(const bk_search *search, const bk_chunk *chunk, search_work *work) {
    const bk_byte_pair *pair = &search->pair;
    BK_ASSERT(chunk->size_bytes > 0);
    BK_ASSERT(pair->ways > 0);
    work->matched_bytes = 0;
    uint32_t at = 0;
    if (chunk->size_bytes > pair->distance) {
        const uint32_t end = chunk->size_bytes - pair->distance;
        at = search_candidate(search, chunk, pair, 0, end, work);
        if (at < end || work->done_bytes > work->stop_bytes) return at;
    }
    // In the last ones, the second byte is in another piece.
    bk_byte_pair alone = {.ways = pair->ways};
    bk_memory_copy(alone.first, pair->first, sizeof(alone.first));
    bk_memory_copy(alone.last, pair->first, sizeof(alone.last));
    return search_candidate(search, chunk, &alone, at, chunk->size_bytes, work);
}

// The text from where the search is, up to the end of its piece, of its range, or of the work.
static bk_chunk search_chunk(bk_search *search, const search_work *work) {
    const uint32_t rest_bytes = search->options.end.at - search->at;
    BK_ASSERT(rest_bytes > 0);
    BK_ASSERT(work->done_bytes <= work->max_bytes);
    bk_chunk chunk = bk_reader_chunk_near(&search->reader, (bk_byte){search->at}, &search->near);
    if (chunk.size_bytes > rest_bytes) chunk.size_bytes = rest_bytes;
    // The pattern has to fit, or a short piece of work would never go over it.
    const uint64_t goal_bytes = work->max_bytes - work->done_bytes + search->bytes_max;
    if (chunk.size_bytes <= goal_bytes) return chunk;
    uint32_t size_bytes = (uint32_t)goal_bytes;
    while (size_bytes < chunk.size_bytes && bk_utf8_is_tail(chunk.text[size_bytes])) {
        size_bytes += 1;
    }
    chunk.size_bytes = size_bytes;
    return chunk;
}

// Goes to the next place that may have the pattern, and after it. Answers the size of the match, or
// zero if it is none.
static uint32_t search_try(bk_search *search, search_work *work) {
    const bk_search_options *options = &search->options;
    const uint32_t first = search->at;
    const bk_chunk chunk = search_chunk(search, work);
    work->failed_bytes = 0;
    work->failed_max = search->spare_bytes;
    work->stop_bytes = work->max_bytes;
    const uint32_t skipped_bytes = search_skip(search, &chunk, work);
    BK_ASSERT(skipped_bytes <= chunk.size_bytes);
    search->at += skipped_bytes;
    work->done_bytes += skipped_bytes;
    uint32_t size_bytes = 0;
    if (skipped_bytes < chunk.size_bytes) {
        // Only a match that goes on in another piece is compared again.
        size_bytes = work->matched_bytes;
        if (size_bytes == 0) {
            size_bytes = options->ignores_case ? search_match_folded(search, search->at, work)
                                               : search_match_exact(search, search->at, work);
        }
        const uint8_t *letter = &chunk.text[skipped_bytes];
        // Also if it is not a word, as Monaco: with `a a`, there is none in `xa a a`.
        search->at += size_bytes > 0
                          ? size_bytes
                          : bk_utf8_letter_bytes(letter, chunk.size_bytes - skipped_bytes);
    }
    search->spare_bytes += (uint64_t)(search->at - first) * SPARE_TIMES;
    if (work->failed_bytes < search->spare_bytes) {
        search->spare_bytes -= work->failed_bytes;
    } else {
        bk_search_careful(search);
        work->done_bytes += options->pattern_bytes;
    }
    return size_bytes;
}

// The same, letter by letter.
static uint32_t search_try_careful(bk_search *search, search_work *work) {
    const uint32_t first = search->at;
    uint64_t letters = 0;
    const bk_search_try one = {.reader = &search->reader,
        .repeat = &search->repeat,
        .pattern = search->options.pattern,
        .end = search->options.end.at,
        .ignores_case = search->options.ignores_case,
        .letters_read = &letters};
    BK_ASSERT(search->careful_bytes > 0);
    const uint64_t left = work->max_bytes > work->done_bytes ? work->max_bytes - work->done_bytes
                                                             : 0;
    uint32_t letters_max = (uint32_t)(left / LETTER_BYTES);
    if (letters_max > search->careful_bytes) letters_max = search->careful_bytes;
    const uint32_t start = bk_search_repeat_next(
        &one, &search->walk, &search->at, letters_max + 1U);
    const uint32_t gone_bytes = search->at - first;
    BK_ASSERT(gone_bytes > 0);
    work->done_bytes += PLACE_BYTES + (letters * LETTER_BYTES);
    search->careful_bytes -= gone_bytes < search->careful_bytes ? gone_bytes
                                                                : search->careful_bytes;
    return start == BK_SEARCH_NOWHERE ? 0 : search->at - start;
}

static bk_search_state search_go(bk_search *search, search_work *work, bk_match *match) {
    const bk_search_options *options = &search->options;
    BK_ASSERT(match != NULL);
    BK_ASSERT(search->at <= options->end.at);
    do {
        if (options->end.at - search->at < search->bytes_min) return BK_SEARCH_END;
        const uint32_t size_bytes = search->careful_bytes > 0 ? search_try_careful(search, work)
                                                              : search_try(search, work);
        if (size_bytes == 0) continue;
        const uint32_t start = search->at - size_bytes;
        if (options->separators != NULL) {
            work->done_bytes += WORD_BYTES;
            if (!search_is_edge(search, start, false)) continue;
            if (!search_is_edge(search, search->at, true)) continue;
        }
        *match = (bk_match){.start = {start}, .end = {search->at}};
        return BK_SEARCH_FOUND;
    } while (work->done_bytes < work->max_bytes);
    return BK_SEARCH_MORE;
}

bk_search_state bk_search_next(bk_search *search, uint32_t work_bytes, bk_match *match) {
    BK_ASSERT(match != NULL);
    BK_ASSERT(search->done_bytes <= UINT64_MAX / 2U);
    search_work work = {.max_bytes = work_bytes};
    const bk_search_state state = search_go(search, &work, match);
    search->done_bytes += work.done_bytes;
    return state;
}
