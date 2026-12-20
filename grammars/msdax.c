// The grammar of msdax, of monaco-editor 0.57.0.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 2, 337, 10, 36, 40, 3, 2, 3, 3, 276, 1, 19, 0, 2, 326, 327, 301, 0, 0, 331, 332, 333, 0, 1,
    0, 0, 0, 0, 0, 0, 0, 0, 12, 13, 9, 7, 19, 8, 11, 22, 12, 24, 44, 7, 6, 12, 6, 7, 19, 22, 6,
    16, 10, 15, 11, 24, 13, 3, 6, 3, 8, 9, 5, 2, 5, 2, 6, 7, 3, 4, 2, 7, 6, 7, 8, 8, 19, 21, 18,
    7, 12, 13, 8, 8, 8, 10, 12, 9, 9, 13, 8, 12, 7, 9, 11, 8, 19, 21, 18, 14, 11, 13, 15, 12, 18,
    12, 14, 11, 8, 8, 8, 10, 15, 3, 9, 13, 11, 9, 14, 8, 12, 11, 9, 12, 10, 8, 7, 8, 6, 6, 7, 8,
    11, 7, 6, 9, 11, 11, 11, 16, 20, 7, 12, 6, 19, 11, 16, 3, 6, 13, 19, 9, 16, 4, 7, 5, 15, 6, 3,
    4, 4, 12, 8, 15, 10, 7, 8, 8, 5, 6, 7, 10, 9, 6, 13, 6, 7, 8, 3, 4, 4, 6, 7, 3, 4, 4, 14, 14,
    15, 15, 7, 8, 7, 5, 7, 7, 8, 8, 5, 5, 6, 6, 4, 4, 4, 8, 9, 3, 5, 7, 4, 6, 5, 3, 6, 4, 9, 5, 7,
    7, 4, 8, 8, 11, 10, 5, 12, 11, 7, 15, 7, 7, 6, 10, 9, 9, 8, 5, 10, 6, 8, 17, 3, 5, 2, 7, 2, 6,
    4, 3, 4, 5, 4, 5, 4, 5, 4, 5, 9, 8, 7, 10, 13, 9, 12, 6, 7, 15, 12, 3, 4, 3, 4, 7, 4, 3, 10,
    4, 5, 3, 3, 11, 3, 2, 3, 5, 3, 6, 3, 6, 2, 12, 5, 8, 7, 4, 11, 5, 9, 7, 4, 3, 4, 4, 6, 3, 4,
    5, 5, 11, 12, 5, 4, 5, 6, 4, 3, 5, 3, 7, 4, 5, 6, 10, 4, 7, 7, 5, 5, 16, 21, 14, 4, 10, 8, 11,
    9, 6, 7, 7, 10, 7, 18, 11, 7, 6, 10, 7, 1, 1, 22, 1, 1, 24, 1, 1, 27, 5, 6, 1, 1, 4, 2, 2, 2,
    85, 3, 12, 301, 0, 14, 302, 14, 1, 303, 15, 2, 4, 17, 3, 307, 20, 3, 308, 23, 2, 13, 25, 3,
    311, 28, 2, 17, 30, 3, 20, 33, 3, 1, 0, 0, 0, 3, 0, 0, 1, 6, 0, 0, 2, 8, 0, 0, 3, 10, 0, 0, 4,
    11, 0, 0, 5, 12, 0, 0, 6, 15, 0, 0, 7, 16, 0, 0, 8, 19, 0, 0, 9, 21, 0, 0, 10, 23, 0, 0, 11,
    24, 0, 0, 12, 299, 0, 0, 17, 6, 0, 0, 18, 1, 0, 0, 19, 3, 0, 0, 20, 304, 0, 0, 21, 305, 0, 0,
    22, 306, 0, 0, 23, 8, 0, 0, 24, 10, 0, 0, 25, 11, 0, 0, 26, 12, 0, 0, 27, 15, 0, 0, 28, 309,
    0, 0, 29, 310, 0, 0, 30, 15, 0, 0, 31, 16, 0, 0, 32, 19, 0, 0, 33, 312, 0, 0, 34, 313, 0, 0,
    35, 314, 0, 0, 36, 315, 0, 0, 37, 316, 0, 0, 38, 19, 0, 0, 39, 0, 0, 2, 0, 0, 0, 0, 0, 0, 1,
    0, 5, 4, 4, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0,
    0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 1, 0, 14, 4, 13, 0, 0, 0, 0, 1, 0, 14, 4, 13, 0, 0, 0,
    0, 1, 0, 18, 4, 17, 0, 0, 0, 0, 1, 0, 18, 4, 20, 0, 0, 0, 0, 0, 0, 22, 0, 0, 0, 0, 0, 0, 0, 2,
    0, 0, 0, 0, 0, 0, 0, 3, 0, 3, 16, 0, 0, 0, 0, 0, 0, 0, 25, 0, 0, 0, 0, 0, 0, 0, 0, 25, 0, 0,
    0, 0, 0, 0, 0, 0, 298, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 300, 0, 0, 0, 0, 0,
    0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 1, 0, 5, 4, 4, 0, 0, 0, 0, 0, 0, 2,
    0, 0, 0, 0, 0, 0, 1, 0, 5, 2, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0,
    0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 1, 0, 14, 4, 13, 0, 0, 0, 0, 1, 0,
    14, 4, 13, 0, 0, 0, 0, 0, 0, 14, 0, 0, 0, 0, 0, 0, 0, 0, 14, 0, 0, 0, 0, 0, 0, 1, 0, 14, 2, 0,
    0, 0, 0, 0, 1, 0, 18, 4, 17, 0, 0, 0, 0, 1, 0, 18, 4, 20, 0, 0, 0, 0, 0, 0, 298, 0, 0, 0, 0,
    0, 0, 0, 0, 298, 0, 0, 0, 0, 0, 0, 1, 0, 18, 2, 0, 0, 0, 0, 0, 0, 0, 298, 0, 0, 0, 0, 0, 0, 0,
    0, 298, 0, 0, 0, 0, 0, 0, 1, 0, 18, 2, 0, 0, 0, 0, 0, UINT32_MAX, 4, 0, 13, UINT32_MAX, 4, 1,
    14, 0, 0, 0, 15, 0, 20, 20, 256, 317, 318, 319, 320, 321, 322, 323, 324, 325, 326, 335, 336,
    26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 13, 45, 46, 47,
    48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70,
    71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 30,
    93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112,
    113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131,
    132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150,
    151, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169,
    170, 171, 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188,
    189, 190, 191, 192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207,
    208, 209, 210, 211, 212, 213, 214, 28, 215, 216, 217, 218, 219, 220, 221, 222, 223, 224, 225,
    226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239, 240, 241, 44, 242, 243,
    244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256, 257, 258, 259, 260, 261, 262,
    263, 264, 265, 266, 267, 268, 269, 270, 271, 272, 273, 274, 275, 276, 277, 278, 279, 280, 281,
    282, 283, 284, 285, 286, 287, 288, 289, 290, 291, 292, 293, 294, 295, 296, 297, 334, 0, 0,
    317, 318, 0, 0, 0, 323, 324, 0, 0, 0, 320, 321, 0, 0, 1, 317, 318, 0, 0, 1, 323, 324, 0, 0, 1,
    320, 321, 0, 0, 2, 317, 318, 0, 0, 2, 323, 324, 0, 0, 2, 320, 321, 0, 0, 3, 328, 328, 3, 0, 3,
    329, 329, 3, 0, 3, 317, 318, 3, 0, 3, 323, 324, 3, 0, 3, 320, 321, 3, 0, 4, 328, 328, 3, 0, 4,
    329, 329, 3, 0, 4, 317, 318, 3, 0, 4, 323, 324, 3, 0, 4, 320, 321, 3, 0, 0, 330, 0, 327,
};

static const uint8_t text[] =
    "^(?:\\/\\/+.*)comment.msdax^(?:\\/\\*)commentcomment.quote.msdax^(?:\\s+)white.msdax^(?:0[xX"
    "][0-9a-fA-F]*)number.msdax^(?:[$][+-]*\\d*(\\.\\d*)?)^(?:((\\d+(\\.\\d*)?)|(\\.\\d+))([eE]["
    "\\-+]?\\d+)?)^(?:N\")stringstring.msdax^(?:\")^(?:\\[)bracketedIdentifieridentifier.quote.ms"
    "dax^(?:')quotedIdentifier^(?:[;,.])delimiter.msdax^(?:[({})])^(?:[a-z_][a-zA-Z0-9_]*)keyword"
    ".msdaxvarreturnnotevaluatedatatableorderbystartatdefinemeasureascdescinbooleandoubleintegerd"
    "atetimecurrencyclosingbalancemonthclosingbalancequarterclosingbalanceyeardateadddatesbetween"
    "datesinperioddatesmtddatesqtddatesytdendofmonthendofquarterendofyearfirstdatefirstnonblankla"
    "stdatelastnonblanknextdaynextmonthnextquarternextyearopeningbalancemonthopeningbalancequarte"
    "ropeningbalanceyearparallelperiodpreviousdaypreviousmonthpreviousquarterpreviousyearsameperi"
    "odlastyearstartofmonthstartofquarterstartofyeartotalmtdtotalqtdtotalytdaddcolumnsaddmissingi"
    "temsallallexceptallnoblankrowallselectedcalculatecalculatetablecalendarcalendarautocrossfilt"
    "ercrossjoincurrentgroupdetailrowsdistinctearlierearliestexceptfilterfiltersgenerategeneratea"
    "llgroupbyignoreintersectisonorafterkeepfilterslookupvaluenaturalinnerjoinnaturalleftouterjoi"
    "nrelatedrelatedtablerolluprollupaddissubtotalrollupgrouprollupissubtotalrowsampleselectcolum"
    "nssubstitutewithindexsummarizesummarizecolumnstopntreatasunionuserelationshipvaluessumsumxpa"
    "thpathcontainspathitempathitemreversepathlengthaverageaverageaaveragexcountcountacountaxcoun"
    "tblankcountrowscountxdistinctcountdividegeomeangeomeanxmaxmaxamaxxmedianmedianxminminaminxpe"
    "rcentile.excpercentile.incpercentilex.excpercentilex.incproductproductxrank.eqrankxstdev.pst"
    "dev.sstdevx.pstdevx.svar.pvar.svarx.pvarx.sxirrxnpvdatedatediffdatevaluedayedateeomonthhourm"
    "inutemonthnowsecondtimetimevaluetodayweekdayweeknumyearyearfraccontainscontainsrowcustomdata"
    "errorhasonefilterhasonevalueisblankiscrossfilteredisemptyiserrorisevenisfilteredislogicalisn"
    "ontextisnumberisoddissubtotalistextusernameuserprincipalnameandfalseififerrororswitchtrueabs"
    "acosacoshacotacothasinasinhatanatanhbeta.distbeta.invceilingchisq.distchisq.dist.rtchisq.inv"
    "chisq.inv.rtcombincombinaconfidence.normconfidence.tcoscoshcotcothdegreesevenexpexpon.distfa"
    "ctfloorgcdintiso.ceilinglcmlnloglog10modmroundoddpermutpipoisson.distpowerquotientradiansran"
    "drandbetweenroundrounddownroundupsignsinsinhsqrtsqrtpitantanhtruncblankconcatenateconcatenat"
    "exexactfindfixedformatleftlenlowermidreplacereptrightsearchsubstitutetrimunicharunicodeupper"
    "valueidentifier.msdax^(?:[<>=!%&+\\-*/|~^])operator.msdaxrootwhitespacecomments^(?:[^*/]+)^("
    "?:\\*\\/)^(?:.)numbersstrings^(?:[^\"]+)^(?:\"\")complexIdentifiers^(?:[^\\]]+)^(?:]])^(?:])"
    "^(?:[^']+)^(?:'')[]delimiter.square.msdax{}delimiter.brackets.msdax()delimiter.parenthesis.m"
    "sdaxmsdax.msdax\"'.dax///**/(-?\\d*\\.\\d\\w*)|([^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\)\\-\\="
    "\\+\\[\\{\\]\\}\\\\\\|\\;\\:\\'\\\"\\,\\.\\<\\>\\/\\?\\s]+)daxtext/x-msdax";

const blk_grammar *blk_grammar_msdax(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
