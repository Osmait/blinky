// The grammar of objective-c, of monaco-editor 0.57.0, with the changes of oracle/own/mends.mjs.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 0, 151, 8, 34, 43, 6, 1, 4, 4, 85, 1, 19, 0, 1, 139, 140, 113, 0, 0, 144, 145, 146, 0, 1,
    0, 0, 0, 0, 0, 0, 0, 0, 9, 7, 19, 12, 8, 17, 38, 22, 75, 18, 7, 24, 7, 25, 6, 10, 7, 6, 13,
    10, 21, 17, 18, 19, 7, 8, 7, 5, 6, 3, 6, 7, 6, 6, 6, 5, 8, 7, 4, 15, 10, 8, 8, 10, 9, 9, 7, 9,
    11, 10, 6, 4, 4, 5, 6, 5, 4, 4, 5, 5, 4, 8, 7, 2, 6, 4, 4, 6, 5, 5, 5, 3, 4, 2, 2, 3, 2, 5, 3,
    4, 3, 9, 4, 6, 3, 7, 6, 9, 9, 8, 8, 6, 3, 4, 5, 6, 6, 6, 6, 5, 6, 7, 4, 4, 5, 8, 8, 4, 5, 22,
    53, 20, 4, 10, 8, 9, 6, 7, 7, 13, 18, 12, 8, 8, 13, 12, 1, 1, 27, 1, 1, 28, 1, 1, 33, 1, 1,
    27, 11, 12, 1, 1, 2, 2, 2, 2, 85, 4, 10, 18, 113, 0, 13, 114, 13, 1, 115, 14, 2, 2, 16, 2,
    118, 18, 2, 119, 20, 4, 16, 24, 5, 19, 29, 5, 1, 0, 0, 0, 4, 0, 0, 1, 5, 0, 0, 2, 7, 0, 0, 3,
    9, 0, 0, 4, 13, 0, 0, 8, 15, 0, 0, 9, 17, 0, 0, 10, 18, 0, 0, 11, 20, 0, 0, 12, 22, 0, 0, 13,
    23, 0, 0, 14, 111, 0, 0, 18, 5, 0, 0, 19, 1, 0, 0, 20, 4, 0, 0, 21, 116, 0, 0, 22, 117, 0, 0,
    23, 7, 0, 0, 24, 9, 0, 0, 25, 13, 0, 0, 29, 15, 0, 0, 30, 17, 0, 0, 31, 18, 0, 0, 32, 120, 0,
    0, 33, 122, 0, 0, 34, 123, 0, 0, 35, 15, 0, 0, 36, 124, 0, 0, 37, 125, 0, 0, 38, 126, 0, 0,
    39, 123, 0, 0, 40, 18, 0, 0, 41, 124, 0, 0, 42, 1, 0, 3, 4, 2, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0,
    0, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 3, 0, 2, 7, 0, 0, 0, 0, 0, 0,
    0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 14, 3,
    0, 0, 0, 0, 0, 1, 0, 14, 4, 16, 0, 0, 0, 0, 1, 0, 14, 3, 0, 0, 0, 0, 0, 1, 0, 14, 4, 19, 0, 0,
    0, 0, 0, 0, 21, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 3, 2, 2, 17, 0, 0, 0, 0, 0, 0, 0,
    24, 0, 0, 0, 0, 0, 0, 0, 0, 110, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 112, 0, 0,
    0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 1, 0, 3, 4, 2, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0,
    1, 0, 3, 2, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 3, 4, 2, 28,
    0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 1, 0, 14, 3, 0, 0, 0, 0, 0, 1, 0, 14, 4, 16, 0, 0, 0, 0, 1, 0, 14, 3, 0, 0, 0, 0, 0, 1, 0,
    14, 4, 19, 0, 0, 0, 0, 1, 0, 121, 3, 0, 0, 0, 0, 0, 0, 0, 121, 0, 0, 0, 0, 0, 0, 0, 0, 121, 0,
    0, 0, 0, 0, 0, 1, 0, 14, 3, 0, 0, 0, 0, 0, 0, 0, 121, 0, 0, 0, 0, 0, 0, 1, 0, 121, 3, 0, 0, 0,
    0, 0, 0, 0, 121, 0, 0, 0, 0, 0, 0, 0, 0, 121, 0, 0, 0, 0, 0, 0, 1, 0, 14, 3, 0, 0, 0, 0, 0, 0,
    0, 121, 0, 0, 0, 0, 0, 0, UINT32_MAX, 6, 11, 5, 0, 3, 0, 6, UINT32_MAX, 4, 0, 15, 0, 0, 0, 16,
    UINT32_MAX, 6, 11, 26, 0, 3, 0, 27, 0, 85, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136,
    137, 138, 139, 148, 149, 150, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40,
    41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63,
    64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86,
    87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107,
    108, 109, 147, 0, 0, 127, 128, 0, 0, 0, 130, 131, 0, 0, 0, 133, 134, 0, 0, 1, 127, 128, 0, 0,
    1, 130, 131, 0, 0, 1, 133, 134, 0, 0, 2, 127, 128, 0, 0, 2, 130, 131, 0, 0, 2, 133, 134, 0, 0,
    3, 127, 128, 0, 0, 3, 130, 131, 0, 0, 3, 133, 134, 0, 0, 3, 141, 141, 0, 0, 3, 142, 142, 0, 0,
    4, 127, 128, 0, 0, 4, 130, 131, 0, 0, 4, 133, 134, 0, 0, 4, 141, 141, 0, 0, 4, 142, 142, 0, 0,
    0, 143,
};

static const uint8_t text[] =
    "^(?:\\/\\*)commentcomment.objective-c^(?:\\/\\/+.*)^(?:\\s+)white.objective-c^(?:0[xX][0-9a-"
    "fA-F]*(_?[0-9a-fA-F])*)number.hex.objective-c^(?:(?:0|(?:\\d(_?\\d)*))((\\.(?:\\d(_?\\d)*))?"
    "([eE][\\-+]?(?:\\d(_?\\d)*))?)[fF]*)number.objective-c^(\\d)*$number.float.objective-c^(?:'$"
    ")string.escape.objective-c^(?:')stringBody^(?:\"$)^(?:\")dblStringBody^(?:[,:;])delimiter.ob"
    "jective-c^(?:[{}\\[\\]()<>])^(?:[a-zA-Z@#]\\w*)keyword.objective-c#import#include#define#els"
    "e#endif#if#ifdef#ifndef#ident#undef@class@defs@dynamic@encode@end@implementation@interface@p"
    "ackage@private@protected@property@protocol@public@selector@synthesize__declspecassignautoBOO"
    "LbreakbycopybyrefcasecharClassconstcopycontinuedefaultdodoubleelseenumexternFALSEfalsefloatf"
    "orgotoifinintidinoutIMPlongnilnonatomicNULLonewayoutprivatepublicprotectedreadwritereadonlyr"
    "egisterreturnSELselfshortsignedsizeofstaticstructsuperswitchtypedefTRUEtrueunionunsignedvola"
    "tilevoidwhileidentifier.objective-c^(?:[<>=\\\\+\\\\-\\\\*\\\\/\\\\^\\\\|\\\\~,]|and\\\\b|or"
    "\\\\b|not\\\\b])operator.objective-crootwhitespacecomments^(?:\\*\\/)^(?:.)numbersstrings^(?"
    ":[^\\\\']+$)string.objective-c^(?:[^\\\\']+)^(?:\\\\.)^(?:\\\\$)^(?:[^\\\\\"]+$)^(?:[^\\\\\""
    "]+){}delimiter.curly.objective-c[]delimiter.square.objective-c()delimiter.parenthesis.object"
    "ive-c<>delimiter.angle.objective-cobjective-c.objective-c\"'.m///**/(-?\\d*\\.\\d\\w*)|([^\\"
    "`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\)\\-\\=\\+\\[\\{\\]\\}\\\\\\|\\;\\:\\'\\\"\\,\\.\\<\\>\\/\\"
    "?\\s]+)objcobjectivectext/x-objective-c";

const blk_grammar *blk_grammar_objective_c(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
