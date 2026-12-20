// The grammar of pascaligo of monaco-editor 0.57.0, as data. Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    1, 2, 92, 4, 25, 31, 4, 2, 4, 2, 44, 90, 91, 72, 0, 0, 19, 10, 5, 5, 4, 5, 4, 3, 4, 3, 4, 8,
    2, 2, 3, 2, 6, 6, 4, 4, 4, 3, 5, 4, 6, 4, 11, 20, 15, 15, 9, 7, 17, 12, 15, 38, 30, 19, 1, 1,
    1, 2, 2, 2, 1, 2, 3, 3, 2, 1, 1, 1, 1, 1, 1, 1, 1, 29, 22, 24, 20, 8, 16, 10, 20, 24, 6, 6,
    16, 13, 10, 4, 13, 9, 12, 8, 31, 22, 10, 1, 1, 25, 1, 1, 26, 1, 1, 31, 25, 9, 10, 72, 0, 16,
    32, 16, 3, 68, 19, 3, 79, 22, 3, 1, 0, 0, 0, 29, 0, 0, 4, 31, 0, 0, 5, 34, 0, 0, 6, 35, 0, 0,
    7, 36, 0, 0, 8, 37, 0, 0, 9, 58, 0, 0, 13, 60, 0, 0, 14, 62, 0, 0, 15, 64, 0, 0, 16, 65, 0, 0,
    17, 67, 0, 0, 18, 70, 0, 0, 19, 67, 0, 0, 20, 71, 0, 0, 21, 73, 0, 0, 22, 74, 0, 0, 23, 31, 0,
    0, 24, 75, 0, 0, 25, 76, 0, 0, 26, 67, 0, 0, 27, 29, 0, 0, 28, 31, 0, 0, 29, 34, 0, 0, 30, 3,
    0, 2, 3, 0, 0, 0, 0, 0, 1, 3, 2, 0, 0, 0, 0, 0, 0, 0, 0, 28, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 30, 0, 0, 0, 0, 0, 0, 1, 0, 33, 4, 32, 0, 0, 0, 0, 0, 0, 33, 0, 0, 0, 0, 0,
    0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 3, 2, 2, 12, 0, 0, 0, 0, 0, 0, 0, 38,
    0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 59, 0, 0, 0, 0,
    0, 0, 0, 0, 61, 0, 0, 0, 0, 0, 0, 0, 0, 63, 0, 0, 0, 0, 0, 0, 0, 0, 38, 0, 0, 0, 0, 0, 0, 0,
    0, 66, 0, 0, 0, 0, 0, 0, 1, 0, 69, 4, 68, 0, 0, 0, 0, 0, 0, 69, 0, 0, 0, 0, 0, 0, 0, 0, 66, 0,
    0, 0, 0, 0, 0, 0, 0, 69, 0, 0, 0, 0, 0, 0, 0, 0, 33, 0, 0, 0, 0, 0, 0, 1, 0, 33, 2, 0, 0, 0,
    0, 0, 0, 0, 33, 0, 0, 0, 0, 0, 0, 0, 0, 69, 0, 0, 0, 0, 0, 0, 0, 0, 77, 0, 0, 0, 0, 0, 0, 1,
    0, 78, 2, 0, 0, 0, 0, 0, 0, 0, 30, 0, 0, 0, 0, 0, 0, 1, 0, 33, 4, 32, 0, 0, 0, 0, 0, 0, 33, 0,
    0, 0, 0, 0, 0, UINT32_MAX, 4, 0, 1, 0, 0, 0, 2, UINT32_MAX, 4, 1, 10, 0, 0, 0, 11, 0, 25, 25,
    19, 80, 81, 82, 83, 84, 85, 86, 87, 88, 41, 40, 89, 90, 90, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12,
    13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 39, 40, 41, 42, 43, 44, 45, 46,
    47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57,
};

static const uint8_t text[] =
    "^(?:[a-zA-Z_][\\w]*)keyword.$0beginblockcaseconstelseendfailforfromfunctionifisnilofremovere"
    "turnskipthentypevarwhilewithoptionnonetransactionidentifier.pascaligo^(?:[ \\t\\r\\n]+)white"
    ".pascaligo^(?:\\(\\*)commentcomment.pascaligo^(?:\\/\\/.*$)^(?:[{}()\\[\\]])^(?:[<>](?!(?:[="
    "><:@\\^&|+\\-*\\/\\^%]+)))^(?:(?:[=><:@\\^&|+\\-*\\/\\^%]+))delimiter.pascaligo=><<=>=<>::=a"
    "ndmodor+-*/@&^%^(?:\\d*\\.\\d+([eE][\\-+]?\\d+)?)number.float.pascaligo^(?:\\$[0-9a-fA-F]{1,"
    "16})number.hex.pascaligo^(?:\\d+)number.pascaligo^(?:[;,.])^(?:'([^'\\\\]|\\\\.)*$)string.in"
    "valid.pascaligo^(?:')stringstring.pascaligo^(?:'[^\\\\']')^(?:\\#\\d+)root^(?:[^\\(\\*]+)^(?"
    ":\\*\\))^(?:[^\\\\']+)^(?:\\\\.)string.escape.invalid.pascaligostring.quote.pascaligowhitesp"
    "ace{}delimiter.curly.pascaligo[]delimiter.square.pascaligo()delimiter.parenthesis.pascaligod"
    "elimiter.angle.pascaligopascaligo.pascaligo";

const blk_grammar *blk_grammar_pascaligo(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
