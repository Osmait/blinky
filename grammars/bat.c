// The grammar of bat of monaco-editor 0.57.0, as data. Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    1, 2, 54, 2, 24, 34, 4, 0, 3, 2, 4, 51, 52, 31, 0, 0, 25, 11, 111, 11, 10, 15, 19, 24, 19, 17,
    9, 11, 12, 12, 18, 15, 32, 13, 29, 16, 34, 14, 8, 10, 10, 6, 8, 10, 6, 8, 4, 14, 78, 17, 8,
    25, 13, 9, 3, 6, 6, 1, 1, 21, 1, 1, 25, 1, 1, 20, 3, 4, 5, 31, 0, 17, 41, 17, 7, 1, 0, 1, 0,
    3, 0, 0, 3, 6, 0, 0, 6, 7, 0, 0, 7, 9, 0, 0, 8, 10, 0, 0, 9, 11, 0, 0, 10, 13, 0, 0, 11, 15,
    0, 0, 12, 16, 0, 0, 13, 17, 0, 0, 14, 19, 0, 0, 15, 21, 0, 0, 16, 23, 0, 0, 17, 25, 0, 0, 18,
    26, 0, 0, 19, 29, 0, 0, 20, 32, 0, 0, 21, 33, 0, 0, 25, 35, 0, 0, 26, 37, 0, 0, 27, 15, 0, 0,
    28, 38, 0, 0, 29, 40, 0, 0, 33, 2, 0, 2, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2,
    0, 0, 0, 0, 0, 0, 2, 2, 2, 0, 0, 0, 0, 0, 0, 1, 0, 4, 0, 0, 0, 0, 0, 0, 1, 3, 5, 0, 0, 0, 0,
    0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 1, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 14, 0, 0, 0, 0, 0, 0, 0, 0, 14, 0, 0,
    0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 18, 0, 0, 0, 0, 0, 0, 0, 0, 20, 0, 0, 0, 0, 0, 0,
    0, 0, 22, 0, 0, 0, 0, 0, 0, 0, 0, 24, 0, 0, 0, 0, 0, 0, 0, 0, 18, 0, 0, 0, 0, 0, 0, 1, 0, 28,
    4, 27, 0, 0, 0, 0, 1, 0, 28, 4, 30, 0, 0, 0, 0, 3, 0, 2, 24, 0, 0, 0, 0, 0, 1, 0, 28, 3, 0, 0,
    0, 0, 0, 0, 0, 28, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 34, 0, 0, 0, 0, 0, 0, 0,
    0, 36, 0, 0, 0, 0, 0, 0, 0, 0, 14, 0, 0, 0, 0, 0, 0, 0, 0, 14, 0, 0, 0, 0, 0, 0, 3, 2, 2, 32,
    0, 0, 0, 0, 0, 1, 0, 28, 2, 0, 0, 0, 0, 0, 0, 0, 28, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 1, 0, 28, 3, 0, 0, 0, 0, 0, 0, 1, 0, 22, 0, 0, 0, 23, UINT32_MAX, 10, 39, 30, 0, 0, 0, 31,
    42, 43, 44, 45, 46, 47, 48, 49, 50, 53, 51, 1, 2, 4, 5,
};

static const uint8_t text[] =
    "^(?:(\\s*)(rem(?:\\s.*|))$)comment.bat^(?:(\\@?)((?:call|defined|echo|errorlevel|exist|for|g"
    "oto|if|pause|set|shift|start|title|not|pushd|popd))(?!\\w))keyword.batkeyword.$2^(?:[ \\t\\r"
    "\\n]+)^(?:setlocal(?!\\w))keyword.tag-setlocal.bat^(?:endlocal(?!\\w))^(?:[a-zA-Z_]\\w*)^(?:"
    ":\\w*)metatag.bat^(?:%[^%]+%)variable.bat^(?:%%[\\w]+(?!\\w))^(?:[{}()\\[\\]])^(?:(?:[=><!~?"
    "&|+\\-*\\/\\^;\\.,]+))delimiter.bat^(?:\\d*\\.\\d+([eE][\\-+]?\\d+)?)number.float.bat^(?:0[x"
    "X][0-9a-fA-F_]*[0-9a-fA-F])number.hex.bat^(?:\\d+)number.bat^(?:[;,.])^(?:\")string.\"string"
    ".bat^(?:')string.'root^(?:[^\\\\\"'%]+)^(?:(?:\\\\(?:[abfnrtv\\\\\"']|x[0-9A-Fa-f]{1,4}|u[0-"
    "9A-Fa-f]{4}|U[0-9A-Fa-f]{8})))string.escape.bat^(?:\\\\.)string.escape.invalid.bat^(?:%[\\w "
    "]+%)^(?:[\"'])$s2^(?:$)string{}delimiter.bracket.bat()delimiter.parenthesis.bat[]delimiter.s"
    "quare.batbat.batbatch";

const blk_grammar *blk_grammar_bat(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
