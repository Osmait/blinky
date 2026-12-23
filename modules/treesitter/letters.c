// What the scanners of the grammars ask about a letter, without the locale of the app. A scanner
// asks also about the end of the text, which is zero, and about what is not a letter at all.
#include "base/letter_case.h"
#include "rules/pattern.h"
#include "rules/pattern_set.h"
#include "treesitter/config.h"

#include <stdbool.h>
#include <stdint.h>
#include <wctype.h>

static bool has_class(uint32_t point, uint32_t class_bits) {
    return point <= BK_PATTERN_POINT_MAX && (bk_letter_class(point) & class_bits) != 0;
}

int blk_ts_is_letter(wint_t point) {
    return has_class((uint32_t)point, BK_LETTER_LETTER) ? 1 : 0;
}

int blk_ts_is_digit(wint_t point) {
    return point >= (wint_t)'0' && point <= (wint_t)'9' ? 1 : 0;
}

int blk_ts_is_letter_or_digit(wint_t point) {
    return has_class((uint32_t)point, BK_LETTER_LETTER | BK_LETTER_NUMBER) ? 1 : 0;
}

int blk_ts_is_space(wint_t point) {
    if ((uint32_t)point > BK_PATTERN_POINT_MAX) return 0;
    return bk_letter_is_space((uint32_t)point) ? 1 : 0;
}
