// The grammar of graphql of monaco-editor 0.57.0, as data. Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    1, 0, 87, 4, 23, 35, 8, 4, 4, 3, 47, 84, 85, 63, 22, 0, 17, 11, 4, 4, 5, 5, 8, 12, 6, 6, 9, 6,
    4, 9, 5, 4, 5, 10, 8, 2, 18, 11, 14, 23, 17, 3, 5, 6, 7, 2, 19, 15, 9, 11, 15, 18, 12, 1, 1,
    1, 1, 1, 1, 27, 14, 29, 16, 22, 14, 8, 10, 10, 13, 8, 8, 8, 10, 20, 18, 6, 6, 16, 4, 10, 3,
    12, 43, 17, 8, 25, 10, 1, 1, 19, 1, 1, 20, 1, 1, 25, 1, 1, 19, 7, 4, 19, 63, 0, 15, 56, 15, 2,
    61, 17, 4, 71, 21, 2, 1, 0, 0, 0, 23, 0, 0, 4, 25, 0, 0, 8, 32, 0, 0, 12, 33, 0, 0, 13, 35, 0,
    0, 14, 36, 0, 0, 15, 44, 0, 0, 19, 46, 0, 0, 20, 48, 0, 0, 21, 50, 0, 0, 22, 52, 0, 0, 23, 54,
    0, 0, 24, 58, 0, 0, 25, 60, 0, 0, 26, 64, 0, 0, 27, 54, 65, 4, 28, 66, 0, 0, 29, 67, 0, 0, 30,
    69, 0, 0, 31, 60, 0, 0, 32, 32, 0, 0, 33, 33, 0, 0, 34, 3, 0, 2, 3, 0, 0, 0, 0, 0, 0, 0, 2, 0,
    0, 0, 0, 0, 0, 0, 0, 21, 0, 0, 0, 0, 0, 0, 0, 0, 22, 0, 0, 0, 0, 0, 0, 3, 2, 2, 7, 0, 0, 0, 0,
    0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 24, 0, 0, 0, 0, 0, 0, 0, 0, 22, 0, 0, 0, 0, 0, 0, 3, 4, 2,
    11, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 31, 0, 0, 0, 0, 0, 0, 0, 0, 22, 0, 0, 0,
    0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 34, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 3,
    6, 2, 18, 0, 0, 0, 0, 0, 0, 0, 37, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 22, 0,
    0, 0, 0, 0, 0, 1, 0, 45, 0, 0, 0, 0, 0, 0, 0, 0, 47, 0, 0, 0, 0, 0, 0, 0, 0, 49, 0, 0, 0, 0,
    0, 0, 0, 0, 51, 0, 0, 0, 0, 0, 0, 0, 0, 53, 0, 0, 0, 0, 0, 0, 1, 0, 57, 4, 56, 4, 55, 0, 0, 0,
    0, 59, 0, 0, 0, 0, 0, 0, 1, 0, 62, 4, 61, 0, 0, 0, 0, 0, 0, 57, 0, 0, 0, 0, 0, 0, 1, 0, 57, 2,
    0, 2, 0, 0, 0, 0, 0, 57, 0, 0, 0, 0, 0, 0, 0, 0, 68, 0, 0, 0, 0, 0, 0, 0, 0, 70, 0, 0, 0, 0,
    0, 0, 1, 0, 62, 2, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 34, 0, 0, 0, 0, 0, 0,
    UINT32_MAX, 4, 0, 1, 0, 0, 0, 2, UINT32_MAX, 4, 1, 5, 0, 0, 0, 6, UINT32_MAX, 4, 2, 9, 0, 0,
    0, 10, UINT32_MAX, 4, 3, 16, 0, 0, 0, 17, 0, 18, 18, 18, 36, 5, 41, 6, 72, 73, 74, 75, 76, 77,
    78, 79, 80, 81, 82, 83, 84, 86, 84, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18,
    19, 20, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 26, 27, 28, 29, 30,
    38, 39, 40, 41, 42, 43,
};

static const uint8_t text[] =
    "^(?:[a-z_][\\w$]*)keyword.gqlnulltruefalsequerymutationsubscriptionextendschemadirectivescal"
    "artypeinterfaceunionenuminputimplementsfragmentonkey.identifier.gqlinvalid.gql^(?:[$][\\w$]*"
    ")argument.identifier.gql^(?:[A-Z][\\w\\$]*)IntFloatStringBooleanIDtype.identifier.gql^(?:[ "
    "\\t\\r\\n]+)^(?:#.*$)comment.gql^(?:[{}()\\[\\]])^(?:(?:[=!?:&|]+))operator.gql=!?:&|^(?:@\\"
    "s*[a-zA-Z_\\$][\\w\\$]*)annotation.gql^(?:\\d*\\.\\d+([eE][\\-+]?\\d+)?)number.float.gql^(?:"
    "0[xX][0-9a-fA-F]+)number.hex.gql^(?:\\d+)number.gql^(?:[;,.])delimiter.gql^(?:\"\"\")markdow"
    "nmlstringstring.gql^(?:\"([^\"\\\\]|\\\\.)*$)string.invalid.gql^(?:\")stringstring.quote.gql"
    "root^(?:[^\"]+)\"\"\"^(?:[^\\\\\"]+)^(?:(?:\\\\(?:[\"\\\\\\/bfnrt]|u[0-9A-Fa-f]{4})))string."
    "escape.gql^(?:\\\\.)string.escape.invalid.gqlwhitespace{}delimiter.curly.gql[]delimiter.squa"
    "re.gql()delimiter.parenthesis.gql<>delimiter.angle.gqlgraphql.gqlapplication/graphql";

const blk_grammar *blk_grammar_graphql(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
