// The grammar of sparql of monaco-editor 0.57.0, as data. Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    1, 2, 160, 4, 30, 34, 3, 2, 4, 2, 108, 158, 159, 140, 0, 0, 21, 6, 20, 17, 7, 13, 6, 10, 20,
    7, 6, 13, 8, 10, 15, 10, 12, 84, 76, 18, 10, 3, 2, 3, 3, 4, 2, 5, 9, 4, 6, 4, 6, 4, 8, 8, 4,
    5, 6, 4, 5, 5, 6, 2, 6, 5, 4, 5, 4, 5, 3, 6, 8, 5, 6, 7, 6, 7, 6, 2, 4, 5, 5, 5, 6, 5, 4, 17,
    1, 3, 3, 4, 5, 5, 4, 8, 6, 8, 5, 8, 3, 14, 6, 5, 12, 5, 2, 3, 7, 5, 9, 9, 5, 4, 11, 5, 3, 3,
    3, 7, 5, 3, 4, 5, 7, 5, 8, 6, 7, 4, 6, 6, 6, 3, 8, 9, 5, 7, 7, 6, 9, 7, 6, 3, 8, 2, 5, 3, 4,
    4, 13, 9, 15, 24, 20, 16, 15, 8, 8, 4, 7, 12, 8, 16, 12, 1, 1, 18, 1, 1, 24, 1, 1, 19, 1, 1,
    18, 6, 3, 140, 0, 18, 141, 18, 6, 8, 24, 3, 12, 27, 3, 1, 0, 0, 0, 3, 0, 0, 1, 5, 0, 0, 2, 7,
    0, 0, 3, 9, 0, 0, 4, 10, 0, 0, 5, 11, 0, 0, 6, 13, 0, 0, 7, 15, 0, 0, 8, 16, 0, 0, 9, 18, 0,
    0, 10, 19, 0, 0, 11, 20, 0, 0, 12, 132, 0, 0, 17, 134, 0, 0, 18, 135, 0, 0, 19, 136, 0, 0, 20,
    138, 0, 0, 21, 3, 0, 0, 22, 5, 0, 0, 23, 7, 0, 0, 24, 9, 0, 0, 25, 10, 0, 0, 26, 11, 0, 0, 27,
    142, 0, 0, 28, 143, 0, 0, 29, 7, 0, 0, 30, 145, 0, 0, 31, 143, 0, 0, 32, 11, 0, 0, 33, 0, 0,
    2, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 1, 0, 6, 2, 0, 0, 0, 0, 0, 1, 0, 6, 4, 8, 0,
    0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 1, 0, 6, 2, 0, 0, 0, 0, 0, 1, 0, 6, 4, 12, 0, 0, 0, 0, 0,
    0, 14, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 17, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0,
    0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 3, 0, 3, 16, 0, 0, 0, 0, 0, 1, 0, 21, 0, 0, 0, 0, 0, 0,
    1, 0, 68, 0, 0, 0, 0, 0, 0, 0, 0, 131, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 133,
    0, 0, 0, 0, 0, 0, 0, 0, 133, 0, 0, 0, 0, 0, 0, 0, 0, 133, 0, 0, 0, 0, 0, 0, 0, 0, 137, 0, 0,
    0, 0, 0, 0, 0, 0, 139, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 1, 0, 6, 2, 0, 0, 0, 0, 0,
    1, 0, 6, 4, 8, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 1, 0, 6, 2, 0, 0, 0, 0, 0, 1, 0, 6, 4,
    12, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 144, 0, 0, 0, 0, 0, 0, 1, 0, 6, 2, 0, 0, 0,
    0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 144, 0, 0, 0, 0, 0, 0, 1, 0, 6, 2, 0, 0, 0, 0, 0,
    UINT32_MAX, 4, 0, 13, UINT32_MAX, 4, 1, 14, 0, 0, 0, 15, 0, 46, 46, 62, 146, 147, 148, 149,
    150, 151, 152, 153, 154, 155, 156, 157, 158, 158, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32,
    33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55,
    56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79,
    80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102,
    103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121,
    122, 123, 124, 125, 126, 127, 128, 129, 130,
};

static const uint8_t text[] =
    "^(?:<[^\\s\\u00a0>]*>?)tag.rq^(?:'([^'\\\\]|\\\\.)*$)string.invalid.rq^(?:'$)string.sql.rq^("
    "?:')stringBody^(?:\"([^\"\\\\]|\\\\.)*$)^(?:\"$)^(?:\")dblStringBody^(?:#.*)comment.rq^(?:[{"
    "}()\\[\\]])^(?:[;,.])delimiter.rq^(?:[_\\w\\d]+:(\\.(?=[\\w_\\-\\\\%])|[:\\w_-]|\\\\[-\\\\_~"
    ".!$&'()*+,;=/?#@%]|%[a-f\\d][a-f\\d])*)^(?::(\\.(?=[\\w_\\-\\\\%])|[:\\w_-]|\\\\[-\\\\_~.!$&"
    "'()*+,;=/?#@%]|%[a-f\\d][a-f\\d])+)^(?:[$?]?[_\\w\\d]+)keyword.rqaddasascaskbasebyclearconst"
    "ructcopycreatedatadeletedescdescribedistinctdropfalsefilterfromgraphgrouphavingininsertlimit"
    "loadminusmovenamednotoffsetoptionalorderprefixreducedselectservicesilenttotrueundefunionusin"
    "gvalueswherewithpredefined.sql.rqaabsavgbindbnodeboundceilcoalesceconcatcontainscountdatatyp"
    "edayencode_for_uriexistsfloorgroup_concathoursifiriisblankisiriisliteralisnumericisurilangla"
    "ngmatcheslcasemaxmd5minminutesmonthnowrandregexreplaceroundsametermsamplesecondssha1sha256sh"
    "a384sha512strstrafterstrbeforestrdtstrendsstrlangstrlenstrstartsstruuidsubstrsumtimezonetzuc"
    "aseuriuuidyearidentifier.rq^(?:\\^\\^)operator.sql.rq^(?:\\^[*+\\-<>=&|^\\/!?]*)^(?:[*+\\-<>"
    "=&|\\/!?])^(?:@[a-z\\d\\-]*)metatag.html.rq^(?:\\s+)white.rqrootstrings^(?:[^\\\\']+)^(?:\\"
    "\\.)string.escape.rq^(?:[^\\\\\"]+){}delimiter.curly.rq()delimiter.parenthesis.rq[]delimiter"
    ".square.rq<>delimiter.angle.rqsparql.rq";

const blk_grammar *blk_grammar_sparql(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
