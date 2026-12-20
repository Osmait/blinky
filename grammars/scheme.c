// The grammar of scheme of monaco-editor 0.57.0, as data. Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    1, 2, 77, 5, 23, 31, 4, 3, 3, 2, 35, 75, 76, 54, 0, 0, 26, 17, 45, 19, 75, 14, 12, 15, 15, 8,
    7, 14, 9, 7, 13, 11, 15, 36, 4, 2, 3, 4, 2, 4, 4, 4, 3, 3, 4, 6, 7, 12, 6, 4, 5, 4, 6, 4, 5,
    7, 4, 15, 2, 2, 16, 3, 4, 6, 3, 2, 3, 5, 17, 4, 12, 8, 10, 10, 7, 13, 12, 8, 20, 6, 8, 1, 1,
    28, 1, 1, 22, 1, 1, 23, 6, 7, 54, 0, 9, 11, 9, 4, 58, 13, 3, 59, 16, 2, 17, 18, 5, 1, 0, 0, 0,
    3, 0, 0, 1, 5, 0, 0, 2, 9, 0, 0, 6, 10, 0, 0, 7, 13, 0, 0, 8, 14, 0, 0, 9, 16, 0, 0, 10, 18,
    0, 0, 11, 55, 0, 0, 17, 10, 0, 0, 18, 56, 0, 0, 19, 57, 0, 0, 20, 9, 0, 0, 21, 10, 0, 0, 22,
    13, 0, 0, 23, 14, 0, 0, 24, 16, 0, 0, 25, 60, 0, 0, 26, 61, 0, 0, 27, 62, 0, 0, 28, 64, 0, 0,
    29, 65, 0, 0, 30, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 2, 0, 3, 0, 0, 0, 0,
    0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0,
    7, 0, 0, 0, 0, 0, 0, 1, 0, 12, 4, 11, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 1, 0, 15, 3, 0,
    0, 0, 0, 0, 1, 0, 15, 4, 17, 0, 0, 0, 0, 3, 0, 4, 16, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0,
    0, 0, 0, 42, 0, 0, 0, 0, 0, 0, 0, 0, 45, 0, 0, 0, 0, 0, 0, 0, 0, 53, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 1, 0, 12, 1, 0, 0, 0, 0, 0, 1, 0, 12, 2, 0,
    0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 1, 0, 12, 4, 11, 0, 0, 0,
    0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 1, 0, 15, 3, 0, 0, 0, 0, 0, 1, 0, 15, 4, 17, 0, 0, 0, 0, 1, 0,
    15, 3, 0, 0, 0, 0, 0, 0, 0, 15, 0, 0, 0, 0, 0, 0, 0, 0, 63, 0, 0, 0, 0, 0, 0, 1, 0, 15, 3, 0,
    0, 0, 0, 0, 0, 0, 15, 0, 0, 0, 0, 0, 0, UINT32_MAX, 4, 0, 12, UINT32_MAX, 4, 1, 13,
    UINT32_MAX, 4, 2, 14, 0, 0, 0, 15, 3, 23, 26, 2, 28, 7, 66, 67, 68, 69, 70, 71, 72, 73, 74,
    75, 75, 3, 4, 5, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37,
    38, 39, 40, 41, 43, 44, 46, 47, 48, 49, 50, 51, 52,
};

static const uint8_t text[] =
    "^(?:#[xXoObB][0-9a-fA-F]+)number.hex.scheme^(?:[+-]?\\d+(?:(?:\\.\\d*)?(?:[eE][+-]?\\d+)?)?)"
    "number.float.scheme^(?:(?:\\b(?:(define|define-syntax|define-macro))\\b)(\\s+)((?:\\w|\\-|\\"
    "!|\\?)*))keyword.schemewhite.schemevariable.scheme^(?:[ \\t\\r\\n]+)^(?:#\\|)commentcomment."
    "scheme^(?:;.*$)^(?:\"$)string.scheme^(?:\"(?=.))multiLineString^(?:[a-zA-Z_#][a-zA-Z0-9_\\-"
    "\\?\\!\\*]*)casedoletloopifelsewhenconscarcdrcondlambdalambda*syntax-rulesformatset!quoteeva"
    "lappendlistlist?member?loadconstant.scheme#t#foperators.schemeeq?eqv?equal?andornotnull?iden"
    "tifier.schemeroot^(?:[^\\|#]+)^(?:\\|#)^(?:[\\|#])whitespacestrings^(?:[^\\\\\"]+$)^(?:[^\\"
    "\\\"]+)^(?:\\\\.)string.escape.scheme^(?:\")^(?:\\\\$)()delimiter.parenthesis.scheme{}delimi"
    "ter.curly.scheme[]delimiter.square.schemescheme.scheme";

const blk_grammar *blk_grammar_scheme(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
