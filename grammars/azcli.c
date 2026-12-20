// The grammar of azcli, of monaco-editor 0.57.0.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 2, 30, 3, 7, 25, 11, 0, 4, 3, 0, 1, 0, 0, 1, 24, 25, 8, 3, 0, 26, 0, 0, 0, 1, 0, 0, 0, 0,
    0, 0, 0, 0, 9, 13, 13, 23, 20, 4, 21, 4, 19, 12, 7, 1, 1, 21, 1, 1, 22, 1, 1, 27, 1, 1, 21, 5,
    6, 1, 85, 9, 12, 8, 0, 3, 6, 3, 3, 11, 6, 1, 1, 0, 0, 0, 4, 0, 0, 3, 7, 0, 1, 7, 1, 0, 0, 11,
    7, 0, 0, 14, 9, 0, 0, 18, 1, 0, 0, 22, 3, 0, 1, 2, 0, 0, 0, 0, 0, 1, 0, 2, 3, 0, 0, 0, 0, 0,
    0, 0, 3, 0, 0, 0, 0, 0, 0, 3, 1, 2, 6, 0, 0, 0, 0, 0, 1, 0, 5, 3, 0, 0, 0, 0, 0, 1, 0, 5, 4,
    6, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 3, 3, 2, 10, 0, 0, 0, 0, 0, 1, 0, 5, 3, 0, 0, 0, 0,
    0, 1, 0, 5, 4, 6, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 3, 5, 1, 13, 0, 0, 0, 0, 0, 1, 0, 2,
    3, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 3, 6, 2, 17, 0, 0, 0, 0, 0, 1, 0, 5, 3, 0, 0, 0,
    0, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 3, 8, 2, 21, 0, 0, 0, 0, 0, 1, 0,
    10, 3, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 3, 10, 1, 24, 0,
    0, 0, 0, 0, 1, 0, 2, 3, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0, 1, 0, 4, 0,
    0, 0, 5, 0, 1, 0, 8, 0, 0, 0, 9, 0, 1, 0, 12, 0, 1, 0, 15, 0, 0, 0, 16, 0, 1, 0, 19, 0, 0, 0,
    20, 0, 1, 0, 23, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 28, 29, 27, 0, 0, 25,
};

static const uint8_t text[] =
    "^(?:#.*$)comment.azclikeyword.azcli^(?:\\s-+(?:[^#\\s])*\\s*)key.identifier.azclitype^(?:-+("
    "?:[^#\\s])*\\s*)root^(?:(?:[^#\\s])+\\s*)string.azclicomment{}delimiter.curly.azcli[]delimit"
    "er.square.azcli()delimiter.parenthesis.azcli<>delimiter.angle.azcliazcli.azcli#(-?\\d*\\.\\d"
    "\\w*)|([^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\)\\-\\=\\+\\[\\{\\]\\}\\\\\\|\\;\\:\\'\\\"\\,\\."
    "\\<\\>\\/\\?\\s]+)azure clitext/x-azcli";

const blk_grammar *blk_grammar_azcli(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
