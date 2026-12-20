// The grammar of st of monaco-editor 0.57.0, as data. Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    1, 2, 279, 7, 50, 62, 8, 7, 3, 2, 202, 276, 277, 251, 0, 0, 11, 12, 29, 13, 21, 16, 22, 15,
    33, 15, 29, 53, 9, 8, 34, 6, 33, 22, 29, 49, 13, 33, 8, 8, 6, 17, 12, 1, 1, 1, 1, 2, 2, 2, 2,
    1, 1, 1, 1, 2, 3, 1, 2, 3, 3, 3, 3, 4, 4, 4, 3, 3, 4, 2, 3, 3, 4, 3, 3, 3, 3, 5, 3, 3, 3, 3,
    3, 7, 6, 3, 7, 6, 8, 3, 6, 10, 2, 6, 5, 4, 4, 2, 2, 5, 7, 9, 2, 4, 2, 5, 6, 9, 10, 8, 3, 7, 4,
    6, 10, 8, 2, 4, 6, 8, 8, 7, 4, 10, 4, 3, 4, 4, 7, 11, 11, 9, 7, 6, 13, 4, 7, 10, 7, 3, 4, 4,
    4, 5, 4, 5, 5, 4, 5, 4, 4, 11, 13, 6, 4, 4, 4, 5, 5, 7, 5, 11, 3, 9, 10, 10, 8, 10, 10, 12, 7,
    4, 8, 6, 10, 7, 11, 8, 12, 14, 18, 9, 13, 6, 10, 8, 12, 9, 13, 13, 17, 3, 7, 8, 12, 7, 11, 7,
    11, 6, 10, 8, 12, 8, 12, 7, 11, 6, 10, 4, 12, 8, 11, 15, 11, 5, 4, 4, 2, 2, 2, 3, 3, 2, 2, 2,
    2, 2, 5, 5, 3, 4, 4, 6, 6, 4, 6, 6, 4, 6, 4, 3, 7, 5, 3, 13, 15, 8, 12, 10, 9, 7, 9, 8, 15,
    20, 17, 6, 9, 15, 6, 9, 13, 9, 86, 16, 4, 28, 22, 16, 12, 8, 10, 12, 9, 10, 10, 12, 78, 8, 24,
    12, 1, 1, 18, 1, 1, 24, 1, 1, 19, 2, 3, 14, 251, 0, 28, 25, 28, 2, 236, 30, 4, 238, 34, 4,
    261, 38, 4, 243, 42, 4, 246, 46, 4, 1, 0, 0, 0, 3, 0, 0, 1, 5, 0, 0, 2, 7, 0, 0, 3, 9, 0, 0,
    4, 11, 0, 0, 5, 12, 0, 0, 6, 14, 0, 0, 7, 15, 0, 0, 8, 17, 0, 0, 9, 18, 0, 0, 10, 19, 0, 0,
    11, 20, 0, 0, 12, 22, 0, 0, 13, 23, 0, 0, 14, 24, 0, 0, 15, 26, 0, 0, 16, 231, 0, 0, 26, 233,
    0, 0, 27, 235, 0, 0, 28, 237, 0, 0, 29, 239, 0, 0, 30, 240, 0, 0, 31, 242, 0, 0, 32, 245, 0,
    0, 33, 247, 0, 0, 34, 249, 0, 0, 35, 245, 0, 0, 39, 252, 0, 0, 40, 253, 0, 0, 41, 255, 0, 0,
    42, 235, 0, 0, 43, 256, 0, 0, 44, 257, 0, 0, 45, 258, 0, 0, 46, 237, 0, 0, 47, 259, 0, 0, 48,
    260, 0, 0, 49, 231, 0, 0, 50, 233, 0, 0, 51, 235, 0, 0, 52, 237, 0, 0, 53, 262, 0, 0, 54, 263,
    0, 0, 55, 264, 0, 0, 56, 242, 0, 0, 57, 266, 0, 0, 58, 263, 0, 0, 59, 264, 0, 0, 60, 245, 0,
    0, 61, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0,
    8, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 13, 0, 0,
    0, 0, 0, 0, 0, 0, 13, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 0, 0, 0, 0,
    0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0, 0, 21, 0, 0, 0, 0, 0, 0, 0, 0,
    21, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 1, 0, 2, 4, 25, 0, 0, 0, 0, 3, 0, 8, 25, 0,
    0, 0, 0, 0, 0, 0, 27, 0, 0, 0, 0, 0, 0, 0, 0, 76, 0, 0, 0, 0, 0, 0, 0, 0, 123, 0, 0, 0, 0, 0,
    0, 0, 0, 146, 0, 0, 0, 0, 0, 0, 0, 0, 199, 0, 0, 0, 0, 0, 0, 0, 0, 21, 0, 0, 0, 0, 0, 0, 0, 0,
    21, 0, 0, 0, 0, 0, 0, 0, 0, 230, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 232, 0, 0,
    0, 0, 0, 0, 0, 0, 234, 0, 0, 0, 0, 0, 0, 1, 0, 234, 4, 236, 0, 0, 0, 0, 1, 0, 234, 4, 238, 0,
    0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 241, 0, 0, 0, 0, 0, 0, 1, 0, 244, 4, 243, 0, 0, 0,
    0, 1, 0, 244, 4, 246, 0, 0, 0, 0, 0, 0, 248, 0, 0, 0, 0, 0, 0, 2, 199, 3, 0, 0, 0, 0, 0, 0, 0,
    0, 248, 0, 0, 0, 0, 0, 0, 0, 0, 250, 0, 0, 0, 0, 0, 0, 0, 0, 248, 0, 0, 0, 0, 0, 0, 0, 0, 241,
    0, 0, 0, 0, 0, 0, 1, 0, 230, 2, 0, 0, 0, 0, 0, 1, 0, 254, 2, 0, 0, 0, 0, 0, 0, 0, 234, 0, 0,
    0, 0, 0, 0, 1, 0, 234, 1, 0, 0, 0, 0, 0, 1, 0, 234, 2, 0, 0, 0, 0, 0, 0, 0, 234, 0, 0, 0, 0,
    0, 0, 0, 0, 234, 0, 0, 0, 0, 0, 0, 1, 0, 234, 1, 0, 0, 0, 0, 0, 1, 0, 234, 2, 0, 0, 0, 0, 0,
    0, 0, 234, 0, 0, 0, 0, 0, 0, 0, 0, 232, 0, 0, 0, 0, 0, 0, 0, 0, 234, 0, 0, 0, 0, 0, 0, 1, 0,
    234, 4, 236, 0, 0, 0, 0, 1, 0, 234, 4, 238, 0, 0, 0, 0, 0, 0, 248, 0, 0, 0, 0, 0, 0, 0, 0,
    250, 0, 0, 0, 0, 0, 0, 0, 0, 265, 0, 0, 0, 0, 0, 0, 1, 0, 244, 2, 0, 0, 0, 0, 0, 0, 0, 248, 0,
    0, 0, 0, 0, 0, 0, 0, 250, 0, 0, 0, 0, 0, 0, 0, 0, 265, 0, 0, 0, 0, 0, 0, 1, 0, 244, 2, 0, 0,
    0, 0, 0, UINT32_MAX, 4, 0, 17, UINT32_MAX, 4, 1, 18, UINT32_MAX, 4, 2, 19, UINT32_MAX, 4, 3,
    20, UINT32_MAX, 4, 4, 21, UINT32_MAX, 4, 5, 22, UINT32_MAX, 4, 6, 23, 0, 0, 0, 24, 0, 48, 48,
    47, 95, 22, 117, 52, 169, 3, 172, 0, 172, 27, 267, 268, 269, 270, 271, 272, 273, 274, 275,
    278, 276, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48,
    49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71,
    72, 73, 74, 75, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95,
    96, 97, 98, 99, 100, 88, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114,
    115, 116, 117, 118, 119, 120, 121, 122, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134,
    135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 147, 148, 149, 150, 151, 152, 153, 154,
    155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171, 172, 173,
    174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 192,
    193, 194, 195, 196, 197, 198, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209, 210, 211, 212,
    213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 223, 224, 225, 226, 227, 228, 229, 36, 37,
    38,
};

static const uint8_t text[] =
    "^(?:(\\.\\.))delimiter.st^(?:\\b(16#[0-9A-Fa-f\\_]*)+\\b)number.hex.st^(?:\\b(2#[01\\_]+)+\\"
    "b)number.binary.st^(?:\\b(8#[0-9\\_]*)+\\b)number.octal.st^(?:\\b\\d*\\.\\d+([eE][\\-+]?\\d+"
    ")?\\b)number.float.st^(?:\\b(L?REAL)#[0-9\\_\\.e]+\\b)^(?:\\b(BYTE|(?:D|L)?WORD|U?(?:S|D|L)?"
    "INT)#[0-9\\_]+\\b)number.st^(?:\\d+)^(?:\\b(T|DT|TOD)#[0-9:-_shmyd]+\\b)tag.st^(?:\\%(I|Q|M)"
    "(X|B|W|D|L)[0-9\\.]+)^(?:\\%(I|Q|M)[0-9\\.]*)^(?:\\b[A-Za-z]{1,6}#[0-9]+\\b)^(?:\\b(TO_|CTU_"
    "|CTD_|CTUD_|MUX_|SEL_)[A_Za-z]+\\b)predefined.st^(?:\\b[A_Za-z]+(_TO_)[A_Za-z]+\\b)^(?:[;])^"
    "(?:[.])params^(?:[a-zA-Z_]\\w*)operators.st=><::=<=>=<>&+-***mod^orandnotxorabsacosasinatanc"
    "osexpexptlnlogsinsqrttanselmaxminlimitmuxshlshrrolrorindexofsizeofadradrinstbitadris_validre"
    "fref_tokeyword.stifend_ifelsifelsecaseofto__try__catch__finallydowithbywhilerepeatend_whilee"
    "nd_repeatend_caseforend_fortaskretainnon_retainconstantatexitreturnintervalpriorityaddresspo"
    "rton_channeltheniecfileusesversionpackagetypedisplaynamecopyrightsummaryvendorcommon_sourcef"
    "romextendsimplementstype.stintsintdintlintusintuintudintulintreallrealtimedatetime_of_daydat"
    "e_and_timestringboolbyteworddwordarraypointerlwordvariable.stvarvar_inputvar_outputvar_in_ou"
    "tvar_tempvar_globalvar_accessvar_externalend_vartypeend_typestructend_structprogramend_progr"
    "amfunctionend_functionfunction_blockend_function_blockinterfaceend_interfacemethodend_method"
    "propertyend_propertynamespaceend_namespaceconfigurationend_configurationtcpend_tcpresourceen"
    "d_resourcechannelend_channellibraryend_libraryfolderend_folderbinariesend_binariesincludesen"
    "d_includessourcesend_sourcesactionend_actionstepinitial_stepend_steptransactionend_transacti"
    "onconstant.stfalsetruenullsrrstptontofeqgeleltneroundtruncctd\321\201tuctudr_trigf_trigmovec"
    "oncatdeletefindinsertleftlenreplacerightrtcidentifier.st^(?:[ \\t\\r\\n]+)white.st^(?:\\/\\/"
    ".*$)comment.st^(?:\\/\\*)comment^(?:\\(\\*)comment2^(?:[{}()\\[\\]])^(?:\"([^\"\\\\]|\\\\.)*"
    "$)string.invalid.st^(?:\")string_dqstring.quote.st^(?:')string_sq^(?:'[^\\\\']')string.st^(?"
    ":(')((?:\\\\(?:[abfnrtv\\\\\"']|x[0-9A-Fa-f]{1,4}|u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{8})))('))stri"
    "ng.escape.stroot^(?:\\b[A-Za-z0-9_]+\\b(?=\\())^(?:\\b[A-Za-z0-9_]+\\b)variable.name.st^(?:["
    "^\\/*]+)^(?:\\*/)^(?:[\\/*])^(?:[^\\(*]+)^(?:\\*\\))^(?:[\\(*])whitespace^(?:[^\\\\\"]+)^(?:"
    "(?:\\\\(?:[abfnrtv\\\\\"']|x[0-9A-Fa-f]{1,4}|u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{8})))^(?:\\\\.)str"
    "ing.escape.invalid.st^(?:[^\\\\']+){}delimiter.curly.st()delimiter.parenthesis.st[]delimiter"
    ".square.stst.ststructuredtext";

const blk_grammar *blk_grammar_st(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
