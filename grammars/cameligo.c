// The grammar of cameligo of monaco-editor 0.57.0, as data. Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    1, 2, 105, 4, 25, 31, 4, 2, 4, 2, 63, 103, 104, 85, 0, 0, 19, 10, 3, 6, 5, 5, 4, 6, 7, 4, 8,
    5, 3, 3, 2, 2, 3, 9, 8, 4, 3, 5, 9, 3, 3, 9, 2, 6, 3, 6, 4, 6, 6, 4, 2, 4, 4, 4, 19, 15, 14,
    9, 7, 16, 12, 15, 38, 30, 18, 1, 1, 1, 2, 2, 2, 1, 2, 3, 2, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2,
    2, 29, 21, 24, 19, 8, 15, 10, 20, 23, 6, 15, 13, 10, 4, 13, 9, 12, 8, 30, 21, 10, 1, 1, 24, 1,
    1, 25, 1, 1, 30, 24, 8, 9, 85, 0, 16, 43, 16, 3, 33, 19, 3, 92, 22, 3, 1, 0, 0, 0, 40, 0, 0,
    4, 42, 0, 0, 5, 45, 0, 0, 6, 46, 0, 0, 7, 47, 0, 0, 8, 48, 0, 0, 9, 72, 0, 0, 13, 74, 0, 0,
    14, 76, 0, 0, 15, 78, 0, 0, 16, 79, 0, 0, 17, 81, 0, 0, 18, 83, 0, 0, 19, 81, 0, 0, 20, 84, 0,
    0, 21, 86, 0, 0, 22, 87, 0, 0, 23, 42, 0, 0, 24, 88, 0, 0, 25, 89, 0, 0, 26, 81, 0, 0, 27, 40,
    0, 0, 28, 42, 0, 0, 29, 45, 0, 0, 30, 3, 0, 2, 3, 0, 0, 0, 0, 0, 1, 3, 2, 0, 0, 0, 0, 0, 0, 0,
    0, 39, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 41, 0, 0, 0, 0, 0, 0, 1, 0, 44, 4,
    43, 0, 0, 0, 0, 0, 0, 44, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0,
    0, 3, 2, 2, 12, 0, 0, 0, 0, 0, 0, 0, 49, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 73, 0, 0, 0, 0, 0, 0, 0, 0, 75, 0, 0, 0, 0, 0, 0, 0, 0, 77, 0, 0, 0,
    0, 0, 0, 0, 0, 49, 0, 0, 0, 0, 0, 0, 0, 0, 80, 0, 0, 0, 0, 0, 0, 1, 0, 82, 4, 33, 0, 0, 0, 0,
    0, 0, 82, 0, 0, 0, 0, 0, 0, 0, 0, 80, 0, 0, 0, 0, 0, 0, 0, 0, 82, 0, 0, 0, 0, 0, 0, 0, 0, 44,
    0, 0, 0, 0, 0, 0, 1, 0, 44, 2, 0, 0, 0, 0, 0, 0, 0, 44, 0, 0, 0, 0, 0, 0, 0, 0, 82, 0, 0, 0,
    0, 0, 0, 0, 0, 90, 0, 0, 0, 0, 0, 0, 1, 0, 91, 2, 0, 0, 0, 0, 0, 0, 0, 41, 0, 0, 0, 0, 0, 0,
    1, 0, 44, 4, 43, 0, 0, 0, 0, 0, 0, 44, 0, 0, 0, 0, 0, 0, UINT32_MAX, 4, 0, 1, 0, 0, 0, 2,
    UINT32_MAX, 4, 1, 10, 0, 0, 0, 11, 0, 40, 40, 23, 93, 94, 95, 96, 97, 98, 99, 100, 101, 52,
    51, 102, 103, 103, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 20, 21,
    21, 22, 23, 24, 25, 26, 26, 27, 28, 29, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 50, 51, 52,
    53, 54, 55, 56, 57, 58, 24, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71,
};

static const uint8_t text[] =
    "^(?:[a-zA-Z_][\\w]*)keyword.$0absassertblockbytescasecryptocurrentelsefailwithfalseforfunifi"
    "nletlet%entrylet%initlistmapmatchmatch%natmodnotoperationofrecordsetsenderskipsourcestringth"
    "entotruetypewithidentifier.cameligo^(?:[ \\t\\r\\n]+)white.cameligo^(?:\\(\\*)commentcomment"
    ".cameligo^(?:\\/\\/.*$)^(?:[{}()\\[\\]])^(?:[<>](?!(?:[=><:@\\^&|+\\-*\\/\\^%]+)))^(?:(?:[=>"
    "<:@\\^&|+\\-*\\/\\^%]+))delimiter.cameligo=><<=>=<>::=andor+-*/@&^%-><-&&||^(?:\\d*\\.\\d+(["
    "eE][\\-+]?\\d+)?)number.float.cameligo^(?:\\$[0-9a-fA-F]{1,16})number.hex.cameligo^(?:\\d+)n"
    "umber.cameligo^(?:[;,.])^(?:'([^'\\\\]|\\\\.)*$)string.invalid.cameligo^(?:')string.cameligo"
    "^(?:'[^\\\\']')^(?:\\#\\d+)root^(?:[^\\(\\*]+)^(?:\\*\\))^(?:[^\\\\']+)^(?:\\\\.)string.esca"
    "pe.invalid.cameligostring.quote.cameligowhitespace{}delimiter.curly.cameligo[]delimiter.squa"
    "re.cameligo()delimiter.parenthesis.cameligodelimiter.angle.cameligocameligo.cameligo";

const blk_grammar *blk_grammar_cameligo(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
