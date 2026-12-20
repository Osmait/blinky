// The grammar of qsharp, of monaco-editor 0.57.0.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 0, 259, 5, 26, 38, 10, 8, 4, 3, 206, 1, 17, 0, 1, 251, 252, 227, 165, 0, 255, 0, 0, 0, 1,
    0, 0, 0, 0, 0, 0, 0, 0, 21, 9, 10, 4, 7, 6, 11, 4, 3, 6, 6, 4, 6, 5, 6, 5, 5, 14, 6, 2, 9, 8,
    4, 7, 7, 6, 10, 2, 4, 4, 6, 5, 5, 3, 2, 5, 6, 4, 6, 5, 7, 10, 3, 3, 2, 4, 4, 10, 6, 9, 3, 3,
    2, 3, 3, 3, 2, 3, 6, 5, 9, 7, 8, 15, 4, 5, 6, 6, 6, 6, 3, 4, 1, 1, 1, 1, 2, 1, 1, 4, 4, 5, 6,
    1, 5, 2, 2, 2, 2, 6, 3, 7, 7, 1, 6, 7, 6, 6, 10, 11, 14, 8, 4, 4, 5, 4, 4, 5, 4, 7, 5, 5, 8,
    7, 7, 8, 2, 6, 4, 5, 8, 6, 7, 5, 5, 7, 4, 8, 3, 9, 4, 4, 4, 6, 8, 3, 8, 6, 7, 9, 6, 8, 3, 5,
    6, 5, 6, 10, 6, 6, 6, 4, 5, 3, 6, 4, 5, 9, 6, 6, 7, 4, 8, 17, 13, 15, 12, 13, 14, 15, 33, 15,
    4, 2, 2, 1, 2, 1, 1, 1, 2, 1, 2, 1, 2, 2, 3, 1, 2, 1, 2, 1, 2, 1, 2, 2, 3, 1, 2, 1, 1, 2, 1,
    1, 2, 3, 4, 3, 4, 3, 4, 3, 4, 3, 4, 3, 1, 3, 29, 19, 8, 13, 10, 16, 6, 19, 4, 12, 13, 17, 20,
    16, 16, 9, 5, 22, 7, 15, 10, 10, 1, 1, 22, 1, 1, 23, 1, 1, 28, 22, 6, 7, 1, 3, 2, 85, 2, 13,
    227, 0, 9, 150, 9, 3, 2, 12, 5, 5, 17, 7, 240, 24, 2, 1, 0, 0, 0, 166, 0, 0, 10, 168, 0, 0,
    11, 170, 0, 0, 12, 171, 0, 0, 13, 219, 0, 0, 17, 221, 0, 0, 18, 223, 0, 0, 19, 225, 0, 0, 20,
    228, 0, 0, 21, 230, 0, 0, 22, 225, 0, 0, 23, 166, 0, 0, 24, 168, 0, 0, 25, 232, 0, 0, 26, 234,
    0, 0, 27, 235, 0, 0, 28, 166, 0, 0, 29, 168, 0, 0, 30, 236, 0, 0, 31, 232, 0, 0, 32, 237, 0,
    0, 33, 239, 0, 0, 34, 235, 0, 0, 35, 166, 0, 0, 36, 168, 0, 0, 37, 3, 0, 8, 9, 0, 0, 0, 0, 0,
    1, 3, 3, 4, 2, 0, 0, 0, 0, 1, 3, 3, 4, 5, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0, 0, 18, 0,
    0, 0, 0, 0, 0, 0, 0, 64, 0, 0, 0, 0, 0, 0, 0, 0, 18, 0, 0, 0, 0, 0, 0, 0, 0, 101, 0, 0, 0, 0,
    0, 0, 0, 0, 164, 0, 0, 0, 0, 0, 0, 0, 0, 165, 0, 0, 0, 0, 0, 0, 0, 0, 167, 0, 0, 0, 0, 0, 0,
    0, 0, 169, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 3, 8, 2, 16, 0, 0, 0, 0, 0, 0, 0, 172,
    0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 165, 0, 0, 0, 0, 0, 0, 0, 0, 220, 0, 0, 0,
    0, 0, 0, 0, 0, 222, 0, 0, 0, 0, 0, 0, 0, 0, 224, 0, 0, 0, 0, 0, 0, 1, 0, 226, 4, 150, 0, 0, 0,
    0, 0, 0, 229, 0, 0, 0, 0, 0, 0, 0, 0, 231, 0, 0, 0, 0, 0, 0, 1, 0, 226, 2, 0, 0, 0, 0, 0, 0,
    0, 167, 0, 0, 0, 0, 0, 0, 0, 0, 169, 0, 0, 0, 0, 0, 0, 0, 0, 233, 0, 0, 0, 0, 0, 0, 0, 0, 224,
    0, 0, 0, 0, 0, 0, 1, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 167, 0, 0, 0, 0, 0, 0, 0, 0, 169, 0, 0, 0,
    0, 0, 0, 0, 0, 233, 0, 0, 0, 0, 0, 0, 0, 0, 164, 0, 0, 0, 0, 0, 0, 0, 0, 238, 0, 0, 0, 0, 0,
    0, 0, 0, 224, 0, 0, 0, 0, 0, 0, 1, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 167, 0, 0, 0, 0, 0, 0, 0, 0,
    169, 0, 0, 0, 0, 0, 0, UINT32_MAX, 4, 0, 1, UINT32_MAX, 4, 1, 2, UINT32_MAX, 4, 2, 3,
    UINT32_MAX, 4, 3, 4, UINT32_MAX, 4, 4, 5, UINT32_MAX, 4, 5, 6, UINT32_MAX, 4, 6, 7, 0, 0, 0,
    8, UINT32_MAX, 4, 7, 14, 0, 0, 0, 15, 0, 2, 2, 1, 3, 10, 13, 48, 61, 8, 69, 28, 97, 62, 159,
    47, 241, 242, 243, 244, 245, 246, 247, 248, 249, 192, 190, 250, 251, 257, 258, 2, 4, 6, 8, 9,
    10, 11, 12, 13, 14, 15, 16, 17, 2, 4, 6, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31,
    32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54,
    55, 56, 57, 58, 59, 60, 61, 62, 63, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78,
    79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 102,
    103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121,
    122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140,
    141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159,
    160, 161, 162, 163, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187,
    188, 189, 190, 191, 192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206,
    207, 208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 53, 218, 256, 0, 0, 241, 242, 0, 0, 0,
    244, 245, 0, 0, 0, 247, 248, 0, 0, 1, 241, 242, 0, 0, 1, 244, 245, 0, 0, 1, 247, 248, 0, 0, 2,
    241, 242, 0, 0, 2, 244, 245, 0, 0, 2, 247, 248, 0, 0, 3, 241, 242, 0, 0, 3, 244, 245, 0, 0, 3,
    247, 248, 0, 0, 3, 253, 253, 3, 0, 4, 241, 242, 0, 0, 4, 244, 245, 0, 0, 4, 247, 248, 0, 0, 4,
    253, 253, 0, 0, 0, 254,
};

static const uint8_t text[] =
    "^(?:[a-zA-Z_$][\\w$]*)namespacekeyword.$0openimportsimporttype.qsharpUnitIntBigIntDoubleBool"
    "StringQubitResultPauliRangekeyword.qsharpexportasoperationfunctionbodyadjointnewtypestructco"
    "ntrolledifelifelserepeatuntilfixupforinwhilereturnfailwithinapplyAdjointControlledAdjCtlisse"
    "lfautodistributeinvertintrinsicletsetw/newnotandoruseborrowusingborrowingmutableinternalcons"
    "tant.qsharptruefalsePauliIPauliXPauliYPauliZOneZeroXYZHHYSTSWAPCNOTCCNOTMultiXRRFracRxRyRzR1"
    "R1FracExpExpFracMeasureMMultiMMessageLengthAssertAssertProbAssertEqualinvalid.qsharpabstract"
    "baseboolbreakbytecasecatchcharcheckedclassconstcontinuedecimaldefaultdelegatedodoubleenumeve"
    "ntexplicitexternfinallyfixedfloatforeachgotoimplicitintinterfacelocklongnullobjectoperatorou"
    "toverrideparamsprivateprotectedpublicreadonlyrefsbytesealedshortsizeofstackallocstaticstring"
    "switchthisthrowtrytypeofunitulonguncheckedunsafeushortvirtualvoidvolatileidentifier.qsharpso"
    "urce.qsharp^(?:[ \\t\\r\\n]+)white.qsharp^(?:(\\/\\/).*)comment.qsharp^(?:[{}()\\[\\]])^(?:("
    "?:[=><!~?:&|+\\-*\\/\\^%@._]+))operator.qsharpand=<-->**=@!^^=:::...==...==>>>=<<=--=!=or=%%"
    "=|++=?//=&&&&&&=^^^^^^=>>>>>>=<<<<<<=||||||=~~~_w/=^(?:\\d*\\.\\d+([eE][\\-+]?\\d+)?)number."
    "float.qsharp^(?:\\d+)number.qsharp^(?:[;,.])delimiter.qsharp^(?:\")string.quote.qsharproot^("
    "?:[^\\\\\"]+)string.qsharp^(?:(?:\\\\[\\s\\S]))string.escape.qsharp^(?:[A-Za-z]\\w*)namespac"
    "e.qsharp^(?:[\\.])^(?:)^(?:[A-Za-z]\\w*(?=\\.))^(?:\\*)wildcard.qsharp^(?:[\\.,])whitespace{"
    "}delimiter.curly.qsharp[]delimiter.square.qsharp()delimiter.parenthesis.qsharpdelimiter.angl"
    "e.qsharpqsharp.qsharp\".qs//(-?\\d*\\.\\d\\w*)|([^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\)\\-\\="
    "\\+\\[\\{\\]\\}\\\\\\|\\;\\:\\'\\\"\\,\\.\\<\\>\\/\\?\\s]+)q#text/x-qsharp";

const blk_grammar *blk_grammar_qsharp(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
