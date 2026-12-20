// The grammar of pascal, of monaco-editor 0.57.0.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 2, 187, 4, 25, 31, 4, 2, 4, 4, 127, 3, 22, 0, 3, 174, 175, 155, 0, 0, 180, 164, 165, 0, 1,
    0, 0, 0, 0, 2, 3, 0, 0, 19, 10, 8, 8, 3, 8, 5, 2, 3, 9, 5, 8, 4, 5, 5, 8, 7, 3, 4, 3, 6, 7, 8,
    3, 4, 12, 7, 7, 7, 4, 2, 10, 6, 2, 5, 9, 14, 9, 2, 5, 7, 3, 6, 4, 4, 3, 6, 2, 2, 4, 8, 7, 9,
    8, 7, 6, 3, 7, 7, 9, 6, 9, 9, 14, 9, 4, 6, 8, 8, 14, 10, 7, 3, 3, 3, 10, 6, 6, 4, 9, 2, 3, 4,
    4, 4, 3, 4, 7, 7, 8, 11, 4, 5, 3, 4, 5, 9, 8, 11, 10, 8, 5, 8, 4, 5, 5, 2, 3, 5, 6, 5, 17, 15,
    12, 7, 7, 14, 12, 15, 38, 30, 16, 1, 1, 1, 2, 2, 2, 1, 2, 3, 2, 1, 1, 1, 1, 1, 1, 1, 1, 29,
    19, 24, 17, 8, 13, 10, 20, 21, 6, 6, 13, 13, 10, 4, 13, 7, 9, 12, 8, 28, 19, 10, 1, 1, 22, 1,
    1, 23, 1, 1, 28, 22, 6, 7, 1, 4, 2, 3, 2, 81, 27, 19, 3, 20, 13, 155, 0, 16, 116, 16, 3, 151,
    19, 3, 163, 22, 3, 1, 0, 0, 0, 113, 0, 0, 4, 115, 0, 0, 5, 118, 0, 0, 6, 119, 0, 0, 7, 120, 0,
    0, 8, 121, 0, 0, 9, 141, 0, 0, 13, 143, 0, 0, 14, 145, 0, 0, 15, 147, 0, 0, 16, 148, 0, 0, 17,
    150, 0, 0, 18, 153, 0, 0, 19, 150, 0, 0, 20, 154, 0, 0, 21, 156, 0, 0, 22, 157, 0, 0, 23, 158,
    0, 0, 24, 159, 0, 0, 25, 160, 0, 0, 26, 150, 0, 0, 27, 113, 0, 0, 28, 115, 0, 0, 29, 118, 0,
    0, 30, 3, 0, 2, 3, 0, 0, 0, 0, 0, 1, 3, 2, 0, 0, 0, 0, 0, 0, 0, 0, 112, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 114, 0, 0, 0, 0, 0, 0, 1, 0, 117, 4, 116, 0, 0, 0, 0, 0, 0, 117,
    0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 3, 2, 2, 12, 0, 0, 0,
    0, 0, 0, 0, 122, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    142, 0, 0, 0, 0, 0, 0, 0, 0, 144, 0, 0, 0, 0, 0, 0, 0, 0, 146, 0, 0, 0, 0, 0, 0, 0, 0, 122, 0,
    0, 0, 0, 0, 0, 0, 0, 149, 0, 0, 0, 0, 0, 0, 1, 0, 152, 4, 151, 0, 0, 0, 0, 0, 0, 152, 0, 0, 0,
    0, 0, 0, 0, 0, 149, 0, 0, 0, 0, 0, 0, 0, 0, 152, 0, 0, 0, 0, 0, 0, 0, 0, 117, 0, 0, 0, 0, 0,
    0, 1, 0, 117, 2, 0, 0, 0, 0, 0, 0, 0, 117, 0, 0, 0, 0, 0, 0, 0, 0, 152, 0, 0, 0, 0, 0, 0, 0,
    0, 161, 0, 0, 0, 0, 0, 0, 1, 0, 162, 2, 0, 0, 0, 0, 0, 0, 0, 114, 0, 0, 0, 0, 0, 0, 1, 0, 117,
    4, 116, 0, 0, 0, 0, 0, 0, 117, 0, 0, 0, 0, 0, 0, UINT32_MAX, 4, 0, 1, 0, 0, 0, 2, UINT32_MAX,
    4, 1, 10, 0, 0, 0, 11, 0, 109, 109, 18, 164, 165, 166, 167, 168, 169, 170, 171, 172, 125, 124,
    173, 174, 184, 185, 186, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21,
    22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44,
    45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67,
    68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90,
    91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110,
    111, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140,
    181, 0, 182, 0, 183, 0, 0, 164, 165, 0, 0, 0, 167, 168, 0, 0, 0, 170, 171, 0, 0, 0, 125, 124,
    0, 0, 1, 164, 165, 0, 0, 1, 167, 168, 0, 0, 1, 170, 171, 0, 0, 1, 125, 124, 0, 0, 2, 164, 165,
    0, 0, 2, 167, 168, 0, 0, 2, 170, 171, 0, 0, 2, 125, 124, 0, 0, 3, 164, 165, 0, 0, 3, 167, 168,
    0, 0, 3, 170, 171, 0, 0, 3, 125, 124, 0, 0, 3, 176, 176, 0, 0, 4, 164, 165, 0, 0, 4, 167, 168,
    0, 0, 4, 170, 171, 0, 0, 4, 125, 124, 0, 0, 4, 176, 176, 0, 0, 0, 177, 0, 178, 0, 179,
};

static const uint8_t text[] =
    "^(?:[a-zA-Z_][\\w]*)keyword.$0absoluteabstractalland_thenarrayasasmattributebeginbindablecas"
    "eclassconstcontainsdefaultdivelseendexceptexportsexternalfarfilefinalizationfinallyforwardge"
    "nericgotoifimplementsimportinindexinheritedinitializationinterruptislabellibrarymodmodulenam"
    "enearnotobjectofononlyoperatoror_elseotherwiseoverridepackagepackedpowprivateprogramprotecte"
    "dpublicpublishedinterfaceimplementationqualifiedreadrecordresidentrequiresresourcestringrest"
    "rictedsegmentsetshlshrspecializestoredstrictthenthreadvartotrytypeunitusesvarviewvirtualdyna"
    "micoverloadreintroducewithwritexortruefalseprocedurefunctionconstructordestructorpropertybre"
    "akcontinueexitabortwhiledoforraiserepeatuntilidentifier.pascal^(?:[ \\t\\r\\n]+)white.pascal"
    "^(?:\\{)commentcomment.pascal^(?:\\/\\/.*$)^(?:[{}()\\[\\]])^(?:[<>](?!(?:[=><:@\\^&|+\\-*\\"
    "/\\^%]+)))^(?:(?:[=><:@\\^&|+\\-*\\/\\^%]+))delimiter.pascal=><<=>=<>::=andor+-*/@&^%^(?:\\d"
    "*\\.\\d+([eE][\\-+]?\\d+)?)number.float.pascal^(?:\\$[0-9a-fA-F]{1,16})number.hex.pascal^(?:"
    "\\d+)number.pascal^(?:[;,.])^(?:'([^'\\\\]|\\\\.)*$)string.invalid.pascal^(?:')stringstring."
    "pascal^(?:'[^\\\\']')^(?:\\#\\d+)root^(?:[^\\*\\}]+)^(?:\\})^(?:[\\{])^(?:[^\\\\']+)^(?:\\\\"
    ".)string.escape.invalid.pascalstring.quote.pascalwhitespace{}delimiter.curly.pascal[]delimit"
    "er.square.pascal()delimiter.parenthesis.pascaldelimiter.angle.pascalpascal.pascal'.pas.p.pp/"
    "/(-?\\d*\\.\\d\\w*)|([^\\`\\~\\!\\#\\%\\^\\&\\*\\(\\)\\-\\=\\+\\[\\{\\]\\}\\\\\\|\\;\\:\\'\\"
    "\"\\,\\.\\<\\>\\/\\?\\s]+)^\\s*\\{\\$REGION(\\s\\'.*\\')?\\}^\\s*\\{\\$ENDREGION\\}pastext/x"
    "-pascal-sourcetext/x-pascal";

const blk_grammar *blk_grammar_pascal(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
