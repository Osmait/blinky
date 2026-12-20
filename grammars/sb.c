// The grammar of sb of monaco-editor 0.57.0, as data. Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    1, 2, 71, 3, 17, 29, 7, 3, 6, 2, 40, 68, 69, 50, 0, 0, 15, 12, 10, 32, 7, 23, 10, 4, 6, 6, 5,
    6, 8, 3, 4, 2, 4, 3, 4, 2, 5, 11, 1, 1, 2, 2, 2, 3, 2, 1, 1, 1, 1, 1, 16, 30, 12, 14, 13, 15,
    8, 9, 13, 26, 20, 17, 6, 6, 9, 4, 10, 12, 78, 16, 8, 24, 8, 1, 1, 18, 1, 1, 24, 17, 20, 18,
    18, 2, 3, 11, 50, 0, 11, 51, 11, 2, 48, 13, 4, 1, 0, 0, 0, 2, 0, 0, 1, 4, 0, 0, 2, 6, 0, 0, 3,
    36, 0, 0, 8, 39, 0, 0, 14, 41, 0, 0, 15, 43, 0, 0, 16, 44, 0, 0, 17, 45, 0, 0, 21, 47, 0, 0,
    22, 1, 0, 0, 23, 2, 0, 0, 24, 52, 0, 0, 25, 53, 0, 0, 26, 55, 0, 0, 27, 57, 0, 0, 28, 1, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 3, 0, 3, 7, 0, 0, 0,
    0, 0, 1, 3, 7, 0, 0, 0, 0, 0, 0, 0, 0, 22, 0, 0, 0, 0, 0, 0, 0, 0, 35, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 3, 3, 2, 13, 0, 0, 0, 0, 0, 2, 26, 2, 0, 0, 0, 0, 0, 0, 0, 0, 37, 0, 0,
    0, 0, 0, 0, 0, 0, 38, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 40, 0, 0, 0, 0, 0, 0, 0, 0, 42, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 3, 5, 2,
    20, 0, 0, 0, 0, 0, 0, 0, 22, 0, 0, 0, 0, 0, 0, 0, 0, 37, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 46, 0, 0, 0, 0, 0, 0, 1, 0, 49, 4, 48, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 49, 0, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0, 0, 0, 0, 0, 0, 56,
    0, 0, 0, 0, 0, 0, 1, 0, 49, 2, 0, 0, 0, 0, 0, UINT32_MAX, 4, 0, 4, UINT32_MAX, 4, 1, 5, 0, 0,
    0, 6, 2, 3, 0, 9, 0, 0, 0, 12, UINT32_MAX, 4, 2, 18, 0, 0, 0, 19, 0, 14, 14, 12, 28, 12, 58,
    59, 60, 61, 62, 63, 16, 11, 64, 21, 13, 65, 14, 10, 66, 18, 12, 67, 70, 68, 8, 9, 10, 11, 12,
    13, 14, 15, 16, 17, 18, 19, 20, 21, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 10, 11,
    23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34,
};

static const uint8_t text[] =
    "^(?:[ \\t\\r\\n]+)^(?:(\\').*$)comment.sb^(?:((?:[a-zA-Z_][\\w]*))(?=[.]))type.sb^(?:(?:[a-z"
    "A-Z_][\\w]*))keyword.$0elseelseifendforendifendsubendwhileforgotoifstepsubthentowhileoperato"
    "r.sb><<><=>=andor+-*/=variable.name.sb^(?:([.])((?:[a-zA-Z_][\\w]*)))delimiter.sbtype.member"
    ".sb^(?:\\d*\\.\\d+)number.float.sb^(?:\\d+)number.sb^(?:[()\\[\\]])^(?:(?:[=><:+\\-*\\/%\\.,"
    "]+))^(?:\"([^\"\\\\]|\\\\.)*$)string.invalid.sb^(?:\")stringstring.sbrootwhitespace^(?:[^\\"
    "\\\"]+)^(?:(?:\\\\(?:[abfnrtv\\\\\"']|x[0-9A-Fa-f]{1,4}|u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{8})))st"
    "ring.escape.sb^(?:\\\\.)string.escape.invalid.sb^(?:\"C?)[]delimiter.array.sb()delimiter.par"
    "enthesis.sbkeyword.tag-if.sbkeyword.tag-while.sbkeyword.tag-for.sbkeyword.tag-sub.sbsb.sbsma"
    "ll basic";

const blk_grammar *blk_grammar_sb(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
