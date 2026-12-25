// The grammar of clojure, of monaco-editor 0.57.0, with the changes of oracle/own/mends.mjs.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 2, 719, 5, 20, 26, 5, 3, 3, 4, 668, 1, 17, 0, 4, 708, 709, 690, 0, 0, 714, 0, 0, 0, 1, 0,
    0, 0, 0, 0, 0, 0, 0, 11, 9, 9, 11, 16, 7, 152, 10, 135, 10, 6, 15, 15, 33, 10, 13, 8, 216, 12,
    7, 11, 1, 5, 3, 2, 2, 13, 12, 3, 5, 5, 4, 5, 3, 3, 1, 2, 2, 2, 2, 7, 23, 8, 17, 19, 15, 14,
    18, 14, 24, 2, 5, 6, 18, 11, 4, 14, 4, 5, 11, 14, 13, 12, 22, 16, 11, 17, 13, 15, 16, 25, 20,
    20, 1, 2, 1, 2, 2, 3, 12, 10, 5, 9, 8, 18, 14, 2, 1, 1, 2, 1, 2, 1, 2, 10, 4, 22, 14, 8, 6,
    13, 9, 5, 11, 12, 4, 7, 5, 6, 5, 11, 14, 4, 9, 3, 4, 5, 7, 9, 4, 4, 12, 9, 9, 11, 10, 8, 9,
    10, 6, 5, 6, 8, 12, 4, 5, 9, 6, 5, 4, 6, 6, 10, 7, 7, 11, 9, 8, 7, 6, 7, 14, 15, 8, 7, 7, 13,
    8, 8, 8, 9, 6, 13, 7, 4, 10, 5, 6, 4, 4, 3, 4, 10, 18, 16, 5, 5, 5, 12, 12, 10, 11, 10, 10,
    12, 5, 6, 18, 15, 5, 7, 4, 10, 7, 16, 7, 10, 10, 6, 4, 6, 7, 5, 4, 5, 4, 10, 15, 9, 5, 8, 9,
    13, 5, 3, 4, 8, 7, 6, 20, 9, 12, 8, 9, 8, 4, 5, 7, 11, 9, 9, 7, 5, 6, 7, 11, 5, 6, 11, 11, 4,
    5, 6, 7, 8, 9, 5, 5, 5, 6, 7, 4, 6, 12, 7, 7, 4, 9, 10, 8, 5, 6, 6, 14, 15, 13, 10, 4, 5, 10,
    6, 7, 7, 6, 15, 11, 9, 8, 6, 6, 8, 6, 7, 4, 12, 7, 18, 20, 8, 5, 7, 5, 11, 6, 6, 5, 2, 3, 5,
    4, 3, 5, 6, 11, 6, 11, 13, 17, 12, 7, 9, 13, 6, 3, 6, 10, 15, 19, 13, 8, 9, 4, 12, 8, 17, 8,
    19, 6, 10, 8, 6, 6, 7, 4, 6, 5, 3, 4, 8, 10, 7, 8, 5, 9, 3, 9, 4, 8, 10, 6, 9, 4, 10, 4, 3, 4,
    7, 12, 4, 4, 12, 3, 4, 7, 8, 4, 8, 8, 3, 5, 8, 4, 5, 5, 4, 9, 11, 11, 11, 7, 4, 10, 5, 4, 11,
    13, 10, 14, 3, 10, 11, 4, 6, 4, 3, 7, 5, 7, 5, 10, 4, 10, 7, 3, 7, 19, 3, 5, 4, 9, 15, 8, 8,
    4, 7, 4, 6, 4, 5, 3, 8, 9, 10, 4, 2, 10, 10, 10, 6, 7, 10, 9, 10, 10, 8, 3, 7, 7, 3, 7, 9, 12,
    4, 2, 7, 7, 9, 13, 12, 6, 4, 11, 4, 3, 4, 19, 8, 4, 2, 6, 13, 7, 21, 5, 10, 9, 12, 12, 9, 6,
    7, 11, 3, 7, 7, 5, 21, 14, 10, 11, 20, 7, 16, 18, 17, 4, 4, 8, 8, 13, 5, 6, 9, 11, 7, 9, 10,
    10, 10, 6, 4, 9, 11, 18, 19, 9, 7, 6, 9, 7, 8, 10, 3, 17, 15, 15, 7, 5, 13, 5, 21, 3, 6, 18,
    13, 9, 12, 6, 10, 7, 9, 7, 6, 11, 11, 7, 4, 13, 13, 7, 11, 4, 7, 4, 10, 6, 11, 4, 8, 8, 3, 4,
    8, 5, 8, 11, 3, 24, 28, 18, 15, 14, 4, 5, 11, 6, 7, 15, 13, 15, 14, 5, 4, 6, 7, 7, 5, 4, 7,
    10, 13, 10, 13, 7, 15, 4, 8, 10, 3, 7, 6, 10, 4, 6, 6, 6, 5, 10, 6, 7, 4, 14, 15, 4, 9, 8, 10,
    4, 6, 13, 4, 8, 11, 10, 9, 9, 8, 5, 4, 13, 17, 14, 14, 13, 17, 20, 16, 15, 13, 17, 13, 14, 18,
    22, 16, 20, 23, 15, 18, 22, 8, 7, 16, 9, 24, 6, 9, 12, 4, 3, 5, 3, 4, 7, 7, 4, 9, 3, 6, 9, 7,
    9, 9, 7, 6, 4, 10, 8, 8, 9, 5, 13, 14, 11, 20, 15, 9, 9, 12, 14, 11, 14, 7, 5, 6, 4, 5, 3, 14,
    4, 10, 7, 7, 10, 6, 77, 17, 6, 1, 1, 20, 1, 1, 25, 1, 1, 19, 7, 4, 1, 5, 5, 4, 2, 85, 3, 4,
    14, 690, 0, 10, 691, 10, 3, 6, 13, 3, 695, 16, 1, 12, 17, 3, 1, 0, 0, 0, 3, 0, 0, 1, 5, 0, 0,
    2, 7, 0, 0, 3, 9, 0, 0, 4, 11, 0, 0, 5, 13, 0, 0, 6, 14, 0, 0, 7, 16, 0, 0, 8, 18, 0, 0, 9, 1,
    0, 0, 16, 3, 0, 0, 17, 5, 0, 0, 18, 692, 0, 0, 19, 693, 0, 0, 20, 694, 0, 0, 21, 11, 0, 0, 22,
    11, 0, 0, 23, 696, 0, 0, 24, 698, 0, 0, 25, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0,
    0, 1, 0, 4, 4, 6, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 1, 0, 10,
    4, 12, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 15, 0, 0, 0, 0, 0, 0, 0, 0, 17, 0, 0, 0,
    0, 0, 0, 3, 0, 5, 15, 0, 0, 0, 0, 0, 0, 0, 19, 0, 0, 0, 0, 0, 0, 0, 0, 21, 0, 0, 0, 0, 0, 0,
    0, 0, 21, 0, 0, 0, 0, 0, 0, 0, 0, 19, 0, 0, 0, 0, 0, 0, 0, 0, 689, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 1, 0, 4, 4, 6, 0, 0,
    0, 0, 1, 0, 4, 1, 0, 0, 0, 0, 0, 1, 0, 4, 2, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 1, 0,
    10, 4, 12, 0, 0, 0, 0, 1, 0, 10, 3, 0, 0, 0, 0, 0, 0, 0, 697, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0,
    0, 0, 0, 0, 0, UINT32_MAX, 6, 20, 10, UINT32_MAX, 4, 0, 11, UINT32_MAX, 4, 1, 12, UINT32_MAX,
    4, 2, 13, 0, 0, 0, 14, 0, 14, 14, 651, 665, 3, 699, 700, 701, 702, 703, 704, 705, 706, 707,
    708, 716, 717, 718, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39,
    40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62,
    63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85,
    86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106,
    107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125,
    126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144,
    145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163,
    164, 165, 166, 167, 168, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182,
    183, 184, 185, 186, 187, 188, 189, 190, 6, 191, 192, 193, 194, 195, 196, 197, 198, 199, 200,
    201, 202, 203, 204, 205, 206, 207, 208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218, 219,
    220, 221, 222, 223, 224, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 238,
    239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256, 257,
    258, 259, 260, 261, 262, 263, 264, 265, 266, 267, 268, 269, 270, 271, 272, 273, 274, 275, 276,
    277, 278, 279, 280, 281, 282, 283, 284, 285, 286, 287, 288, 289, 290, 291, 292, 293, 294, 295,
    296, 297, 298, 299, 300, 301, 302, 303, 304, 305, 306, 307, 308, 309, 310, 311, 312, 313, 314,
    315, 316, 317, 318, 319, 320, 321, 322, 323, 324, 325, 326, 327, 328, 329, 330, 331, 332, 333,
    334, 335, 336, 337, 338, 339, 340, 341, 342, 343, 344, 345, 346, 347, 348, 349, 350, 351, 352,
    353, 354, 355, 356, 357, 358, 359, 360, 361, 362, 363, 364, 365, 366, 367, 368, 369, 370, 371,
    372, 373, 374, 375, 376, 377, 378, 379, 380, 381, 382, 383, 384, 385, 386, 387, 388, 389, 390,
    391, 392, 393, 394, 395, 396, 397, 398, 399, 400, 401, 402, 403, 404, 405, 406, 407, 408, 409,
    410, 411, 412, 413, 414, 415, 416, 417, 418, 419, 420, 421, 422, 423, 424, 425, 426, 427, 428,
    429, 430, 431, 432, 433, 434, 435, 436, 437, 438, 439, 440, 441, 442, 443, 444, 445, 446, 447,
    448, 449, 450, 451, 452, 453, 454, 455, 456, 457, 458, 459, 460, 461, 462, 463, 464, 465, 466,
    467, 468, 469, 470, 471, 472, 473, 474, 475, 476, 477, 478, 479, 480, 481, 482, 483, 484, 485,
    486, 487, 488, 489, 490, 491, 492, 493, 494, 495, 496, 497, 498, 499, 500, 501, 502, 503, 504,
    505, 506, 507, 508, 509, 510, 511, 512, 513, 514, 515, 516, 517, 518, 519, 520, 521, 522, 523,
    524, 525, 526, 527, 528, 529, 530, 531, 532, 533, 534, 535, 536, 537, 538, 539, 540, 541, 542,
    543, 544, 545, 546, 547, 548, 549, 550, 551, 552, 553, 554, 555, 556, 557, 558, 559, 560, 561,
    562, 563, 564, 565, 566, 567, 568, 569, 570, 571, 572, 573, 574, 575, 576, 577, 578, 579, 580,
    581, 582, 583, 584, 585, 586, 587, 588, 589, 590, 591, 592, 593, 594, 595, 596, 597, 598, 599,
    600, 601, 602, 603, 604, 605, 606, 607, 608, 609, 610, 611, 612, 613, 614, 615, 616, 617, 618,
    619, 620, 621, 622, 623, 624, 625, 626, 627, 628, 629, 630, 631, 632, 633, 634, 635, 636, 637,
    638, 639, 640, 641, 642, 643, 644, 645, 646, 647, 648, 649, 650, 651, 652, 653, 654, 655, 656,
    657, 658, 659, 660, 661, 662, 663, 664, 665, 666, 667, 668, 669, 670, 671, 672, 673, 674, 675,
    676, 677, 678, 679, 680, 681, 682, 683, 684, 685, 686, 687, 688, 715, 0, 0, 699, 700, 0, 0, 0,
    702, 703, 0, 0, 0, 705, 706, 0, 0, 1, 699, 700, 0, 0, 1, 702, 703, 0, 0, 1, 705, 706, 0, 0, 2,
    699, 700, 0, 0, 2, 702, 703, 0, 0, 2, 705, 706, 0, 0, 3, 699, 700, 0, 0, 3, 710, 710, 0, 0, 3,
    702, 703, 0, 0, 3, 705, 706, 0, 0, 4, 699, 700, 0, 0, 4, 710, 710, 0, 0, 4, 702, 703, 0, 0, 4,
    705, 706, 0, 0, 0, 709, 0, 711, 0, 712, 0, 713,
};

static const uint8_t text[] =
    "^(?:[\\s,]+)white.clj^(?:;.*$)comment.clj^(?:\\(comment\\b)comment^(?:(?:^(?:[+\\-]?\\d+(?:("
    "?:N|(?:[eE][+\\-]?\\d+))|(?:\\.?\\d*(?:M|(?:[eE][+\\-]?\\d+))?)|\\/\\d+|[xX][0-9a-fA-F]+|r[0"
    "-9a-zA-Z]+)?(?=[\\\\\\[\\]\\s\"#'(),;@^`{}~]|$))))number.clj^(?:(?:^(?:\\\\(?:backspace|form"
    "feed|newline|return|space|tab|o[0-7]{3}|u[0-9A-Fa-f]{4}|x[0-9A-Fa-f]{4}|.)?(?=[\\\\\\[\\]\\s"
    "\"(),;@^`{}~]|$))))string.clj^(?:\")multiLineString^(?:[()\\[\\]{}])^(?:\\/#\"(?:\\.|(?:\")|"
    "[^\"\\n])*\"\\/g)regexp.clj^(?:[#'@^`~])meta.clj^(?:(?:^(?:(?:[^\\\\\\/\\[\\]\\d\\s\"#'(),;@"
    "^`{}~][^\\\\\\[\\]\\s\"(),;@^`{}~]*(?:\\.[^\\\\\\/\\[\\]\\d\\s\"#'(),;@^`{}~][^\\\\\\[\\]\\s"
    "\"(),;@^`{}~]*)*\\/)?(?:\\/|[^\\\\\\/\\[\\]\\d\\s\"#'(),;@^`{}~][^\\\\\\[\\]\\s\"(),;@^`{}~]"
    "*)*(?=[\\\\\\[\\]\\s\"(),;@^`{}~]|$))))constant.clj^^:.+$$keyword.clj.catchdefdoifmonitor-en"
    "termonitor-exitnewquoterecurset!throwtryvar**'*1*2*3*agent**allow-unresolved-vars**assert**c"
    "lojure-version**command-line-args**compile-files**compile-path**compiler-options**data-reade"
    "rs**default-data-reader-fn**e*err**file**flush-on-newline**fn-loader**in**math-context**ns**"
    "out**print-dup**print-length**print-level**print-meta**print-namespace-maps**print-readably*"
    "*read-eval**reader-resolver**source-path**suppress-read**unchecked-math**use-context-classlo"
    "ader**verbose-defrecords**warn-on-reflection*++'--'->->>->arraychunk->eduction->vec->vecnode"
    "->vecseq-cache-protocol-fn-reset-methods../<<====>>=empty-nodeinststacktraceelement->vecthro"
    "wable->mapaccessoracloneadd-classpathadd-watchagentagent-erroragent-errorsagetalengthaliasal"
    "l-nsalteralter-meta!alter-var-rootamapancestorsandany?applyareducearray-mapas->asetaset-bool"
    "eanaset-byteaset-charaset-doubleaset-floataset-intaset-longaset-shortassertassocassoc!assoc-"
    "inassociative?atomawaitawait-forawait1basesbeanbigdecbigintbigintegerbindingbit-andbit-and-n"
    "otbit-clearbit-flipbit-notbit-orbit-setbit-shift-leftbit-shift-rightbit-testbit-xorbooleanbo"
    "olean-arrayboolean?booleansbound-fnbound-fn*bound?bounded-countbutlastbytebyte-arraybytesbyt"
    "es?casecastcatcharchar-arraychar-escape-stringchar-name-stringchar?charschunkchunk-appendchu"
    "nk-bufferchunk-conschunk-firstchunk-nextchunk-restchunked-seq?classclass?clear-agent-errorsc"
    "lojure-versioncoll?commutecompcomparatorcomparecompare-and-set!compilecomplementcompletingco"
    "ncatcondcond->cond->>condpconjconj!consconstantlyconstruct-proxycontains?countcounted?create"
    "-nscreate-structcycledecdec'decimal?declarededupedefault-data-readersdefinlinedefinterfacede"
    "fmacrodefmethoddefmultidefndefn-defoncedefprotocoldefrecorddefstructdeftypedelaydelay?delive"
    "rdenominatorderefderivedescendantsdestructuredisjdisj!dissocdissoc!distinctdistinct?doalldor"
    "undoseqdosyncdotimesdotodoubledouble-arraydouble?doublesdropdrop-lastdrop-whileeductionempty"
    "empty?ensureensure-reducedenumeration-seqerror-handlererror-modeevaleven?every-predevery?ex-"
    "dataex-infoextendextend-protocolextend-typeextendersextends?false?ffirstfile-seqfilterfilter"
    "vfindfind-keywordfind-nsfind-protocol-implfind-protocol-methodfind-varfirstflattenfloatfloat"
    "-arrayfloat?floatsflushfnfn?fnextfnilforforceformatfrequenciesfuturefuture-callfuture-cancel"
    "future-cancelled?future-done?future?gen-classgen-interfacegensymgetget-inget-methodget-proxy"
    "-classget-thread-bindingsget-validatorgroup-byhalt-whenhashhash-combinehash-maphash-ordered-"
    "collhash-sethash-unordered-collident?identical?identityif-letif-notif-someifn?importin-nsinc"
    "inc'indexed?init-proxyinst-msinst-ms*inst?instance?intint-arrayint?integer?interleaveinterni"
    "nterposeintointo-arrayintsio!isa?iterateiterator-seqjuxtkeepkeep-indexedkeykeyskeywordkeywor"
    "d?lastlazy-catlazy-seqletletfnline-seqlistlist*list?loadload-fileload-readerload-stringloade"
    "d-libslockinglonglong-arraylongsloopmacroexpandmacroexpand-1make-arraymake-hierarchymapmap-e"
    "ntry?map-indexedmap?mapcatmapvmaxmax-keymemfnmemoizemergemerge-withmetamethod-sigmethodsminm"
    "in-keymix-collection-hashmodmungenamenamespacenamespace-mungenat-int?neg-int?neg?newlinenext"
    "nfirstnil?nnextnotnot-any?not-emptynot-every?not=nsns-aliasesns-importsns-internsns-mapns-na"
    "mens-publicsns-refersns-resolvens-unaliasns-unmapnthnthnextnthrestnumnumber?numeratorobject-"
    "arrayodd?orparentspartialpartitionpartition-allpartition-bypcallspeekpersistent!pmappoppop!p"
    "op-thread-bindingspos-int?pos?prpr-strprefer-methodprefersprimitives-classnamesprintprint-ct"
    "orprint-dupprint-methodprint-simpleprint-strprintfprintlnprintln-strprnprn-strpromiseproxypr"
    "oxy-call-with-superproxy-mappingsproxy-nameproxy-superpush-thread-bindingspvaluesqualified-i"
    "dent?qualified-keyword?qualified-symbol?quotrandrand-intrand-nthrandom-samplerangeratio?rati"
    "onal?rationalizere-findre-groupsre-matcherre-matchesre-patternre-seqreadread-lineread-string"
    "reader-conditionalreader-conditional?realized?record?reducereduce-kvreducedreduced?reduction"
    "srefref-history-countref-max-historyref-min-historyref-setreferrefer-clojurereifyrelease-pen"
    "ding-sendsremremoveremove-all-methodsremove-methodremove-nsremove-watchrepeatrepeatedlyrepla"
    "cereplicaterequirereset!reset-meta!reset-vals!resolverestrestart-agentresultset-seqreversere"
    "versible?rseqrsubseqrun!satisfies?secondselect-keyssendsend-offsend-viaseqseq?seqable?seques"
    "equencesequential?setset-agent-send-executor!set-agent-send-off-executor!set-error-handler!s"
    "et-error-mode!set-validator!set?shortshort-arrayshortsshuffleshutdown-agentssimple-ident?sim"
    "ple-keyword?simple-symbol?slurpsomesome->some->>some-fnsome?sortsort-bysorted-mapsorted-map-"
    "bysorted-setsorted-set-bysorted?special-symbol?spitsplit-atsplit-withstrstring?structstruct-"
    "mapsubssubseqsubvecsupersswap!swap-vals!symbolsymbol?synctagged-literaltagged-literal?taketa"
    "ke-lasttake-nthtake-whiletestthe-nsthread-bound?timeto-arrayto-array-2dtrampolinetransducetr"
    "ansienttree-seqtrue?typeunchecked-addunchecked-add-intunchecked-byteunchecked-charunchecked-"
    "decunchecked-dec-intunchecked-divide-intunchecked-doubleunchecked-floatunchecked-incunchecke"
    "d-inc-intunchecked-intunchecked-longunchecked-multiplyunchecked-multiply-intunchecked-negate"
    "unchecked-negate-intunchecked-remainder-intunchecked-shortunchecked-subtractunchecked-subtra"
    "ct-intunderiveunquoteunquote-splicingunreducedunsigned-bit-shift-rightupdateupdate-inupdate-"
    "proxyuri?useuuid?valvalsvar-getvar-setvar?vary-metavecvectorvector-ofvector?volatile!volatil"
    "e?vreset!vswap!whenwhen-firstwhen-letwhen-notwhen-somewhilewith-bindingswith-bindings*with-i"
    "n-strwith-loading-contextwith-local-varswith-metawith-openwith-out-strwith-precisionwith-red"
    "efswith-redefs-fnxml-seqzero?zipmaptruefalsenilidentifier.cljrootwhitespace^(?:\\()^(?:\\))^"
    "(?:[^()])string^(?:(?:^\\\\(?:[\"'\\\\bfnrt]|x[0-9A-Fa-f]{1,4}|u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{"
    "8})))string.escape.clj^(?:.)[]delimiter.square.clj()delimiter.parenthesis.clj{}delimiter.cur"
    "ly.cljclojure.clj\".cljs.cljc.edn;;(-?\\d*\\.\\d\\w*)|([^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\"
    ")\\-\\=\\+\\[\\{\\]\\}\\\\\\|\\;\\:\\'\\\"\\,\\.\\<\\>\\/\\?\\s]+)cljcljstext/x-clojure";

const blk_grammar *blk_grammar_clojure(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
