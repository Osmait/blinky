#include "language/tint_forms.h"

#include "language/tints.h"
#include "test.h"

#include <stdint.h>

static void known_ones(void) {
    static const struct {
        bk_tint_hsl hsl;
        uint8_t rgb[3];
    } known[] = {
        {{0, 0, 0}, {0, 0, 0}},
        {{0, 0, 1000}, {255, 255, 255}},
        {{0, 1000, 500}, {255, 0, 0}},
        {{60, 1000, 500}, {255, 255, 0}},
        {{120, 1000, 500}, {0, 255, 0}},
        {{180, 1000, 500}, {0, 255, 255}},
        {{240, 1000, 500}, {0, 0, 255}},
        {{300, 1000, 500}, {255, 0, 255}},
        {{0, 0, 502}, {128, 128, 128}},
    };
    for (uint32_t index = 0; index < sizeof(known) / sizeof(known[0]); index += 1) {
        const bk_tint tint = bk_tint_of_hsl(&known[index].hsl, 300);
        TEST_CHECK(tint.red == known[index].rgb[0]);
        TEST_CHECK(tint.green == known[index].rgb[1]);
        TEST_CHECK(tint.blue == known[index].rgb[2]);
        TEST_CHECK(tint.alpha == 300);
        const bk_tint_hsl back = bk_tint_to_hsl(&tint);
        TEST_CHECK(back.hue == known[index].hsl.hue);
        TEST_CHECK(back.saturation == known[index].hsl.saturation);
        TEST_CHECK(back.lightness == known[index].hsl.lightness);
    }
}

static uint32_t distance(uint32_t a, uint32_t b) {
    return a > b ? a - b : b - a;
}

// Going to the other form and back changes each part by very little. The degrees are whole, so
// it cannot be nothing.
static void there_and_back(void) {
    for (uint32_t number = 0; number < 1U << 24U; number += 97U) {
        const bk_tint tint = {.red = (uint8_t)(number >> 16U),
            .green = (uint8_t)(number >> 8U),
            .blue = (uint8_t)number,
            .alpha = BK_TINT_ALPHA_MAX};
        const bk_tint_hsl hsl = bk_tint_to_hsl(&tint);
        const bk_tint back = bk_tint_of_hsl(&hsl, tint.alpha);
        TEST_CHECK(distance(back.red, tint.red) <= 3U);
        TEST_CHECK(distance(back.green, tint.green) <= 3U);
        TEST_CHECK(distance(back.blue, tint.blue) <= 3U);
    }
}

static void every_hsl_is_a_tint(void) {
    for (uint32_t hue = 0; hue <= 360U; hue += 1) {
        for (uint32_t part = 0; part <= 1000U; part += 50U) {
            const bk_tint_hsl hsl = {.hue = hue, .saturation = part, .lightness = 1000U - part};
            TEST_CHECK(bk_tint_of_hsl(&hsl, 1000).alpha == 1000);
        }
    }
    TEST_CHECK(bk_tint_thousandths(0) == 0);
    TEST_CHECK(bk_tint_thousandths(0.0005) == 1);
    TEST_CHECK(bk_tint_thousandths(0.0004) == 0);
    TEST_CHECK(bk_tint_thousandths(7.5) == 1000);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(known_ones),
        TEST_CASE(there_and_back),
        TEST_CASE(every_hsl_is_a_tint),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
