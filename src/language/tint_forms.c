#include "language/tint_forms.h"

#include "base/assert.h"
#include "language/tints.h"

#include <stdint.h>

// `Math.round` of something that is not negative.
static uint32_t rounded(double number) {
    BK_ASSERT(number >= 0);
    BK_ASSERT(number < 65536.0);
    return (uint32_t)(number + 0.5);
}

uint32_t bk_tint_thousandths(double part) {
    BK_ASSERT(part >= 0);
    const uint32_t thousandths = part >= 1.0 ? 1000U : rounded(part * 1000.0);
    BK_ASSERT(thousandths <= 1000U);
    return thousandths;
}

static double hue_part(double p, double q, double turn) {
    BK_ASSERT(turn >= -1.0);
    BK_ASSERT(turn <= 2.0);
    double t = turn;
    if (t < 0) t += 1.0;
    if (t > 1.0) t -= 1.0;
    if (t < 1.0 / 6.0) return p + ((q - p) * 6.0 * t);
    if (t < 1.0 / 2.0) return q;
    if (t < 2.0 / 3.0) return p + ((q - p) * ((2.0 / 3.0) - t) * 6.0);
    return p;
}

static uint8_t tint_byte_of(double part) {
    BK_ASSERT(part > -0.001);
    const double whole = part * 255.0;
    if (whole <= 0) return 0;
    const uint32_t byte = rounded(whole);
    BK_ASSERT(byte < 257U);
    return byte > 255U ? 255U : (uint8_t)byte;
}

bk_tint bk_tint_of_hsl(const bk_tint_hsl *hsl, uint32_t alpha) {
    BK_ASSERT(hsl->hue <= 360U);
    BK_ASSERT(hsl->saturation <= 1000U);
    BK_ASSERT(hsl->lightness <= 1000U);
    BK_ASSERT(alpha <= BK_TINT_ALPHA_MAX);
    const double h = (double)hsl->hue / 360.0;
    const double s = (double)hsl->saturation / 1000.0;
    const double l = (double)hsl->lightness / 1000.0;
    bk_tint tint = {.alpha = (uint16_t)alpha};
    if (hsl->saturation == 0) {
        tint.red = tint_byte_of(l);
        tint.green = tint.red;
        tint.blue = tint.red;
        return tint;
    }
    const double q = l < 0.5 ? l * (1.0 + s) : l + s - (l * s);
    const double p = (2.0 * l) - q;
    tint.red = tint_byte_of(hue_part(p, q, h + (1.0 / 3.0)));
    tint.green = tint_byte_of(hue_part(p, q, h));
    tint.blue = tint_byte_of(hue_part(p, q, h - (1.0 / 3.0)));
    return tint;
}

bk_tint_hsl bk_tint_to_hsl(const bk_tint *tint) {
    BK_ASSERT(tint->alpha <= BK_TINT_ALPHA_MAX);
    const double r = (double)tint->red / 255.0;
    const double g = (double)tint->green / 255.0;
    const double b = (double)tint->blue / 255.0;
    uint8_t most = tint->red > tint->green ? tint->red : tint->green;
    if (tint->blue > most) most = tint->blue;
    uint8_t least = tint->red < tint->green ? tint->red : tint->green;
    if (tint->blue < least) least = tint->blue;
    const double max = (double)most / 255.0;
    const double min = (double)least / 255.0;
    const double l = (min + max) / 2.0;
    bk_tint_hsl hsl = {.lightness = bk_tint_thousandths(l)};
    if (most == least) return hsl;
    const double chroma = max - min;
    const double s = l <= 0.5 ? chroma / (2.0 * l) : chroma / (2.0 - (2.0 * l));
    hsl.saturation = bk_tint_thousandths(s);
    double h = 0;
    if (most == tint->red) {
        h = ((g - b) / chroma) + (tint->green < tint->blue ? 6.0 : 0.0);
    } else if (most == tint->green) {
        h = ((b - r) / chroma) + 2.0;
    } else {
        h = ((r - g) / chroma) + 4.0;
    }
    hsl.hue = rounded(h * 60.0);
    BK_ASSERT(hsl.hue <= 360U);
    return hsl;
}
