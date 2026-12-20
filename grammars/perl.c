// The grammar of perl, of monaco-editor 0.57.0.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 0, 542, 17, 77, 102, 18, 5, 3, 3, 414, 1, 21, 0, 2, 531, 532, 451, 0, 0, 538, 0, 0, 0, 1,
    0, 0, 0, 0, 0, 0, 0, 0, 8, 10, 13, 12, 12, 12, 24, 12, 8, 4, 4, 7, 5, 2, 8, 2, 8, 3, 2, 3, 11,
    3, 2, 3, 7, 2, 6, 3, 2, 7, 5, 8, 2, 5, 4, 2, 3, 2, 2, 7, 8, 20, 2, 3, 6, 7, 2, 8, 4, 11, 2,
    10, 6, 11, 2, 9, 5, 8, 2, 11, 9, 10, 2, 8, 3, 10, 2, 10, 5, 5, 2, 3, 3, 6, 2, 4, 5, 6, 2, 4,
    6, 7, 2, 6, 6, 8, 2, 4, 6, 8, 2, 5, 6, 3, 2, 6, 2, 5, 2, 5, 4, 6, 2, 4, 3, 10, 2, 6, 3, 4, 2,
    8, 4, 6, 2, 4, 7, 5, 2, 8, 3, 7, 2, 8, 3, 4, 2, 8, 4, 5, 2, 13, 4, 4, 2, 13, 3, 5, 2, 10, 3,
    5, 2, 8, 5, 6, 2, 12, 6, 7, 3, 12, 9, 7, 6, 9, 4, 7, 5, 11, 9, 7, 5, 7, 4, 7, 8, 7, 4, 6, 5,
    11, 7, 8, 4, 14, 8, 4, 7, 16, 8, 7, 5, 11, 8, 3, 5, 8, 4, 4, 6, 8, 4, 4, 5, 8, 3, 5, 5, 13, 6,
    8, 5, 13, 7, 2, 5, 10, 5, 7, 4, 11, 6, 5, 5, 10, 7, 5, 3, 4, 9, 9, 6, 6, 6, 6, 5, 4, 5, 6, 8,
    4, 3, 7, 7, 3, 6, 5, 3, 5, 4, 3, 5, 4, 7, 5, 8, 3, 6, 6, 7, 5, 6, 3, 7, 4, 6, 4, 6, 4, 5, 7,
    7, 4, 4, 9, 3, 4, 8, 4, 4, 2, 10, 5, 4, 7, 9, 24, 4, 6, 6, 7, 5, 3, 16, 2, 1, 1, 1, 2, 2, 2,
    2, 1, 38, 2, 16, 24, 2, 3, 15, 2, 3, 6, 2, 7, 19, 2, 9, 3, 2, 12, 5, 2, 3, 4, 2, 3, 4, 2, 14,
    9, 2, 19, 7, 2, 3, 18, 2, 2, 23, 2, 2, 24, 2, 2, 13, 2, 12, 7, 2, 4, 4, 2, 5, 10, 2, 2, 9, 2,
    9, 11, 2, 12, 13, 2, 10, 14, 2, 10, 13, 2, 19, 3, 2, 18, 20, 2, 5, 7, 2, 6, 14, 2, 5, 4, 3,
    11, 8, 3, 24, 2, 20, 16, 2, 3, 18, 2, 3, 16, 3, 10, 29, 4, 3, 18, 4, 3, 22, 9, 3, 12, 4, 3,
    19, 2, 3, 16, 2, 3, 4, 2, 3, 13, 5, 6, 18, 4, 3, 23, 17, 3, 15, 16, 17, 13, 6, 10, 11, 6, 13,
    8, 11, 16, 31, 14, 29, 15, 75, 11, 33, 14, 29, 17, 34, 15, 8, 11, 9, 14, 4, 10, 7, 7, 8, 18,
    6, 10, 78, 8, 26, 10, 9, 9, 21, 11, 17, 21, 11, 21, 11, 20, 11, 17, 11, 36, 13, 23, 18, 11,
    17, 18, 11, 18, 11, 17, 11, 14, 11, 34, 13, 20, 17, 12, 17, 12, 17, 12, 16, 12, 13, 12, 32,
    14, 19, 3, 3, 7, 18, 15, 7, 23, 20, 8, 7, 15, 19, 11, 7, 11, 9, 1, 1, 22, 1, 1, 26, 1, 1, 21,
    4, 5, 1, 1, 1, 3, 3, 1, 85, 2, 11, 451, 0, 16, 452, 16, 3, 453, 19, 3, 454, 22, 1, 428, 23, 3,
    458, 26, 1, 431, 27, 7, 285, 34, 21, 508, 55, 2, 511, 57, 5, 510, 62, 1, 514, 63, 5, 515, 68,
    1, 518, 69, 2, 519, 71, 1, 433, 72, 2, 521, 74, 3, 1, 0, 0, 0, 3, 0, 0, 1, 5, 0, 0, 2, 7, 0,
    0, 3, 295, 0, 0, 10, 427, 0, 0, 14, 430, 0, 0, 15, 432, 0, 1, 16, 435, 0, 0, 17, 438, 0, 0,
    18, 439, 0, 0, 19, 441, 0, 0, 20, 443, 0, 0, 21, 445, 0, 0, 22, 447, 0, 0, 23, 449, 0, 0, 24,
    1, 0, 0, 25, 3, 0, 0, 26, 5, 0, 0, 27, 443, 0, 0, 28, 445, 0, 0, 29, 447, 0, 0, 30, 427, 0, 0,
    31, 427, 0, 0, 32, 455, 0, 0, 33, 457, 0, 0, 34, 430, 0, 0, 35, 430, 0, 0, 36, 459, 0, 0, 37,
    460, 0, 0, 38, 462, 0, 0, 39, 463, 0, 0, 40, 464, 0, 0, 41, 457, 0, 0, 42, 465, 0, 0, 43, 468,
    0, 0, 44, 470, 0, 0, 45, 472, 0, 0, 46, 474, 0, 0, 47, 476, 0, 0, 48, 478, 0, 0, 49, 479, 0,
    0, 50, 482, 0, 0, 51, 484, 0, 0, 52, 486, 0, 0, 53, 488, 0, 0, 54, 490, 0, 0, 55, 492, 0, 0,
    56, 493, 0, 0, 57, 495, 0, 0, 58, 497, 0, 0, 59, 499, 0, 0, 60, 501, 0, 0, 61, 503, 0, 0, 62,
    505, 0, 0, 63, 460, 0, 0, 64, 457, 0, 0, 65, 462, 0, 0, 70, 463, 0, 0, 71, 464, 0, 0, 72, 460,
    0, 0, 73, 457, 0, 0, 74, 512, 0, 0, 79, 462, 0, 0, 80, 463, 0, 0, 81, 464, 0, 0, 82, 460, 0,
    0, 83, 457, 0, 0, 84, 435, 0, 0, 89, 516, 0, 1, 90, 457, 0, 0, 95, 432, 0, 1, 96, 520, 0, 1,
    97, 457, 0, 0, 98, 462, 0, 0, 99, 463, 0, 0, 100, 464, 0, 0, 101, 0, 0, 2, 0, 0, 0, 0, 0, 0,
    0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 3, 0, 5, 9, 0, 0, 0, 0, 0, 0, 0, 8, 0,
    0, 0, 0, 0, 0, 0, 0, 42, 0, 0, 0, 0, 0, 0, 0, 0, 278, 0, 0, 0, 0, 0, 0, 1, 1, 0, 4, 285, 0, 0,
    0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 5, 2, 13, 0, 0, 0, 0, 0, 0, 0,
    278, 0, 0, 0, 0, 0, 0, 0, 0, 426, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 429, 4,
    428, 0, 0, 0, 0, 1, 0, 429, 4, 431, 0, 0, 0, 0, 1, 0, 434, 4, 433, 0, 0, 0, 0, 1, 0, 437, 5,
    436, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 440, 0, 0, 0, 0, 0, 0, 0, 0, 442, 0, 0, 0,
    0, 0, 0, 0, 0, 444, 0, 0, 0, 0, 0, 0, 0, 0, 446, 0, 0, 0, 0, 0, 0, 0, 0, 448, 0, 0, 0, 0, 0,
    0, 0, 0, 450, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 6,
    0, 0, 0, 0, 0, 0, 0, 0, 444, 0, 0, 0, 0, 0, 0, 0, 0, 446, 0, 0, 0, 0, 0, 0, 0, 0, 448, 0, 0,
    0, 0, 0, 0, 1, 0, 429, 4, 428, 0, 0, 0, 0, 1, 0, 429, 3, 0, 0, 0, 0, 0, 0, 0, 456, 0, 0, 0, 0,
    0, 0, 0, 0, 429, 0, 0, 0, 0, 0, 0, 1, 0, 429, 4, 431, 0, 0, 0, 0, 1, 0, 429, 3, 0, 0, 0, 0, 0,
    0, 0, 456, 0, 0, 0, 0, 0, 0, 0, 0, 461, 0, 0, 0, 0, 0, 0, 0, 0, 426, 0, 0, 0, 0, 0, 0, 0, 0,
    426, 0, 0, 0, 0, 0, 0, 0, 0, 426, 0, 0, 0, 0, 0, 0, 0, 0, 429, 0, 0, 0, 0, 0, 0, 1, 0, 467, 6,
    466, 0, 0, 0, 0, 1, 0, 467, 6, 469, 0, 0, 0, 0, 1, 0, 467, 6, 471, 0, 0, 0, 0, 1, 0, 467, 6,
    473, 0, 0, 0, 0, 1, 0, 467, 6, 475, 0, 0, 0, 0, 1, 0, 467, 7, 477, 0, 0, 0, 0, 1, 0, 467, 7,
    477, 0, 0, 0, 0, 1, 0, 481, 6, 480, 0, 0, 0, 0, 1, 0, 481, 6, 483, 0, 0, 0, 0, 1, 0, 481, 6,
    485, 0, 0, 0, 0, 1, 0, 481, 6, 487, 0, 0, 0, 0, 1, 0, 481, 6, 489, 0, 0, 0, 0, 1, 0, 481, 7,
    491, 0, 0, 0, 0, 1, 0, 481, 7, 491, 0, 0, 0, 0, 1, 0, 467, 6, 494, 0, 0, 0, 0, 1, 0, 467, 6,
    496, 0, 0, 0, 0, 1, 0, 467, 6, 498, 0, 0, 0, 0, 1, 0, 467, 6, 500, 0, 0, 0, 0, 1, 0, 467, 6,
    502, 0, 0, 0, 0, 1, 0, 467, 7, 504, 0, 0, 0, 0, 1, 0, 467, 7, 504, 0, 0, 0, 0, 0, 0, 456, 0,
    0, 0, 0, 0, 0, 3, 7, 3, 69, 0, 0, 0, 0, 0, 1, 0, 467, 2, 0, 0, 0, 0, 0, 1, 0, 467, 1, 0, 0, 0,
    0, 0, 0, 0, 429, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 426, 0, 0, 0, 0, 0, 0, 0,
    0, 426, 0, 0, 0, 0, 0, 0, 0, 0, 426, 0, 0, 0, 0, 0, 0, 0, 0, 509, 0, 0, 0, 0, 0, 0, 3, 10, 3,
    78, 0, 0, 0, 0, 0, 1, 0, 481, 4, 510, 0, 0, 0, 0, 1, 0, 481, 1, 0, 0, 0, 0, 0, 0, 0, 440, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 513, 3, 0, 0, 0, 0, 0, 0, 0, 426, 0, 0, 0, 0,
    0, 0, 0, 0, 426, 0, 0, 0, 0, 0, 0, 0, 0, 426, 0, 0, 0, 0, 0, 0, 0, 0, 456, 0, 0, 0, 0, 0, 0,
    3, 13, 3, 88, 0, 0, 0, 0, 0, 1, 0, 467, 2, 0, 0, 0, 0, 0, 1, 0, 467, 1, 0, 0, 0, 0, 0, 0, 0,
    429, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 437, 5, 436, 0, 0, 0, 0, 3, 16, 2, 94,
    0, 0, 0, 0, 0, 2, 413, 1, 0, 0, 0, 0, 0, 0, 1, 0, 437, 3, 0, 0, 0, 0, 0, 0, 0, 517, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 517, 0, 0, 0, 0, 0, 0, 1, 0, 434, 4, 433, 0, 0, 0,
    0, 1, 0, 42, 3, 0, 0, 0, 0, 0, 0, 0, 434, 0, 0, 0, 0, 0, 0, 0, 0, 426, 0, 0, 0, 0, 0, 0, 0, 0,
    426, 0, 0, 0, 0, 0, 0, 0, 0, 426, 0, 0, 0, 0, 0, 0, UINT32_MAX, 4, 0, 4, UINT32_MAX, 4, 1, 5,
    UINT32_MAX, 4, 2, 6, UINT32_MAX, 4, 3, 7, 0, 0, 0, 8, UINT32_MAX, 4, 4, 11, 0, 0, 0, 12,
    UINT32_MAX, 10, 506, 66, UINT32_MAX, 10, 507, 67, 0, 0, 0, 68, UINT32_MAX, 10, 506, 75,
    UINT32_MAX, 10, 507, 76, 0, 0, 0, 77, UINT32_MAX, 10, 506, 85, UINT32_MAX, 10, 507, 86, 0, 0,
    0, 87, 1, 10, 507, 91, 0, 0, 0, 93, 0, 33, 33, 235, 268, 6, 274, 9, 283, 130, 522, 523, 524,
    525, 526, 527, 528, 529, 530, 531, 540, 541, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20,
    21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 43, 44,
    45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67,
    68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90,
    91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110,
    111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129,
    130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148,
    149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167,
    168, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186,
    187, 188, 189, 190, 191, 192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205,
    206, 207, 208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 223, 224,
    225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239, 240, 241, 242, 243,
    244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256, 257, 258, 259, 260, 261, 262,
    263, 264, 265, 266, 267, 268, 269, 270, 271, 272, 273, 274, 275, 276, 277, 279, 280, 281, 282,
    283, 284, 286, 287, 288, 289, 290, 291, 292, 293, 294, 296, 297, 298, 299, 300, 301, 302, 303,
    304, 305, 306, 307, 308, 309, 310, 311, 312, 313, 314, 315, 316, 317, 318, 319, 320, 321, 322,
    323, 324, 325, 326, 327, 328, 329, 330, 331, 332, 333, 334, 335, 336, 337, 338, 339, 340, 341,
    342, 343, 344, 345, 346, 347, 348, 349, 350, 351, 352, 353, 354, 355, 356, 357, 358, 359, 360,
    361, 362, 363, 364, 365, 366, 367, 368, 369, 370, 371, 372, 373, 374, 375, 376, 377, 378, 379,
    380, 381, 382, 383, 384, 385, 386, 387, 388, 389, 390, 391, 392, 393, 394, 395, 396, 397, 398,
    399, 400, 401, 402, 403, 404, 405, 406, 407, 408, 409, 410, 411, 412, 413, 414, 415, 416, 417,
    418, 419, 420, 421, 422, 423, 424, 425, 92, 539, 0, 0, 522, 523, 0, 0, 0, 528, 529, 0, 0, 0,
    525, 526, 0, 0, 1, 522, 523, 0, 0, 1, 528, 529, 0, 0, 1, 525, 526, 0, 0, 2, 522, 523, 0, 0, 2,
    528, 529, 0, 0, 2, 525, 526, 0, 0, 3, 522, 523, 0, 0, 3, 528, 529, 0, 0, 3, 525, 526, 0, 0, 3,
    533, 533, 0, 0, 3, 534, 534, 0, 0, 3, 535, 535, 0, 0, 4, 522, 523, 0, 0, 4, 528, 529, 0, 0, 4,
    525, 526, 0, 0, 4, 533, 533, 0, 0, 4, 534, 534, 0, 0, 4, 535, 535, 0, 0, 0, 536, 0, 537,
};

static const uint8_t text[] =
    "^(?:\\s+)white.perl^(?:(^#!.*$))metatag.perl^(?:(^#.*$))comment.perl^(?:[a-zA-Z\\-_][\\w\\-_"
    "]*)keyword.perl__DATA__elselock__END__elsiflt__FILE__eq__LINE__expnesub__PACKAGE__fornoandfo"
    "reachorunlesscmpgepackageuntilcontinuegtwhileCOREifxordole__DIE____WARN__type.identifier.per"
    "l-AENDlengthsetpgrp-Bendgrentlinksetpriority-bendhostentlistensetprotoent-Cendnetentlocalset"
    "pwent-cendprotoentlocaltimesetservent-dendpwentlogsetsockopt-eendserventlstatshift-feofmapsh"
    "mctl-gevalmkdirshmget-kexecmsgctlshmread-lexistsmsggetshmwrite-Mexitmsgrcvshutdown-Ofcntlmsg"
    "sndsin-ofilenomysleep-pflocknextsocket-rforknotsocketpair-Rformatoctsort-Sformlineopensplice"
    "-sgetcopendirsplit-Tgetgrentordsprintf-tgetgrgidoursqrt-ugetgrnampacksrand-wgethostbyaddrpip"
    "estat-Wgethostbynamepopstate-Xgethostentposstudy-xgetloginprintsubstr-zgetnetbyaddrprintfsym"
    "linkabsgetnetbynameprototypesyscallacceptgetnetentpushsysopenalarmgetpeernamequotemetasysrea"
    "datan2getpgrprandsysseekAUTOLOADgetppidreadsystemBEGINgetpriorityreaddirsyswritebindgetproto"
    "bynamereadlinetellbinmodegetprotobynumberreadlinktelldirblessgetprotoentreadpipetiebreakgetp"
    "wentrecvtiedcallergetpwnamredotimechdirgetpwuidreftimesCHECKgetservbynamerenametruncatechmod"
    "getservbyportrequireucchompgetserventresetucfirstchopgetsocknamereturnumaskchowngetsockoptre"
    "verseundefchrglobrewinddirUNITCHECKchrootgmtimerindexunlinkclosegotormdirunpackclosedirgreps"
    "ayunshiftconnecthexscalaruntiecosindexseekusecryptINITseekdirutimedbmcloseintselectvaluesdbm"
    "openioctlsemctlvecdefinedjoinsemgetwaitdeletekeyssemopwaitpidDESTROYkillsendwantarraydielast"
    "setgrentwarndumplcsethostentwriteeachlcfirstsetnetentvariable.predefined.perlARGVSTDERRSTDOU"
    "TARGVOUTSTDINENVquotedConstructsqrmsqqqqxqwtry^(?:[\\$@%][*@#?\\+\\-\\$!\\w\\\\\\^><~:;\\.]+"
    ")$!$^RE_TRIE_MAXBUF$LAST_REGEXP_CODE_RESULT$\"$^S$LIST_SEPARATOR$#$^T$MATCH$$$^TAINT$MULTILI"
    "NE_MATCHING$%$^UNICODE$NR$&$^UTF8LOCALE$OFMT$'$^V$OFS$($^W$ORS$)$^WARNING_BITS$OS_ERROR$*$^W"
    "IDE_SYSTEM_CALLS$OSNAME$+$^X$OUTPUT_AUTO_FLUSH$,$_$OUTPUT_FIELD_SEPARATOR$-$`$OUTPUT_RECORD_"
    "SEPARATOR$.$a$PERL_VERSION$/$ACCUMULATOR$PERLDB$0$ARG$PID$:$ARGV$POSTMATCH$;$b$PREMATCH$<$BA"
    "SETIME$PROCESS_ID$=$CHILD_ERROR$PROGRAM_NAME$>$COMPILING$REAL_GROUP_ID$?$DEBUGGING$REAL_USER"
    "_ID$@$EFFECTIVE_GROUP_ID$RS$[$EFFECTIVE_USER_ID$SUBSCRIPT_SEPARATOR$\\$EGID$SUBSEP$]$ERRNO$S"
    "YSTEM_FD_MAX$^$EUID$UID$^A$EVAL_ERROR$WARNING$^C$EXCEPTIONS_BEING_CAUGHT$|$^CHILD_ERROR_NATI"
    "VE$EXECUTABLE_NAME$~$^D$EXTENDED_OS_ERROR%!$^E$FORMAT_FORMFEED%^H$^ENCODING$FORMAT_LINE_BREA"
    "K_CHARACTERS%ENV$^F$FORMAT_LINES_LEFT%INC$^H$FORMAT_LINES_PER_PAGE%OVERLOAD$^I$FORMAT_NAME%S"
    "IG$^L$FORMAT_PAGE_NUMBER@+$^M$FORMAT_TOP_NAME@-$^N$GID@_$^O$INPLACE_EDIT@ARGV$^OPEN$INPUT_LI"
    "NE_NUMBER@INC$^P$INPUT_RECORD_SEPARATOR@LAST_MATCH_START$^R$LAST_MATCH_END$^RE_DEBUG_FLAGS$L"
    "AST_PAREN_MATCHvariable.perl^(?:')stringBodystring.perl^(?:\")dblStringBody^(?:=\\w)perldocB"
    "odycomment.doc.perl^(?:<<\\s*['\"`]?([\\w\\-]+)['\"`]?)heredocBody.$1string.heredoc.delimite"
    "r.perl^(?:[{}\\[\\]()])^(?:[\\/](?:(?:\\[(?:\\\\]|[^\\]])+\\])|(?:\\\\\\/|[^\\]\\/]))*[\\/]"
    "\\w*\\s*(?=[).,;]|$))regexp.perl^(?:(?:[:+\\-\\^*$&%@=<>!?|\\/~\\.]))operators.perl^(?:\\d*"
    "\\.\\d+([eE][\\-+]?\\d+)?)number.float.perl^(?:0[xX][0-9a-fA-F_]*[0-9a-fA-F])number.hex.perl"
    "^(?:\\d+)number.perl^(?:[,;])delimiter.perlrootwhitespacenumbersstrings^(?:\\\\')string.esca"
    "pe.perl^(?:.)dblStrings^(?:(?:\\\\(?:[abfnrtv\\\\\"']|x[0-9A-Fa-f]{1,4}|u[0-9A-Fa-f]{4}|U[0-"
    "9A-Fa-f]{8})))^(?:\\\\.)string.escape.invalid.perl^(?:\\$\\w+)^(?:@\\w+)^(?:%\\w+)^(?:(q|qw|"
    "tr|y)\\s*\\()qstring.(.)string.delim.perl^(?:(q|qw|tr|y)\\s*\\[)qstring.[.]^(?:(q|qw|tr|y)\\"
    "s*\\{)qstring.{.}^(?:(q|qw|tr|y)\\s*<)qstring.<.>^(?:(q|qw|tr|y)#)qstring.#.#^(?:(q|qw|tr|y)"
    "\\s*([^A-Za-z0-9#\\s]))qstring.$2.$2^(?:(q|qw|tr|y)\\s+(\\w))^(?:(qr|m|s)\\s*\\()qregexp.(.)"
    "regexp.delim.perl^(?:(qr|m|s)\\s*\\[)qregexp.[.]^(?:(qr|m|s)\\s*\\{)qregexp.{.}^(?:(qr|m|s)"
    "\\s*<)qregexp.<.>^(?:(qr|m|s)#)qregexp.#.#^(?:(qr|m|s)\\s*([^A-Za-z0-9_#\\s]))qregexp.$2.$2^"
    "(?:(qr|m|s)\\s+(\\w))^(?:(qq|qx)\\s*\\()qqstring.(.)^(?:(qq|qx)\\s*\\[)qqstring.[.]^(?:(qq|q"
    "x)\\s*\\{)qqstring.{.}^(?:(qq|qx)\\s*<)qqstring.<.>^(?:(qq|qx)#)qqstring.#.#^(?:(qq|qx)\\s*("
    "[^A-Za-z0-9#\\s]))qqstring.$2.$2^(?:(qq|qx)\\s+(\\w))$S3$S2qstringregexp.escape.perlregexpMo"
    "difiersqregexp^(?:[msixpodualngcer]+)regexp.modifier.perlqqstringheredoc^(?:([\\w\\-]+)$)str"
    "ing.heredoc.perlheredocBodyperldoc^(?:=cut\\b)variables{}delimiter.bracket.perl()delimiter.p"
    "arenthesis.perl[]delimiter.square.perlperl.perl\"'`.pl.pm#(-?\\d*\\.\\d\\w*)|([^\\`\\~\\!\\@"
    "\\#\\$\\%\\^\\&\\*\\(\\)\\-\\=\\+\\[\\{\\]\\}\\\\\\|\\;\\:\\'\\\"\\,\\.\\<\\>\\/\\?\\s]+)plt"
    "ext/x-perl";

const blk_grammar *blk_grammar_perl(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
