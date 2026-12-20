// The grammar of plaintext, of oracle/own.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 0, 24, 1, 1, 1, 0, 0, 4, 4, 0, 1, 16, 0, 1, 15, 0, 2, 0, 2, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0,
    0, 0, 0, 9, 4, 1, 1, 15, 1, 1, 16, 1, 1, 21, 1, 1, 15, 9, 1, 1, 1, 4, 85, 10, 4, 10, 2, 0, 1,
    1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 21, 22,
    23, 20, 0, 0, 9, 10, 0, 0, 0, 6, 7, 0, 0, 0, 3, 4, 0, 0, 1, 9, 10, 0, 0, 1, 6, 7, 0, 0, 1, 3,
    4, 0, 0, 3, 9, 10, 0, 0, 3, 6, 7, 0, 0, 3, 3, 4, 0, 0, 4, 3, 4, 0, 0, 4, 6, 7, 0, 0, 4, 9, 10,
    0, 0, 4, 12, 13, 0, 0, 4, 16, 16, 0, 0, 4, 17, 17, 0, 0, 4, 18, 18, 0, 0, 0, 19,
};

static const uint8_t text[] =
    "^(?:[^]+)root{}delimiter.curly[]delimiter.square()delimiter.parenthesis<>delimiter.angleplai"
    "ntext\"'`.txt(-?\\d*\\.\\d\\w*)|([^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\)\\-\\=\\+\\[\\{\\]\\}"
    "\\\\\\|\\;\\:\\'\\\"\\,\\.\\<\\>\\/\\?\\s]+)plain texttexttext/plain";

const blk_grammar *blk_grammar_plaintext(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
