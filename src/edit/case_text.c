#include "edit/case_text.h"

#include "base/assert.h"
#include "base/letter_case.h"
#include "base/utf8.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void bk_case_put(bk_case_out *out, uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    uint8_t bytes[BK_UTF8_LETTER_BYTES_MAX];
    uint32_t count = 0;
    if (point < 0x80U) {
        bytes[count++] = (uint8_t)point;
    } else if (point < 0x800U) {
        bytes[count++] = (uint8_t)(0xC0U | (point >> 6U));
        bytes[count++] = (uint8_t)(0x80U | (point & 0x3FU));
    } else if (point < 0x10000U) {
        bytes[count++] = (uint8_t)(0xE0U | (point >> 12U));
        bytes[count++] = (uint8_t)(0x80U | ((point >> 6U) & 0x3FU));
        bytes[count++] = (uint8_t)(0x80U | (point & 0x3FU));
    } else {
        bytes[count++] = (uint8_t)(0xF0U | (point >> 18U));
        bytes[count++] = (uint8_t)(0x80U | ((point >> 12U) & 0x3FU));
        bytes[count++] = (uint8_t)(0x80U | ((point >> 6U) & 0x3FU));
        bytes[count++] = (uint8_t)(0x80U | (point & 0x3FU));
    }
    BK_ASSERT(count <= BK_UTF8_LETTER_BYTES_MAX);
    if (out->to != NULL) {
        for (uint32_t at = 0; at < count; at += 1) out->to[out->size + at] = bytes[at];
    }
    out->size += count;
}

void bk_case_put_all(bk_case_out *out, const uint32_t *letters, uint32_t count) {
    BK_ASSERT(count <= BK_LETTER_CASE_MAX);
    BK_ASSERT(letters != NULL);
    for (uint32_t at = 0; at < count; at += 1) bk_case_put(out, letters[at]);
}

// The letter at `at`, and how many bytes it has. The text of a document is valid.
uint32_t bk_case_point(bk_name text, uint32_t at, uint32_t *bytes) {
    BK_ASSERT(at < text.size);
    *bytes = bk_utf8_letter_bytes(&text.text[at], text.size - at);
    BK_ASSERT(*bytes > 0);
    return bk_utf8_point(&text.text[at]);
}

// Where the letter before `at` starts.
uint32_t bk_case_before(bk_name text, uint32_t at) {
    BK_ASSERT(at > 0);
    BK_ASSERT(at <= text.size);
    at -= 1U;
    while (at > 0 && bk_utf8_is_tail(text.text[at])) at -= 1U;
    return at;
}

bool bk_case_is(uint32_t point, uint32_t bits) {
    BK_ASSERT(bits != 0);
    BK_ASSERT(point <= 0x10FFFFU);
    return (bk_letter_class(point) & bits) != 0;
}

// `isFollowedByCasedLetter` of ICU, which V8 uses: what can be skipped is skipped, even a letter
// that has a case too.
static bool case_is_cased_next(uint32_t point, bool *is_skipped) {
    BK_ASSERT(point <= 0x10FFFFU);
    BK_ASSERT(is_skipped != NULL);
    const uint32_t found = bk_letter_class(point);
    *is_skipped = (found & BK_LETTER_CASE_IGNORABLE) != 0;
    return !*is_skipped && (found & BK_LETTER_CASED) != 0;
}

bool bk_case_is_cased_after(bk_name text, uint32_t at, uint32_t end) {
    BK_ASSERT(at <= end);
    BK_ASSERT(end <= text.size);
    while (at < end) {
        uint32_t bytes = 0;
        bool is_skipped = false;
        const bool is_cased = case_is_cased_next(bk_case_point(text, at, &bytes), &is_skipped);
        if (!is_skipped) return is_cased;
        at += bytes;
    }
    return false;
}

// The letters `before` come before `start` in the string that JavaScript lowers.
bool bk_case_is_cased_before(
    bk_name text, uint32_t at, uint32_t start, const uint32_t *before, uint32_t before_count) {
    BK_ASSERT(start <= at);
    BK_ASSERT(before != NULL || before_count == 0);
    bool is_skipped = false;
    while (at > start) {
        at = bk_case_before(text, at);
        uint32_t bytes = 0;
        const bool is_cased = case_is_cased_next(bk_case_point(text, at, &bytes), &is_skipped);
        if (!is_skipped) return is_cased;
    }
    for (uint32_t left = before_count; left > 0; left -= 1U) {
        const bool is_cased = case_is_cased_next(before[left - 1U], &is_skipped);
        if (!is_skipped) return is_cased;
    }
    return false;
}

// `toLowerCase` of the letters from `start` to `end`, after the letters `before`.
void bk_case_lower(bk_case_out *out, bk_name text, uint32_t start, uint32_t end,
    const uint32_t *before, uint32_t before_count) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= text.size);
    for (uint32_t at = start; at < end;) {
        uint32_t bytes = 0;
        const uint32_t point = bk_case_point(text, at, &bytes);
        const bool is_final = point == BK_LETTER_SIGMA &&
                              bk_case_is_cased_before(text, at, start, before, before_count) &&
                              !bk_case_is_cased_after(text, at + bytes, end);
        if (is_final) {
            bk_case_put(out, BK_LETTER_FINAL_SIGMA);
        } else {
            uint32_t letters[BK_LETTER_CASE_MAX];
            bk_case_put_all(out, letters, bk_letter_lower(point, letters));
        }
        at += bytes;
    }
}

void bk_case_upper(bk_case_out *out, bk_name text, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= text.size);
    for (uint32_t at = start; at < end;) {
        uint32_t bytes = 0;
        uint32_t letters[BK_LETTER_CASE_MAX];
        bk_case_put_all(out, letters, bk_letter_upper(bk_case_point(text, at, &bytes), letters));
        at += bytes;
    }
}

void bk_case_copy(bk_case_out *out, bk_name text, uint32_t start, uint32_t end) {
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= text.size);
    if (out->to != NULL) {
        for (uint32_t at = start; at < end; at += 1)
            out->to[out->size + at - start] = text.text[at];
    }
    out->size += end - start;
}
