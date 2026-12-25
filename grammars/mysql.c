// The grammar of mysql, of monaco-editor 0.57.0, with the changes of oracle/own/mends.mjs.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 2, 778, 11, 41, 47, 5, 4, 2, 2, 763, 1, 19, 0, 0, 767, 768, 742, 0, 0, 773, 774, 775, 0, 1,
    0, 0, 0, 0, 0, 0, 0, 0, 10, 11, 9, 9, 7, 17, 8, 9, 22, 10, 24, 44, 6, 6, 10, 6, 12, 17, 6, 16,
    20, 10, 13, 9, 11, 12, 3, 7, 2, 4, 3, 2, 2, 4, 9, 5, 5, 4, 4, 5, 5, 14, 3, 4, 7, 7, 11, 11, 9,
    4, 8, 5, 5, 4, 6, 5, 18, 17, 18, 15, 17, 4, 5, 3, 9, 3, 7, 9, 10, 6, 7, 6, 4, 4, 7, 8, 4, 11,
    16, 7, 8, 12, 9, 8, 6, 9, 13, 8, 4, 7, 10, 10, 3, 3, 5, 5, 26, 25, 20, 13, 7, 9, 7, 12, 12,
    12, 17, 12, 7, 8, 4, 8, 11, 8, 8, 3, 7, 10, 9, 9, 6, 7, 7, 11, 11, 10, 9, 8, 8, 3, 6, 7, 8, 8,
    6, 3, 10, 12, 7, 12, 5, 11, 11, 5, 6, 12, 16, 10, 11, 9, 13, 9, 13, 11, 11, 16, 14, 16, 26,
    15, 25, 18, 9, 12, 12, 16, 11, 15, 10, 8, 7, 8, 12, 8, 11, 13, 3, 4, 11, 2, 6, 9, 9, 10, 10,
    6, 5, 13, 10, 8, 12, 7, 14, 14, 7, 12, 7, 8, 7, 6, 8, 11, 10, 17, 17, 13, 13, 18, 10, 12, 11,
    9, 11, 10, 16, 19, 11, 14, 13, 11, 10, 11, 12, 17, 29, 11, 8, 17, 17, 10, 9, 12, 10, 3, 8, 14,
    10, 5, 4, 5, 6, 12, 18, 11, 17, 10, 2, 9, 9, 14, 6, 3, 5, 4, 5, 4, 5, 8, 8, 8, 10, 10, 8, 16,
    8, 15, 3, 11, 12, 9, 11, 8, 9, 13, 11, 10, 9, 3, 9, 11, 3, 3, 6, 13, 23, 12, 22, 3, 5, 9, 14,
    18, 13, 17, 13, 20, 12, 19, 15, 10, 12, 10, 6, 3, 9, 5, 6, 13, 16, 9, 3, 12, 12, 3, 8, 8, 12,
    10, 11, 2, 5, 13, 12, 6, 12, 15, 11, 14, 7, 8, 3, 5, 20, 12, 17, 7, 5, 7, 4, 12, 4, 12, 11,
    14, 17, 12, 6, 7, 7, 13, 5, 9, 10, 4, 5, 6, 11, 6, 12, 4, 3, 4, 4, 3, 5, 7, 15, 5, 4, 4, 7,
    11, 8, 12, 9, 8, 9, 18, 11, 10, 11, 13, 10, 13, 12, 11, 11, 18, 11, 11, 9, 15, 18, 10, 19, 29,
    18, 18, 28, 12, 15, 18, 15, 19, 14, 18, 20, 16, 15, 13, 11, 10, 11, 10, 17, 9, 15, 21, 14, 20,
    23, 24, 18, 12, 15, 16, 26, 15, 25, 17, 21, 16, 20, 16, 23, 15, 22, 16, 18, 19, 12, 11, 18,
    19, 16, 15, 9, 15, 18, 14, 17, 11, 7, 13, 9, 16, 10, 12, 8, 11, 9, 4, 4, 10, 16, 21, 3, 6, 10,
    11, 11, 6, 7, 6, 9, 15, 7, 3, 7, 11, 3, 4, 11, 11, 8, 9, 12, 13, 9, 7, 10, 7, 4, 8, 5, 10, 19,
    5, 14, 9, 5, 4, 8, 8, 13, 4, 10, 11, 26, 6, 7, 8, 8, 7, 26, 33, 4, 7, 10, 13, 6, 1, 1, 4, 8,
    11, 10, 3, 3, 5, 7, 2, 3, 10, 6, 6, 6, 4, 4, 2, 4, 7, 4, 6, 9, 5, 7, 6, 9, 10, 8, 6, 5, 4, 6,
    9, 8, 15, 10, 10, 3, 7, 7, 7, 6, 4, 8, 13, 8, 11, 3, 6, 4, 4, 4, 4, 6, 5, 8, 7, 6, 6, 4, 7, 5,
    5, 5, 6, 6, 3, 5, 7, 4, 8, 8, 9, 3, 5, 5, 6, 6, 13, 16, 11, 11, 6, 5, 6, 5, 11, 3, 4, 4, 4, 4,
    4, 7, 4, 14, 15, 7, 3, 4, 4, 7, 7, 5, 5, 6, 5, 4, 4, 4, 8, 8, 4, 12, 11, 29, 5, 8, 10, 9, 10,
    9, 18, 13, 8, 7, 18, 7, 2, 2, 8, 15, 6, 10, 5, 3, 7, 4, 9, 9, 7, 9, 5, 5, 4, 5, 10, 4, 9, 10,
    6, 7, 6, 7, 8, 8, 6, 6, 5, 3, 4, 7, 18, 6, 9, 9, 3, 4, 6, 8, 7, 8, 3, 12, 8, 10, 14, 19, 16,
    3, 8, 6, 13, 6, 5, 10, 4, 8, 7, 8, 2, 8, 7, 4, 4, 6, 6, 8, 6, 5, 3, 5, 9, 7, 12, 7, 7, 4, 5,
    5, 6, 4, 5, 3, 10, 8, 14, 21, 4, 10, 8, 11, 9, 6, 7, 7, 8, 8, 12, 7, 7, 12, 7, 18, 10, 7, 6,
    1, 1, 20, 1, 1, 25, 5, 4, 1, 1, 1, 1, 2, 2, 2, 85, 12, 742, 0, 14, 743, 14, 1, 744, 15, 3, 5,
    18, 3, 748, 21, 3, 749, 24, 2, 14, 26, 6, 17, 32, 5, 757, 37, 1, 20, 38, 3, 760, 41, 0, 1, 0,
    0, 0, 3, 0, 0, 1, 4, 0, 0, 2, 7, 0, 0, 3, 9, 0, 0, 4, 11, 0, 0, 5, 12, 0, 0, 6, 13, 0, 0, 7,
    16, 0, 0, 8, 19, 0, 0, 9, 22, 0, 0, 10, 24, 0, 0, 11, 25, 0, 0, 12, 741, 0, 0, 19, 7, 0, 0,
    20, 1, 0, 0, 21, 3, 0, 0, 22, 4, 0, 0, 23, 745, 0, 0, 24, 746, 0, 0, 25, 747, 0, 0, 26, 9, 0,
    0, 27, 11, 0, 0, 28, 12, 0, 0, 29, 13, 0, 0, 30, 16, 0, 0, 31, 750, 0, 0, 32, 751, 0, 0, 33,
    752, 0, 0, 34, 753, 0, 0, 35, 754, 0, 0, 36, 13, 0, 0, 37, 751, 0, 0, 38, 755, 0, 0, 39, 753,
    0, 0, 40, 756, 0, 0, 41, 16, 0, 0, 42, 19, 0, 0, 43, 758, 0, 0, 44, 759, 0, 0, 45, 19, 0, 0,
    46, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 1, 0, 6, 4, 5, 0, 0, 0, 0, 0, 0, 8,
    0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0,
    0, 0, 0, 1, 0, 15, 4, 14, 0, 0, 0, 0, 1, 0, 18, 4, 17, 0, 0, 0, 0, 1, 0, 21, 4, 20, 0, 0, 0,
    0, 0, 0, 23, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 3, 0, 5, 18, 0, 0, 0, 0, 0, 0, 0,
    26, 0, 0, 0, 0, 0, 0, 0, 0, 42, 0, 0, 0, 0, 0, 0, 0, 0, 42, 0, 0, 0, 0, 0, 0, 0, 0, 526, 0, 0,
    0, 0, 0, 0, 0, 0, 740, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 26, 0, 0, 0, 0, 0,
    0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 1, 0, 6,
    4, 5, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 1, 0, 6, 2, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0,
    0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 1,
    0, 15, 4, 14, 0, 0, 0, 0, 1, 0, 18, 4, 17, 0, 0, 0, 0, 0, 0, 15, 0, 0, 0, 0, 0, 0, 0, 0, 15,
    0, 0, 0, 0, 0, 0, 0, 0, 15, 0, 0, 0, 0, 0, 0, 0, 0, 15, 0, 0, 0, 0, 0, 0, 0, 0, 15, 0, 0, 0,
    0, 0, 0, 1, 0, 15, 2, 0, 0, 0, 0, 0, 0, 0, 18, 0, 0, 0, 0, 0, 0, 0, 0, 18, 0, 0, 0, 0, 0, 0,
    0, 0, 18, 0, 0, 0, 0, 0, 0, 0, 0, 18, 0, 0, 0, 0, 0, 0, 1, 0, 18, 2, 0, 0, 0, 0, 0, 1, 0, 21,
    4, 20, 0, 0, 0, 0, 0, 0, 740, 0, 0, 0, 0, 0, 0, 0, 0, 740, 0, 0, 0, 0, 0, 0, 1, 0, 21, 2, 0,
    0, 0, 0, 0, UINT32_MAX, 4, 0, 13, UINT32_MAX, 4, 1, 14, UINT32_MAX, 4, 2, 15, UINT32_MAX, 4,
    3, 16, 0, 0, 0, 17, 0, 15, 15, 0, 15, 487, 502, 261, 761, 762, 763, 764, 765, 766, 767, 777,
    27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 43, 44, 45, 46, 47, 48, 49, 50,
    51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 62, 64, 65, 66, 67, 68, 69, 70, 71, 72,
    73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95,
    96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114,
    115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133,
    134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 151, 152,
    153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171,
    172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190,
    191, 192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209,
    210, 211, 212, 213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 223, 224, 225, 226, 227, 228,
    229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239, 240, 39, 241, 242, 243, 244, 245, 246,
    247, 248, 249, 250, 251, 252, 253, 254, 255, 256, 257, 258, 259, 260, 261, 262, 263, 264, 265,
    266, 267, 268, 269, 270, 271, 272, 273, 274, 275, 276, 277, 278, 279, 280, 281, 282, 283, 284,
    285, 286, 287, 288, 289, 290, 291, 292, 293, 294, 295, 296, 297, 298, 299, 300, 301, 302, 303,
    304, 305, 306, 307, 308, 309, 310, 311, 312, 313, 314, 315, 316, 317, 318, 319, 320, 321, 322,
    323, 324, 325, 326, 327, 328, 329, 330, 331, 332, 333, 334, 335, 336, 337, 338, 339, 340, 341,
    342, 343, 344, 344, 345, 346, 347, 348, 349, 41, 350, 351, 352, 353, 354, 355, 356, 357, 358,
    359, 360, 361, 362, 363, 364, 365, 366, 367, 368, 369, 370, 371, 372, 373, 374, 375, 376, 377,
    378, 379, 380, 381, 382, 383, 384, 385, 386, 387, 388, 389, 390, 391, 392, 393, 394, 395, 396,
    397, 398, 399, 400, 401, 402, 403, 404, 405, 406, 407, 408, 409, 410, 411, 412, 413, 414, 415,
    416, 417, 418, 419, 420, 421, 422, 423, 424, 425, 426, 427, 428, 429, 430, 431, 432, 433, 434,
    435, 436, 437, 438, 439, 440, 441, 442, 443, 444, 445, 446, 447, 448, 449, 450, 451, 452, 453,
    454, 455, 456, 457, 458, 459, 460, 461, 462, 463, 464, 465, 466, 467, 468, 469, 470, 471, 472,
    473, 474, 475, 476, 477, 478, 479, 480, 481, 482, 483, 484, 485, 486, 487, 488, 489, 490, 491,
    492, 493, 494, 495, 496, 497, 498, 499, 500, 501, 502, 503, 504, 505, 506, 507, 508, 509, 510,
    511, 512, 513, 514, 515, 516, 517, 518, 519, 520, 521, 522, 523, 524, 525, 527, 528, 529, 530,
    531, 27, 532, 533, 534, 535, 28, 536, 537, 538, 539, 540, 541, 542, 543, 544, 77, 545, 546,
    547, 548, 549, 550, 551, 90, 552, 553, 554, 102, 104, 106, 107, 108, 555, 110, 556, 557, 558,
    559, 560, 561, 562, 563, 122, 564, 565, 126, 566, 567, 568, 569, 570, 571, 572, 573, 574, 575,
    576, 577, 578, 579, 580, 581, 582, 583, 584, 585, 586, 143, 587, 588, 589, 590, 591, 592, 593,
    594, 595, 596, 597, 598, 599, 174, 600, 601, 602, 603, 604, 605, 180, 606, 29, 607, 608, 37,
    609, 610, 186, 611, 612, 613, 614, 615, 616, 617, 190, 618, 619, 620, 33, 621, 38, 230, 622,
    623, 624, 234, 237, 625, 239, 626, 627, 39, 30, 628, 629, 630, 631, 249, 250, 632, 633, 634,
    635, 636, 637, 638, 639, 640, 641, 642, 643, 644, 645, 646, 647, 288, 648, 649, 31, 650, 305,
    306, 34, 651, 652, 653, 654, 655, 656, 657, 32, 658, 659, 40, 660, 661, 662, 317, 663, 664,
    665, 666, 667, 341, 668, 669, 670, 671, 672, 673, 674, 675, 676, 347, 348, 677, 678, 679, 680,
    681, 41, 682, 683, 684, 353, 356, 685, 686, 687, 688, 689, 690, 691, 692, 693, 694, 695, 696,
    697, 698, 699, 700, 701, 702, 703, 704, 705, 706, 707, 708, 709, 710, 711, 712, 713, 714, 715,
    716, 717, 718, 36, 719, 720, 721, 722, 723, 724, 725, 503, 504, 505, 510, 726, 727, 728, 729,
    730, 731, 732, 733, 734, 735, 736, 737, 738, 739, 776, 0, 0, 769, 770, 0, 0, 0, 761, 762, 0,
    0, 0, 764, 765, 0, 0, 1, 769, 770, 0, 0, 1, 761, 762, 0, 0, 1, 764, 765, 0, 0, 2, 769, 770, 0,
    0, 2, 761, 762, 0, 0, 2, 764, 765, 0, 0, 3, 769, 770, 0, 0, 3, 761, 762, 0, 0, 3, 764, 765, 0,
    0, 3, 771, 771, 0, 0, 3, 772, 772, 0, 0, 4, 769, 770, 0, 0, 4, 761, 762, 0, 0, 4, 764, 765, 0,
    0, 4, 771, 771, 0, 0, 4, 772, 772, 0, 0,
};

static const uint8_t text[] =
    "^(?:--+.*)comment.sql^(?:#+.*)^(?:\\/\\*)commentcomment.quote.sql^(?:\\s+)white.sql^(?:0[xX]"
    "[0-9a-fA-F]*)number.sql^(?:[$][+-]*\\d*(\\.\\d*)?)^(?:((\\d+(\\.\\d*)?)|(\\.\\d+))([eE][\\-+"
    "]?\\d+)?)^(?:')stringstring.sql^(?:\")stringDoublestring.double.sql^(?:`)quotedIdentifieride"
    "ntifier.quote.sql^(?:[;,.])delimiter.sql^(?:[()])^(?:[\\w@]+)operator.sqlandbetweeninlikenot"
    "orisnullintersectunioninnerjoinleftouterrightpredefined.sqlabsacosadddateaddtimeaes_decrypta"
    "es_encryptany_valueareaasbinaryaswkbasciiasinastextaswktasymmetric_decryptasymmetric_derivea"
    "symmetric_encryptasymmetric_signasymmetric_verifyatanatan2avgbenchmarkbinbit_andbit_countbit"
    "_lengthbit_orbit_xorbuffercastceilceilingcentroidcharchar_lengthcharacter_lengthcharsetcoale"
    "scecoercibilitycollationcompressconcatconcat_wsconnection_idcontainsconvconvertconvert_tzcon"
    "vexhullcoscotcountcrc32create_asymmetric_priv_keycreate_asymmetric_pub_keycreate_dh_paramete"
    "rscreate_digestcrossescume_distcurdatecurrent_datecurrent_rolecurrent_timecurrent_timestampc"
    "urrent_usercurtimedatabasedatedate_adddate_formatdate_subdatediffdaydaynamedayofmonthdayofwe"
    "ekdayofyeardecodedefaultdegreesdes_decryptdes_encryptdense_rankdimensiondisjointdistanceelte"
    "ncodeencryptendpointenvelopeequalsexpexport_setexteriorringextractextractvaluefieldfind_in_s"
    "etfirst_valuefloorformatformat_bytesformat_pico_timefound_rowsfrom_base64from_daysfrom_unixt"
    "imegen_rangegen_rnd_emailgen_rnd_pangen_rnd_ssngen_rnd_us_phonegeomcollectiongeomcollfromtex"
    "tgeometrycollectionfromtextgeomcollfromwkbgeometrycollectionfromwkbgeometrycollectiongeometr"
    "yngeometrytypegeomfromtextgeometryfromtextgeomfromwkbgeometryfromwkbget_formatget_lockglengt"
    "hgreatestgroup_concatgroupinggtid_subsetgtid_subtracthexhouricu_versionififnullinet_atoninet"
    "_ntoainet6_atoninet6_ntoainsertinstrinteriorringnintersectsintervalis_free_lockis_ipv4is_ipv"
    "4_compatis_ipv4_mappedis_ipv6is_used_lockis_uuidisclosedisemptyisnullissimplejson_appendjson"
    "_arrayjson_array_appendjson_array_insertjson_arrayaggjson_containsjson_contains_pathjson_dep"
    "thjson_extractjson_insertjson_keysjson_lengthjson_mergejson_merge_patchjson_merge_preservejs"
    "on_objectjson_objectaggjson_overlapsjson_prettyjson_quotejson_removejson_replacejson_schema_"
    "validjson_schema_validation_reportjson_searchjson_setjson_storage_freejson_storage_sizejson_"
    "tablejson_typejson_unquotejson_validlaglast_daylast_insert_idlast_valuelcaseleadleastlengthl"
    "inefromtextlinestringfromtextlinefromwkblinestringfromwkblinestringlnload_filelocaltimelocal"
    "timestamplocateloglog10log2lowerlpadltrimmake_setmakedatemaketimemask_innermask_outermask_pa"
    "nmask_pan_relaxedmask_ssnmaster_pos_waitmaxmbrcontainsmbrcoveredbymbrcoversmbrdisjointmbrequ"
    "almbrequalsmbrintersectsmbroverlapsmbrtouchesmbrwithinmd5member ofmicrosecondmidminminutemli"
    "nefromtextmultilinestringfromtextmlinefromwkbmultilinestringfromwkbmodmonthmonthnamempointfr"
    "omtextmultipointfromtextmpointfromwkbmultipointfromwkbmpolyfromtextmultipolygonfromtextmpoly"
    "fromwkbmultipolygonfromwkbmultilinestringmultipointmultipolygonname_constnot innownth_valuen"
    "tilenullifnumgeometriesnuminteriorringsnumpointsoctoctet_lengthold_passwordordoverlapspasswo"
    "rdpercent_rankperiod_addperiod_diffpipointpointfromtextpointfromwkbpointnpolyfromtextpolygon"
    "fromtextpolyfromwkbpolygonfromwkbpolygonpositionpowpowerps_current_thread_idps_thread_idproc"
    "edure analysequarterquoteradiansrandrandom_bytesrankregexp_instrregexp_likeregexp_replacerel"
    "ease_all_locksrelease_lockrepeatreplacereverseroles_graphmlroundrow_countrow_numberrpadrtrim"
    "schemasec_to_timesecondsession_usersha1shasha2signsinsleepsoundexsource_pos_waitspacesqrtsri"
    "dst_areast_asbinaryst_aswkbst_asgeojsonst_astextst_aswktst_bufferst_buffer_strategyst_centro"
    "idst_collectst_containsst_convexhullst_crossesst_differencest_dimensionst_disjointst_distanc"
    "est_distance_spherest_endpointst_envelopest_equalsst_exteriorringst_frechetdistancest_geohas"
    "hst_geomcollfromtextst_geometrycollectionfromtextst_geomcollfromtxtst_geomcollfromwkbst_geom"
    "etrycollectionfromwkbst_geometrynst_geometrytypest_geomfromgeojsonst_geomfromtextst_geometry"
    "fromtextst_geomfromwkbst_geometryfromwkbst_hausdorffdistancest_interiorringnst_intersections"
    "t_intersectsst_isclosedst_isemptyst_issimplest_isvalidst_latfromgeohashst_lengthst_linefromt"
    "extst_linestringfromtextst_linefromwkbst_linestringfromwkbst_lineinterpolatepointst_lineinte"
    "rpolatepointsst_longfromgeohashst_longitudest_makeenvelopest_mlinefromtextst_multilinestring"
    "fromtextst_mlinefromwkbst_multilinestringfromwkbst_mpointfromtextst_multipointfromtextst_mpo"
    "intfromwkbst_multipointfromwkbst_mpolyfromtextst_multipolygonfromtextst_mpolyfromwkbst_multi"
    "polygonfromwkbst_numgeometriesst_numinteriorringst_numinteriorringsst_numpointsst_overlapsst"
    "_pointatdistancest_pointfromgeohashst_pointfromtextst_pointfromwkbst_pointnst_polyfromtextst"
    "_polygonfromtextst_polyfromwkbst_polygonfromwkbst_simplifyst_sridst_startpointst_swapxyst_sy"
    "mdifferencest_touchesst_transformst_unionst_validatest_withinst_xst_ystartpointstatement_dig"
    "eststatement_digest_textstdstddevstddev_popstddev_sampstr_to_datestrcmpsubdatesubstrsubstrin"
    "gsubstring_indexsubtimesumsysdatesystem_usertantimetime_formattime_to_sectimedifftimestampti"
    "mestampaddtimestampdiffto_base64to_daysto_secondstouchestrimtruncateucaseuncompressuncompres"
    "sed_lengthunhexunix_timestampupdatexmlupperuserutc_dateutc_timeutc_timestampuuiduuid_shortuu"
    "id_to_binvalidate_password_strengthvaluesvar_popvar_sampvarianceversionwait_for_executed_gti"
    "d_setwait_until_sql_thread_after_gtidsweekweekdayweekofyearweight_stringwithinxyyearyearweek"
    "keyword.sqlaccessibleaddallalteranalyzeasascasensitivebeforebigintbinaryblobbothbycallcascad"
    "ecasechangecharactercheckcollatecolumnconditionconstraintcontinuecreatecrosscubecursordataba"
    "sesday_hourday_microsecondday_minuteday_seconddecdecimaldeclaredelayeddeletedescdescribedete"
    "rministicdistinctdistinctrowdivdoubledropdualeachelseelseifemptyenclosedescapedexceptexistse"
    "xitexplainfalsefetchfloatfloat4float8forforceforeignfromfulltextfunctiongeneratedgetgrantgro"
    "upgroupshavinghigh_priorityhour_microsecondhour_minutehour_secondignoreindexinfileinoutinsen"
    "sitiveintint1int2int3int4int8integerintoio_after_gtidsio_before_gtidsiteratekeykeyskilllater"
    "alleadingleavelimitlinearlinesloadlocklonglongbloblongtextlooplow_prioritymaster_bindmaster_"
    "ssl_verify_server_certmatchmaxvaluemediumblobmediumintmediumtextmiddleintminute_microsecondm"
    "inute_secondmodifiesnaturalno_write_to_binlognumericofonoptimizeoptimizer_costsoptionoptiona"
    "llyorderoutoutfileoverpartitionprecisionprimaryprocedurepurgerangereadreadsread_writerealrec"
    "ursivereferencesregexpreleaserenamerequireresignalrestrictreturnrevokerlikerowrowsschemassec"
    "ond_microsecondselectsensitiveseparatorsetshowsignalsmallintspatialspecificsqlsqlexceptionsq"
    "lstatesqlwarningsql_big_resultsql_calc_found_rowssql_small_resultsslstartingstoredstraight_j"
    "oinsystemtableterminatedthentinyblobtinyinttinytexttotrailingtriggertrueundouniqueunlockunsi"
    "gnedupdateusageuseusingvarbinaryvarcharvarcharactervaryingvirtualwhenwherewhilewindowwithwri"
    "texoryear_monthzerofillidentifier.sql^(?:[<>=!%&+\\-*/|~^])rootwhitespacecomments^(?:[^*/]+)"
    "^(?:\\*\\/)^(?:.)numbersstrings^(?:\\\\')^(?:\\\\.)^(?:[^\\\\']+)^(?:\\\\)^(?:'')^(?:[^\\\\"
    "\"]+)^(?:\"\")complexIdentifiers^(?:[^`]+)^(?:``)scopes[]delimiter.square.sql()delimiter.par"
    "enthesis.sqlmysql.sql{}\"'--/**/(-?\\d*\\.\\d\\w*)|([^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\)\\"
    "-\\=\\+\\[\\{\\]\\}\\\\\\|\\;\\:\\'\\\"\\,\\.\\<\\>\\/\\?\\s]+)text/x-mysql";

const blk_grammar *blk_grammar_mysql(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
