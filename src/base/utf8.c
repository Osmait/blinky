#include "base/utf8.h"

#include "base/assert.h"
#include "base/memory.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VECTOR_BYTES 16U
#define VECTOR_WORDS (VECTOR_BYTES / 8U)
// Each lane of a vector counts up to 255.
#define VECTOR_ROUNDS_MAX 255U
#define VECTORS_AT_ONCE 4U

typedef uint8_t utf8_bytes __attribute__((vector_size(VECTOR_BYTES)));
typedef int8_t utf8_signed __attribute__((vector_size(VECTOR_BYTES)));
typedef uint64_t utf8_words __attribute__((vector_size(VECTOR_BYTES)));

static utf8_bytes utf8_load(const uint8_t *text) {
    BK_ASSERT(text != NULL);
    utf8_bytes loaded;
    __builtin_memcpy(&loaded, text, sizeof(loaded));
    return loaded;
}

static utf8_bytes utf8_fill(uint8_t byte) {
    return (utf8_bytes){0} + byte;
}

static uint32_t utf8_sum_lanes(utf8_bytes lanes) {
    // A round adds at most one to each lane, and the sum of eight lanes has to fit in 16 bits.
    _Static_assert(VECTOR_ROUNDS_MAX * 8U <= UINT16_MAX, "a sum would not fit");
    const uint64_t odd_mask = 0x00FF00FF00FF00FFU;
    const utf8_words words = (utf8_words)lanes;
    const utf8_words pairs = (words & odd_mask) + ((words >> 8U) & odd_mask);
    uint32_t sum = 0;
    for (uint32_t index = 0; index < VECTOR_WORDS; index += 1) {
        sum += (uint32_t)((pairs[index] * 0x0001000100010001U) >> 48U);
    }
    BK_ASSERT(sum <= VECTOR_ROUNDS_MAX * VECTOR_BYTES);
    return sum;
}

static bool utf8_is_any(utf8_bytes lanes) {
    const utf8_words words = (utf8_words)lanes;
    return (words[0] | words[1]) != 0;
}

// Lanes with every bit on where a byte is inside a letter. Comparing with sign is one instruction.
static utf8_bytes utf8_tails(utf8_bytes loaded) {
    return (utf8_bytes)((utf8_signed)loaded < (utf8_signed)utf8_fill(0xC0));
}

bool bk_utf8_is_tail(uint8_t byte) {
    return (byte & 0xC0U) == 0x80U;
}

static void utf8_count_byte(bk_utf8_counts *counts, uint8_t byte) {
    BK_ASSERT(counts != NULL);
    BK_ASSERT(counts->units >= counts->points);
    if (byte == '\n') counts->breaks += 1;
    if (bk_utf8_is_tail(byte)) return;
    counts->points += 1;
    counts->units += byte >= 0xF0U ? 2U : 1U;
}

bk_utf8_counts bk_utf8_count(const uint8_t *text, uint32_t size_bytes) {
    BK_ASSERT(text != NULL || size_bytes == 0);
    BK_ASSERT(size_bytes <= UINT32_MAX / 2);
    bk_utf8_counts counts = {.breaks = 0, .points = 0, .units = 0};
    uint32_t at = 0;
    while (size_bytes - at >= VECTOR_BYTES) {
        utf8_bytes breaks = {0};
        utf8_bytes tails = {0};
        utf8_bytes wides = {0};
        const uint32_t rest = (size_bytes - at) / VECTOR_BYTES;
        const uint32_t rounds = rest < VECTOR_ROUNDS_MAX ? rest : VECTOR_ROUNDS_MAX;
        for (uint32_t round = 0; round < rounds; round += 1) {
            const utf8_bytes loaded = utf8_load(&text[at]);
            // A lane that is true is 255, so subtracting it adds one.
            breaks -= (utf8_bytes)(loaded == utf8_fill('\n'));
            tails -= utf8_tails(loaded);
            wides -= (utf8_bytes)(loaded >= utf8_fill(0xF0));
            at += VECTOR_BYTES;
        }
        BK_ASSERT(rounds > 0);
        BK_ASSERT(at <= size_bytes);
        const uint32_t points = (rounds * VECTOR_BYTES) - utf8_sum_lanes(tails);
        counts.breaks += utf8_sum_lanes(breaks);
        counts.points += points;
        counts.units += points + utf8_sum_lanes(wides);
    }
    for (; at < size_bytes; at += 1) utf8_count_byte(&counts, text[at]);
    BK_ASSERT(at == size_bytes);
    BK_ASSERT(counts.breaks <= counts.points);
    BK_ASSERT(counts.points <= size_bytes);
    BK_ASSERT(counts.units >= counts.points);
    return counts;
}

uint32_t bk_utf8_letter_bytes(const uint8_t *text, uint64_t rest_bytes) {
    BK_ASSERT(text != NULL);
    BK_ASSERT(rest_bytes > 0);
    const uint8_t first = text[0];
    if (first < 0x80U) return 1;
    if (first < 0xC2U || first > 0xF4U) return 0;
    const uint32_t size_bytes = first < 0xE0U ? 2U : first < 0xF0U ? 3U : 4U;
    if (rest_bytes < size_bytes) return 0;
    for (uint32_t at = 1; at < size_bytes; at += 1) {
        if (!bk_utf8_is_tail(text[at])) return 0;
    }
    // Some letters could be written with more bytes than they need, or are not letters.
    BK_ASSERT(size_bytes > 1);
    if (first == 0xE0U && text[1] < 0xA0U) return 0;
    if (first == 0xEDU && text[1] >= 0xA0U) return 0; // Half of a pair of UTF-16.
    if (first == 0xF0U && text[1] < 0x90U) return 0;
    if (first == 0xF4U && text[1] >= 0x90U) return 0; // After the last code point.
    return size_bytes;
}

uint32_t bk_utf8_error_bytes(const uint8_t *text, uint64_t rest_bytes) {
    BK_ASSERT(bk_utf8_letter_bytes(text, rest_bytes) == 0);
    // Some end makes a letter of each good start. Only these four have to be tried.
    static const uint8_t ends[] = {0x80, 0x8F, 0x90, 0xBF};
    const uint32_t known_max = rest_bytes < BK_UTF8_LETTER_BYTES_MAX
                                   ? (uint32_t)rest_bytes
                                   : BK_UTF8_LETTER_BYTES_MAX - 1U;
    for (uint32_t known = known_max; known > 0; known -= 1) {
        for (uint32_t end = 0; end < sizeof(ends); end += 1) {
            uint8_t letter[BK_UTF8_LETTER_BYTES_MAX] = {ends[end], ends[end], ends[end], ends[end]};
            bk_memory_copy(letter, text, known);
            if (bk_utf8_letter_bytes(letter, sizeof(letter)) > known) return known;
        }
    }
    BK_ASSERT(known_max > 0);
    return 1;
}

uint32_t bk_utf8_point(const uint8_t *text) {
    const uint32_t size_bytes = bk_utf8_letter_bytes(text, BK_UTF8_LETTER_BYTES_MAX);
    BK_ASSERT(size_bytes > 0);
    BK_ASSERT(size_bytes <= BK_UTF8_LETTER_BYTES_MAX);
    if (size_bytes == 1) return text[0];
    uint32_t point = text[0] & (0x7FU >> size_bytes);
    for (uint32_t at = 1; at < size_bytes; at += 1) point = (point << 6U) | (text[at] & 0x3FU);
    BK_ASSERT(point <= 0x10FFFFU);
    return point;
}

uint32_t bk_utf8_point_bytes(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    if (point < 0x80U) return 1;
    return point < 0x800U ? 2U : point < 0x10000U ? 3U : 4U;
}

uint32_t bk_utf8_write(uint32_t point, uint8_t *to) {
    BK_ASSERT(to != NULL);
    const uint32_t size_bytes = bk_utf8_point_bytes(point);
    BK_ASSERT(size_bytes <= BK_UTF8_LETTER_BYTES_MAX);
    if (size_bytes == 1) {
        to[0] = (uint8_t)point;
        return 1;
    }
    for (uint32_t at = size_bytes - 1U; at > 0; at -= 1) {
        to[at] = (uint8_t)(0x80U | (point & 0x3FU));
        point >>= 6U;
    }
    // As many ones at the start as bytes, and then a zero.
    to[0] = (uint8_t)((0xF00U >> size_bytes) | point);
    return size_bytes;
}

static bool utf8_is_valid_slowly(const uint8_t *text, uint64_t size_bytes) {
    BK_ASSERT(text != NULL || size_bytes == 0);
    uint64_t at = 0;
    while (at < size_bytes) {
        const uint32_t letter_bytes = bk_utf8_letter_bytes(&text[at], size_bytes - at);
        if (letter_bytes == 0) return false;
        at += letter_bytes;
    }
    BK_ASSERT(at == size_bytes);
    return true;
}

// What is wrong in 16 bytes, if the three before them can be read.
static utf8_bytes utf8_errors(const uint8_t *text) {
    BK_ASSERT(text != NULL);
    const utf8_bytes now = utf8_load(text);
    const utf8_bytes before = utf8_load(text - 1);
    const utf8_bytes wanted = (utf8_bytes)(before >= utf8_fill(0xC0)) |
                              (utf8_bytes)(utf8_load(text - 2) >= utf8_fill(0xE0)) |
                              (utf8_bytes)(utf8_load(text - 3) >= utf8_fill(0xF0));
    utf8_bytes errors = utf8_tails(now) ^ wanted;
    errors |= (utf8_bytes)((now & utf8_fill(0xFE)) == utf8_fill(0xC0));
    errors |= (utf8_bytes)(now > utf8_fill(0xF4));
    errors |= (utf8_bytes)(before == utf8_fill(0xE0)) & (utf8_bytes)(now < utf8_fill(0xA0));
    errors |= (utf8_bytes)(before == utf8_fill(0xED)) & (utf8_bytes)(now >= utf8_fill(0xA0));
    errors |= (utf8_bytes)(before == utf8_fill(0xF0)) & (utf8_bytes)(now < utf8_fill(0x90));
    errors |= (utf8_bytes)(before == utf8_fill(0xF4)) & (utf8_bytes)(now >= utf8_fill(0x90));
    return errors;
}

// The same for 64 bytes. Most text has none above 127 there, and then nothing can be wrong.
static bool utf8_is_any_error(const uint8_t *text) {
    BK_ASSERT(text != NULL);
    _Static_assert(VECTOR_BYTES >= BK_UTF8_LETTER_BYTES_MAX, "a letter would be in three vectors");
    utf8_bytes joined = utf8_load(text - VECTOR_BYTES);
    for (uint32_t index = 0; index < VECTORS_AT_ONCE; index += 1) {
        joined |= utf8_load(&text[(size_t)index * VECTOR_BYTES]);
    }
    if (!utf8_is_any(joined & utf8_fill(0x80))) return false;
    utf8_bytes errors = {0};
    for (uint32_t index = 0; index < VECTORS_AT_ONCE; index += 1) {
        errors |= utf8_errors(&text[(size_t)index * VECTOR_BYTES]);
    }
    return utf8_is_any(errors);
}

bool bk_utf8_is_valid(const uint8_t *text, uint64_t size_bytes) {
    BK_ASSERT(text != NULL || size_bytes == 0);
    BK_ASSERT(size_bytes <= SIZE_MAX);
    if (size_bytes < sizeof(utf8_bytes) * 2U) return utf8_is_valid_slowly(text, size_bytes);

    // The start and the end are copied with zeros around, where no letter can continue.
    uint8_t edge[3U * VECTOR_BYTES] = {0};
    bk_memory_copy(&edge[VECTOR_BYTES], text, VECTOR_BYTES);
    if (utf8_is_any(utf8_errors(&edge[VECTOR_BYTES]))) return false;

    BK_ASSERT(size_bytes >= 2U * sizeof(utf8_bytes));
    uint64_t at = VECTOR_BYTES;
    const uint64_t step_bytes = (uint64_t)VECTORS_AT_ONCE * VECTOR_BYTES;
    for (; size_bytes - at >= step_bytes; at += step_bytes) {
        if (utf8_is_any_error(&text[at])) return false;
    }
    for (; size_bytes - at >= VECTOR_BYTES; at += VECTOR_BYTES) {
        if (utf8_is_any(utf8_errors(&text[at]))) return false;
    }
    BK_ASSERT(size_bytes - at < VECTOR_BYTES);
    bk_memory_zero(edge, sizeof(edge));
    bk_memory_copy(edge, &text[at - VECTOR_BYTES], VECTOR_BYTES);
    bk_memory_copy(&edge[VECTOR_BYTES], &text[at], size_bytes - at);
    const utf8_bytes last = utf8_errors(&edge[VECTOR_BYTES]);
    return !utf8_is_any(last | utf8_errors(&edge[(size_t)2U * VECTOR_BYTES]));
}

uint64_t bk_utf8_find_byte(const uint8_t *text, uint64_t size_bytes, uint8_t byte) {
    BK_ASSERT(text != NULL || size_bytes == 0);
    BK_ASSERT(size_bytes <= SIZE_MAX);
    uint64_t at = 0;
    for (; size_bytes - at >= VECTOR_BYTES; at += VECTOR_BYTES) {
        if (utf8_is_any((utf8_bytes)(utf8_load(&text[at]) == utf8_fill(byte)))) break;
    }
    BK_ASSERT(at <= size_bytes);
    while (at < size_bytes && text[at] != byte) at += 1;
    BK_ASSERT(at <= size_bytes);
    return at;
}

uint32_t bk_utf8_plain_bytes(const uint8_t *text, uint32_t size_bytes, uint8_t lowest) {
    BK_ASSERT(text != NULL || size_bytes == 0);
    BK_ASSERT(lowest <= '~');
    uint32_t at = 0;
    for (; size_bytes - at >= VECTOR_BYTES; at += VECTOR_BYTES) {
        const utf8_bytes loaded = utf8_load(&text[at]);
        // With sign, the bytes of longer letters are the lowest ones.
        const utf8_bytes low = (utf8_bytes)((utf8_signed)loaded < (utf8_signed)utf8_fill(lowest));
        if (utf8_is_any(low | (utf8_bytes)(loaded == utf8_fill(0x7F)))) break;
    }
    BK_ASSERT(at <= size_bytes);
    while (at < size_bytes && text[at] >= lowest && text[at] <= '~') at += 1;
    BK_ASSERT(at <= size_bytes);
    return at;
}

static bool utf8_may_turn(uint8_t byte) {
    if (byte < 0xD6U) return false;
    return byte <= 0xE0U || byte == 0xE2U || byte >= 0xEFU;
}

static bool utf8_may_any_turn(const uint8_t *text) {
    BK_ASSERT(text != NULL);
    const utf8_bytes loaded = utf8_load(text);
    const utf8_bytes first = (utf8_bytes)((loaded >= utf8_fill(0xD6)) &
                                          (loaded <= utf8_fill(0xE0)));
    const utf8_bytes others = (utf8_bytes)((loaded == utf8_fill(0xE2)) |
                                           (loaded >= utf8_fill(0xEF)));
    return utf8_is_any(first | others);
}

uint32_t bk_utf8_forward_bytes(const uint8_t *text, uint32_t size_bytes) {
    BK_ASSERT(text != NULL || size_bytes == 0);
    uint32_t at = 0;
    while (size_bytes - at >= VECTOR_BYTES && !utf8_may_any_turn(&text[at])) at += VECTOR_BYTES;
    // The last ones are looked at again with some of the ones before them, which had none.
    const uint32_t rest = size_bytes - at;
    BK_ASSERT(at % VECTOR_BYTES == 0);
    if (at > 0 && rest < VECTOR_BYTES && !utf8_may_any_turn(&text[size_bytes - VECTOR_BYTES])) {
        return size_bytes;
    }
    while (at < size_bytes && !utf8_may_turn(text[at])) at += 1U;
    BK_ASSERT(at <= size_bytes);
    BK_ASSERT(at == size_bytes || !bk_utf8_is_tail(text[at]));
    return at;
}
