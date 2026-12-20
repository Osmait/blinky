// The grammar of csp, of monaco-editor 0.57.0.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 0, 51, 1, 31, 31, 0, 0, 4, 2, 0, 1, 0, 0, 1, 46, 47, 33, 48, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0,
    0, 0, 0, 0, 14, 16, 16, 16, 13, 14, 12, 17, 14, 15, 15, 14, 15, 13, 17, 12, 18, 16, 20, 15,
    14, 30, 28, 20, 18, 13, 15, 11, 20, 18, 21, 31, 4, 1, 1, 19, 1, 1, 20, 1, 1, 25, 1, 1, 19, 3,
    4, 10, 85, 10, 33, 0, 31, 1, 0, 0, 0, 3, 0, 0, 1, 4, 0, 0, 2, 5, 0, 0, 3, 6, 0, 0, 4, 7, 0, 0,
    5, 8, 0, 0, 6, 9, 0, 0, 7, 10, 0, 0, 8, 11, 0, 0, 9, 12, 0, 0, 10, 13, 0, 0, 11, 14, 0, 0, 12,
    15, 0, 0, 13, 16, 0, 0, 14, 17, 0, 0, 15, 18, 0, 0, 16, 19, 0, 0, 17, 20, 0, 0, 18, 21, 0, 0,
    19, 22, 0, 0, 20, 23, 0, 0, 21, 24, 0, 0, 22, 25, 0, 0, 23, 26, 0, 0, 24, 27, 0, 0, 25, 28, 0,
    0, 26, 29, 0, 0, 27, 30, 0, 0, 28, 31, 0, 0, 29, 32, 0, 0, 30, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0,
    0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0,
    0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0,
    0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0,
    0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0,
    0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2,
    0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0,
    0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0,
    2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0,
    0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 34, 35, 36, 37, 38, 39, 40, 41,
    42, 43, 44, 45, 46, 50, 49, 0, 0, 47,
};

static const uint8_t text[] =
    "^(?:child-src)string.quote.csp^(?:connect-src)^(?:default-src)^(?:font-src)^(?:frame-src)^(?"
    ":img-src)^(?:manifest-src)^(?:media-src)^(?:object-src)^(?:script-src)^(?:style-src)^(?:work"
    "er-src)^(?:base-uri)^(?:plugin-types)^(?:sandbox)^(?:disown-opener)^(?:form-action)^(?:frame"
    "-ancestors)^(?:report-uri)^(?:report-to)^(?:upgrade-insecure-requests)^(?:block-all-mixed-co"
    "ntent)^(?:require-sri-for)^(?:reflected-xss)^(?:referrer)^(?:policy-uri)^(?:'self')^(?:'unsa"
    "fe-inline')^(?:'unsafe-eval')^(?:'strict-dynamic')^(?:'unsafe-hashed-attributes')root{}delim"
    "iter.curly.csp[]delimiter.square.csp()delimiter.parenthesis.csp<>delimiter.angle.cspcsp.csps"
    "ource.csp(-?\\d*\\.\\d\\w*)|([^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\)\\-\\=\\+\\[\\{\\]\\}\\\\"
    "\\|\\;\\:\\'\\\"\\,\\.\\<\\>\\/\\?\\s]+)text/x-csp";

const blk_grammar *blk_grammar_csp(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
