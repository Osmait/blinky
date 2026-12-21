// Reads and writes the letters of a text in another case, as `toUpperCase` and `toLowerCase` of
// JavaScript. The actions of `cases.h` and the transforms of snippets share it.
#pragma once

#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

/// Where the letters go. While `to` is NULL they are only counted.
typedef struct bk_case_out {
    uint8_t *to;
    uint32_t size;
} bk_case_out;

void bk_case_put(bk_case_out *out, uint32_t point);
void bk_case_put_all(bk_case_out *out, const uint32_t *letters, uint32_t count);

/// The letters of a range as they are.
void bk_case_copy(bk_case_out *out, bk_name text, uint32_t start, uint32_t end);

/// The letter at `at`, and how many bytes it has. The text is valid UTF-8.
uint32_t bk_case_point(bk_name text, uint32_t at, uint32_t *bytes);

/// Where the letter before `at` starts.
uint32_t bk_case_before(bk_name text, uint32_t at);

/// Whether a letter is of some class, with the bits of `letter_case.h`.
bool bk_case_is(uint32_t point, uint32_t bits);

/// Whether the closest letters that count around a capital sigma have a case: it is final if only
/// the ones before it do. The letters `before` come before `start` in the string that is lowered.
bool bk_case_is_cased_before(
    bk_name text, uint32_t at, uint32_t start, const uint32_t *before, uint32_t before_count);
bool bk_case_is_cased_after(bk_name text, uint32_t at, uint32_t end);

/// `toUpperCase` of a range.
void bk_case_upper(bk_case_out *out, bk_name text, uint32_t start, uint32_t end);

/// `toLowerCase` of a range, after the letters `before`.
void bk_case_lower(bk_case_out *out, bk_name text, uint32_t start, uint32_t end,
    const uint32_t *before, uint32_t before_count);
