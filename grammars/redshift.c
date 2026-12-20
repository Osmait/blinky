// The grammar of redshift, of monaco-editor 0.57.0.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 2, 719, 11, 31, 43, 9, 6, 2, 2, 690, 1, 19, 0, 0, 708, 709, 687, 0, 0, 714, 715, 716, 0, 1,
    0, 0, 0, 0, 0, 0, 0, 0, 10, 11, 9, 7, 17, 8, 9, 25, 14, 14, 22, 10, 24, 44, 6, 6, 10, 6, 16,
    20, 10, 13, 9, 13, 11, 6, 6, 3, 14, 7, 7, 3, 3, 5, 2, 3, 13, 4, 6, 7, 6, 12, 4, 8, 5, 4, 4, 5,
    7, 6, 10, 6, 11, 5, 12, 12, 17, 12, 15, 7, 10, 7, 6, 5, 8, 4, 7, 8, 2, 4, 11, 6, 6, 7, 10, 3,
    6, 8, 5, 3, 7, 6, 4, 4, 13, 13, 5, 5, 4, 6, 8, 6, 5, 2, 9, 5, 9, 4, 2, 6, 4, 8, 7, 4, 4, 5, 9,
    14, 3, 4, 3, 4, 5, 8, 8, 7, 7, 3, 3, 7, 4, 5, 3, 7, 6, 3, 3, 2, 4, 4, 2, 5, 5, 8, 8, 9, 7, 11,
    7, 7, 3, 9, 7, 10, 7, 9, 6, 7, 5, 6, 12, 7, 8, 4, 7, 6, 5, 3, 4, 7, 7, 4, 9, 2, 3, 8, 4, 15,
    5, 6, 4, 5, 7, 6, 4, 5, 4, 7, 12, 14, 15, 22, 20, 19, 3, 8, 3, 5, 7, 8, 7, 8, 8, 27, 3, 5, 7,
    3, 6, 3, 15, 11, 10, 3, 8, 7, 7, 6, 8, 7, 9, 11, 3, 10, 4, 9, 15, 10, 5, 12, 4, 10, 8, 6, 8,
    5, 3, 4, 6, 10, 12, 16, 8, 18, 20, 14, 7, 8, 9, 10, 7, 7, 12, 8, 14, 8, 9, 13, 18, 25, 15, 20,
    25, 8, 12, 5, 3, 4, 4, 4, 5, 4, 4, 7, 8, 3, 3, 7, 4, 5, 6, 3, 5, 2, 3, 3, 2, 5, 7, 6, 5, 3, 4,
    4, 3, 6, 9, 5, 18, 11, 16, 9, 3, 6, 5, 9, 7, 15, 3, 6, 5, 14, 5, 3, 12, 8, 11, 13, 12, 12, 14,
    13, 6, 7, 9, 7, 5, 10, 6, 6, 9, 7, 9, 4, 5, 7, 7, 7, 9, 17, 31, 22, 15, 17, 20, 10, 16, 14,
    18, 15, 16, 20, 9, 7, 6, 5, 4, 9, 12, 9, 10, 10, 12, 11, 11, 14, 15, 13, 12, 13, 13, 15, 17,
    11, 5, 6, 5, 3, 10, 9, 3, 25, 9, 11, 6, 6, 15, 15, 9, 12, 10, 4, 4, 4, 9, 10, 15, 13, 12, 7,
    13, 8, 3, 10, 9, 10, 5, 6, 6, 11, 15, 19, 21, 22, 8, 24, 20, 34, 22, 22, 22, 20, 24, 18, 6, 4,
    8, 16, 16, 10, 16, 16, 16, 8, 7, 6, 8, 11, 15, 20, 23, 14, 17, 9, 16, 12, 13, 16, 7, 4, 9, 9,
    4, 4, 9, 13, 9, 14, 16, 7, 4, 7, 7, 7, 7, 12, 9, 7, 15, 7, 11, 4, 6, 15, 16, 23, 18, 22, 25,
    21, 28, 20, 16, 18, 23, 14, 17, 21, 15, 19, 17, 24, 34, 35, 23, 30, 31, 24, 16, 18, 24, 18,
    20, 22, 20, 11, 25, 34, 22, 18, 15, 15, 21, 21, 14, 22, 17, 15, 14, 11, 18, 29, 28, 21, 23,
    15, 15, 17, 23, 24, 22, 29, 29, 28, 21, 23, 34, 27, 35, 28, 9, 17, 27, 21, 22, 22, 19, 24, 19,
    12, 20, 20, 16, 14, 28, 26, 25, 30, 38, 38, 35, 35, 32, 32, 17, 13, 14, 8, 12, 14, 15, 12, 14,
    14, 19, 13, 23, 22, 18, 22, 16, 20, 27, 25, 32, 23, 21, 23, 25, 18, 9, 24, 21, 20, 21, 16, 23,
    16, 15, 5, 7, 5, 15, 12, 9, 14, 6, 11, 14, 21, 21, 9, 9, 10, 14, 7, 10, 8, 8, 8, 19, 11, 4, 5,
    11, 7, 6, 9, 17, 4, 7, 19, 6, 10, 15, 5, 6, 12, 26, 4, 4, 7, 11, 15, 10, 14, 10, 15, 10, 10,
    10, 11, 21, 8, 9, 9, 11, 9, 8, 7, 10, 10, 7, 13, 14, 17, 23, 30, 12, 21, 17, 18, 18, 24, 6, 9,
    9, 8, 5, 12, 18, 26, 27, 6, 10, 9, 10, 9, 9, 8, 5, 7, 12, 5, 12, 21, 4, 10, 8, 11, 9, 6, 13,
    7, 7, 10, 7, 18, 10, 7, 6, 1, 1, 20, 1, 1, 25, 8, 4, 1, 1, 1, 1, 2, 2, 2, 85, 15, 687, 0, 13,
    688, 13, 1, 689, 14, 2, 4, 16, 3, 693, 19, 1, 694, 20, 3, 695, 23, 1, 16, 24, 3, 698, 27, 1,
    19, 28, 3, 701, 31, 0, 1, 0, 0, 0, 3, 0, 0, 1, 6, 0, 0, 2, 8, 0, 0, 3, 11, 0, 0, 7, 13, 0, 0,
    8, 14, 0, 0, 9, 15, 0, 0, 10, 18, 0, 0, 11, 21, 0, 0, 12, 23, 0, 0, 13, 24, 0, 0, 14, 686, 0,
    0, 21, 6, 0, 0, 22, 1, 0, 0, 23, 3, 0, 0, 24, 690, 0, 0, 25, 691, 0, 0, 26, 692, 0, 0, 27, 8,
    0, 0, 28, 11, 0, 0, 32, 13, 0, 0, 33, 14, 0, 0, 34, 15, 0, 0, 35, 696, 0, 0, 36, 697, 0, 0,
    37, 15, 0, 0, 38, 18, 0, 0, 39, 699, 0, 0, 40, 700, 0, 0, 41, 18, 0, 0, 42, 0, 0, 2, 0, 0, 0,
    0, 0, 0, 1, 0, 5, 4, 4, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 3, 0, 2, 6, 0, 0, 0, 0, 0, 0,
    0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0,
    0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 1, 0, 17, 4, 16, 0, 0, 0,
    0, 1, 0, 20, 4, 19, 0, 0, 0, 0, 0, 0, 22, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 3, 2,
    5, 20, 0, 0, 0, 0, 0, 0, 0, 25, 0, 0, 0, 0, 0, 0, 0, 0, 179, 0, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0,
    0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 179, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 1, 0, 5, 4,
    4, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 1, 0, 5, 2, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0,
    0, 3, 7, 2, 31, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 0, 0,
    0, 0, 0, 1, 0, 17, 4, 16, 0, 0, 0, 0, 0, 0, 17, 0, 0, 0, 0, 0, 0, 0, 0, 17, 0, 0, 0, 0, 0, 0,
    1, 0, 17, 2, 0, 0, 0, 0, 0, 1, 0, 20, 4, 19, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 10,
    0, 0, 0, 0, 0, 0, 1, 0, 20, 2, 0, 0, 0, 0, 0, UINT32_MAX, 4, 0, 4, 0, 0, 0, 5, UINT32_MAX, 4,
    1, 15, UINT32_MAX, 4, 2, 16, UINT32_MAX, 4, 3, 17, UINT32_MAX, 4, 4, 18, 0, 0, 0, 19,
    UINT32_MAX, 4, 5, 29, 0, 0, 0, 30, 0, 0, 0, 153, 153, 15, 168, 0, 168, 522, 690, 0, 702, 703,
    704, 705, 706, 707, 708, 718, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41,
    42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64,
    65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87,
    88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108,
    109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127,
    128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146,
    147, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165,
    166, 167, 168, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 32, 40, 94, 105, 119, 131,
    99, 121, 97, 169, 96, 101, 104, 133, 149, 180, 181, 182, 183, 184, 185, 56, 57, 107, 186, 187,
    188, 189, 190, 191, 192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206,
    207, 208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 46, 223, 224,
    225, 226, 227, 228, 229, 230, 231, 232, 55, 233, 234, 235, 236, 237, 238, 239, 240, 241, 242,
    243, 244, 245, 246, 155, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256, 257, 258, 259, 260,
    261, 262, 263, 264, 265, 266, 267, 268, 269, 270, 271, 272, 273, 274, 275, 276, 277, 278, 279,
    280, 281, 282, 283, 284, 285, 286, 287, 288, 289, 290, 291, 292, 293, 294, 295, 296, 297, 298,
    299, 300, 301, 302, 303, 304, 305, 306, 307, 308, 309, 310, 311, 312, 313, 314, 315, 316, 317,
    318, 319, 320, 321, 322, 323, 324, 325, 47, 326, 327, 328, 329, 330, 331, 332, 333, 334, 335,
    336, 337, 58, 59, 338, 339, 340, 341, 342, 151, 343, 171, 344, 345, 346, 33, 347, 348, 349,
    350, 351, 352, 353, 354, 355, 356, 357, 358, 359, 360, 361, 362, 363, 364, 365, 366, 367, 368,
    369, 370, 371, 372, 373, 374, 375, 376, 377, 378, 379, 380, 381, 382, 383, 384, 385, 386, 387,
    388, 389, 390, 391, 392, 393, 73, 394, 395, 396, 397, 398, 399, 400, 401, 402, 403, 404, 405,
    406, 407, 408, 409, 410, 411, 412, 413, 414, 415, 416, 417, 418, 419, 420, 421, 422, 423, 424,
    425, 426, 427, 428, 429, 430, 431, 432, 433, 434, 435, 436, 437, 438, 439, 104, 440, 108, 441,
    442, 443, 444, 445, 446, 447, 448, 449, 450, 451, 452, 453, 454, 455, 456, 457, 458, 459, 460,
    461, 462, 463, 464, 465, 466, 467, 468, 469, 470, 471, 472, 473, 474, 475, 476, 477, 478, 479,
    480, 481, 482, 483, 484, 485, 486, 487, 488, 489, 490, 491, 492, 493, 494, 495, 496, 497, 498,
    499, 500, 501, 502, 503, 504, 505, 506, 507, 508, 509, 510, 511, 512, 513, 514, 515, 516, 517,
    518, 519, 520, 521, 522, 523, 524, 525, 526, 527, 528, 529, 530, 531, 532, 533, 534, 535, 536,
    537, 538, 539, 540, 541, 542, 543, 544, 545, 546, 547, 548, 549, 550, 551, 552, 553, 554, 555,
    556, 557, 558, 559, 560, 561, 562, 563, 564, 565, 566, 567, 568, 569, 570, 571, 572, 573, 574,
    575, 576, 577, 578, 579, 580, 581, 582, 583, 584, 585, 586, 587, 588, 589, 590, 591, 592, 593,
    594, 595, 596, 597, 598, 599, 600, 601, 602, 603, 604, 605, 606, 607, 608, 609, 610, 149, 611,
    612, 613, 614, 615, 616, 617, 618, 619, 620, 621, 622, 623, 624, 625, 626, 627, 628, 629, 630,
    631, 632, 633, 634, 635, 636, 637, 638, 639, 640, 641, 642, 643, 644, 645, 646, 647, 648, 649,
    650, 651, 652, 653, 654, 655, 656, 657, 658, 659, 660, 661, 662, 663, 664, 665, 666, 667, 668,
    669, 670, 671, 672, 673, 674, 675, 676, 677, 678, 679, 680, 681, 682, 683, 684, 685, 717, 0,
    0, 710, 711, 0, 0, 0, 702, 703, 0, 0, 0, 705, 706, 0, 0, 1, 710, 711, 0, 0, 1, 702, 703, 0, 0,
    1, 705, 706, 0, 0, 2, 710, 711, 0, 0, 2, 702, 703, 0, 0, 2, 705, 706, 0, 0, 3, 710, 711, 0, 0,
    3, 702, 703, 0, 0, 3, 705, 706, 0, 0, 3, 712, 712, 0, 0, 3, 713, 713, 0, 0, 4, 710, 711, 0, 0,
    4, 702, 703, 0, 0, 4, 705, 706, 0, 0, 4, 712, 712, 0, 0, 4, 713, 713, 0, 0,
};

static const uint8_t text[] =
    "^(?:--+.*)comment.sql^(?:\\/\\*)commentcomment.quote.sql^(?:\\s+)white.sql^(?:[$][A-Za-z_]["
    "\\w@#$]*)predefined.sqlidentifier.sql^(?:0[xX][0-9a-fA-F]*)number.sql^(?:[$][+-]*\\d*(\\.\\d"
    "*)?)^(?:((\\d+(\\.\\d*)?)|(\\.\\d+))([eE][\\-+]?\\d+)?)^(?:')stringstring.sql^(?:\")quotedId"
    "entifieridentifier.quote.sql^(?:[;,.])delimiter.sql^(?:[()])^(?:[\\w@#$]+)keyword.sqlaes128a"
    "es256allallowoverwriteanalyseanalyzeandanyarrayasascauthorizationaz64backupbetweenbinaryblan"
    "ksasnullbothbytedictbzip2casecastcheckcollatecolumnconstraintcreatecredentialscrosscurrent_d"
    "atecurrent_timecurrent_timestampcurrent_usercurrent_user_iddefaultdeferrabledeflatedefragdel"
    "tadelta32kdescdisabledistinctdoelseemptyasnullenableencodeencryptencryptionendexceptexplicit"
    "falseforforeignfreezefromfullglobaldict256globaldict64kgrantgroupgziphavingidentityignoreili"
    "keininitiallyinnerintersectintoisisnulljoinlanguageleadingleftlikelimitlocaltimelocaltimesta"
    "mplunlunslzolzopminusmostly16mostly32mostly8naturalnewnotnotnullnullnullsoffofflineoffsetoid"
    "oldononlyopenororderouteroverlapsparallelpartitionpercentpermissionsplacingprimaryrawreadrat"
    "iorecoverreferencesrespectrejectlogresortrestorerightselectsession_usersimilarsnapshotsomesy"
    "sdatesystemtabletagtdestext255text32kthentimestamptotoptrailingtruetruncatecolumnsunionuniqu"
    "euserusingverbosewalletwhenwherewithwithoutoperator.sqlcurrent_schemacurrent_schemashas_data"
    "base_privilegehas_schema_privilegehas_table_privilegeageisfinitenowasciiget_bitget_byteset_b"
    "itset_byteto_asciiapproximate percentile_discavgcountlistaggmaxmedianminpercentile_contstdde"
    "v_sampstddev_popsumvar_sampvar_popbit_andbit_orbool_andbool_orcume_distfirst_valuelaglast_va"
    "lueleadnth_valueratio_to_reportdense_rankntilepercent_rankrankrow_numbercoalescedecodegreate"
    "stleastnvlnvl2nullifadd_monthsat time zoneconvert_timezonedate_cmpdate_cmp_timestampdate_cmp"
    "_timestamptzdate_part_yeardateadddatediffdate_partdate_truncextractgetdateinterval_cmplast_d"
    "aymonths_betweennext_daytimeofdaytimestamp_cmptimestamp_cmp_datetimestamp_cmp_timestamptztim"
    "estamptz_cmptimestamptz_cmp_datetimestamptz_cmp_timestamptimezoneto_timestamptruncabsacosasi"
    "natanatan2cbrtceilceilingchecksumcoscotdegreesdexpdlog1dlog10expfloorlnlogmodpipowerradiansr"
    "andomroundsinsignsqrttanto_hexbpcharcmpbtrimbttext_pattern_cmpchar_lengthcharacter_lengthcha"
    "rindexchrconcatcrc32func_sha1initcapleft and rightslenlengthlowerlpad and rpadsltrimmd5octet"
    "_lengthpositionquote_identquote_literalregexp_countregexp_instrregexp_replaceregexp_substrre"
    "peatreplacereplicatereversertrimsplit_partstrposstrtolsubstringtextlentranslatetrimupperconv"
    "ertto_charto_dateto_numberjson_array_lengthjson_extract_array_element_textjson_extract_path_"
    "textcurrent_settingpg_cancel_backendpg_terminate_backendset_configcurrent_databasepg_backend"
    "_pidpg_last_copy_countpg_last_copy_idpg_last_query_idpg_last_unload_countslice_numversionabb"
    "revacosdareaarray_aggarray_appendarray_catarray_dimsarray_fillarray_lengtharray_lowerarray_n"
    "dimsarray_positionarray_positionsarray_prependarray_removearray_replacearray_to_jsonarray_to"
    "_stringarray_to_tsvectorarray_upperasindatan2datandbitbit_lengthbound_boxboxbrin_summarize_n"
    "ew_valuesbroadcastcardinalitycentercircleclock_timestampcol_descriptionconcat_wsconvert_from"
    "convert_tocorrcosdcotdcovar_popcovar_sampcurrent_catalogcurrent_querycurrent_rolecurrvalcurs"
    "or_to_xmldiameterdivenum_firstenum_lastenum_rangeeveryfamilyformatformat_typegenerate_series"
    "generate_subscriptsget_current_ts_configgin_clean_pending_listgroupinghas_any_column_privile"
    "gehas_column_privilegehas_foreign_data_wrapper_privilegehas_function_privilegehas_language_p"
    "rivilegehas_sequence_privilegehas_server_privilegehas_tablespace_privilegehas_type_privilege"
    "heighthosthostmaskinet_client_addrinet_client_portinet_mergeinet_same_familyinet_server_addr"
    "inet_server_portisclosedisemptyisopenjson_aggjson_objectjson_object_aggjson_populate_recordj"
    "son_populate_recordsetjson_to_recordjson_to_recordsetjsonb_aggjsonb_object_aggjustify_daysju"
    "stify_hoursjustify_intervallastvallinelower_inclower_inflpadlsegmake_datemake_intervalmake_t"
    "imemake_timestampmake_timestamptzmasklenmodenetmasknetworknextvalnpointsnum_nonnullsnum_null"
    "snumnodeobj_descriptionoverlayparse_identpathpclosepercentile_discpg_advisory_lockpg_advisor"
    "y_lock_sharedpg_advisory_unlockpg_advisory_unlock_allpg_advisory_unlock_sharedpg_advisory_xa"
    "ct_lockpg_advisory_xact_lock_sharedpg_backup_start_timepg_blocking_pidspg_client_encodingpg_"
    "collation_is_visiblepg_column_sizepg_conf_load_timepg_control_checkpointpg_control_initpg_co"
    "ntrol_recoverypg_control_systempg_conversion_is_visiblepg_create_logical_replication_slotpg_"
    "create_physical_replication_slotpg_create_restore_pointpg_current_xlog_flush_locationpg_curr"
    "ent_xlog_insert_locationpg_current_xlog_locationpg_database_sizepg_describe_objectpg_drop_re"
    "plication_slotpg_export_snapshotpg_filenode_relationpg_function_is_visiblepg_get_constraintd"
    "efpg_get_exprpg_get_function_argumentspg_get_function_identity_argumentspg_get_function_resu"
    "ltpg_get_functiondefpg_get_indexdefpg_get_keywordspg_get_object_addresspg_get_owned_sequence"
    "pg_get_ruledefpg_get_serial_sequencepg_get_triggerdefpg_get_userbyidpg_get_viewdefpg_has_rol"
    "epg_identify_objectpg_identify_object_as_addresspg_index_column_has_propertypg_index_has_pro"
    "pertypg_indexam_has_propertypg_indexes_sizepg_is_in_backuppg_is_in_recoverypg_is_other_temp_"
    "schemapg_is_xlog_replay_pausedpg_last_committed_xactpg_last_xact_replay_timestamppg_last_xlo"
    "g_receive_locationpg_last_xlog_replay_locationpg_listening_channelspg_logical_emit_messagepg"
    "_logical_slot_get_binary_changespg_logical_slot_get_changespg_logical_slot_peek_binary_chang"
    "espg_logical_slot_peek_changespg_ls_dirpg_my_temp_schemapg_notification_queue_usagepg_opclas"
    "s_is_visiblepg_operator_is_visiblepg_opfamily_is_visiblepg_options_to_tablepg_postmaster_sta"
    "rt_timepg_read_binary_filepg_read_filepg_relation_filenodepg_relation_filepathpg_relation_si"
    "zepg_reload_confpg_replication_origin_createpg_replication_origin_droppg_replication_origin_"
    "oidpg_replication_origin_progresspg_replication_origin_session_is_setuppg_replication_origin"
    "_session_progresspg_replication_origin_session_resetpg_replication_origin_session_setuppg_re"
    "plication_origin_xact_resetpg_replication_origin_xact_setuppg_rotate_logfilepg_size_bytespg_"
    "size_prettypg_sleeppg_sleep_forpg_sleep_untilpg_start_backuppg_stat_filepg_stop_backuppg_swi"
    "tch_xlogpg_table_is_visiblepg_table_sizepg_tablespace_databasespg_tablespace_locationpg_tabl"
    "espace_sizepg_total_relation_sizepg_trigger_depthpg_try_advisory_lockpg_try_advisory_lock_sh"
    "aredpg_try_advisory_xact_lockpg_try_advisory_xact_lock_sharedpg_ts_config_is_visiblepg_ts_di"
    "ct_is_visiblepg_ts_parser_is_visiblepg_ts_template_is_visiblepg_type_is_visiblepg_typeofpg_x"
    "act_commit_timestamppg_xlog_location_diffpg_xlog_replay_pausepg_xlog_replay_resumepg_xlogfil"
    "e_namepg_xlogfile_name_offsetphraseto_tsqueryplainto_tsquerypointpolygonpopenpqserverversion"
    "query_to_xmlquerytreequote_nullableradiusrange_mergeregexp_matchesregexp_split_to_arrayregex"
    "p_split_to_tableregr_avgxregr_avgyregr_countregr_interceptregr_r2regr_sloperegr_sxxregr_sxyr"
    "egr_syyrow_security_activerow_to_jsonrpadscaleset_masklensetseedsetvalsetweightshobj_descrip"
    "tionsindsprintfstatement_timestampstddevstring_aggstring_to_arraystripsubstrtable_to_xmltabl"
    "e_to_xml_and_xmlschematandtextto_jsonto_regclassto_regnamespaceto_regoperto_regoperatorto_re"
    "gprocto_regprocedureto_regroleto_regtypeto_tsqueryto_tsvectortransaction_timestampts_debugts"
    "_deletets_filterts_headlinets_lexizets_parsets_rankts_rank_cdts_rewritets_statts_token_typet"
    "squery_phrasetsvector_to_arraytsvector_update_triggertsvector_update_trigger_columntxid_curr"
    "enttxid_current_snapshottxid_snapshot_xiptxid_snapshot_xmaxtxid_snapshot_xmintxid_visible_in"
    "_snapshotunnestupper_incupper_infvariancewidthwidth_bucketxml_is_well_formedxml_is_well_form"
    "ed_contentxml_is_well_formed_documentxmlaggxmlcommentxmlconcatxmlelementxmlexistsxmlforestxm"
    "lparsexmlpixmlrootxmlserializexpathxpath_exists^(?:[<>=!%&+\\-*/|~^])rootwhitespacecomments^"
    "(?:[^*/]+)^(?:\\*\\/)^(?:.)pseudoColumnsnumbersstrings^(?:[^']+)^(?:'')complexIdentifiers^(?"
    ":[^\"]+)^(?:\"\")scopes[]delimiter.square.sql()delimiter.parenthesis.sqlredshift.sql{}\"'--/"
    "**/(-?\\d*\\.\\d\\w*)|([^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\)\\-\\=\\+\\[\\{\\]\\}\\\\\\|\\;"
    "\\:\\'\\\"\\,\\.\\<\\>\\/\\?\\s]+)text/x-redshift";

const blk_grammar *blk_grammar_redshift(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
