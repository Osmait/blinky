// The grammar of sql, of monaco-editor 0.57.0.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 2, 695, 12, 56, 68, 9, 6, 2, 2, 688, 1, 19, 0, 1, 603, 685, 661, 0, 0, 690, 691, 692, 0, 1,
    0, 0, 0, 0, 0, 0, 0, 0, 10, 11, 9, 7, 17, 8, 9, 25, 14, 7, 9, 8, 10, 14, 22, 10, 24, 44, 7, 6,
    10, 6, 7, 19, 20, 6, 16, 46, 11, 18, 15, 16, 20, 17, 18, 19, 17, 10, 11, 18, 11, 10, 13, 9,
    13, 12, 3, 3, 3, 7, 6, 2, 4, 3, 2, 4, 6, 9, 5, 5, 5, 4, 5, 4, 4, 5, 5, 8, 8, 2, 4, 5, 7, 7,
    11, 6, 8, 10, 14, 17, 15, 11, 9, 11, 12, 13, 6, 10, 9, 13, 14, 8, 7, 10, 10, 11, 13, 10, 6, 9,
    15, 15, 11, 11, 14, 12, 13, 3, 12, 5, 9, 8, 11, 3, 3, 3, 5, 6, 3, 4, 9, 11, 3, 10, 4, 15, 15,
    12, 7, 17, 16, 26, 4, 7, 5, 8, 11, 9, 10, 15, 12, 7, 16, 16, 13, 12, 23, 20, 19, 16, 13, 12,
    19, 9, 15, 8, 6, 8, 13, 10, 14, 18, 21, 13, 10, 13, 10, 10, 8, 20, 17, 7, 8, 13, 8, 8, 18, 17,
    23, 3, 7, 7, 10, 6, 5, 22, 12, 11, 17, 14, 13, 16, 4, 6, 8, 3, 6, 3, 4, 4, 4, 4, 7, 3, 3, 7,
    3, 5, 3, 5, 2, 5, 7, 4, 5, 4, 3, 4, 6, 3, 8, 12, 12, 16, 10, 8, 14, 21, 18, 5, 7, 7, 9, 9, 12,
    14, 17, 12, 23, 23, 9, 17, 13, 17, 9, 11, 18, 14, 16, 16, 9, 9, 11, 14, 14, 10, 7, 9, 12, 10,
    5, 4, 10, 20, 14, 9, 10, 7, 11, 14, 12, 12, 17, 9, 13, 16, 13, 14, 11, 10, 10, 12, 15, 8, 10,
    9, 11, 11, 4, 7, 9, 5, 4, 9, 6, 10, 6, 3, 5, 5, 5, 8, 9, 7, 9, 7, 5, 7, 5, 3, 5, 9, 7, 5, 15,
    8, 18, 12, 18, 10, 12, 13, 15, 14, 11, 13, 11, 34, 7, 9, 6, 9, 21, 5, 15, 12, 10, 7, 9, 15, 9,
    17, 6, 11, 23, 31, 33, 33, 13, 13, 22, 30, 23, 17, 20, 14, 8, 23, 5, 8, 6, 3, 3, 5, 8, 5, 6,
    7, 3, 2, 3, 9, 2, 6, 13, 13, 6, 6, 5, 3, 10, 4, 5, 6, 4, 2, 7, 8, 4, 7, 9, 16, 11, 5, 10, 5,
    9, 9, 6, 6, 7, 8, 7, 10, 10, 11, 8, 13, 6, 7, 12, 12, 6, 8, 4, 4, 10, 3, 7, 7, 7, 10, 8, 6, 4,
    4, 8, 10, 6, 11, 10, 4, 8, 11, 2, 6, 6, 4, 4, 4, 4, 3, 8, 6, 6, 9, 7, 9, 4, 7, 4, 7, 8, 7, 4,
    5, 5, 4, 10, 6, 5, 5, 9, 3, 7, 7, 5, 4, 8, 9, 3, 4, 6, 2, 4, 5, 5, 6, 6, 8, 4, 11, 15, 2, 6,
    9, 7, 5, 7, 9, 9, 5, 11, 6, 7, 3, 7, 8, 4, 9, 3, 4, 8, 4, 7, 5, 5, 6, 4, 5, 5, 12, 5, 6, 6, 5,
    8, 7, 4, 2, 7, 12, 4, 7, 7, 5, 7, 12, 2, 3, 6, 7, 2, 4, 4, 6, 5, 6, 6, 4, 8, 3, 7, 9, 6, 7, 4,
    8, 6, 9, 9, 7, 8, 7, 5, 5, 10, 4, 9, 6, 5, 5, 9, 5, 4, 8, 4, 11, 9, 10, 6, 7, 8, 7, 6, 11, 7,
    8, 6, 9, 6, 6, 8, 3, 8, 10, 4, 4, 4, 9, 6, 6, 6, 7, 13, 6, 7, 3, 7, 8, 4, 8, 3, 5, 7, 8, 8,
    10, 10, 5, 11, 4, 9, 8, 4, 4, 4, 9, 13, 15, 2, 3, 8, 4, 11, 9, 11, 7, 4, 4, 8, 7, 9, 6, 7, 10,
    5, 3, 5, 6, 5, 6, 7, 7, 4, 7, 7, 4, 8, 5, 5, 6, 4, 12, 7, 4, 5, 9, 4, 21, 4, 10, 8, 11, 9, 6,
    13, 7, 7, 10, 7, 18, 11, 7, 6, 10, 7, 6, 1, 1, 20, 1, 1, 25, 4, 1, 1, 1, 1, 2, 2, 2, 85, 10,
    661, 0, 24, 662, 24, 1, 663, 25, 2, 4, 27, 3, 667, 30, 1, 668, 31, 3, 669, 34, 2, 20, 36, 3,
    672, 39, 2, 24, 41, 3, 27, 44, 3, 678, 47, 9, 1, 0, 0, 0, 3, 0, 0, 1, 6, 0, 0, 2, 8, 0, 0, 3,
    15, 0, 0, 7, 17, 0, 0, 8, 18, 0, 0, 9, 19, 0, 0, 10, 22, 0, 0, 11, 23, 0, 0, 12, 26, 0, 0, 13,
    28, 0, 0, 14, 30, 0, 0, 15, 32, 0, 0, 16, 33, 0, 0, 17, 35, 0, 0, 18, 36, 0, 0, 19, 38, 0, 0,
    20, 39, 0, 0, 21, 41, 0, 0, 22, 42, 0, 0, 23, 44, 0, 0, 24, 45, 0, 0, 25, 660, 0, 0, 32, 6, 0,
    0, 33, 1, 0, 0, 34, 3, 0, 0, 35, 664, 0, 0, 36, 665, 0, 0, 37, 666, 0, 0, 38, 8, 0, 0, 39, 15,
    0, 0, 43, 17, 0, 0, 44, 18, 0, 0, 45, 19, 0, 0, 46, 22, 0, 0, 47, 670, 0, 0, 48, 671, 0, 0,
    49, 22, 0, 0, 50, 23, 0, 0, 51, 26, 0, 0, 52, 673, 0, 0, 53, 674, 0, 0, 54, 675, 0, 0, 55,
    676, 0, 0, 56, 677, 0, 0, 57, 26, 0, 0, 58, 28, 0, 0, 59, 30, 0, 0, 60, 32, 0, 0, 61, 33, 0,
    0, 62, 35, 0, 0, 63, 36, 0, 0, 64, 38, 0, 0, 65, 39, 0, 0, 66, 41, 0, 0, 67, 0, 0, 2, 0, 0, 0,
    0, 0, 0, 1, 0, 5, 4, 4, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 3, 0, 2, 6, 0, 0, 0, 0, 0, 0,
    0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 14, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 0,
    0, 0, 0, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 1, 0, 21, 4, 20, 0, 0, 0,
    0, 1, 0, 21, 4, 20, 0, 0, 0, 0, 1, 0, 25, 4, 24, 0, 0, 0, 0, 1, 0, 25, 4, 27, 0, 0, 0, 0, 0,
    0, 29, 0, 0, 0, 0, 0, 0, 1, 0, 31, 0, 0, 0, 0, 0, 0, 1, 0, 31, 0, 0, 0, 0, 0, 0, 1, 0, 34, 0,
    0, 0, 0, 0, 0, 1, 0, 34, 0, 0, 0, 0, 0, 0, 1, 0, 37, 0, 0, 0, 0, 0, 0, 1, 0, 37, 0, 0, 0, 0,
    0, 0, 1, 0, 40, 0, 0, 0, 0, 0, 0, 1, 0, 40, 0, 0, 0, 0, 0, 0, 0, 0, 43, 0, 0, 0, 0, 0, 0, 0,
    2, 0, 0, 0, 0, 0, 0, 0, 3, 2, 5, 31, 0, 0, 0, 0, 0, 0, 0, 46, 0, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0,
    0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 29, 0, 0, 0, 0, 0, 0, 0, 0, 14, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 46, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0,
    0, 0, 0, 0, 0, 1, 0, 5, 4, 4, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 1, 0, 5, 2, 0, 0, 0, 0,
    0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 3, 7, 2, 42, 0, 0, 0, 0, 0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 14,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 0, 0, 0,
    0, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 1, 0, 21, 4, 20, 0, 0, 0, 0, 1, 0, 21, 4, 20, 0, 0, 0, 0, 0,
    0, 21, 0, 0, 0, 0, 0, 0, 0, 0, 21, 0, 0, 0, 0, 0, 0, 1, 0, 21, 2, 0, 0, 0, 0, 0, 1, 0, 25, 4,
    24, 0, 0, 0, 0, 1, 0, 25, 4, 27, 0, 0, 0, 0, 0, 0, 14, 0, 0, 0, 0, 0, 0, 0, 0, 14, 0, 0, 0, 0,
    0, 0, 1, 0, 25, 2, 0, 0, 0, 0, 0, 0, 0, 14, 0, 0, 0, 0, 0, 0, 0, 0, 14, 0, 0, 0, 0, 0, 0, 1,
    0, 25, 2, 0, 0, 0, 0, 0, 0, 0, 29, 0, 0, 0, 0, 0, 0, 1, 0, 31, 0, 0, 0, 0, 0, 0, 1, 0, 31, 0,
    0, 0, 0, 0, 0, 1, 0, 34, 0, 0, 0, 0, 0, 0, 1, 0, 34, 0, 0, 0, 0, 0, 0, 1, 0, 37, 0, 0, 0, 0,
    0, 0, 1, 0, 37, 0, 0, 0, 0, 0, 0, 1, 0, 40, 0, 0, 0, 0, 0, 0, 1, 0, 40, 0, 0, 0, 0, 0, 0,
    UINT32_MAX, 4, 0, 4, 0, 0, 0, 5, UINT32_MAX, 4, 1, 26, UINT32_MAX, 4, 2, 27, UINT32_MAX, 4, 3,
    28, UINT32_MAX, 4, 4, 29, 0, 0, 0, 30, UINT32_MAX, 4, 5, 40, 0, 0, 0, 41, 0, 4, 4, 28, 32, 34,
    66, 253, 319, 365, 684, 4, 679, 680, 681, 682, 683, 684, 603, 694, 10, 11, 12, 13, 47, 48, 49,
    50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72,
    73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 75, 92, 93, 94,
    95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114,
    115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133,
    134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 151, 152,
    153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171,
    172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190,
    191, 192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209,
    210, 211, 212, 213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 223, 224, 225, 226, 227, 228,
    229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247,
    248, 249, 250, 251, 252, 253, 254, 255, 256, 257, 258, 259, 260, 261, 262, 263, 264, 265, 266,
    267, 268, 269, 270, 271, 272, 273, 274, 275, 276, 277, 278, 279, 280, 281, 282, 283, 284, 285,
    286, 287, 288, 289, 290, 291, 292, 293, 294, 295, 296, 297, 65, 298, 299, 300, 301, 302, 303,
    304, 305, 306, 67, 307, 308, 309, 310, 311, 312, 313, 314, 315, 316, 317, 318, 319, 320, 321,
    322, 323, 324, 325, 326, 327, 328, 329, 330, 331, 332, 333, 334, 335, 336, 337, 338, 339, 340,
    341, 342, 343, 344, 345, 346, 347, 348, 349, 350, 351, 352, 353, 354, 355, 356, 357, 358, 359,
    360, 361, 362, 363, 364, 47, 365, 366, 367, 368, 48, 49, 369, 370, 371, 372, 373, 374, 375,
    376, 108, 377, 378, 379, 50, 380, 381, 382, 383, 384, 385, 386, 387, 388, 389, 133, 390, 293,
    391, 392, 393, 394, 395, 396, 397, 195, 129, 398, 399, 400, 401, 402, 403, 404, 405, 406, 68,
    349, 407, 134, 408, 110, 409, 61, 410, 411, 412, 171, 271, 413, 414, 415, 180, 416, 417, 418,
    419, 420, 421, 422, 423, 424, 425, 426, 427, 428, 429, 430, 431, 432, 433, 434, 435, 436, 437,
    438, 439, 440, 441, 442, 443, 444, 445, 57, 446, 447, 448, 449, 450, 51, 451, 452, 453, 454,
    455, 456, 457, 458, 459, 460, 461, 462, 463, 464, 465, 466, 467, 69, 350, 468, 62, 469, 470,
    471, 472, 473, 474, 475, 476, 477, 478, 479, 480, 481, 169, 482, 483, 484, 485, 486, 52, 487,
    488, 489, 490, 491, 63, 492, 493, 494, 495, 496, 497, 58, 498, 499, 70, 331, 500, 64, 501,
    502, 503, 504, 505, 65, 506, 53, 507, 508, 509, 510, 299, 511, 512, 114, 513, 115, 514, 515,
    185, 516, 517, 518, 301, 519, 520, 521, 522, 523, 54, 524, 525, 71, 197, 526, 527, 528, 529,
    530, 531, 532, 533, 534, 535, 265, 266, 267, 268, 536, 55, 537, 538, 66, 539, 540, 541, 542,
    543, 544, 545, 546, 72, 547, 548, 549, 550, 551, 552, 553, 554, 555, 556, 557, 558, 559, 560,
    561, 562, 563, 564, 565, 566, 567, 568, 569, 570, 571, 572, 573, 574, 575, 304, 576, 577, 578,
    579, 580, 581, 582, 67, 583, 584, 585, 586, 587, 588, 589, 590, 591, 592, 593, 594, 595, 596,
    351, 352, 353, 597, 282, 598, 599, 600, 601, 602, 56, 309, 603, 604, 605, 606, 607, 608, 609,
    312, 116, 288, 610, 611, 612, 613, 614, 615, 616, 617, 618, 619, 620, 621, 622, 623, 624, 625,
    626, 627, 628, 629, 630, 631, 137, 632, 633, 59, 634, 635, 73, 343, 636, 314, 637, 638, 289,
    639, 640, 641, 642, 643, 644, 645, 646, 647, 648, 649, 650, 651, 652, 653, 654, 655, 656, 657,
    658, 193, 659, 10, 11, 12, 13, 693, 0, 0, 686, 687, 0, 0, 0, 679, 680, 0, 0, 0, 682, 683, 0,
    0, 1, 686, 687, 0, 0, 1, 679, 680, 0, 0, 1, 682, 683, 0, 0, 2, 686, 687, 0, 0, 2, 679, 680, 0,
    0, 2, 682, 683, 0, 0, 3, 686, 687, 0, 0, 3, 679, 680, 0, 0, 3, 682, 683, 0, 0, 3, 688, 688, 0,
    0, 3, 689, 689, 0, 0, 4, 686, 687, 0, 0, 4, 679, 680, 0, 0, 4, 682, 683, 0, 0, 4, 688, 688, 0,
    0, 4, 689, 689, 0, 0, 0, 685,
};

static const uint8_t text[] =
    "^(?:--+.*)comment.sql^(?:\\/\\*)commentcomment.quote.sql^(?:\\s+)white.sql^(?:[$][A-Za-z_]["
    "\\w@#$]*)predefined.sql$action$identity$rowguid$partitionidentifier.sql^(?:0[xX][0-9a-fA-F]*"
    ")number.sql^(?:[$][+-]*\\d*(\\.\\d*)?)^(?:((\\d+(\\.\\d*)?)|(\\.\\d+))([eE][\\-+]?\\d+)?)^(?"
    ":N')stringstring.sql^(?:')^(?:\\[)bracketedIdentifieridentifier.quote.sql^(?:\")quotedIdenti"
    "fier^(?:BEGIN\\s+(DISTRIBUTED\\s+)?TRAN(SACTION)?\\b)keyword.sql^(?:BEGIN\\s+TRY\\b)keyword."
    "try.sql^(?:END\\s+TRY\\b)^(?:BEGIN\\s+CATCH\\b)keyword.catch.sql^(?:END\\s+CATCH\\b)^(?:(BEG"
    "IN|CASE)\\b)keyword.block.sql^(?:END\\b)^(?:WHEN\\b)keyword.choice.sql^(?:THEN\\b)^(?:[;,.])"
    "delimiter.sql^(?:[()])^(?:[\\w@#$]+)operator.sqlallandanybetweenexistsinlikenotorsomeexcepti"
    "ntersectunionapplycrossfullinnerjoinleftouterrightcontainsfreetextisnullpivotunpivotmatched@"
    "@datefirst@@dbts@@langid@@language@@lock_timeout@@max_connections@@max_precision@@nestlevel@"
    "@options@@remserver@@servername@@servicename@@spid@@textsize@@version@@cursor_rows@@fetch_st"
    "atus@@procid@@error@@identity@@rowcount@@trancount@@connections@@cpu_busy@@idle@@io_busy@@pa"
    "cket_errors@@pack_received@@pack_sent@@timeticks@@total_errors@@total_read@@total_writeavgch"
    "ecksum_aggcountcount_biggroupinggrouping_idmaxminsumstdevstdevpvarvarpcume_distfirst_valuela"
    "glast_valueleadpercentile_contpercentile_discpercent_rankcollatecollationpropertytertiary_we"
    "ightsfederation_filtering_valuecastconvertparsetry_casttry_converttry_parseasymkey_idasymkey"
    "propertycertpropertycert_idcrypt_gen_randomdecryptbyasymkeydecryptbycertdecryptbykeydecryptb"
    "ykeyautoasymkeydecryptbykeyautocertdecryptbypassphraseencryptbyasymkeyencryptbycertencryptby"
    "keyencryptbypassphrasehashbytesis_objectsignedkey_guidkey_idkey_namesignbyasymkeysignbycerts"
    "ymkeypropertyverifysignedbycertverifysignedbyasymkeycursor_statusdatalengthident_currentiden"
    "t_incrident_seedidentitysql_variant_propertycurrent_timestampdateadddatediffdatefrompartsdat"
    "enamedatepartdatetime2frompartsdatetimefrompartsdatetimeoffsetfrompartsdayeomonthgetdategetu"
    "tcdateisdatemonthsmalldatetimefrompartsswitchoffsetsysdatetimesysdatetimeoffsetsysutcdatetim"
    "etimefrompartstodatetimeoffsetyearchoosecoalesceiifnullifabsacosasinatanatn2ceilingcoscotdeg"
    "reesexpfloorloglog10pipowerradiansrandroundsignsinsqrtsquaretanapp_nameapplock_modeapplock_t"
    "estassemblypropertycol_lengthcol_namecolumnpropertydatabase_principal_iddatabasepropertyexdb"
    "_iddb_namefile_idfile_idexfile_namefilegroup_idfilegroup_namefilegrouppropertyfilepropertyfu"
    "lltextcatalogpropertyfulltextservicepropertyindex_colindexkey_propertyindexpropertyobject_de"
    "finitionobject_idobject_nameobject_schema_nameobjectpropertyobjectpropertyexoriginal_db_name"
    "parsenameschema_idschema_namescope_identityserverpropertystats_datetype_idtype_nametypeprope"
    "rtydense_rankntilerankrow_numberpublishingservernameopendatasourceopenqueryopenrowsetopenxml"
    "certencodedcertprivatekeycurrent_userhas_dbaccesshas_perms_by_nameis_memberis_rolememberis_s"
    "rvrolememberloginpropertyoriginal_loginpermissionspwdencryptpwdcomparesession_usersessionpro"
    "pertysuser_idsuser_namesuser_sidsuser_snamesystem_useruseruser_iduser_nameasciicharcharindex"
    "concatdifferenceformatlenlowerltrimncharpatindexquotenamereplacereplicatereversertrimsoundex"
    "spacestrstuffsubstringunicodeupperbinary_checksumchecksumconnectionpropertycontext_infocurre"
    "nt_request_iderror_lineerror_numbererror_messageerror_procedureerror_severityerror_stateform"
    "atmessagegetansinullget_filestream_transaction_contexthost_idhost_nameisnullisnumericmin_act"
    "ive_rowversionnewidnewsequentialidrowcount_bigxact_statetextptrtextvalidcolumns_updatedevent"
    "datatrigger_nestlevelupdatechangetablechange_tracking_contextchange_tracking_current_version"
    "change_tracking_is_column_in_maskchange_tracking_min_valid_versioncontainstablefreetexttable"
    "semantickeyphrasetablesemanticsimilaritydetailstablesemanticsimilaritytablefiletablerootpath"
    "getfilenamespacepathgetpathlocatorpathnameget_transmission_statusabortabsoluteactionadaaddaf"
    "terallocatealteralwaysanalyzeareasascassertionatattachauthorizationautoincrementbackupbefore"
    "beginbitbit_lengthbothbreakbrowsebulkbycascadecascadedcasecatalogcharactercharacter_lengthch"
    "ar_lengthcheckcheckpointcloseclusteredcollationcolumncommitcomputeconflictconnectconnectionc"
    "onstraintconstraintscontinuecorrespondingcreatecurrentcurrent_datecurrent_timecursordatabase"
    "datedbccdeallocatedecdecimaldeclaredefaultdeferrabledeferreddeletedenydescdescribedescriptor"
    "detachdiagnosticsdisconnectdiskdistinctdistributeddodomaindoubledropdumpeachelseendend-exece"
    "rrlvlescapeexceptionexcludeexclusiveexecexecuteexitexplainexternalextractfailfalsefetchfilef"
    "illfactorfilterfirstfloatfollowingforforeignfortranfoundfromfunctiongeneratedgetglobglobalgo"
    "gotograntgroupgroupshavingholdlockhouridentitycolidentity_insertifignoreimmediateincludeinde"
    "xindexedindicatorinitiallyinputinsensitiveinsertinsteadintintegerintervalintoisolationkeykil"
    "llanguagelastleadinglevellimitlinenoloadlocalmatchmaterializedmergeminutemodulenamesnational"
    "naturalnextnonochecknonclusterednonenothingnotnullnullsnumericoctet_lengthofoffoffsetoffsets"
    "ononlyopenoptionorderothersoutputoveroverlapspadpartialpartitionpascalpercentplanpositionpra"
    "gmaprecedingprecisionpreparepreserveprimaryprintpriorprivilegesprocprocedurepublicqueryraise"
    "raiserrorrangereadreadtextrealreconfigurerecursivereferencesregexpreindexrelativereleaserena"
    "mereplicationrestorerestrictreturnreturningrevertrevokerollbackrowrowcountrowguidcolrowsrule"
    "savesavepointschemascrollsecondsectionsecurityauditselectsessionsetsetusershutdownsizesmalli"
    "ntsqlsqlcasqlcodesqlerrorsqlstatesqlwarningstatisticstabletablesampletemptemporarytextsizeth"
    "entiestimetimestamptimezone_hourtimezone_minutetotoptrailingtrantransactiontranslatetranslat"
    "iontriggertrimtruetruncatetsequalunboundeduniqueunknownupdatetextusageuseusingvacuumvalueval"
    "uesvarcharvaryingviewvirtualwaitforwhenwheneverwherewhilewindowwithwithin groupwithoutworkwr"
    "itewritetextzone^(?:[<>=!%&+\\-*/|~^])rootwhitespacecomments^(?:[^*/]+)^(?:\\*\\/)^(?:.)pseu"
    "doColumnsnumbersstrings^(?:[^']+)^(?:'')complexIdentifiers^(?:[^\\]]+)^(?:]])^(?:])^(?:[^\"]"
    "+)^(?:\"\")scopes[]delimiter.square.sql()delimiter.parenthesis.sql.sql{}\"'--/**/(-?\\d*\\."
    "\\d\\w*)|([^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\)\\-\\=\\+\\[\\{\\]\\}\\\\\\|\\;\\:\\'\\\"\\,"
    "\\.\\<\\>\\/\\?\\s]+)text/x-sql";

const blk_grammar *blk_grammar_sql(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
