#include "language/tint_write.h"

#include "base/assert.h"
#include "language/tint_forms.h"
#include "language/tints.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct tint_text {
    char *of;
    uint32_t bytes;
} tint_text;

static void tint_letter_add(tint_text *text, char letter) {
    BK_ASSERT(text->bytes < BK_TINT_TEXT_MAX);
    BK_ASSERT(letter != 0);
    text->of[text->bytes] = letter;
    text->bytes += 1;
}

static void tint_words_add(tint_text *text, const char *words) {
    BK_ASSERT(words[0] != 0);
    for (uint32_t index = 0; words[index] != 0; index += 1) {
        BK_ASSERT(index < BK_TINT_TEXT_MAX);
        tint_letter_add(text, words[index]);
    }
}

static void number_add(tint_text *text, uint32_t number) {
    BK_ASSERT(number < 1000U);
    BK_ASSERT(text->bytes > 0);
    if (number >= 100U) tint_letter_add(text, (char)('0' + (number / 100U)));
    if (number >= 10U) tint_letter_add(text, (char)('0' + (number / 10U % 10U)));
    tint_letter_add(text, (char)('0' + (number % 10U)));
}

static void byte_add(tint_text *text, uint32_t byte) {
    static const char digits[] = "0123456789abcdef";
    BK_ASSERT(byte < 256U);
    BK_ASSERT(text->bytes > 0);
    tint_letter_add(text, digits[byte >> 4U]);
    tint_letter_add(text, digits[byte & 15U]);
}

// `toFixed(2)`. A number that ends in five is a little more or a little less than that, as it is
// kept in binary, and it goes to that side.
static uint32_t hundredths_of(uint32_t thousandths) {
    BK_ASSERT(thousandths <= 1000U);
    const uint32_t less = thousandths / 10U;
    const uint32_t rest = thousandths % 10U;
    if (rest != 5U) return less + (rest > 5U ? 1U : 0U);
    double kept = (double)thousandths / 1000.0;
    uint64_t exact = thousandths;
    BK_ASSERT(kept > 0.004);
    // Both by two until the one that is kept has nothing after its point.
    while (kept < 4503599627370496.0) {
        kept *= 2.0;
        exact *= 2U;
    }
    BK_ASSERT(exact < (1ULL << 63U));
    return less + ((uint64_t)kept * 1000U >= exact ? 1U : 0U);
}

// `0.5`, or `0.50` with every digit.
static void alpha_add(tint_text *text, uint32_t alpha, bool is_padded) {
    const uint32_t hundredths = hundredths_of(alpha);
    BK_ASSERT(hundredths <= 100U);
    BK_ASSERT(text->bytes > 0);
    tint_letter_add(text, (char)('0' + (hundredths / 100U)));
    const uint32_t rest = hundredths % 100U;
    if (rest == 0 && !is_padded) return;
    tint_letter_add(text, '.');
    tint_letter_add(text, (char)('0' + (rest / 10U)));
    if (rest % 10U != 0 || is_padded) tint_letter_add(text, (char)('0' + (rest % 10U)));
}

// `Math.round(part * 100)`.
static uint32_t percent_of(uint32_t thousandths) {
    BK_ASSERT(thousandths <= 1000U);
    const uint32_t percent = (uint32_t)(((double)thousandths / 1000.0 * 100.0) + 0.5);
    BK_ASSERT(percent <= 100U);
    return percent;
}

uint32_t bk_tint_write(const bk_tint *tint, bk_tint_form form, char text[BK_TINT_TEXT_MAX]) {
    BK_ASSERT(tint->alpha <= BK_TINT_ALPHA_MAX);
    BK_ASSERT(form <= BK_TINT_HEX);
    const bool is_whole = tint->alpha == BK_TINT_ALPHA_MAX;
    tint_text to = {.of = text};
    if (form == BK_TINT_HEX) {
        tint_letter_add(&to, '#');
        byte_add(&to, tint->red);
        byte_add(&to, tint->green);
        byte_add(&to, tint->blue);
        const double alpha = (double)tint->alpha / 1000.0;
        if (!is_whole) byte_add(&to, (uint32_t)((alpha * 255.0) + 0.5));
        return to.bytes;
    }
    if (form == BK_TINT_RGB) {
        tint_words_add(&to, is_whole ? "rgb(" : "rgba(");
        number_add(&to, tint->red);
        tint_words_add(&to, ", ");
        number_add(&to, tint->green);
        tint_words_add(&to, ", ");
        number_add(&to, tint->blue);
    } else {
        const bk_tint_hsl hsl = bk_tint_to_hsl(tint);
        tint_words_add(&to, is_whole ? "hsl(" : "hsla(");
        number_add(&to, hsl.hue);
        tint_words_add(&to, ", ");
        number_add(&to, percent_of(hsl.saturation));
        tint_words_add(&to, "%, ");
        number_add(&to, percent_of(hsl.lightness));
        tint_letter_add(&to, '%');
    }
    if (!is_whole) tint_words_add(&to, ", ");
    if (!is_whole) alpha_add(&to, tint->alpha, form == BK_TINT_HSL);
    tint_letter_add(&to, ')');
    return to.bytes;
}
