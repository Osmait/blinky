#include "large/count.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/utf8.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SUM_LANES 8U
#define SUM_BYTES (SUM_LANES * 4U)

typedef uint32_t count_lanes __attribute__((vector_size(SUM_BYTES)));

// Two sums in each lane, as Fletcher does: one of the bytes, and one of that sum, which knows their
// order. It is not against somebody who wants two texts with the same one.
static uint32_t count_sum(const uint8_t *bytes, uint32_t size) {
    BK_ASSERT(bytes != NULL || size == 0);
    count_lanes first = {0};
    count_lanes second = {0};
    uint32_t at = 0;
    for (; size - at >= SUM_BYTES; at += SUM_BYTES) {
        count_lanes loaded;
        bk_memory_copy(&loaded, &bytes[at], sizeof(loaded));
        first += loaded;
        second += first;
    }
    uint32_t sum = size;
    for (uint32_t lane = 0; lane < SUM_LANES; lane += 1) {
        sum = (sum * 0x01000193U) ^ first[lane];
        sum = (sum * 0x01000193U) ^ second[lane];
    }
    for (; at < size; at += 1) sum = (sum * 0x01000193U) ^ bytes[at];
    BK_ASSERT(at == size);
    return sum == 0 ? 1U : sum;
}

// Where a cut goes, which is `at` or a few bytes after it. The bytes are the ones around.
static uint32_t count_cut(const uint8_t *bytes, uint32_t at, uint32_t size) {
    BK_ASSERT(bytes != NULL);
    BK_ASSERT(at <= size);
    static const uint8_t mark[] = {0xEF, 0xBB, 0xBF};
    if (at == 0)
        return size >= sizeof(mark) && bk_memory_is_equal(bytes, mark, sizeof(mark)) ? 3 : 0;
    if (at == size) return at;
    if (bytes[at] == '\n' && bytes[at - 1U] == '\r') return at + 1U;
    for (uint32_t back = 1; back < BK_UTF8_LETTER_BYTES_MAX && back <= at; back += 1) {
        const uint32_t start = at - back;
        const uint32_t letter = bk_utf8_letter_bytes(&bytes[start], size - start);
        if (letter > back) return start + letter;
        // The start of a letter with no end is one U+FFFD, so it is not cut either.
        const uint32_t broken = letter == 0 ? bk_utf8_error_bytes(&bytes[start], size - start) : 0U;
        if (broken > back) return start + broken;
        if (!bk_utf8_is_tail(bytes[start])) break;
    }
    return at;
}

static uint32_t count_kind(const uint8_t *page, uint32_t size, uint32_t *breaks) {
    BK_ASSERT(breaks != NULL);
    const uint32_t feeds = bk_utf8_count(page, size).breaks;
    *breaks = feeds;
    uint64_t at = bk_utf8_find_byte(page, size, '\r');
    if (at == size) return 0;
    uint32_t pairs = 0;
    uint32_t alone = 0;
    while (at < size) {
        const bool is_pair = at + 1U < size && page[at + 1U] == '\n';
        pairs += is_pair ? 1U : 0U;
        alone += is_pair ? 0U : 1U;
        at += 1U;
        at += bk_utf8_find_byte(&page[at], size - at, '\r');
    }
    BK_ASSERT(pairs <= feeds);
    *breaks = feeds + alone;
    const uint32_t most = pairs > *breaks / 2U ? BK_LARGE_MOST_PAIRS : 0U;
    return most | (alone == 0 && pairs == feeds ? BK_LARGE_PAIRS : BK_LARGE_MIXED);
}

bk_large_counted bk_large_count(const bk_large_question *question, const uint8_t *bytes) {
    BK_ASSERT(question->read_from <= question->from);
    BK_ASSERT(question->from <= question->to);
    // Without the bytes around, a cut at the start of what was read would be taken as the start.
    BK_ASSERT(question->is_settled || question->from == 0 || question->from > question->read_from);
    BK_ASSERT(question->to <= question->read_to);
    BK_ASSERT(question->read_to - question->read_from <= UINT32_MAX / 4U);
    const uint32_t size = (uint32_t)(question->read_to - question->read_from);
    uint32_t from = (uint32_t)(question->from - question->read_from);
    uint32_t to = (uint32_t)(question->to - question->read_from);
    if (!question->is_settled) from = count_cut(bytes, from, size);
    if (!question->is_end_settled) to = count_cut(bytes, to, size);
    if (to < from) to = from;
    bk_large_counted counted = {
        .from = question->read_from + from,
        .to = question->read_from + to,
    };
    // Without bytes `bytes` may have no room for that place, and nobody looks there.
    const uint8_t *page = to == from ? bytes : &bytes[from];
    counted.flags = count_kind(page, to - from, &counted.breaks);
    if (!bk_utf8_is_valid(page, to - from)) counted.flags |= BK_LARGE_INVALID;
    if (from > 0 && bytes[from - 1U] == '\r') counted.flags |= BK_LARGE_AFTER_CR;
    if (to > from && bytes[to - 1U] == '\r') counted.flags |= BK_LARGE_ENDS_CR;
    counted.sum = count_sum(page, to - from);
    return counted;
}

// One letter, or what goes in its place.
typedef struct count_letter {
    const uint8_t *text;
    uint32_t raw_bytes;
    uint32_t text_bytes;
} count_letter;

static count_letter count_letter_at(const uint8_t *raw, uint32_t rest) {
    static const uint8_t broken[] = {0xEF, 0xBF, 0xBD};
    static const uint8_t feed[] = {'\n'};
    BK_ASSERT(raw != NULL);
    BK_ASSERT(rest > 0);
    if (raw[0] == '\r') {
        const uint32_t raw_bytes = rest > 1U && raw[1] == '\n' ? 2U : 1U;
        return (count_letter){.text = feed, .raw_bytes = raw_bytes, .text_bytes = 1};
    }
    const uint32_t bytes = bk_utf8_letter_bytes(raw, rest);
    if (bytes > 0) return (count_letter){.text = raw, .raw_bytes = bytes, .text_bytes = bytes};
    return (count_letter){
        .text = broken,
        .raw_bytes = bk_utf8_error_bytes(raw, rest),
        .text_bytes = sizeof(broken),
    };
}

bk_large_walked bk_large_text_write(
    const uint8_t *raw, uint32_t raw_bytes, bk_large_walked max, uint8_t *to) {
    BK_ASSERT(raw != NULL || raw_bytes == 0);
    bk_large_walked at = {.raw = 0};
    while (at.raw < raw_bytes && at.raw < max.raw) {
        // Most of a log is ASCII.
        uint32_t plain = bk_utf8_plain_bytes(&raw[at.raw], raw_bytes - at.raw, ' ');
        if (plain > max.raw - at.raw) plain = max.raw - at.raw;
        if (plain > max.text - at.text) plain = max.text - at.text;
        if (plain > 0) {
            if (to != NULL) bk_memory_copy(&to[at.text], &raw[at.raw], plain);
            at.raw += plain;
            at.text += plain;
            continue;
        }
        const count_letter letter = count_letter_at(&raw[at.raw], raw_bytes - at.raw);
        if (letter.text_bytes > max.text - at.text) break;
        if (to != NULL) bk_memory_copy(&to[at.text], letter.text, letter.text_bytes);
        at.raw += letter.raw_bytes;
        at.text += letter.text_bytes;
    }
    BK_ASSERT(at.text <= max.text);
    BK_ASSERT(at.raw <= raw_bytes);
    return at;
}
