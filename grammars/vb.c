// The grammar of vb, of monaco-editor 0.57.0, with the changes of oracle/own/mends.mjs.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 2, 259, 3, 21, 25, 3, 2, 29, 3, 182, 3, 96, 0, 1, 250, 251, 185, 0, 0, 253, 0, 0, 0, 1, 0,
    0, 0, 0, 2, 3, 0, 0, 15, 22, 10, 15, 18, 15, 17, 191, 14, 17, 14, 2, 3, 6, 3, 5, 4, 8, 3, 9,
    6, 9, 8, 3, 9, 5, 5, 4, 2, 4, 3, 4, 8, 8, 10, 13, 5, 10, 8, 10, 9, 5, 3, 7, 2, 5, 7, 5, 4, 5,
    4, 4, 5, 5, 5, 5, 5, 4, 4, 4, 4, 4, 4, 5, 6, 6, 4, 4, 5, 5, 5, 7, 4, 7, 7, 7, 8, 3, 10, 6, 4,
    4, 6, 3, 5, 5, 5, 4, 5, 7, 6, 7, 15, 6, 5, 4, 7, 10, 7, 2, 8, 7, 2, 5, 3, 3, 4, 4, 2, 3, 11,
    12, 6, 7, 6, 9, 3, 3, 7, 14, 14, 6, 2, 2, 6, 8, 2, 6, 3, 9, 11, 9, 10, 7, 7, 9, 6, 8, 5, 6, 6,
    5, 7, 6, 5, 6, 6, 4, 4, 6, 4, 5, 2, 4, 7, 6, 8, 5, 6, 7, 4, 4, 8, 10, 9, 3, 13, 12, 10, 37,
    15, 39, 34, 13, 31, 15, 26, 9, 9, 15, 34, 12, 20, 15, 4, 10, 22, 9, 23, 16, 22, 1, 1, 20, 1,
    1, 18, 1, 1, 24, 1, 1, 18, 14, 25, 9, 20, 8, 19, 9, 20, 12, 23, 7, 18, 6, 17, 13, 24, 10, 21,
    13, 24, 12, 23, 12, 23, 14, 25, 17, 28, 10, 21, 7, 18, 13, 24, 7, 18, 12, 23, 7, 18, 9, 20, 8,
    19, 9, 20, 2, 3, 1, 1, 85, 13, 17, 12, 9, 185, 0, 16, 186, 16, 2, 150, 18, 3, 1, 0, 0, 0, 2,
    0, 0, 1, 4, 0, 0, 2, 6, 0, 0, 3, 8, 0, 0, 4, 10, 0, 0, 5, 168, 0, 1, 10, 170, 0, 0, 11, 172,
    0, 0, 12, 173, 0, 0, 13, 175, 0, 0, 14, 177, 0, 0, 15, 179, 0, 0, 16, 180, 0, 0, 17, 181, 0,
    0, 18, 183, 0, 0, 19, 1, 0, 0, 20, 2, 0, 0, 21, 187, 0, 0, 22, 189, 0, 0, 23, 191, 0, 0, 24,
    1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 1, 0, 5, 0, 0, 0, 0, 0, 0, 1, 0, 7, 0,
    0, 0, 0, 0, 0, 1, 3, 9, 0, 0, 0, 0, 0, 0, 3, 0, 3, 9, 0, 0, 0, 0, 0, 1, 3, 11, 0, 0, 0, 0, 0,
    0, 1, 3, 40, 0, 0, 0, 0, 0, 0, 0, 0, 167, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    169, 0, 0, 0, 0, 0, 0, 0, 0, 171, 0, 0, 0, 0, 0, 0, 0, 0, 171, 0, 0, 0, 0, 0, 0, 0, 0, 174, 0,
    0, 0, 0, 0, 0, 0, 0, 176, 0, 0, 0, 0, 0, 0, 0, 0, 178, 0, 0, 0, 0, 0, 0, 0, 0, 178, 0, 0, 0,
    0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 182, 0, 0, 0, 0, 0, 0, 1, 0, 184, 4, 150, 0, 0, 0,
    0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0, 0, 0, 0, 0, 188, 0, 0, 0, 0, 0, 0, 0, 0,
    190, 0, 0, 0, 0, 0, 0, 1, 0, 184, 2, 0, 0, 0, 0, 0, UINT32_MAX, 4, 0, 6, UINT32_MAX, 4, 1, 7,
    0, 0, 0, 8, 0, 28, 28, 154, 192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 35,
    204, 205, 16, 206, 207, 17, 208, 209, 37, 210, 211, 18, 212, 213, 19, 214, 215, 12, 216, 217,
    20, 218, 219, 21, 220, 221, 22, 222, 223, 23, 224, 225, 33, 226, 227, 38, 228, 229, 36, 230,
    231, 14, 232, 233, 24, 234, 235, 25, 236, 237, 13, 238, 239, 39, 240, 241, 15, 242, 243, 27,
    244, 245, 28, 246, 247, 26, 248, 249, 29, 30, 7, 31, 32, 5, 250, 257, 258, 12, 13, 14, 15, 16,
    17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39,
    35, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 16,
    62, 63, 64, 34, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 29, 80, 81, 82,
    83, 84, 85, 17, 86, 87, 37, 88, 89, 90, 31, 91, 18, 19, 92, 93, 94, 95, 96, 97, 12, 98, 99,
    100, 101, 102, 20, 103, 104, 105, 106, 107, 108, 30, 109, 110, 21, 111, 112, 113, 114, 115,
    22, 116, 117, 32, 118, 119, 120, 121, 122, 123, 124, 23, 125, 126, 127, 128, 129, 130, 131,
    132, 133, 134, 135, 33, 136, 137, 38, 138, 139, 36, 140, 141, 142, 14, 24, 143, 144, 145, 146,
    147, 148, 149, 150, 25, 13, 39, 151, 152, 153, 154, 15, 155, 156, 157, 158, 159, 26, 160, 161,
    162, 27, 163, 28, 164, 165, 166, 254, 0, 255, 0, 256, 0, 0, 192, 193, 0, 0, 0, 195, 196, 0, 0,
    0, 198, 199, 0, 0, 0, 201, 202, 0, 0, 0, 35, 204, 0, 0, 0, 16, 206, 0, 0, 0, 17, 208, 0, 0, 0,
    37, 210, 0, 0, 0, 18, 212, 0, 0, 0, 19, 214, 0, 0, 0, 12, 216, 0, 0, 0, 20, 218, 0, 0, 0, 21,
    220, 0, 0, 0, 22, 222, 0, 0, 0, 23, 224, 0, 0, 0, 33, 226, 0, 0, 0, 38, 228, 0, 0, 0, 36, 230,
    0, 0, 0, 14, 232, 0, 0, 0, 24, 234, 0, 0, 0, 25, 236, 0, 0, 0, 13, 238, 0, 0, 0, 39, 240, 0,
    0, 0, 15, 242, 0, 0, 0, 27, 244, 0, 0, 0, 28, 246, 0, 0, 0, 26, 248, 0, 0, 0, 29, 30, 0, 0, 0,
    31, 32, 0, 0, 1, 192, 193, 0, 0, 1, 195, 196, 0, 0, 1, 198, 199, 0, 0, 1, 201, 202, 0, 0, 1,
    35, 204, 0, 0, 1, 16, 206, 0, 0, 1, 17, 208, 0, 0, 1, 37, 210, 0, 0, 1, 18, 212, 0, 0, 1, 19,
    214, 0, 0, 1, 12, 216, 0, 0, 1, 20, 218, 0, 0, 1, 21, 220, 0, 0, 1, 22, 222, 0, 0, 1, 23, 224,
    0, 0, 1, 33, 226, 0, 0, 1, 38, 228, 0, 0, 1, 36, 230, 0, 0, 1, 14, 232, 0, 0, 1, 24, 234, 0,
    0, 1, 25, 236, 0, 0, 1, 13, 238, 0, 0, 1, 39, 240, 0, 0, 1, 15, 242, 0, 0, 1, 27, 244, 0, 0,
    1, 28, 246, 0, 0, 1, 26, 248, 0, 0, 1, 29, 30, 0, 0, 1, 31, 32, 0, 0, 2, 192, 193, 0, 0, 2,
    195, 196, 0, 0, 2, 198, 199, 0, 0, 2, 35, 204, 0, 0, 2, 16, 206, 0, 0, 2, 17, 208, 0, 0, 2,
    37, 210, 0, 0, 2, 18, 212, 0, 0, 2, 19, 214, 0, 0, 2, 12, 216, 0, 0, 2, 20, 218, 0, 0, 2, 21,
    220, 0, 0, 2, 22, 222, 0, 0, 2, 23, 224, 0, 0, 2, 33, 226, 0, 0, 2, 38, 228, 0, 0, 2, 36, 230,
    0, 0, 2, 14, 232, 0, 0, 2, 24, 234, 0, 0, 2, 25, 236, 0, 0, 2, 13, 238, 0, 0, 2, 39, 240, 0,
    0, 2, 15, 242, 0, 0, 2, 27, 244, 0, 0, 2, 28, 246, 0, 0, 2, 26, 248, 0, 0, 2, 29, 30, 0, 0, 2,
    31, 32, 0, 0, 3, 192, 193, 3, 0, 3, 195, 196, 3, 0, 3, 198, 199, 3, 0, 3, 252, 252, 3, 0, 3,
    201, 202, 3, 0, 4, 192, 193, 3, 0, 4, 195, 196, 3, 0, 4, 198, 199, 3, 0, 4, 252, 252, 3, 0, 4,
    201, 202, 3, 0, 0, 251,
};

static const uint8_t text[] =
    "^(?:[ \\t\\r\\n]+)^(?:(\\'|REM(?!\\w)).*$)comment.vb^(?:next(?!\\w))keyword.tag-for.vb^(?:lo"
    "op(?!\\w))keyword.tag-do.vb^(?:end\\s+(?!for|do)(addhandler|class|enum|event|function|get|if"
    "|interface|module|namespace|operator|property|raiseevent|removehandler|select|set|structure|"
    "sub|synclock|try|while|with|using))keyword.tag-$1^(?:[a-zA-Z_]\\w*)keyword.tag-$0ifsubselect"
    "tryclassenumfunctiongetinterfacemodulenamespaceoperatorsetstructureusingwhilewithdoloopforne"
    "xtpropertycontinueaddhandlerremovehandlereventraiseeventsynclockkeyword.$0addressofaliasanda"
    "ndalsoasasyncbooleanbyrefbytebyvalcallcasecatchcboolcbyteccharcdatecdblcdeccharcintclngcobjc"
    "onstcsbytecshortcsngcstrctypecuintculngcushortdatedecimaldeclaredefaultdelegatedimdirectcast"
    "doubleeachelseelseifendendiferaseerrorexitfalsefinallyfriendgettypegetxmlnamespaceglobalgosu"
    "bgotohandlesimplementsimportsininheritsintegerisisnotletliblikelongmemodmustinheritmustoverr"
    "idemybasemyclassnameofnarrowingnewnotnothingnotinheritablenotoverridableobjectofonoptionopti"
    "onalororelseoutoverloadsoverridableoverridesparamarraypartialprivateprotectedpublicreadonlyr"
    "edimresumereturnsbyteshadowssharedshortsinglestaticstepstopstringthenthrowtotruetrycasttypeo"
    "fuintegerulongushortvariantwendwhenwideningwitheventswriteonlyxoridentifier.vb^(?:\\s*#\\w+)"
    "keyword.vb^(?:\\d*\\d+e([\\-+]?\\d+)?((?:[R#F!]?)))number.float.vb^(?:\\d*\\.\\d+(e[\\-+]?\\"
    "d+)?((?:[R#F!]?)))^(?:&H[0-9a-f]+((?:U?[DI%L&S@]?)))number.hex.vb^(?:&0[0-7]+((?:U?[DI%L&S@]"
    "?)))number.octal.vb^(?:\\d+((?:U?[DI%L&S@]?)))number.vb^(?:#.*#)^(?:[{}()\\[\\]])^(?:(?:[=><"
    "!~?;\\.,:&|+\\-*\\/\\^%]+))delimiter.vb^(?:[\"\\u201c\\u201d])string.quote.vbrootwhitespace^"
    "(?:[^\"\\u201c\\u201d]+)string.vb^(?:[\"\\u201c\\u201d]{2})string.escape.vb^(?:[\"\\u201c\\u"
    "201d]C?){}delimiter.bracket.vb[]delimiter.array.vb()delimiter.parenthesis.vb<>delimiter.angl"
    "e.vbend addhandlerkeyword.tag-addhandler.vbend classkeyword.tag-class.vbend enumkeyword.tag-"
    "enum.vbend eventkeyword.tag-event.vbend functionkeyword.tag-function.vbend getkeyword.tag-ge"
    "t.vbend ifkeyword.tag-if.vbend interfacekeyword.tag-interface.vbend modulekeyword.tag-module"
    ".vbend namespacekeyword.tag-namespace.vbend operatorkeyword.tag-operator.vbend propertykeywo"
    "rd.tag-property.vbend raiseeventkeyword.tag-raiseevent.vbend removehandlerkeyword.tag-remove"
    "handler.vbend selectkeyword.tag-select.vbend setkeyword.tag-set.vbend structurekeyword.tag-s"
    "tructure.vbend subkeyword.tag-sub.vbend synclockkeyword.tag-synclock.vbend trykeyword.tag-tr"
    "y.vbend whilekeyword.tag-while.vbend withkeyword.tag-with.vbend usingkeyword.tag-using.vbvb."
    "vb\"'(-?\\d*\\.\\d\\w*)|([^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\)\\-\\=\\+\\[\\{\\]\\}\\\\\\|"
    "\\;\\:\\'\\\"\\,\\.\\<\\>\\/\\?\\s]+)^\\s*#Region\\b^\\s*#End Region\\bvisual basictext/x-vb";

const blk_grammar *blk_grammar_vb(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
