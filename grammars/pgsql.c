// The grammar of pgsql, of monaco-editor 0.57.0.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 2, 767, 11, 31, 43, 9, 6, 2, 6, 731, 1, 19, 0, 0, 752, 753, 731, 0, 0, 758, 759, 760, 0, 1,
    0, 0, 0, 0, 0, 0, 0, 0, 10, 11, 9, 7, 17, 8, 9, 25, 14, 14, 22, 10, 24, 44, 6, 6, 10, 6, 16,
    20, 10, 13, 9, 13, 12, 3, 7, 2, 4, 3, 2, 2, 4, 9, 5, 5, 4, 4, 5, 5, 6, 3, 10, 10, 4, 5, 5, 3,
    3, 4, 9, 12, 9, 10, 10, 12, 11, 11, 14, 15, 13, 12, 13, 13, 15, 17, 11, 5, 4, 5, 5, 4, 5, 6,
    5, 5, 3, 3, 7, 9, 10, 6, 7, 8, 7, 9, 3, 22, 25, 20, 9, 5, 11, 4, 4, 7, 6, 11, 16, 3, 6, 15, 8,
    15, 6, 9, 7, 12, 10, 4, 3, 4, 4, 3, 4, 5, 9, 10, 9, 15, 16, 12, 13, 12, 14, 15, 15, 12, 17,
    12, 7, 13, 19, 8, 9, 10, 15, 29, 21, 6, 7, 10, 8, 8, 3, 6, 10, 9, 10, 5, 3, 7, 9, 6, 11, 5, 6,
    11, 3, 15, 15, 19, 7, 8, 21, 22, 8, 8, 24, 20, 22, 34, 22, 22, 20, 22, 20, 19, 24, 18, 6, 4,
    8, 16, 16, 10, 16, 16, 16, 7, 8, 7, 8, 6, 8, 19, 24, 17, 16, 17, 9, 14, 17, 22, 11, 15, 16,
    20, 23, 16, 14, 17, 16, 11, 9, 20, 25, 18, 17, 18, 10, 15, 18, 23, 12, 12, 16, 17, 17, 16, 16,
    22, 20, 22, 25, 25, 19, 19, 21, 24, 12, 9, 13, 17, 15, 18, 17, 12, 12, 13, 16, 3, 10, 7, 3, 4,
    5, 6, 4, 2, 9, 14, 3, 5, 5, 9, 9, 4, 4, 5, 16, 9, 13, 9, 14, 16, 11, 7, 3, 3, 3, 9, 3, 4, 10,
    7, 7, 7, 9, 3, 7, 9, 5, 6, 12, 9, 7, 15, 12, 7, 11, 4, 6, 12, 15, 15, 16, 23, 18, 22, 25, 21,
    28, 14, 20, 16, 17, 18, 27, 23, 21, 14, 17, 21, 15, 19, 17, 24, 32, 33, 34, 35, 23, 18, 19,
    24, 25, 18, 18, 30, 30, 31, 24, 16, 18, 24, 29, 32, 34, 37, 18, 20, 22, 27, 20, 11, 25, 34,
    22, 18, 15, 15, 21, 21, 14, 22, 23, 17, 15, 14, 29, 11, 18, 29, 27, 28, 21, 23, 15, 15, 17,
    23, 23, 24, 16, 22, 23, 22, 29, 29, 28, 21, 30, 23, 34, 27, 35, 28, 23, 9, 12, 12, 12, 17, 17,
    27, 21, 22, 22, 19, 22, 17, 17, 24, 10, 19, 12, 20, 20, 16, 14, 29, 28, 26, 25, 30, 38, 38,
    35, 35, 32, 32, 27, 17, 30, 13, 14, 8, 12, 14, 15, 16, 16, 15, 12, 28, 14, 13, 14, 19, 13, 23,
    22, 18, 20, 22, 16, 20, 27, 25, 32, 23, 21, 23, 25, 18, 9, 22, 15, 19, 20, 15, 22, 24, 31, 14,
    21, 20, 21, 16, 23, 16, 2, 15, 5, 7, 5, 8, 5, 15, 12, 26, 18, 9, 11, 13, 14, 7, 6, 6, 9, 19,
    11, 4, 12, 12, 11, 12, 14, 14, 21, 21, 13, 9, 9, 10, 14, 7, 10, 8, 8, 8, 6, 7, 7, 5, 10, 19,
    11, 4, 5, 5, 13, 27, 19, 12, 7, 8, 10, 11, 7, 6, 9, 6, 6, 6, 6, 17, 4, 3, 4, 4, 5, 10, 7, 4,
    11, 19, 6, 10, 11, 10, 15, 15, 5, 6, 6, 9, 3, 34, 12, 26, 18, 3, 4, 4, 4, 9, 8, 8, 7, 7, 6, 7,
    9, 11, 15, 15, 10, 14, 10, 15, 10, 10, 12, 10, 11, 21, 9, 4, 10, 10, 5, 8, 9, 9, 11, 9, 8, 7,
    10, 10, 7, 13, 14, 17, 23, 30, 12, 24, 21, 17, 18, 18, 11, 24, 6, 6, 5, 9, 9, 4, 7, 8, 8, 7,
    20, 5, 12, 18, 26, 27, 6, 10, 9, 10, 9, 9, 8, 5, 7, 12, 5, 12, 11, 3, 7, 7, 5, 2, 3, 10, 13,
    6, 4, 4, 4, 5, 7, 9, 6, 12, 10, 6, 5, 7, 10, 4, 8, 2, 4, 3, 6, 5, 5, 3, 7, 6, 4, 4, 5, 5, 6,
    5, 9, 4, 6, 7, 7, 5, 7, 7, 6, 2, 4, 5, 8, 7, 7, 10, 9, 6, 7, 4, 9, 5, 11, 4, 2, 8, 4, 6, 5, 8,
    7, 4, 5, 6, 4, 21, 4, 10, 8, 11, 9, 6, 13, 7, 7, 10, 7, 18, 10, 7, 6, 1, 1, 20, 1, 1, 25, 5,
    4, 1, 1, 1, 1, 2, 2, 2, 85, 10, 8, 2, 7, 12, 731, 0, 13, 732, 13, 1, 733, 14, 2, 4, 16, 3,
    737, 19, 1, 738, 20, 3, 739, 23, 1, 16, 24, 3, 742, 27, 1, 19, 28, 3, 745, 31, 0, 1, 0, 0, 0,
    3, 0, 0, 1, 6, 0, 0, 2, 8, 0, 0, 3, 11, 0, 0, 7, 13, 0, 0, 8, 14, 0, 0, 9, 15, 0, 0, 10, 18,
    0, 0, 11, 21, 0, 0, 12, 23, 0, 0, 13, 24, 0, 0, 14, 730, 0, 0, 21, 6, 0, 0, 22, 1, 0, 0, 23,
    3, 0, 0, 24, 734, 0, 0, 25, 735, 0, 0, 26, 736, 0, 0, 27, 8, 0, 0, 28, 11, 0, 0, 32, 13, 0, 0,
    33, 14, 0, 0, 34, 15, 0, 0, 35, 740, 0, 0, 36, 741, 0, 0, 37, 15, 0, 0, 38, 18, 0, 0, 39, 743,
    0, 0, 40, 744, 0, 0, 41, 18, 0, 0, 42, 0, 0, 2, 0, 0, 0, 0, 0, 0, 1, 0, 5, 4, 4, 0, 0, 0, 0,
    0, 0, 7, 0, 0, 0, 0, 0, 0, 3, 0, 2, 6, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0,
    0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 1, 0, 17, 4, 16, 0, 0, 0, 0, 1, 0, 20, 4, 19, 0, 0, 0, 0, 0, 0,
    22, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 3, 2, 5, 20, 0, 0, 0, 0, 0, 0, 0, 25, 0, 0,
    0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 655, 0, 0, 0, 0, 0, 0,
    0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 25, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0,
    0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 1, 0, 5, 4, 4, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0,
    0, 1, 0, 5, 2, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 3, 7, 2, 31, 0, 0, 0, 0, 0, 0, 0, 9,
    0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0,
    0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 1, 0, 17, 4, 16, 0, 0, 0, 0, 0,
    0, 17, 0, 0, 0, 0, 0, 0, 0, 0, 17, 0, 0, 0, 0, 0, 0, 1, 0, 17, 2, 0, 0, 0, 0, 0, 1, 0, 20, 4,
    19, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 1, 0, 20, 2, 0, 0, 0,
    0, 0, UINT32_MAX, 4, 0, 4, 0, 0, 0, 5, UINT32_MAX, 4, 1, 15, UINT32_MAX, 4, 2, 16, UINT32_MAX,
    4, 3, 17, UINT32_MAX, 4, 4, 18, 0, 0, 0, 19, UINT32_MAX, 4, 5, 29, 0, 0, 0, 30, 0, 0, 0, 15,
    15, 0, 15, 616, 631, 100, 731, 0, 746, 747, 748, 749, 750, 751, 752, 762, 763, 764, 765, 766,
    26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48,
    49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71,
    72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94,
    95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114,
    115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133,
    134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 151, 152,
    153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171,
    172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190,
    191, 192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209,
    210, 211, 212, 213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 223, 224, 225, 226, 227, 228,
    229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247,
    248, 249, 250, 251, 252, 253, 254, 255, 256, 257, 38, 258, 259, 260, 261, 262, 263, 264, 265,
    266, 267, 268, 269, 270, 271, 272, 273, 274, 275, 276, 277, 278, 279, 280, 281, 282, 283, 284,
    285, 286, 287, 288, 289, 290, 291, 292, 293, 294, 295, 296, 297, 298, 299, 300, 301, 302, 303,
    304, 305, 306, 307, 308, 309, 310, 311, 312, 313, 314, 315, 316, 317, 318, 319, 320, 321, 322,
    323, 324, 325, 326, 327, 328, 329, 330, 331, 332, 333, 334, 335, 336, 337, 338, 339, 340, 341,
    342, 343, 344, 345, 346, 347, 348, 349, 350, 351, 352, 353, 354, 355, 356, 357, 358, 359, 360,
    361, 362, 363, 364, 365, 366, 367, 368, 369, 370, 371, 372, 373, 374, 375, 376, 377, 378, 379,
    380, 381, 382, 383, 384, 385, 386, 387, 388, 389, 390, 391, 392, 393, 394, 395, 396, 397, 398,
    399, 400, 401, 402, 403, 404, 405, 406, 407, 408, 409, 410, 411, 412, 413, 414, 415, 416, 417,
    418, 419, 420, 421, 422, 423, 424, 425, 426, 427, 428, 429, 430, 431, 432, 433, 434, 435, 436,
    437, 438, 439, 440, 441, 442, 443, 444, 445, 446, 447, 448, 449, 450, 451, 452, 453, 454, 455,
    456, 457, 458, 459, 460, 461, 462, 463, 464, 465, 466, 467, 468, 469, 470, 471, 472, 473, 474,
    475, 476, 477, 478, 479, 480, 481, 482, 483, 484, 485, 486, 487, 488, 489, 490, 491, 492, 493,
    494, 495, 496, 497, 498, 499, 500, 501, 502, 503, 504, 505, 506, 507, 508, 509, 510, 511, 512,
    513, 514, 515, 516, 517, 518, 519, 520, 521, 522, 523, 524, 525, 40, 526, 527, 528, 529, 530,
    531, 532, 533, 534, 535, 536, 537, 538, 539, 540, 541, 542, 543, 544, 545, 546, 547, 548, 549,
    550, 551, 552, 553, 554, 555, 556, 557, 558, 559, 560, 561, 562, 563, 564, 565, 566, 567, 568,
    569, 570, 571, 572, 573, 574, 575, 576, 577, 578, 579, 580, 581, 582, 583, 584, 585, 586, 587,
    588, 589, 590, 591, 592, 593, 594, 595, 596, 597, 598, 599, 600, 601, 602, 603, 604, 605, 606,
    607, 608, 609, 610, 611, 612, 613, 614, 615, 616, 617, 618, 619, 620, 621, 622, 623, 624, 625,
    626, 627, 628, 629, 630, 631, 632, 633, 634, 635, 636, 637, 638, 639, 640, 641, 642, 643, 644,
    645, 646, 647, 648, 649, 650, 651, 652, 653, 654, 656, 657, 658, 26, 49, 659, 660, 661, 662,
    663, 664, 665, 666, 667, 668, 669, 670, 671, 672, 673, 674, 675, 120, 122, 124, 125, 128, 129,
    130, 676, 677, 678, 679, 680, 681, 682, 683, 684, 685, 686, 687, 688, 689, 690, 691, 692, 693,
    694, 28, 695, 36, 34, 696, 32, 697, 37, 698, 699, 38, 29, 700, 261, 262, 701, 30, 702, 33,
    703, 704, 705, 31, 706, 39, 707, 708, 709, 710, 711, 40, 712, 536, 713, 714, 715, 716, 717,
    718, 719, 720, 721, 35, 722, 632, 723, 724, 725, 726, 727, 728, 729, 761, 0, 0, 754, 755, 0,
    0, 0, 746, 747, 0, 0, 0, 749, 750, 0, 0, 1, 754, 755, 0, 0, 1, 746, 747, 0, 0, 1, 749, 750, 0,
    0, 2, 754, 755, 0, 0, 2, 746, 747, 0, 0, 2, 749, 750, 0, 0, 3, 754, 755, 0, 0, 3, 746, 747, 0,
    0, 3, 749, 750, 0, 0, 3, 756, 756, 0, 0, 3, 757, 757, 0, 0, 4, 754, 755, 0, 0, 4, 746, 747, 0,
    0, 4, 749, 750, 0, 0, 4, 756, 756, 0, 0, 4, 757, 757, 0, 0,
};

static const uint8_t text[] =
    "^(?:--+.*)comment.sql^(?:\\/\\*)commentcomment.quote.sql^(?:\\s+)white.sql^(?:[$][A-Za-z_]["
    "\\w@#$]*)predefined.sqlidentifier.sql^(?:0[xX][0-9a-fA-F]*)number.sql^(?:[$][+-]*\\d*(\\.\\d"
    "*)?)^(?:((\\d+(\\.\\d*)?)|(\\.\\d+))([eE][\\-+]?\\d+)?)^(?:')stringstring.sql^(?:\")quotedId"
    "entifieridentifier.quote.sql^(?:[;,.])delimiter.sql^(?:[()])^(?:[\\w@#$]+)operator.sqlandbet"
    "weeninlikenotorisnullintersectunioninnerjoinleftouterrightabbrevabsacldefaultaclexplodeacosa"
    "cosdacoshageanyareaarray_aggarray_appendarray_catarray_dimsarray_fillarray_lengtharray_lower"
    "array_ndimsarray_positionarray_positionsarray_prependarray_removearray_replacearray_to_jsona"
    "rray_to_stringarray_to_tsvectorarray_upperasciiasinasindasinhatanatan2atan2datandatanhavgbit"
    "bit_andbit_countbit_lengthbit_orbit_xorbool_andbool_orbound_boxboxbrin_desummarize_rangebrin"
    "_summarize_new_valuesbrin_summarize_rangebroadcastbtrimcardinalitycbrtceilceilingcenterchar_"
    "lengthcharacter_lengthchrcircleclock_timestampcoalescecol_descriptionconcatconcat_wsconvertc"
    "onvert_fromconvert_tocorrcoscosdcoshcotcotdcountcovar_popcovar_sampcume_distcurrent_catalogc"
    "urrent_databasecurrent_datecurrent_querycurrent_rolecurrent_schemacurrent_schemascurrent_set"
    "tingcurrent_timecurrent_timestampcurrent_usercurrvalcursor_to_xmlcursor_to_xmlschemadate_bin"
    "date_partdate_truncdatabase_to_xmldatabase_to_xml_and_xmlschemadatabase_to_xmlschemadecodede"
    "greesdense_rankdiagonaldiameterdivencodeenum_firstenum_lastenum_rangeeveryexpextractfactoria"
    "lfamilyfirst_valuefloorformatformat_typegcdgen_random_uuidgenerate_seriesgenerate_subscripts"
    "get_bitget_byteget_current_ts_configgin_clean_pending_listgreatestgroupinghas_any_column_pri"
    "vilegehas_column_privilegehas_database_privilegehas_foreign_data_wrapper_privilegehas_functi"
    "on_privilegehas_language_privilegehas_schema_privilegehas_sequence_privilegehas_server_privi"
    "legehas_table_privilegehas_tablespace_privilegehas_type_privilegeheighthosthostmaskinet_clie"
    "nt_addrinet_client_portinet_mergeinet_same_familyinet_server_addrinet_server_portinitcapiscl"
    "osedisemptyisfiniteisopenjson_aggjson_array_elementsjson_array_elements_textjson_array_lengt"
    "hjson_build_arrayjson_build_objectjson_eachjson_each_textjson_extract_pathjson_extract_path_"
    "textjson_objectjson_object_aggjson_object_keysjson_populate_recordjson_populate_recordsetjso"
    "n_strip_nullsjson_to_recordjson_to_recordsetjson_to_tsvectorjson_typeofjsonb_aggjsonb_array_"
    "elementsjsonb_array_elements_textjsonb_array_lengthjsonb_build_arrayjsonb_build_objectjsonb_"
    "eachjsonb_each_textjsonb_extract_pathjsonb_extract_path_textjsonb_insertjsonb_objectjsonb_ob"
    "ject_aggjsonb_object_keysjsonb_path_existsjsonb_path_matchjsonb_path_queryjsonb_path_query_a"
    "rrayjsonb_path_exists_tzjsonb_path_query_firstjsonb_path_query_array_tzjsonb_path_query_firs"
    "t_tzjsonb_path_query_tzjsonb_path_match_tzjsonb_populate_recordjsonb_populate_recordsetjsonb"
    "_prettyjsonb_setjsonb_set_laxjsonb_strip_nullsjsonb_to_recordjsonb_to_recordsetjsonb_to_tsve"
    "ctorjsonb_typeofjustify_daysjustify_hoursjustify_intervallaglast_valuelastvallcmleadleastlen"
    "gthlinelnlocaltimelocaltimestamploglog10lowerlower_inclower_inflpadlsegltrimmacaddr8_set7bit"
    "make_datemake_intervalmake_timemake_timestampmake_timestamptzmakeaclitemmasklenmaxmd5minmin_"
    "scalemodmodemultirangenetmasknetworknextvalnormalizenownpointsnth_valuentilenullifnum_nonnul"
    "lsnum_nullsnumnodeobj_descriptionoctet_lengthoverlayparse_identpathpclosepercent_rankpercent"
    "ile_contpercentile_discpg_advisory_lockpg_advisory_lock_sharedpg_advisory_unlockpg_advisory_"
    "unlock_allpg_advisory_unlock_sharedpg_advisory_xact_lockpg_advisory_xact_lock_sharedpg_backe"
    "nd_pidpg_backup_start_timepg_blocking_pidspg_cancel_backendpg_client_encodingpg_collation_ac"
    "tual_versionpg_collation_is_visiblepg_column_compressionpg_column_sizepg_conf_load_timepg_co"
    "ntrol_checkpointpg_control_initpg_control_recoverypg_control_systempg_conversion_is_visiblep"
    "g_copy_logical_replication_slotpg_copy_physical_replication_slotpg_create_logical_replicatio"
    "n_slotpg_create_physical_replication_slotpg_create_restore_pointpg_current_logfilepg_current"
    "_snapshotpg_current_wal_flush_lsnpg_current_wal_insert_lsnpg_current_wal_lsnpg_current_xact_"
    "idpg_current_xact_id_if_assignedpg_current_xlog_flush_locationpg_current_xlog_insert_locatio"
    "npg_current_xlog_locationpg_database_sizepg_describe_objectpg_drop_replication_slotpg_event_"
    "trigger_ddl_commandspg_event_trigger_dropped_objectspg_event_trigger_table_rewrite_oidpg_eve"
    "nt_trigger_table_rewrite_reasonpg_export_snapshotpg_filenode_relationpg_function_is_visiblep"
    "g_get_catalog_foreign_keyspg_get_constraintdefpg_get_exprpg_get_function_argumentspg_get_fun"
    "ction_identity_argumentspg_get_function_resultpg_get_functiondefpg_get_indexdefpg_get_keywor"
    "dspg_get_object_addresspg_get_owned_sequencepg_get_ruledefpg_get_serial_sequencepg_get_stati"
    "sticsobjdefpg_get_triggerdefpg_get_userbyidpg_get_viewdefpg_get_wal_replay_pause_statepg_has"
    "_rolepg_identify_objectpg_identify_object_as_addresspg_import_system_collationspg_index_colu"
    "mn_has_propertypg_index_has_propertypg_indexam_has_propertypg_indexes_sizepg_is_in_backuppg_"
    "is_in_recoverypg_is_other_temp_schemapg_is_wal_replay_pausedpg_is_xlog_replay_pausedpg_jit_a"
    "vailablepg_last_committed_xactpg_last_wal_receive_lsnpg_last_wal_replay_lsnpg_last_xact_repl"
    "ay_timestamppg_last_xlog_receive_locationpg_last_xlog_replay_locationpg_listening_channelspg"
    "_log_backend_memory_contextspg_logical_emit_messagepg_logical_slot_get_binary_changespg_logi"
    "cal_slot_get_changespg_logical_slot_peek_binary_changespg_logical_slot_peek_changespg_ls_arc"
    "hive_statusdirpg_ls_dirpg_ls_logdirpg_ls_tmpdirpg_ls_waldirpg_mcv_list_itemspg_my_temp_schem"
    "apg_notification_queue_usagepg_opclass_is_visiblepg_operator_is_visiblepg_opfamily_is_visibl"
    "epg_options_to_tablepg_partition_ancestorspg_partition_rootpg_partition_treepg_postmaster_st"
    "art_timepg_promotepg_read_binary_filepg_read_filepg_relation_filenodepg_relation_filepathpg_"
    "relation_sizepg_reload_confpg_replication_origin_advancepg_replication_origin_createpg_repli"
    "cation_origin_droppg_replication_origin_oidpg_replication_origin_progresspg_replication_orig"
    "in_session_is_setuppg_replication_origin_session_progresspg_replication_origin_session_reset"
    "pg_replication_origin_session_setuppg_replication_origin_xact_resetpg_replication_origin_xac"
    "t_setuppg_replication_slot_advancepg_rotate_logfilepg_safe_snapshot_blocking_pidspg_size_byt"
    "espg_size_prettypg_sleeppg_sleep_forpg_sleep_untilpg_snapshot_xippg_snapshot_xmaxpg_snapshot"
    "_xminpg_start_backuppg_stat_filepg_statistics_obj_is_visiblepg_stop_backuppg_switch_walpg_sw"
    "itch_xlogpg_table_is_visiblepg_table_sizepg_tablespace_databasespg_tablespace_locationpg_tab"
    "lespace_sizepg_terminate_backendpg_total_relation_sizepg_trigger_depthpg_try_advisory_lockpg"
    "_try_advisory_lock_sharedpg_try_advisory_xact_lockpg_try_advisory_xact_lock_sharedpg_ts_conf"
    "ig_is_visiblepg_ts_dict_is_visiblepg_ts_parser_is_visiblepg_ts_template_is_visiblepg_type_is"
    "_visiblepg_typeofpg_visible_in_snapshotpg_wal_lsn_diffpg_wal_replay_pausepg_wal_replay_resum"
    "epg_walfile_namepg_walfile_name_offsetpg_xact_commit_timestamppg_xact_commit_timestamp_origi"
    "npg_xact_statuspg_xlog_location_diffpg_xlog_replay_pausepg_xlog_replay_resumepg_xlogfile_nam"
    "epg_xlogfile_name_offsetphraseto_tsquerypiplainto_tsquerypointpolygonpopenpositionpowerpqser"
    "verversionquery_to_xmlquery_to_xml_and_xmlschemaquery_to_xmlschemaquerytreequote_identquote_"
    "literalquote_nullableradiansradiusrandomrange_aggrange_intersect_aggrange_mergerankregexp_co"
    "untregexp_instrregexp_likeregexp_matchregexp_matchesregexp_replaceregexp_split_to_arrayregex"
    "p_split_to_tableregexp_substrregr_avgxregr_avgyregr_countregr_interceptregr_r2regr_sloperegr"
    "_sxxregr_sxyregr_syyrepeatreplacereverseroundrow_numberrow_security_activerow_to_jsonrpadrtr"
    "imscaleschema_to_xmlschema_to_xml_and_xmlschemaschema_to_xmlschemasession_userset_bitset_byt"
    "eset_configset_masklensetseedsetvalsetweightsha224sha256sha384sha512shobj_descriptionsignsin"
    "sindsinhslopesplit_partsprintfsqrtstarts_withstatement_timestampstddevstddev_popstddev_samps"
    "tring_aggstring_to_arraystring_to_tablestripstrpossubstrsubstringsumsuppress_redundant_updat"
    "es_triggertable_to_xmltable_to_xml_and_xmlschematable_to_xmlschematantandtanhtexttimeofdayti"
    "mezoneto_asciito_charto_dateto_hexto_jsonto_numberto_regclassto_regcollationto_regnamespacet"
    "o_regoperto_regoperatorto_regprocto_regprocedureto_regroleto_regtypeto_timestampto_tsqueryto"
    "_tsvectortransaction_timestamptranslatetrimtrim_arraytrim_scaletruncts_debugts_deletets_filt"
    "erts_headlinets_lexizets_parsets_rankts_rank_cdts_rewritets_statts_token_typetsquery_phraset"
    "svector_to_arraytsvector_update_triggertsvector_update_trigger_columntxid_currenttxid_curren"
    "t_if_assignedtxid_current_snapshottxid_snapshot_xiptxid_snapshot_xmaxtxid_snapshot_xmintxid_"
    "statustxid_visible_in_snapshotunistrunnestupperupper_incupper_infuservar_popvar_sampvariance"
    "versionwebsearch_to_tsquerywidthwidth_bucketxml_is_well_formedxml_is_well_formed_contentxml_"
    "is_well_formed_documentxmlaggxmlcommentxmlconcatxmlelementxmlexistsxmlforestxmlparsexmlpixml"
    "rootxmlserializexpathxpath_existskeyword.sqlallanalyseanalyzearrayasascasymmetricauthorizati"
    "onbinarybothcasecastcheckcollatecollationcolumnconcurrentlyconstraintcreatecrossdefaultdefer"
    "rabledescdistinctdoelseendexceptfalsefetchforforeignfreezefromfullgrantgrouphavingilikeiniti"
    "allyintoisnulllateralleadinglimitnaturalnotnulloffsetononlyorderoverlapsplacingprimaryrefere"
    "ncesreturningselectsimilarsomesymmetrictabletablesamplethentotrailingtrueuniqueusingvariadic"
    "verbosewhenwherewindowwith^(?:[<>=!%&+\\-*/|~^])rootwhitespacecomments^(?:[^*/]+)^(?:\\*\\/)"
    "^(?:.)pseudoColumnsnumbersstrings^(?:[^']+)^(?:'')complexIdentifiers^(?:[^\"]+)^(?:\"\")scop"
    "es[]delimiter.square.sql()delimiter.parenthesis.sqlpgsql.sql{}\"'--/**/(-?\\d*\\.\\d\\w*)|(["
    "^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\)\\-\\=\\+\\[\\{\\]\\}\\\\\\|\\;\\:\\'\\\"\\,\\.\\<\\>\\"
    "/\\?\\s]+)postgresqlpostgrespgpostgretext/x-pgsql";

const blk_grammar *blk_grammar_pgsql(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
