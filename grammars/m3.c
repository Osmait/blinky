// The grammar of m3 of monaco-editor 0.57.0, as data. Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    1, 0, 178, 5, 27, 40, 8, 6, 3, 2, 129, 175, 176, 158, 0, 0, 9, 10, 26, 10, 3, 3, 5, 2, 5, 4,
    7, 2, 4, 5, 3, 2, 4, 5, 3, 4, 6, 9, 4, 7, 7, 3, 4, 7, 2, 6, 2, 9, 4, 4, 7, 3, 6, 3, 6, 2, 2,
    9, 9, 5, 6, 8, 6, 3, 6, 6, 6, 3, 4, 2, 3, 4, 8, 6, 5, 8, 5, 3, 5, 4, 20, 3, 3, 7, 7, 8, 7, 3,
    7, 5, 5, 5, 5, 3, 6, 4, 8, 3, 3, 6, 3, 3, 6, 3, 5, 8, 4, 5, 8, 3, 16, 7, 7, 8, 4, 8, 7, 8, 7,
    8, 5, 4, 4, 6, 4, 4, 13, 15, 8, 9, 7, 10, 8, 6, 17, 15, 45, 15, 32, 9, 27, 12, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 2, 1, 2, 2, 1, 12, 1, 2, 2, 1, 1, 2, 13, 14, 42, 16, 6, 20, 6, 4, 14, 4, 12,
    34, 8, 9, 6, 8, 10, 1, 1, 18, 1, 1, 24, 1, 1, 19, 2, 3, 8, 158, 0, 14, 156, 14, 4, 115, 18, 3,
    118, 21, 3, 165, 24, 3, 1, 0, 0, 0, 3, 0, 0, 1, 112, 0, 0, 7, 114, 0, 0, 8, 117, 0, 0, 9, 120,
    0, 0, 10, 121, 0, 0, 11, 123, 0, 0, 12, 125, 0, 0, 13, 149, 0, 0, 19, 151, 0, 0, 20, 153, 0,
    0, 24, 154, 0, 0, 25, 155, 0, 0, 26, 159, 0, 0, 27, 160, 0, 0, 28, 161, 0, 0, 29, 155, 0, 0,
    30, 114, 0, 0, 31, 162, 0, 0, 32, 163, 0, 0, 33, 117, 0, 0, 34, 164, 0, 0, 35, 163, 0, 0, 36,
    112, 0, 0, 37, 114, 0, 0, 38, 117, 0, 0, 39, 0, 0, 2, 0, 0, 0, 0, 0, 0, 3, 0, 4, 6, 0, 0, 0,
    0, 0, 1, 3, 4, 0, 0, 0, 0, 0, 0, 1, 3, 65, 0, 0, 0, 0, 0, 0, 1, 3, 95, 0, 0, 0, 0, 0, 0, 0, 0,
    111, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 113, 0, 0, 0, 0, 0, 0, 1, 0, 116, 4,
    115, 0, 0, 0, 0, 1, 0, 119, 4, 118, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 122, 0, 0, 0,
    0, 0, 0, 0, 0, 124, 0, 0, 0, 0, 0, 0, 3, 4, 4, 18, 0, 0, 0, 0, 0, 0, 0, 126, 0, 0, 0, 0, 0, 0,
    0, 0, 126, 0, 0, 0, 0, 0, 0, 0, 0, 142, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 150, 0, 0, 0, 0, 0, 0, 2, 126, 3, 0, 0, 0, 0, 0, 0, 0, 0, 150, 0, 0,
    0, 0, 0, 0, 0, 0, 152, 0, 0, 0, 0, 0, 0, 0, 0, 150, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0,
    0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 1, 0, 157, 4, 156, 0, 0, 0, 0, 0, 0, 157, 0, 0, 0, 0, 0, 0, 0,
    0, 152, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 1, 0, 157, 2, 0, 0, 0, 0, 0, 1, 0, 116,
    1, 0, 0, 0, 0, 0, 1, 0, 116, 2, 0, 0, 0, 0, 0, 0, 0, 116, 0, 0, 0, 0, 0, 0, 1, 0, 119, 1, 0,
    0, 0, 0, 0, 1, 0, 119, 2, 0, 0, 0, 0, 0, 0, 0, 119, 0, 0, 0, 0, 0, 0, 0, 0, 113, 0, 0, 0, 0,
    0, 0, 1, 0, 116, 4, 115, 0, 0, 0, 0, 1, 0, 119, 4, 118, 0, 0, 0, 0, UINT32_MAX, 4, 0, 2,
    UINT32_MAX, 4, 1, 3, UINT32_MAX, 4, 2, 4, 0, 0, 0, 5, UINT32_MAX, 4, 3, 14, UINT32_MAX, 4, 4,
    15, UINT32_MAX, 4, 5, 16, 0, 0, 0, 17, 0, 60, 60, 29, 89, 16, 105, 7, 112, 8, 120, 6, 166,
    167, 168, 169, 170, 171, 172, 173, 174, 177, 175, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
    17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39,
    40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62,
    63, 64, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86,
    87, 88, 89, 90, 91, 92, 93, 94, 96, 6, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107,
    108, 109, 110, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 143,
    144, 145, 146, 147, 148, 21, 22, 23,
};

static const uint8_t text[] =
    "^(?:_\\w*)invalid.m3^(?:[a-zA-Z][a-zA-Z0-9_]*)keyword.$0ANDANYARRAYASBEGINBITSBRANDEDBYCASEC"
    "ONSTDIVDOELSEELSIFENDEVALEXCEPTEXCEPTIONEXITEXPORTSFINALLYFORFROMGENERICIFIMPORTININTERFACEL"
    "OCKLOOPMETHODSMODMODULENOTOBJECTOFOROVERRIDESPROCEDURERAISERAISESREADONLYRECORDREFREPEATRETU"
    "RNREVEALSETTHENTOTRYTYPETYPECASEUNSAFEUNTILUNTRACEDVALUEVARWHILEWITHconstant.reserved.$0ABSA"
    "DRADRSIZEBITSIZEBYTESIZECEILINGDECDISPOSEFALSEFIRSTFLOATFLOORINCISTYPELASTLOOPHOLEMAXMINNARR"
    "OWNEWNILNUMBERORDROUNDSUBARRAYTRUETRUNCTYPECODEVALtype.reserved.$0ADDRESSBOOLEANCARDINALCHAR"
    "EXTENDEDINTEGERLONGCARDLONGINTLONGREALMUTEXNULLREALREFANYROOTTEXTidentifier.m3^(?:[ \\t\\r\\"
    "n]+)white.m3^(?:\\(\\*)commentcomment.m3^(?:<\\*)pragmakeyword.pragma.m3^(?:[{}()\\[\\]])^(?"
    ":[0-9]+\\.[0-9]+(?:[DdEeXx][\\+\\-]?[0-9]+)?)number.float.m3^(?:[0-9]+(?:\\_[0-9a-fA-F]+)?L?"
    ")number.m3^(?:(?:[>=<#.,:;+\\-*/&^]+))operators.m3+-*/&^.=#<<=>>=<::delimiter.m3|..=>,;:=^(?"
    ":'[^\\\\']')string.char.m3^(?:(')((?:\\\\(?:[\\\\fnrt\"']|[0-7]{3})))('))string.escape.m3^(?"
    ":')^(?:\"([^\"\\\\]|\\\\.)*$)^(?:\")textstring.text.m3root^(?:[^\\\\\"]+)^(?:(?:\\\\(?:[\\\\"
    "fnrt\"']|[0-7]{3})))^(?:\\\\.)^(?:\\*\\))^(?:.)^(?:\\*>)whitespace{}delimiter.curly.m3()deli"
    "miter.parenthesis.m3[]delimiter.square.m3m3.m3modula-3";

const blk_grammar *blk_grammar_m3(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
