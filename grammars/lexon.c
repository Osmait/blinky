// The grammar of lexon of monaco-editor 0.57.0, as data. Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    1, 2, 90, 7, 29, 36, 4, 3, 4, 2, 39, 42, 89, 69, 54, 0, 31, 13, 6, 17, 22, 9, 23, 13, 10, 6,
    6, 15, 18, 14, 4, 7, 5, 2, 2, 2, 3, 3, 5, 8, 10, 8, 10, 5, 6, 7, 2, 2, 9, 18, 6, 6, 3, 4, 4,
    5, 4, 5, 3, 6, 5, 9, 3, 3, 4, 8, 4, 2, 16, 12, 15, 11, 15, 38, 30, 18, 19, 29, 18, 22, 16, 8,
    12, 10, 4, 12, 6, 15, 29, 12, 7, 10, 1, 1, 21, 1, 1, 22, 1, 1, 27, 1, 1, 21, 6, 69, 0, 15, 4,
    15, 2, 73, 17, 2, 7, 19, 4, 72, 23, 2, 10, 25, 3, 76, 28, 1, 1, 0, 1, 0, 3, 0, 0, 3, 6, 0, 0,
    4, 9, 0, 0, 5, 11, 0, 0, 6, 13, 0, 0, 7, 55, 0, 0, 13, 57, 0, 0, 14, 58, 0, 0, 15, 59, 0, 0,
    16, 60, 0, 0, 17, 62, 0, 0, 18, 64, 0, 0, 19, 66, 0, 0, 20, 68, 0, 0, 21, 70, 0, 0, 22, 3, 0,
    0, 23, 11, 0, 0, 24, 71, 0, 0, 25, 55, 0, 0, 26, 11, 0, 0, 27, 74, 0, 0, 28, 75, 0, 0, 29, 74,
    0, 0, 30, 75, 0, 0, 31, 55, 0, 0, 32, 11, 0, 0, 33, 60, 0, 0, 34, 55, 0, 0, 35, 2, 0, 2, 0, 0,
    0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 1, 0, 5, 4, 4, 0, 0, 0, 0,
    1, 0, 8, 4, 7, 0, 0, 0, 0, 1, 0, 8, 4, 10, 0, 0, 0, 0, 1, 0, 12, 4, 7, 0, 0, 0, 0, 3, 0, 4,
    12, 0, 0, 0, 0, 0, 0, 0, 14, 0, 0, 0, 0, 0, 0, 0, 0, 34, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0,
    0, 0, 0, 0, 0, 53, 0, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0, 0, 0, 0, 0, 0, 56, 0, 0, 0, 0, 0, 0,
    0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 61, 0,
    0, 0, 0, 0, 0, 0, 0, 63, 0, 0, 0, 0, 0, 0, 0, 0, 65, 0, 0, 0, 0, 0, 0, 0, 0, 67, 0, 0, 0, 0,
    0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 53, 0, 0, 0, 0, 0, 0, 1, 0, 5, 2, 0, 0, 0, 0, 0, 0, 0,
    12, 0, 0, 0, 0, 0, 0, 1, 0, 56, 4, 72, 0, 0, 0, 0, 0, 0, 56, 0, 0, 0, 0, 0, 0, 1, 0, 12, 4,
    72, 0, 0, 0, 0, 0, 0, 53, 0, 0, 0, 0, 0, 0, 1, 0, 12, 2, 0, 0, 0, 0, 0, 0, 0, 53, 0, 0, 0, 0,
    0, 0, 1, 0, 12, 2, 0, 0, 0, 0, 0, 0, 0, 56, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 1,
    0, 61, 2, 0, 0, 0, 0, 0, 0, 0, 56, 0, 0, 0, 0, 0, 0, UINT32_MAX, 4, 0, 8, UINT32_MAX, 4, 1, 9,
    UINT32_MAX, 4, 2, 10, 0, 0, 0, 11, 2, 19, 21, 7, 28, 11, 77, 78, 79, 80, 81, 82, 83, 84, 85,
    86, 87, 88, 42, 42, 1, 2, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
    32, 33, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52,
};

static const uint8_t text[] =
    "^(?:(\\s*)(comment:?(?:\\s.*|))$)comment.lexon^(?:\")quoted_identifieridentifier.quote.lexon"
    "^(?:LEX$)identifier_until_periodkeyword.lexon^(?:LEXON)semver^(?::)delimiter.lexon^(?:[a-z_$"
    "][\\w$]*)operator.lexonlessgreaterequallegtorandaddaddedsubtractsubtractedmultiplymultiplied"
    "timesdividedividedisbecertifiedkeyword.type.lexonamountpersonkeytimedateassettextlexonlexcla"
    "usetermscontractsmaypaypaysappointsintotoidentifier.lexonsource.lexon^(?:[ \\t\\r\\n]+)white"
    ".lexon^(?:[{}()\\[\\]])^(?:[<>](?!(?:[=><!~?:&|+\\-*\\/\\^%]+)))^(?:(?:[=><!~?:&|+\\-*\\/\\^"
    "%]+))^(?:\\d*\\.\\d*\\.\\d*)number.semver.lexon^(?:\\d*\\.\\d+([eE][\\-+]?\\d+)?)number.floa"
    "t.lexon^(?:0[xX][0-9a-fA-F]+)number.hex.lexon^(?:\\d+)number.lexon^(?:[;,.])root^(?:[^\\\\\""
    "]+)^(?: )identifier_restspace_identifier_until_period^(?:[^\\\\.]+)^(?:\\.)whitespace{}delim"
    "iter.curly.lexon[]delimiter.square.lexon()delimiter.parenthesis.lexon<>delimiter.angle.lexon"
    ".lexon";

const blk_grammar *blk_grammar_lexon(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
