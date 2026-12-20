// The grammar of sol, of monaco-editor 0.57.0.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 0, 1310, 5, 38, 47, 4, 2, 4, 3, 1246, 1, 20, 0, 1, 1302, 1303, 1283, 0, 0, 1305, 1306,
    1307, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 17, 10, 6, 8, 8, 7, 5, 6, 8, 8, 11, 7, 6, 4, 3, 4, 4, 5,
    6, 3, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6,
    6, 6, 6, 4, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
    7, 7, 7, 7, 7, 4, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7,
    7, 7, 7, 7, 7, 7, 7, 7, 5, 8, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 10, 10, 10, 10, 10, 10, 10, 10,
    10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 8, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 10, 10,
    10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 9, 10, 10, 10, 10, 10, 10,
    10, 10, 10, 10, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 9,
    10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11,
    11, 11, 11, 11, 11, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11, 11, 11,
    11, 11, 11, 11, 11, 11, 11, 11, 11, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11,
    11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10,
    11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10,
    10, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 9, 10, 10, 10, 10, 10, 10, 10, 10,
    10, 10, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 9, 10, 10, 10, 10, 10, 10, 10, 10,
    10, 10, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10,
    10, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10,
    11, 11, 11, 11, 11, 11, 11, 11, 11, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11,
    11, 11, 11, 11, 11, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 12, 12, 12, 12, 12,
    12, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 12, 12, 12, 12, 12, 10, 11, 11, 11,
    11, 11, 11, 11, 11, 11, 11, 11, 12, 12, 12, 12, 12, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11,
    11, 11, 12, 12, 12, 12, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 12, 12, 10, 11,
    11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 12, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11,
    11, 12, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 10, 11, 11, 11, 11, 11, 11, 11, 11,
    11, 11, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 10, 11, 11, 11, 11, 11, 11, 11, 11, 10, 11,
    11, 11, 11, 11, 11, 11, 10, 11, 11, 11, 11, 11, 11, 10, 11, 11, 11, 11, 11, 10, 11, 11, 11,
    11, 10, 11, 11, 11, 10, 11, 11, 10, 11, 10, 6, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10,
    11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 9, 10, 10, 10,
    10, 10, 10, 10, 10, 10, 10, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11,
    11, 11, 11, 11, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 12, 12, 12, 12, 12, 12,
    12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11,
    12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 10, 11, 11, 11, 11, 11,
    11, 11, 11, 11, 11, 11, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 10,
    11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12,
    12, 12, 12, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 12, 12, 12, 12, 12, 12, 12,
    12, 12, 12, 12, 12, 12, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 12, 12, 12, 12,
    12, 12, 12, 12, 12, 12, 12, 12, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 12, 12,
    12, 12, 12, 12, 12, 12, 12, 12, 12, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 12,
    12, 12, 12, 12, 12, 12, 12, 12, 12, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 12,
    12, 12, 12, 12, 12, 12, 12, 12, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 12, 12,
    12, 12, 12, 12, 12, 12, 10, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 11, 12, 12, 12, 12, 12,
    12, 12, 12, 11, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 13, 13, 13, 13, 13, 13, 13, 11,
    12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 13, 13, 13, 13, 13, 13, 11, 12, 12, 12, 12, 12,
    12, 12, 12, 12, 12, 12, 13, 13, 13, 13, 13, 11, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12,
    13, 13, 13, 13, 11, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 13, 13, 13, 11, 12, 12, 12,
    12, 12, 12, 12, 12, 12, 12, 12, 13, 13, 11, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 13,
    11, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12, 11, 12, 12, 12, 12, 12, 12, 12, 12, 12, 12,
    11, 12, 12, 12, 12, 12, 12, 12, 12, 12, 11, 12, 12, 12, 12, 12, 12, 12, 12, 11, 12, 12, 12,
    12, 12, 12, 12, 11, 12, 12, 12, 12, 12, 12, 11, 12, 12, 12, 12, 12, 11, 12, 12, 12, 12, 11,
    12, 12, 12, 11, 12, 12, 11, 12, 11, 5, 4, 3, 7, 7, 6, 8, 9, 7, 4, 5, 3, 6, 8, 2, 4, 3, 5, 2,
    5, 8, 5, 7, 6, 7, 3, 2, 4, 5, 14, 15, 17, 10, 15, 9, 7, 11, 12, 15, 14, 12, 11, 11, 15, 38,
    30, 13, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 3, 2, 2, 2,
    2, 2, 2, 2, 2, 3, 3, 4, 40, 16, 42, 72, 14, 56, 16, 60, 17, 53, 10, 45, 10, 20, 18, 6, 10, 13,
    86, 17, 6, 4, 10, 12, 9, 10, 12, 78, 8, 25, 1, 1, 19, 1, 1, 25, 1, 1, 20, 19, 3, 4, 1, 2, 2,
    2, 85, 10, 1283, 0, 24, 1284, 24, 4, 1213, 28, 3, 1210, 31, 3, 13, 34, 4, 1, 0, 0, 0, 1208, 0,
    0, 4, 1209, 0, 0, 5, 1212, 0, 0, 6, 1215, 0, 0, 7, 1216, 0, 0, 8, 1218, 0, 1, 9, 1220, 0, 0,
    10, 1221, 0, 0, 11, 1222, 0, 0, 12, 1223, 0, 0, 13, 1262, 0, 0, 17, 1264, 0, 0, 18, 1265, 0,
    0, 19, 1267, 0, 0, 20, 1269, 0, 0, 21, 1271, 0, 0, 22, 1273, 0, 0, 23, 1274, 0, 0, 24, 1275,
    0, 0, 25, 1277, 0, 0, 26, 1279, 0, 0, 27, 1280, 0, 0, 28, 1282, 0, 0, 32, 1208, 0, 0, 33,
    1209, 0, 0, 34, 1212, 0, 0, 35, 1215, 0, 0, 36, 1285, 0, 0, 37, 1286, 0, 0, 38, 1287, 0, 0,
    39, 1285, 0, 0, 40, 1286, 0, 0, 41, 1287, 0, 0, 42, 1288, 0, 0, 43, 1289, 0, 0, 44, 1290, 0,
    0, 45, 1277, 0, 0, 46, 3, 0, 2, 3, 0, 0, 0, 0, 0, 1, 3, 2, 0, 0, 0, 0, 0, 0, 0, 0, 1207, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1211, 4, 1210, 0, 0,
    0, 0, 1, 0, 1214, 4, 1213, 0, 0, 0, 0, 0, 0, 1214, 0, 0, 0, 0, 0, 0, 0, 0, 1217, 0, 0, 0, 0,
    0, 0, 0, 0, 1219, 0, 0, 0, 0, 0, 0, 0, 0, 1219, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0,
    0, 2, 0, 0, 0, 0, 0, 0, 0, 3, 2, 2, 16, 0, 0, 0, 0, 0, 0, 0, 1224, 0, 0, 0, 0, 0, 0, 1, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1263, 0, 0, 0, 0, 0, 0, 0, 0, 1263, 0, 0,
    0, 0, 0, 0, 0, 0, 1266, 0, 0, 0, 0, 0, 0, 0, 0, 1268, 0, 0, 0, 0, 0, 0, 0, 0, 1270, 0, 0, 0,
    0, 0, 0, 0, 0, 1272, 0, 0, 0, 0, 0, 0, 0, 0, 1272, 0, 0, 0, 0, 0, 0, 0, 0, 1224, 0, 0, 0, 0,
    0, 0, 0, 0, 1276, 0, 0, 0, 0, 0, 0, 1, 0, 1278, 4, 13, 0, 0, 0, 0, 0, 0, 1278, 0, 0, 0, 0, 0,
    0, 2, 1243, 3, 0, 0, 0, 0, 0, 0, 0, 0, 1278, 0, 0, 0, 0, 0, 0, 0, 0, 1281, 0, 0, 0, 0, 0, 0,
    0, 0, 1278, 0, 0, 0, 0, 0, 0, 0, 0, 1276, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0,
    1211, 4, 1210, 0, 0, 0, 0, 1, 0, 1214, 4, 1213, 0, 0, 0, 0, 0, 0, 1214, 0, 0, 0, 0, 0, 0, 0,
    0, 1214, 0, 0, 0, 0, 0, 0, 1, 0, 1214, 2, 0, 0, 0, 0, 0, 0, 0, 1214, 0, 0, 0, 0, 0, 0, 0, 0,
    1211, 0, 0, 0, 0, 0, 0, 1, 0, 1211, 2, 0, 0, 0, 0, 0, 0, 0, 1211, 0, 0, 0, 0, 0, 0, 0, 0,
    1278, 0, 0, 0, 0, 0, 0, 0, 0, 1281, 0, 0, 0, 0, 0, 0, 0, 0, 1291, 0, 0, 0, 0, 0, 0, 1, 0,
    1278, 2, 0, 0, 0, 0, 0, UINT32_MAX, 4, 0, 1, 0, 0, 0, 2, UINT32_MAX, 4, 1, 14, 0, 0, 0, 15, 0,
    1206, 1206, 37, 1292, 1293, 1294, 1295, 1296, 1297, 1298, 1299, 1300, 1227, 1226, 1301, 1302,
    4, 1309, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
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
    248, 249, 250, 251, 252, 253, 254, 255, 256, 257, 258, 259, 260, 261, 262, 263, 264, 265, 266,
    267, 268, 269, 270, 271, 272, 273, 274, 275, 276, 277, 278, 279, 280, 281, 282, 283, 284, 285,
    286, 287, 288, 289, 290, 291, 292, 293, 294, 295, 296, 297, 298, 299, 300, 301, 302, 303, 304,
    305, 306, 307, 308, 309, 310, 311, 312, 313, 314, 315, 316, 317, 318, 319, 320, 321, 322, 323,
    324, 325, 326, 327, 328, 329, 330, 331, 332, 333, 334, 335, 336, 337, 338, 339, 340, 341, 342,
    343, 344, 345, 346, 347, 348, 349, 350, 351, 352, 353, 354, 355, 356, 357, 358, 359, 360, 361,
    362, 363, 364, 365, 366, 367, 368, 369, 370, 371, 372, 373, 374, 375, 376, 377, 378, 379, 380,
    381, 382, 383, 384, 385, 386, 387, 388, 389, 390, 391, 392, 393, 394, 395, 396, 397, 398, 399,
    400, 401, 402, 403, 404, 405, 406, 407, 408, 409, 410, 411, 412, 413, 414, 415, 416, 417, 418,
    419, 420, 421, 422, 423, 424, 425, 426, 427, 428, 429, 430, 431, 432, 433, 434, 435, 436, 437,
    438, 439, 440, 441, 442, 443, 444, 445, 446, 447, 448, 449, 450, 451, 452, 453, 454, 455, 456,
    457, 458, 459, 460, 461, 462, 463, 464, 465, 466, 467, 468, 469, 470, 471, 472, 473, 474, 475,
    476, 477, 478, 479, 480, 481, 482, 483, 484, 485, 486, 487, 488, 489, 490, 491, 492, 493, 494,
    495, 496, 497, 498, 499, 500, 501, 502, 503, 504, 505, 506, 507, 508, 509, 510, 511, 512, 513,
    514, 515, 516, 517, 518, 519, 520, 521, 522, 523, 524, 525, 526, 527, 528, 529, 530, 531, 532,
    533, 534, 535, 536, 537, 538, 539, 540, 541, 542, 543, 544, 545, 546, 547, 548, 549, 550, 551,
    552, 553, 554, 555, 556, 557, 558, 559, 560, 561, 562, 563, 564, 565, 566, 567, 568, 569, 570,
    571, 572, 573, 574, 575, 576, 577, 578, 579, 580, 581, 582, 583, 584, 585, 586, 587, 588, 589,
    590, 591, 592, 593, 594, 595, 596, 597, 598, 599, 600, 601, 602, 603, 604, 605, 606, 607, 608,
    609, 610, 611, 612, 613, 614, 615, 616, 617, 618, 619, 620, 621, 622, 623, 624, 625, 626, 627,
    628, 629, 630, 631, 632, 633, 634, 635, 636, 637, 638, 639, 640, 641, 642, 643, 644, 645, 646,
    647, 648, 649, 650, 651, 652, 653, 654, 655, 656, 657, 658, 659, 660, 661, 662, 663, 664, 665,
    666, 667, 668, 669, 670, 671, 672, 673, 674, 675, 676, 677, 678, 679, 680, 681, 682, 683, 684,
    685, 686, 687, 688, 689, 690, 691, 692, 693, 694, 695, 696, 697, 698, 699, 700, 701, 702, 703,
    704, 705, 706, 707, 708, 709, 710, 711, 712, 713, 714, 715, 716, 717, 718, 719, 720, 721, 722,
    723, 724, 725, 726, 727, 728, 729, 730, 731, 732, 733, 734, 735, 736, 737, 738, 739, 740, 741,
    742, 743, 744, 745, 746, 747, 748, 749, 750, 751, 752, 753, 754, 755, 756, 757, 758, 759, 760,
    761, 762, 763, 764, 765, 766, 767, 768, 769, 770, 771, 772, 773, 774, 775, 776, 777, 778, 779,
    780, 781, 782, 783, 784, 785, 786, 787, 788, 789, 790, 791, 792, 793, 794, 795, 796, 797, 798,
    799, 800, 801, 802, 803, 804, 805, 806, 807, 808, 809, 810, 811, 812, 813, 814, 815, 816, 817,
    818, 819, 820, 821, 822, 823, 824, 825, 826, 827, 828, 829, 830, 831, 832, 833, 834, 835, 836,
    837, 838, 839, 840, 841, 842, 843, 844, 845, 846, 847, 848, 849, 850, 851, 852, 853, 854, 855,
    856, 857, 858, 859, 860, 861, 862, 863, 864, 865, 866, 867, 868, 869, 870, 871, 872, 873, 874,
    875, 876, 877, 878, 879, 880, 881, 882, 883, 884, 885, 886, 887, 888, 889, 890, 891, 892, 893,
    894, 895, 896, 897, 898, 899, 900, 901, 902, 903, 904, 905, 906, 907, 908, 909, 910, 911, 912,
    913, 914, 915, 916, 917, 918, 919, 920, 921, 922, 923, 924, 925, 926, 927, 928, 929, 930, 931,
    932, 933, 934, 935, 936, 937, 938, 939, 940, 941, 942, 943, 944, 945, 946, 947, 948, 949, 950,
    951, 952, 953, 954, 955, 956, 957, 958, 959, 960, 961, 962, 963, 964, 965, 966, 967, 968, 969,
    970, 971, 972, 973, 974, 975, 976, 977, 978, 979, 980, 981, 982, 983, 984, 985, 986, 987, 988,
    989, 990, 991, 992, 993, 994, 995, 996, 997, 998, 999, 1000, 1001, 1002, 1003, 1004, 1005,
    1006, 1007, 1008, 1009, 1010, 1011, 1012, 1013, 1014, 1015, 1016, 1017, 1018, 1019, 1020,
    1021, 1022, 1023, 1024, 1025, 1026, 1027, 1028, 1029, 1030, 1031, 1032, 1033, 1034, 1035,
    1036, 1037, 1038, 1039, 1040, 1041, 1042, 1043, 1044, 1045, 1046, 1047, 1048, 1049, 1050,
    1051, 1052, 1053, 1054, 1055, 1056, 1057, 1058, 1059, 1060, 1061, 1062, 1063, 1064, 1065,
    1066, 1067, 1068, 1069, 1070, 1071, 1072, 1073, 1074, 1075, 1076, 1077, 1078, 1079, 1080,
    1081, 1082, 1083, 1084, 1085, 1086, 1087, 1088, 1089, 1090, 1091, 1092, 1093, 1094, 1095,
    1096, 1097, 1098, 1099, 1100, 1101, 1102, 1103, 1104, 1105, 1106, 1107, 1108, 1109, 1110,
    1111, 1112, 1113, 1114, 1115, 1116, 1117, 1118, 1119, 1120, 1121, 1122, 1123, 1124, 1125,
    1126, 1127, 1128, 1129, 1130, 1131, 1132, 1133, 1134, 1135, 1136, 1137, 1138, 1139, 1140,
    1141, 1142, 1143, 1144, 1145, 1146, 1147, 1148, 1149, 1150, 1151, 1152, 1153, 1154, 1155,
    1156, 1157, 1158, 1159, 1160, 1161, 1162, 1163, 1164, 1165, 1166, 1167, 1168, 1169, 1170,
    1171, 1172, 1173, 1174, 1175, 1176, 1177, 1178, 1179, 1180, 1181, 1182, 1183, 1184, 1185,
    1186, 1187, 1188, 1189, 1190, 1191, 1192, 1193, 1194, 1193, 1194, 1195, 1196, 1197, 1198,
    1199, 1200, 1201, 1202, 1203, 1204, 1205, 1206, 1225, 1226, 1227, 1228, 1229, 1230, 1231,
    1232, 1233, 1234, 1235, 1236, 1237, 1238, 1239, 1240, 1241, 1242, 1243, 1244, 1245, 1246,
    1247, 1248, 1249, 1250, 1251, 1252, 1253, 1254, 1255, 1256, 1257, 1258, 1259, 1260, 1261, 29,
    30, 31, 1308, 0, 0, 1292, 1293, 0, 0, 0, 1298, 1299, 0, 0, 0, 1295, 1296, 0, 0, 0, 1227, 1226,
    0, 0, 1, 1292, 1293, 0, 0, 1, 1298, 1299, 0, 0, 1, 1295, 1296, 0, 0, 1, 1227, 1226, 0, 0, 2,
    1292, 1293, 0, 0, 2, 1298, 1299, 0, 0, 2, 1295, 1296, 0, 0, 2, 1227, 1226, 0, 0, 3, 1304,
    1304, 3, 0, 3, 1292, 1293, 3, 0, 3, 1298, 1299, 3, 0, 3, 1295, 1296, 3, 0, 4, 1304, 1304, 3,
    0, 4, 1292, 1293, 3, 0, 4, 1298, 1299, 3, 0, 4, 1295, 1296, 3, 0, 0, 1303,
};

static const uint8_t text[] =
    "^(?:[a-zA-Z_]\\w*)keyword.$0pragmasoliditycontractlibraryusingstructfunctionmodifierconstruc"
    "toraddressstringboolIntUintByteFixedUfixedintint8int16int24int32int40int48int56int64int72int"
    "80int88int96int104int112int120int128int136int144int152int160int168int176int184int192int200in"
    "t208int216int224int232int240int248int256uintuint8uint16uint24uint32uint40uint48uint56uint64u"
    "int72uint80uint88uint96uint104uint112uint120uint128uint136uint144uint152uint160uint168uint17"
    "6uint184uint192uint200uint208uint216uint224uint232uint240uint248uint256bytebytesbytes1bytes2"
    "bytes3bytes4bytes5bytes6bytes7bytes8bytes9bytes10bytes11bytes12bytes13bytes14bytes15bytes16b"
    "ytes17bytes18bytes19bytes20bytes21bytes22bytes23bytes24bytes25bytes26bytes27bytes28bytes29by"
    "tes30bytes31bytes32fixedfixed0x8fixed0x16fixed0x24fixed0x32fixed0x40fixed0x48fixed0x56fixed0"
    "x64fixed0x72fixed0x80fixed0x88fixed0x96fixed0x104fixed0x112fixed0x120fixed0x128fixed0x136fix"
    "ed0x144fixed0x152fixed0x160fixed0x168fixed0x176fixed0x184fixed0x192fixed0x200fixed0x208fixed"
    "0x216fixed0x224fixed0x232fixed0x240fixed0x248fixed0x256fixed8x8fixed8x16fixed8x24fixed8x32fi"
    "xed8x40fixed8x48fixed8x56fixed8x64fixed8x72fixed8x80fixed8x88fixed8x96fixed8x104fixed8x112fi"
    "xed8x120fixed8x128fixed8x136fixed8x144fixed8x152fixed8x160fixed8x168fixed8x176fixed8x184fixe"
    "d8x192fixed8x200fixed8x208fixed8x216fixed8x224fixed8x232fixed8x240fixed8x248fixed16x8fixed16"
    "x16fixed16x24fixed16x32fixed16x40fixed16x48fixed16x56fixed16x64fixed16x72fixed16x80fixed16x8"
    "8fixed16x96fixed16x104fixed16x112fixed16x120fixed16x128fixed16x136fixed16x144fixed16x152fixe"
    "d16x160fixed16x168fixed16x176fixed16x184fixed16x192fixed16x200fixed16x208fixed16x216fixed16x"
    "224fixed16x232fixed16x240fixed24x8fixed24x16fixed24x24fixed24x32fixed24x40fixed24x48fixed24x"
    "56fixed24x64fixed24x72fixed24x80fixed24x88fixed24x96fixed24x104fixed24x112fixed24x120fixed24"
    "x128fixed24x136fixed24x144fixed24x152fixed24x160fixed24x168fixed24x176fixed24x184fixed24x192"
    "fixed24x200fixed24x208fixed24x216fixed24x224fixed24x232fixed32x8fixed32x16fixed32x24fixed32x"
    "32fixed32x40fixed32x48fixed32x56fixed32x64fixed32x72fixed32x80fixed32x88fixed32x96fixed32x10"
    "4fixed32x112fixed32x120fixed32x128fixed32x136fixed32x144fixed32x152fixed32x160fixed32x168fix"
    "ed32x176fixed32x184fixed32x192fixed32x200fixed32x208fixed32x216fixed32x224fixed40x8fixed40x1"
    "6fixed40x24fixed40x32fixed40x40fixed40x48fixed40x56fixed40x64fixed40x72fixed40x80fixed40x88f"
    "ixed40x96fixed40x104fixed40x112fixed40x120fixed40x128fixed40x136fixed40x144fixed40x152fixed4"
    "0x160fixed40x168fixed40x176fixed40x184fixed40x192fixed40x200fixed40x208fixed40x216fixed48x8f"
    "ixed48x16fixed48x24fixed48x32fixed48x40fixed48x48fixed48x56fixed48x64fixed48x72fixed48x80fix"
    "ed48x88fixed48x96fixed48x104fixed48x112fixed48x120fixed48x128fixed48x136fixed48x144fixed48x1"
    "52fixed48x160fixed48x168fixed48x176fixed48x184fixed48x192fixed48x200fixed48x208fixed56x8fixe"
    "d56x16fixed56x24fixed56x32fixed56x40fixed56x48fixed56x56fixed56x64fixed56x72fixed56x80fixed5"
    "6x88fixed56x96fixed56x104fixed56x112fixed56x120fixed56x128fixed56x136fixed56x144fixed56x152f"
    "ixed56x160fixed56x168fixed56x176fixed56x184fixed56x192fixed56x200fixed64x8fixed64x16fixed64x"
    "24fixed64x32fixed64x40fixed64x48fixed64x56fixed64x64fixed64x72fixed64x80fixed64x88fixed64x96"
    "fixed64x104fixed64x112fixed64x120fixed64x128fixed64x136fixed64x144fixed64x152fixed64x160fixe"
    "d64x168fixed64x176fixed64x184fixed64x192fixed72x8fixed72x16fixed72x24fixed72x32fixed72x40fix"
    "ed72x48fixed72x56fixed72x64fixed72x72fixed72x80fixed72x88fixed72x96fixed72x104fixed72x112fix"
    "ed72x120fixed72x128fixed72x136fixed72x144fixed72x152fixed72x160fixed72x168fixed72x176fixed72"
    "x184fixed80x8fixed80x16fixed80x24fixed80x32fixed80x40fixed80x48fixed80x56fixed80x64fixed80x7"
    "2fixed80x80fixed80x88fixed80x96fixed80x104fixed80x112fixed80x120fixed80x128fixed80x136fixed8"
    "0x144fixed80x152fixed80x160fixed80x168fixed80x176fixed88x8fixed88x16fixed88x24fixed88x32fixe"
    "d88x40fixed88x48fixed88x56fixed88x64fixed88x72fixed88x80fixed88x88fixed88x96fixed88x104fixed"
    "88x112fixed88x120fixed88x128fixed88x136fixed88x144fixed88x152fixed88x160fixed88x168fixed96x8"
    "fixed96x16fixed96x24fixed96x32fixed96x40fixed96x48fixed96x56fixed96x64fixed96x72fixed96x80fi"
    "xed96x88fixed96x96fixed96x104fixed96x112fixed96x120fixed96x128fixed96x136fixed96x144fixed96x"
    "152fixed96x160fixed104x8fixed104x16fixed104x24fixed104x32fixed104x40fixed104x48fixed104x56fi"
    "xed104x64fixed104x72fixed104x80fixed104x88fixed104x96fixed104x104fixed104x112fixed104x120fix"
    "ed104x128fixed104x136fixed104x144fixed104x152fixed112x8fixed112x16fixed112x24fixed112x32fixe"
    "d112x40fixed112x48fixed112x56fixed112x64fixed112x72fixed112x80fixed112x88fixed112x96fixed112"
    "x104fixed112x112fixed112x120fixed112x128fixed112x136fixed112x144fixed120x8fixed120x16fixed12"
    "0x24fixed120x32fixed120x40fixed120x48fixed120x56fixed120x64fixed120x72fixed120x80fixed120x88"
    "fixed120x96fixed120x104fixed120x112fixed120x120fixed120x128fixed120x136fixed128x8fixed128x16"
    "fixed128x24fixed128x32fixed128x40fixed128x48fixed128x56fixed128x64fixed128x72fixed128x80fixe"
    "d128x88fixed128x96fixed128x104fixed128x112fixed128x120fixed128x128fixed136x8fixed136x16fixed"
    "136x24fixed136x32fixed136x40fixed136x48fixed136x56fixed136x64fixed136x72fixed136x80fixed136x"
    "88fixed136x96fixed136x104fixed136x112fixed136x120fixed144x8fixed144x16fixed144x24fixed144x32"
    "fixed144x40fixed144x48fixed144x56fixed144x64fixed144x72fixed144x80fixed144x88fixed144x96fixe"
    "d144x104fixed144x112fixed152x8fixed152x16fixed152x24fixed152x32fixed152x40fixed152x48fixed15"
    "2x56fixed152x64fixed152x72fixed152x80fixed152x88fixed152x96fixed152x104fixed160x8fixed160x16"
    "fixed160x24fixed160x32fixed160x40fixed160x48fixed160x56fixed160x64fixed160x72fixed160x80fixe"
    "d160x88fixed160x96fixed168x8fixed168x16fixed168x24fixed168x32fixed168x40fixed168x48fixed168x"
    "56fixed168x64fixed168x72fixed168x80fixed168x88fixed176x8fixed176x16fixed176x24fixed176x32fix"
    "ed176x40fixed176x48fixed176x56fixed176x64fixed176x72fixed176x80fixed184x8fixed184x16fixed184"
    "x24fixed184x32fixed184x40fixed184x48fixed184x56fixed184x64fixed184x72fixed192x8fixed192x16fi"
    "xed192x24fixed192x32fixed192x40fixed192x48fixed192x56fixed192x64fixed200x8fixed200x16fixed20"
    "0x24fixed200x32fixed200x40fixed200x48fixed200x56fixed208x8fixed208x16fixed208x24fixed208x32f"
    "ixed208x40fixed208x48fixed216x8fixed216x16fixed216x24fixed216x32fixed216x40fixed224x8fixed22"
    "4x16fixed224x24fixed224x32fixed232x8fixed232x16fixed232x24fixed240x8fixed240x16fixed248x8ufi"
    "xedufixed0x8ufixed0x16ufixed0x24ufixed0x32ufixed0x40ufixed0x48ufixed0x56ufixed0x64ufixed0x72"
    "ufixed0x80ufixed0x88ufixed0x96ufixed0x104ufixed0x112ufixed0x120ufixed0x128ufixed0x136ufixed0"
    "x144ufixed0x152ufixed0x160ufixed0x168ufixed0x176ufixed0x184ufixed0x192ufixed0x200ufixed0x208"
    "ufixed0x216ufixed0x224ufixed0x232ufixed0x240ufixed0x248ufixed0x256ufixed8x8ufixed8x16ufixed8"
    "x24ufixed8x32ufixed8x40ufixed8x48ufixed8x56ufixed8x64ufixed8x72ufixed8x80ufixed8x88ufixed8x9"
    "6ufixed8x104ufixed8x112ufixed8x120ufixed8x128ufixed8x136ufixed8x144ufixed8x152ufixed8x160ufi"
    "xed8x168ufixed8x176ufixed8x184ufixed8x192ufixed8x200ufixed8x208ufixed8x216ufixed8x224ufixed8"
    "x232ufixed8x240ufixed8x248ufixed16x8ufixed16x16ufixed16x24ufixed16x32ufixed16x40ufixed16x48u"
    "fixed16x56ufixed16x64ufixed16x72ufixed16x80ufixed16x88ufixed16x96ufixed16x104ufixed16x112ufi"
    "xed16x120ufixed16x128ufixed16x136ufixed16x144ufixed16x152ufixed16x160ufixed16x168ufixed16x17"
    "6ufixed16x184ufixed16x192ufixed16x200ufixed16x208ufixed16x216ufixed16x224ufixed16x232ufixed1"
    "6x240ufixed24x8ufixed24x16ufixed24x24ufixed24x32ufixed24x40ufixed24x48ufixed24x56ufixed24x64"
    "ufixed24x72ufixed24x80ufixed24x88ufixed24x96ufixed24x104ufixed24x112ufixed24x120ufixed24x128"
    "ufixed24x136ufixed24x144ufixed24x152ufixed24x160ufixed24x168ufixed24x176ufixed24x184ufixed24"
    "x192ufixed24x200ufixed24x208ufixed24x216ufixed24x224ufixed24x232ufixed32x8ufixed32x16ufixed3"
    "2x24ufixed32x32ufixed32x40ufixed32x48ufixed32x56ufixed32x64ufixed32x72ufixed32x80ufixed32x88"
    "ufixed32x96ufixed32x104ufixed32x112ufixed32x120ufixed32x128ufixed32x136ufixed32x144ufixed32x"
    "152ufixed32x160ufixed32x168ufixed32x176ufixed32x184ufixed32x192ufixed32x200ufixed32x208ufixe"
    "d32x216ufixed32x224ufixed40x8ufixed40x16ufixed40x24ufixed40x32ufixed40x40ufixed40x48ufixed40"
    "x56ufixed40x64ufixed40x72ufixed40x80ufixed40x88ufixed40x96ufixed40x104ufixed40x112ufixed40x1"
    "20ufixed40x128ufixed40x136ufixed40x144ufixed40x152ufixed40x160ufixed40x168ufixed40x176ufixed"
    "40x184ufixed40x192ufixed40x200ufixed40x208ufixed40x216ufixed48x8ufixed48x16ufixed48x24ufixed"
    "48x32ufixed48x40ufixed48x48ufixed48x56ufixed48x64ufixed48x72ufixed48x80ufixed48x88ufixed48x9"
    "6ufixed48x104ufixed48x112ufixed48x120ufixed48x128ufixed48x136ufixed48x144ufixed48x152ufixed4"
    "8x160ufixed48x168ufixed48x176ufixed48x184ufixed48x192ufixed48x200ufixed48x208ufixed56x8ufixe"
    "d56x16ufixed56x24ufixed56x32ufixed56x40ufixed56x48ufixed56x56ufixed56x64ufixed56x72ufixed56x"
    "80ufixed56x88ufixed56x96ufixed56x104ufixed56x112ufixed56x120ufixed56x128ufixed56x136ufixed56"
    "x144ufixed56x152ufixed56x160ufixed56x168ufixed56x176ufixed56x184ufixed56x192ufixed56x200ufix"
    "ed64x8ufixed64x16ufixed64x24ufixed64x32ufixed64x40ufixed64x48ufixed64x56ufixed64x64ufixed64x"
    "72ufixed64x80ufixed64x88ufixed64x96ufixed64x104ufixed64x112ufixed64x120ufixed64x128ufixed64x"
    "136ufixed64x144ufixed64x152ufixed64x160ufixed64x168ufixed64x176ufixed64x184ufixed64x192ufixe"
    "d72x8ufixed72x16ufixed72x24ufixed72x32ufixed72x40ufixed72x48ufixed72x56ufixed72x64ufixed72x7"
    "2ufixed72x80ufixed72x88ufixed72x96ufixed72x104ufixed72x112ufixed72x120ufixed72x128ufixed72x1"
    "36ufixed72x144ufixed72x152ufixed72x160ufixed72x168ufixed72x176ufixed72x184ufixed80x8ufixed80"
    "x16ufixed80x24ufixed80x32ufixed80x40ufixed80x48ufixed80x56ufixed80x64ufixed80x72ufixed80x80u"
    "fixed80x88ufixed80x96ufixed80x104ufixed80x112ufixed80x120ufixed80x128ufixed80x136ufixed80x14"
    "4ufixed80x152ufixed80x160ufixed80x168ufixed80x176ufixed88x8ufixed88x16ufixed88x24ufixed88x32"
    "ufixed88x40ufixed88x48ufixed88x56ufixed88x64ufixed88x72ufixed88x80ufixed88x88ufixed88x96ufix"
    "ed88x104ufixed88x112ufixed88x120ufixed88x128ufixed88x136ufixed88x144ufixed88x152ufixed88x160"
    "ufixed88x168ufixed96x8ufixed96x16ufixed96x24ufixed96x32ufixed96x40ufixed96x48ufixed96x56ufix"
    "ed96x64ufixed96x72ufixed96x80ufixed96x88ufixed96x96ufixed96x104ufixed96x112ufixed96x120ufixe"
    "d96x128ufixed96x136ufixed96x144ufixed96x152ufixed96x160ufixed104x8ufixed104x16ufixed104x24uf"
    "ixed104x32ufixed104x40ufixed104x48ufixed104x56ufixed104x64ufixed104x72ufixed104x80ufixed104x"
    "88ufixed104x96ufixed104x104ufixed104x112ufixed104x120ufixed104x128ufixed104x136ufixed104x144"
    "ufixed104x152ufixed112x8ufixed112x16ufixed112x24ufixed112x32ufixed112x40ufixed112x48ufixed11"
    "2x56ufixed112x64ufixed112x72ufixed112x80ufixed112x88ufixed112x96ufixed112x104ufixed112x112uf"
    "ixed112x120ufixed112x128ufixed112x136ufixed112x144ufixed120x8ufixed120x16ufixed120x24ufixed1"
    "20x32ufixed120x40ufixed120x48ufixed120x56ufixed120x64ufixed120x72ufixed120x80ufixed120x88ufi"
    "xed120x96ufixed120x104ufixed120x112ufixed120x120ufixed120x128ufixed120x136ufixed128x8ufixed1"
    "28x16ufixed128x24ufixed128x32ufixed128x40ufixed128x48ufixed128x56ufixed128x64ufixed128x72ufi"
    "xed128x80ufixed128x88ufixed128x96ufixed128x104ufixed128x112ufixed128x120ufixed128x128ufixed1"
    "36x8ufixed136x16ufixed136x24ufixed136x32ufixed136x40ufixed136x48ufixed136x56ufixed136x64ufix"
    "ed136x72ufixed136x80ufixed136x88ufixed136x96ufixed136x104ufixed136x112ufixed136x120ufixed144"
    "x8ufixed144x16ufixed144x24ufixed144x32ufixed144x40ufixed144x48ufixed144x56ufixed144x64ufixed"
    "144x72ufixed144x80ufixed144x88ufixed144x96ufixed144x104ufixed144x112ufixed152x8ufixed152x16u"
    "fixed152x24ufixed152x32ufixed152x40ufixed152x48ufixed152x56ufixed152x64ufixed152x72ufixed152"
    "x80ufixed152x88ufixed152x96ufixed152x104ufixed160x8ufixed160x16ufixed160x24ufixed160x32ufixe"
    "d160x40ufixed160x48ufixed160x56ufixed160x64ufixed160x72ufixed160x80ufixed160x88ufixed160x96u"
    "fixed168x8ufixed168x16ufixed168x24ufixed168x32ufixed168x40ufixed168x48ufixed168x56ufixed168x"
    "64ufixed168x72ufixed168x80ufixed168x88ufixed176x8ufixed176x16ufixed176x24ufixed176x32ufixed1"
    "76x40ufixed176x48ufixed176x56ufixed176x64ufixed176x72ufixed176x80ufixed184x8ufixed184x16ufix"
    "ed184x24ufixed184x32ufixed184x40ufixed184x48ufixed184x56ufixed184x64ufixed184x72ufixed192x8u"
    "fixed192x16ufixed192x24ufixed192x32ufixed192x40ufixed192x48ufixed192x56ufixed192x64ufixed200"
    "x8ufixed200x16ufixed200x24ufixed200x32ufixed200x40ufixed200x48ufixed200x56ufixed208x8ufixed2"
    "08x16ufixed208x24ufixed208x32ufixed208x40ufixed208x48ufixed216x8ufixed216x16ufixed216x24ufix"
    "ed216x32ufixed216x40ufixed224x8ufixed224x16ufixed224x24ufixed224x32ufixed232x8ufixed232x16uf"
    "ixed232x24ufixed240x8ufixed240x16ufixed248x8eventenumletmappingprivatepublicexternalinherite"
    "dpayabletruefalsevarimportconstantifelseforwhiledobreakcontinuethrowreturnsreturnsuicidenewi"
    "sthissuperidentifier.sol^(?:[ \\t\\r\\n]+)^(?:\\/\\*\\*(?!\\/))doccommentcomment.doc.sol^(?:"
    "\\/\\*)commentcomment.sol^(?:\\/\\/.*$)^(?:\\[\\[.*\\]\\])annotation.sol^(?:\\s*#\\w+)keywor"
    "d.sol^(?:int\\d*)^(?:[{}()\\[\\]])^(?:[<>](?!(?:[=><!~?:&|+\\-*\\/\\^%]+)))^(?:(?:[=><!~?:&|"
    "+\\-*\\/\\^%]+))delimiter.sol=><!~?:==<=>=!=&&||++--+-*/&|^%<<>>>>>+=-=*=/=&=|=^=%=<<=>>=>>>"
    "=^(?:\\d*\\d+[eE]([\\-+]?\\d+)?((?:[fFlL]?)))number.float.sol^(?:\\d*\\.\\d+([eE][\\-+]?\\d+"
    ")?((?:[fFlL]?)))^(?:0[xX][0-9a-fA-F']*[0-9a-fA-F]((?:(ll|LL|u|U|l|L)?(ll|LL|u|U|l|L)?)))numb"
    "er.hex.sol^(?:0[0-7']*[0-7]((?:(ll|LL|u|U|l|L)?(ll|LL|u|U|l|L)?)))number.octal.sol^(?:0[bB]["
    "0-1']*[0-1]((?:(ll|LL|u|U|l|L)?(ll|LL|u|U|l|L)?)))number.binary.sol^(?:\\d[\\d']*\\d((?:(ll|"
    "LL|u|U|l|L)?(ll|LL|u|U|l|L)?)))number.sol^(?:\\d((?:(ll|LL|u|U|l|L)?(ll|LL|u|U|l|L)?)))^(?:["
    ";,.])^(?:\"([^\"\\\\]|\\\\.)*$)string.invalid.sol^(?:\")string.sol^(?:'[^\\\\']')^(?:(')((?:"
    "\\\\(?:[abfnrtv\\\\\"']|x[0-9A-Fa-f]{1,4}|u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{8})))('))string.escap"
    "e.sol^(?:')rootwhitespace^(?:[^\\/*]+)^(?:\\*\\/)^(?:[\\/*])^(?:[^\\\\\"]+)^(?:(?:\\\\(?:[ab"
    "fnrtv\\\\\"']|x[0-9A-Fa-f]{1,4}|u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{8})))^(?:\\\\.)string.escape.in"
    "valid.sol{}delimiter.curly.sol()delimiter.parenthesis.sol[]delimiter.square.soldelimiter.ang"
    "le.solsol.sol\"///**/(-?\\d*\\.\\d\\w*)|([^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\)\\-\\=\\+\\["
    "\\{\\]\\}\\\\\\|\\;\\:\\'\\\"\\,\\.\\<\\>\\/\\?\\s]+)text/x-sol";

const blk_grammar *blk_grammar_sol(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
