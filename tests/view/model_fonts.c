#include "view/model_fonts.h"

#include "base/result.h"
#include "test.h"
#include "view/projection.h"
#include "view/spans_check.h"
#include "view/widths.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GIVEN_MAX 64U

uint32_t model_fonts_width(uint32_t fonts, const bk_letter_width *letter) {
    uint32_t hash = fonts;
    for (uint32_t at = 0; at < letter->bytes; at += 1) hash = (hash * 31U) + letter->text[at];
    return (hash >> 2U) % (3U * MODEL_NARROW);
}

bool model_fonts_give(bk_projection *projection, uint32_t fonts) {
    const bk_widths *widths = projection->rules.letter_widths;
    const bool is_rough = bk_projection_is_rough(projection);
    if (widths == NULL) return false;
    TEST_CHECK(widths->left_out == 0);
    TEST_CHECK(!is_rough || widths->missing_count > 0);
    if (widths->missing_count == 0) return false;
    if (is_rough) {
        // It waits for them.
        const uint32_t measured = projection->measured;
        TEST_CHECK(bk_projection_step(projection));
        TEST_CHECK(projection->measured == measured);
    }
    static bk_letter_width given[GIVEN_MAX];
    uint32_t count = 0;
    const bk_letter_width *letter = bk_widths_missing(widths, NULL);
    while (letter != NULL && count < GIVEN_MAX) {
        given[count] = *letter;
        given[count].width = model_fonts_width(fonts, letter);
        count += 1;
        letter = bk_widths_missing(widths, letter);
    }
    TEST_CHECK(bk_projection_widths_set(projection, given, count) == BK_OK);
    TEST_CHECK(!bk_projection_is_rough(projection));
    spans_check(&projection->spans);
    return true;
}
