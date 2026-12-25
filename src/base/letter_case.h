// Letters in another case, as `toUpperCase` and `toLowerCase` of JavaScript write them with the
// files of Unicode: one letter may become up to three, as `ß` becomes `SS`. What depends on the
// language is not here, but for the final sigma, which `bk_letter_lower` leaves to who knows the
// letters around it.
#pragma once

#include <stdbool.h>
#include <stdint.h>

/// How many letters one letter may become.
#define BK_LETTER_CASE_MAX 3U

/// What a code point is, as bits. The tables have these numbers.
#define BK_LETTER_UPPER 1U           // `\p{Lu}`.
#define BK_LETTER_LOWER 2U           // `\p{Ll}`.
#define BK_LETTER_LETTER 4U          // `\p{L}`.
#define BK_LETTER_NUMBER 8U          // `\p{N}`.
#define BK_LETTER_CASED 16U          // `Cased`, for the final sigma.
#define BK_LETTER_CASE_IGNORABLE 32U // `Case_Ignorable`, the same.

/// The capital sigma, which is final or not by the letters around it.
#define BK_LETTER_SIGMA 0x3A3U
#define BK_LETTER_FINAL_SIGMA 0x3C2U

uint32_t bk_letter_class(uint32_t point);

/// The letters of a code point in upper case, and how many. Most are one: itself or another.
uint32_t bk_letter_upper(uint32_t point, uint32_t letters[BK_LETTER_CASE_MAX]);

/// The same, in lower case. The capital sigma becomes `σ`: whether it is final, the caller says.
uint32_t bk_letter_lower(uint32_t point, uint32_t letters[BK_LETTER_CASE_MAX]);

/// The simple mappings, always of one letter to one letter, as Vim has them: `ß` stays, and `ᾳ`
/// becomes `ᾼ`.
uint32_t bk_letter_upper_simple(uint32_t point);
uint32_t bk_letter_lower_simple(uint32_t point);
