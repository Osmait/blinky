// The grammar of ini of monaco-editor 0.57.0, as data. Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    1, 0, 43, 3, 15, 21, 2, 0, 4, 2, 3, 41, 42, 19, 0, 0, 15, 11, 20, 7, 13, 15, 15, 11, 8, 10,
    20, 18, 20, 6, 8, 10, 6, 8, 4, 10, 13, 78, 17, 8, 25, 9, 3, 6, 1, 1, 19, 1, 1, 20, 1, 1, 25,
    1, 1, 19, 3, 4, 19, 0, 9, 20, 9, 2, 28, 11, 4, 1, 0, 1, 0, 3, 0, 0, 1, 6, 0, 0, 5, 7, 0, 1, 6,
    9, 0, 0, 7, 11, 0, 0, 8, 13, 0, 0, 9, 14, 0, 0, 10, 17, 0, 0, 11, 6, 0, 0, 12, 7, 0, 1, 13,
    21, 0, 0, 14, 22, 0, 0, 15, 24, 0, 0, 16, 26, 0, 0, 17, 0, 0, 2, 0, 0, 0, 0, 0, 0, 2, 0, 3, 0,
    0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0,
    0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 12,
    0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 1, 0, 16, 4, 15, 0, 0, 0, 0, 1, 0, 16, 4, 18, 0,
    0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0,
    0, 23, 0, 0, 0, 0, 0, 0, 0, 0, 25, 0, 0, 0, 0, 0, 0, 3, 0, 2, 20, 0, 0, 0, 0, 0, 1, 0, 16, 2,
    0, 0, 0, 0, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, UINT32_MAX, 10, 27, 18,
    0, 0, 0, 19, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 41, 2, 3, 4,
};

static const uint8_t text[] =
    "^(?:\\[[^\\]]*\\])metatag.ini^(?:(^\\w+)(\\s*)(\\=))key.inidelimiter.ini^(?:[ \\t\\r\\n]+)^("
    "?:\\s*[#;].*$)comment.ini^(?:\\d+)number.ini^(?:\"([^\"\\\\]|\\\\.)*$)string.invalid.ini^(?:"
    "'([^'\\\\]|\\\\.)*$)^(?:\")string.\"string.ini^(?:')string.'rootwhitespace^(?:[^\\\\\"']+)^("
    "?:(?:\\\\(?:[abfnrtv\\\\\"']|x[0-9A-Fa-f]{1,4}|u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{8})))string.esca"
    "pe.ini^(?:\\\\.)string.escape.invalid.ini^(?:[\"'])$S2string{}delimiter.curly.ini[]delimiter"
    ".square.ini()delimiter.parenthesis.ini<>delimiter.angle.iniini.ini";

const blk_grammar *blk_grammar_ini(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
