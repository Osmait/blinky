// The grammar of ecl, of monaco-editor 0.57.0.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 2, 363, 4, 30, 40, 5, 4, 4, 2, 329, 1, 20, 0, 1, 354, 355, 335, 0, 0, 358, 359, 360, 0, 1,
    0, 0, 0, 0, 0, 0, 0, 0, 30, 8, 124, 195, 22, 20, 3, 4, 9, 8, 5, 5, 4, 6, 8, 4, 5, 3, 5, 10, 4,
    5, 6, 7, 10, 11, 7, 11, 3, 4, 5, 10, 4, 7, 5, 6, 11, 10, 10, 11, 12, 6, 4, 5, 8, 5, 10, 9, 6,
    3, 4, 8, 11, 5, 11, 7, 6, 10, 6, 5, 5, 4, 6, 6, 7, 7, 6, 8, 10, 2, 3, 5, 9, 7, 7, 4, 7, 8, 10,
    6, 7, 5, 2, 7, 5, 3, 4, 3, 7, 11, 13, 9, 12, 3, 5, 9, 3, 6, 7, 8, 9, 6, 6, 6, 8, 5, 4, 5, 7,
    7, 7, 4, 6, 5, 4, 6, 10, 8, 9, 12, 7, 8, 6, 5, 7, 3, 7, 6, 10, 3, 3, 4, 6, 8, 4, 6, 4, 7, 6,
    3, 5, 3, 4, 8, 4, 9, 5, 8, 9, 4, 8, 6, 7, 12, 8, 4, 5, 8, 9, 9, 7, 10, 11, 14, 5, 3, 3, 3, 2,
    6, 6, 6, 4, 7, 7, 10, 11, 5, 7, 3, 7, 7, 5, 8, 7, 3, 4, 8, 8, 4, 6, 6, 9, 6, 6, 6, 3, 12, 5,
    4, 7, 4, 4, 8, 13, 7, 7, 4, 7, 6, 2, 5, 9, 8, 6, 4, 5, 4, 4, 11, 7, 13, 4, 6, 6, 3, 5, 4, 8,
    9, 8, 6, 4, 8, 5, 9, 6, 6, 6, 6, 3, 7, 2, 6, 4, 3, 2, 5, 9, 6, 9, 7, 14, 8, 5, 6, 6, 5, 6, 5,
    6, 6, 4, 6, 4, 5, 4, 9, 7, 6, 4, 4, 5, 10, 3, 6, 5, 10, 4, 9, 9, 7, 5, 4, 9, 8, 8, 6, 3, 8, 7,
    5, 5, 4, 6, 7, 3, 5, 12, 1, 1, 1, 2, 1, 2, 1, 1, 1, 19, 9, 7, 11, 12, 15, 38, 30, 13, 37, 16,
    23, 14, 15, 12, 10, 10, 20, 18, 6, 6, 10, 13, 86, 17, 6, 4, 10, 12, 9, 10, 12, 78, 8, 25, 1,
    1, 19, 1, 1, 20, 1, 1, 25, 19, 3, 4, 1, 1, 2, 2, 2, 85, 10, 335, 0, 20, 336, 20, 3, 311, 23,
    3, 329, 26, 4, 1, 0, 0, 0, 3, 0, 0, 1, 4, 0, 0, 2, 5, 0, 0, 3, 309, 0, 0, 8, 310, 0, 0, 9,
    313, 0, 0, 10, 314, 0, 0, 11, 315, 0, 0, 12, 316, 0, 0, 13, 318, 0, 0, 17, 320, 0, 0, 18, 322,
    0, 0, 19, 323, 0, 0, 20, 325, 0, 0, 21, 326, 0, 0, 22, 328, 0, 0, 23, 331, 0, 0, 24, 332, 0,
    0, 25, 334, 0, 0, 29, 309, 0, 0, 30, 310, 0, 0, 31, 313, 0, 0, 32, 337, 0, 0, 33, 338, 0, 0,
    34, 339, 0, 0, 35, 340, 0, 0, 36, 341, 0, 0, 37, 342, 0, 0, 38, 334, 0, 0, 39, 0, 0, 2, 0, 0,
    0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 3, 0, 3, 7, 0, 0, 0, 0, 0,
    0, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 163, 0, 0, 0, 0, 0, 0, 0, 0, 299, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 312, 4, 311, 0, 0, 0, 0, 0, 0, 312, 0, 0,
    0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 3, 3, 2, 16, 0, 0, 0, 0, 0,
    0, 0, 317, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 319,
    0, 0, 0, 0, 0, 0, 0, 0, 321, 0, 0, 0, 0, 0, 0, 0, 0, 321, 0, 0, 0, 0, 0, 0, 0, 0, 324, 0, 0,
    0, 0, 0, 0, 0, 0, 317, 0, 0, 0, 0, 0, 0, 0, 0, 327, 0, 0, 0, 0, 0, 0, 1, 0, 330, 4, 329, 0, 0,
    0, 0, 0, 0, 330, 0, 0, 0, 0, 0, 0, 2, 326, 3, 0, 0, 0, 0, 0, 0, 0, 0, 330, 0, 0, 0, 0, 0, 0,
    0, 0, 333, 0, 0, 0, 0, 0, 0, 0, 0, 330, 0, 0, 0, 0, 0, 0, 0, 0, 327, 0, 0, 0, 0, 0, 0, 1, 0,
    0, 0, 0, 0, 0, 0, 0, 1, 0, 312, 4, 311, 0, 0, 0, 0, 0, 0, 312, 0, 0, 0, 0, 0, 0, 0, 0, 312, 0,
    0, 0, 0, 0, 0, 1, 0, 312, 2, 0, 0, 0, 0, 0, 0, 0, 312, 0, 0, 0, 0, 0, 0, 0, 0, 330, 0, 0, 0,
    0, 0, 0, 0, 0, 333, 0, 0, 0, 0, 0, 0, 0, 0, 343, 0, 0, 0, 0, 0, 0, 1, 0, 330, 2, 0, 0, 0, 0,
    0, UINT32_MAX, 4, 0, 4, UINT32_MAX, 4, 1, 5, UINT32_MAX, 4, 2, 6, UINT32_MAX, 4, 3, 14, 0, 0,
    0, 15, 0, 156, 156, 144, 300, 13, 313, 13, 344, 345, 346, 347, 348, 349, 350, 351, 352, 304,
    307, 353, 354, 362, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
    26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48,
    49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71,
    72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94,
    95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114,
    115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133,
    134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 151, 152,
    153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 164, 165, 166, 167, 168, 169, 170, 171, 172,
    173, 174, 21, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190,
    191, 192, 193, 194, 195, 196, 51, 197, 198, 199, 200, 201, 202, 203, 204, 205, 61, 206, 207,
    208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218, 219, 82, 220, 221, 222, 223, 85, 224,
    225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239, 240, 241, 242, 243,
    244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 107, 254, 255, 256, 257, 258, 259, 260, 261,
    262, 263, 264, 265, 266, 267, 268, 269, 270, 271, 272, 273, 274, 275, 276, 277, 278, 279, 280,
    281, 282, 283, 149, 150, 284, 154, 285, 286, 287, 288, 289, 290, 291, 292, 293, 294, 295, 296,
    297, 298, 300, 301, 302, 303, 304, 305, 306, 307, 308, 167, 211, 241, 247, 300, 301, 302, 303,
    304, 305, 306, 307, 308, 167, 211, 241, 247, 26, 27, 28, 361, 0, 0, 344, 345, 0, 0, 0, 347,
    348, 0, 0, 0, 350, 351, 0, 0, 1, 344, 345, 0, 0, 1, 347, 348, 0, 0, 1, 350, 351, 0, 0, 2, 344,
    345, 0, 0, 2, 347, 348, 0, 0, 2, 350, 351, 0, 0, 3, 344, 345, 0, 0, 3, 347, 348, 0, 0, 3, 350,
    351, 0, 0, 3, 356, 356, 3, 0, 3, 357, 357, 3, 0, 4, 344, 345, 0, 0, 4, 347, 348, 0, 0, 4, 350,
    351, 0, 0, 4, 304, 307, 0, 0, 4, 356, 356, 0, 0, 4, 357, 357, 0, 0, 0, 355,
};

static const uint8_t text[] =
    "^(?:(?:integer|unsigned)[4|8])type.ecl^(?:#((?:append|break|declare|demangle|end|for|getdata"
    "type|if|inmodule|loop|mangle|onwarning|option|set|stored|uniquename)))^(?:(?:ascii|big_endia"
    "n|boolean|data|decimal|ebcdic|grouped|integer|linkcounted|pattern|qstring|real|record|rule|s"
    "et of|streamed|string|token|udecimal|unicode|unsigned|utf8|varstring|varunicode))^(?:[a-zA-Z"
    "_$][\\w-$]*)keyword.function.eclabsacosaggregateallnodesapplyasciiasinassertasstringatanatan"
    "2avebuildbuildindexcasecatchchoosechoosenchoosesetsclustersizecombinecorrelationcoscoshcount"
    "covariancecrondatasetdedupdefinedenormalizedictionarydistributedistributeddistributionebcdic"
    "entherrorevaluateeventeventextraeventnameexistsexpfailfailcodefailmessagefetchfromunicodefro"
    "mxmlgetenvgetisvalidglobalgraphgrouphashhash32hash64hashcrchashmd5havinghttpcallhttpheaderif"
    "iffindexintformatisvaliditeratejoinkeydiffkeypatchkeyunicodelengthlibrarylimitlnloadxmllocal"
    "logloopmapmatchedmatchlengthmatchpositionmatchtextmatchunicodemaxmergemergejoinminnofoldnolo"
    "calnonemptynormalizenothornotifyoutputparallelparsepipepowerpreloadprocessprojectpullrandomr"
    "angerankrankedrealformatrecordofregexfindregexreplaceregrouprejectedrolluproundrounduprowrow"
    "diffsamplesequentialsetsinsinhsizeofsoapcallsortsortedsqrtsteppedstoredsumtabletantanhthisno"
    "detopntounicodetoxmltransfertransformtrimtruncatetypeofungroupunicodeordervariancewaitwhichw"
    "orkunitxmldecodexmlencodexmltextxmlunicodekeyword.ecl__compressed__afterallandanyasatmostbef"
    "orebegincbestbetweenclustercompressedcompressionconstcountercsvdefaultdescendembedencodingen"
    "cryptendendcendembedendmacroenumescapeexceptexclusiveexpireexportextendfewfilepositionfirstf"
    "latforwardfromfullfunctionfunctionmacrogroupedheadingholeifblockimportininnerinterfaceintern"
    "aljoinedkeepkeyedlastleftlinkcountedliterallittle_endianloadlocalelookuplzwmacromanymaxcount"
    "maxlengthmin skewmodulemofnmultiplenamednamespacenocasenorootnoscannosortnotnoxpathofonfailo"
    "nlyoptorouteroverwritepackedpartitionpenaltyphysicallengthprefetchquoterecordrepeatretryretu"
    "rnrightright1right2rowsrowsetscanscopeselfseparatorservicesharedskewskipsmartsoapactionsqlst"
    "ablestoreterminatorthorthresholdtimelimittimeouttokentypeunorderedunsortedunstableupdateusev"
    "alidatevirtualwholewidthwildwithinwnotrimxmlxpathoperator.ecl+-/:=<<>=>\\^(?:[ \\t\\v\\f\\r"
    "\\n]+)^(?:\\/\\*)commentcomment.ecl^(?:\\/\\/.*$)^(?:[{}()\\[\\]])^(?:[<>](?!(?:[=><!~?:&|+"
    "\\-*\\/\\^%]+)))^(?:(?:[=><!~?:&|+\\-*\\/\\^%]+))delimiter.ecl^(?:[0-9_]*\\.[0-9_]+([eE][\\-"
    "+]?\\d+)?)number.float.ecl^(?:0[xX][0-9a-fA-F_]+)number.hex.ecl^(?:0[bB][01]+)^(?:[0-9_]+)nu"
    "mber.ecl^(?:[;,.])^(?:\"([^\"\\\\]|\\\\.)*$)string.invalid.ecl^(?:\")stringstring.ecl^(?:'[^"
    "\\\\']')^(?:(')((?:\\\\(?:[abfnrtv\\\\\"']|x[0-9A-Fa-f]{1,4}|u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{8}"
    ")))('))string.escape.ecl^(?:')rootwhitespace^(?:[^\\/*]+)^(?:\\*\\/)^(?:[\\/*])^(?:[^\\\\']+"
    ")^(?:(?:\\\\(?:[abfnrtv\\\\\"']|x[0-9A-Fa-f]{1,4}|u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{8})))^(?:\\\\"
    ".)string.escape.invalid.ecl{}delimiter.curly.ecl[]delimiter.square.ecl()delimiter.parenthesi"
    "s.ecldelimiter.angle.eclecl.ecl'\"///**/(-?\\d*\\.\\d\\w*)|([^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*"
    "\\(\\)\\-\\=\\+\\[\\{\\]\\}\\\\\\|\\;\\:\\'\\\"\\,\\.\\<\\>\\/\\?\\s]+)text/x-ecl";

const blk_grammar *blk_grammar_ecl(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
