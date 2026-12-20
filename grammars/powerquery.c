// The grammar of powerquery, of monaco-editor 0.57.0.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 0, 856, 6, 24, 38, 11, 8, 3, 6, 793, 1, 17, 0, 2, 843, 844, 826, 0, 0, 847, 848, 849, 0, 1,
    0, 0, 0, 0, 0, 0, 0, 0, 16, 19, 29, 15, 22, 13, 24, 9, 17, 7, 6, 3, 10, 4, 4, 7, 6, 4, 4, 8,
    12, 8, 4, 6, 4, 6, 5, 8, 10, 2, 4, 4, 5, 5, 2, 2, 2, 3, 4, 9, 7, 6, 4, 4, 3, 4, 11, 9, 4, 9,
    7, 14, 7, 5, 9, 13, 9, 6, 5, 12, 3, 3, 2, 13, 34, 11, 8, 11, 19, 21, 9, 14, 14, 16, 13, 13, 9,
    13, 17, 8, 12, 11, 13, 16, 13, 14, 9, 10, 10, 10, 9, 18, 13, 13, 9, 12, 17, 9, 9, 11, 15, 10,
    13, 15, 14, 15, 11, 21, 17, 24, 25, 11, 10, 9, 17, 9, 15, 9, 8, 14, 47, 19, 15, 13, 15, 10,
    23, 20, 15, 20, 25, 26, 25, 18, 19, 13, 14, 15, 17, 10, 11, 15, 15, 23, 13, 13, 13, 37, 39,
    19, 17, 22, 19, 20, 19, 18, 19, 17, 17, 19, 28, 28, 28, 19, 17, 22, 30, 30, 30, 9, 20, 18, 31,
    35, 29, 31, 28, 15, 20, 16, 26, 12, 32, 21, 19, 22, 28, 29, 15, 19, 13, 15, 15, 16, 22, 14,
    13, 12, 12, 14, 16, 13, 13, 8, 14, 18, 14, 16, 13, 15, 17, 14, 14, 9, 13, 19, 21, 23, 20, 20,
    16, 18, 18, 20, 22, 19, 19, 20, 17, 17, 20, 22, 22, 24, 26, 23, 23, 24, 21, 21, 19, 15, 10,
    14, 18, 15, 17, 19, 16, 16, 13, 11, 16, 15, 9, 16, 13, 22, 13, 21, 17, 24, 26, 26, 21, 23, 23,
    25, 25, 23, 25, 27, 27, 29, 29, 27, 17, 13, 17, 15, 26, 24, 17, 25, 21, 21, 23, 23, 20, 21,
    19, 18, 19, 22, 24, 12, 22, 17, 28, 11, 13, 13, 17, 14, 16, 16, 17, 15, 18, 19, 21, 21, 14,
    12, 21, 14, 17, 19, 19, 21, 14, 13, 15, 12, 13, 15, 20, 21, 24, 9, 20, 18, 15, 13, 10, 17, 10,
    10, 10, 9, 19, 13, 14, 16, 14, 14, 12, 15, 12, 14, 12, 12, 11, 12, 13, 16, 16, 10, 15, 18, 14,
    10, 15, 13, 14, 13, 10, 11, 13, 16, 14, 15, 12, 9, 10, 15, 15, 8, 9, 11, 8, 9, 9, 10, 17, 12,
    15, 18, 14, 12, 11, 10, 17, 16, 16, 24, 16, 16, 11, 25, 17, 17, 12, 11, 11, 20, 9, 9, 22, 8,
    10, 14, 18, 10, 8, 12, 16, 14, 8, 14, 10, 11, 11, 11, 12, 17, 17, 16, 23, 24, 17, 19, 10, 11,
    10, 16, 11, 15, 20, 13, 12, 12, 9, 10, 12, 10, 19, 12, 13, 20, 12, 24, 16, 22, 14, 11, 10, 11,
    11, 10, 11, 13, 10, 15, 10, 16, 11, 15, 15, 19, 16, 15, 14, 12, 17, 17, 21, 18, 15, 16, 16,
    19, 19, 20, 19, 13, 14, 22, 20, 21, 20, 18, 15, 18, 26, 16, 19, 16, 17, 11, 9, 23, 32, 29, 33,
    27, 29, 26, 35, 30, 12, 13, 24, 26, 15, 15, 20, 19, 12, 26, 19, 12, 12, 17, 17, 19, 13, 20,
    14, 17, 17, 19, 14, 21, 22, 24, 23, 14, 12, 25, 14, 11, 12, 16, 17, 14, 20, 17, 14, 15, 11,
    16, 16, 16, 13, 10, 10, 10, 11, 20, 20, 9, 10, 9, 10, 16, 15, 21, 11, 16, 19, 19, 13, 20, 11,
    19, 18, 17, 24, 16, 26, 19, 20, 12, 24, 17, 25, 33, 17, 18, 17, 14, 12, 19, 16, 26, 15, 10,
    10, 17, 15, 12, 15, 12, 26, 26, 22, 19, 15, 13, 25, 10, 18, 22, 22, 22, 23, 17, 19, 7, 20, 22,
    10, 12, 13, 8, 13, 11, 9, 15, 11, 11, 10, 11, 12, 11, 13, 15, 18, 11, 10, 11, 16, 11, 12, 17,
    11, 10, 13, 10, 15, 13, 11, 9, 12, 14, 10, 14, 9, 13, 9, 11, 11, 16, 13, 11, 16, 17, 11, 16,
    14, 23, 31, 19, 7, 15, 17, 13, 16, 15, 17, 18, 21, 16, 14, 13, 16, 10, 20, 11, 20, 9, 9, 8,
    13, 12, 12, 14, 14, 8, 14, 14, 17, 20, 20, 21, 17, 14, 10, 27, 19, 14, 12, 8, 17, 12, 10, 21,
    18, 25, 26, 25, 19, 22, 19, 16, 28, 20, 15, 10, 10, 12, 10, 12, 11, 13, 17, 18, 16, 16, 15,
    21, 22, 23, 26, 23, 24, 23, 18, 14, 17, 18, 18, 19, 13, 14, 18, 19, 20, 8, 14, 10, 23, 9, 23,
    14, 16, 15, 19, 20, 19, 15, 16, 17, 16, 14, 15, 24, 26, 25, 17, 19, 23, 15, 23, 30, 23, 29,
    27, 32, 40, 29, 37, 30, 18, 29, 20, 18, 17, 20, 19, 16, 22, 18, 18, 16, 13, 14, 15, 14, 13,
    27, 8, 8, 9, 7, 10, 12, 6, 6, 9, 15, 59, 9, 12, 4, 10, 8, 9, 6, 7, 7, 16, 1, 1, 19, 1, 1, 21,
    1, 1, 24, 10, 3, 1, 4, 2, 2, 2, 85, 2, 1, 11, 13, 17, 826, 0, 15, 827, 15, 1, 828, 16, 2, 816,
    18, 2, 831, 20, 1, 820, 21, 3, 1, 0, 0, 0, 3, 0, 0, 1, 5, 0, 0, 2, 7, 0, 0, 3, 9, 0, 0, 4, 65,
    0, 0, 12, 121, 0, 0, 16, 812, 0, 0, 21, 813, 0, 0, 22, 815, 0, 0, 23, 818, 0, 0, 24, 819, 0,
    0, 25, 822, 0, 0, 26, 823, 0, 0, 27, 824, 0, 0, 28, 813, 0, 0, 29, 815, 0, 0, 30, 818, 0, 0,
    31, 829, 0, 0, 32, 830, 0, 0, 33, 819, 0, 0, 34, 832, 0, 0, 35, 819, 0, 0, 36, 830, 0, 0, 37,
    0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 8, 0,
    0, 0, 0, 0, 0, 3, 0, 6, 11, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 29, 0, 0, 0, 0,
    0, 0, 0, 0, 47, 0, 0, 0, 0, 0, 0, 0, 0, 52, 0, 0, 0, 0, 0, 0, 0, 0, 60, 0, 0, 0, 0, 0, 0, 0,
    0, 64, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 6, 2, 15, 0, 0, 0, 0, 0, 0, 0, 10, 0,
    0, 0, 0, 0, 0, 0, 0, 64, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 8, 3, 20, 0, 0, 0, 0,
    0, 0, 0, 122, 0, 0, 0, 0, 0, 0, 0, 0, 47, 0, 0, 0, 0, 0, 0, 0, 0, 64, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 64, 0, 0, 0, 0, 0, 0, 0, 0, 814, 0, 0, 0, 0, 0, 0, 1, 0, 817, 4,
    816, 0, 0, 0, 0, 0, 0, 817, 0, 0, 0, 0, 0, 0, 1, 0, 821, 4, 820, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 60, 0, 0, 0, 0, 0, 0, 0, 0, 825, 0, 0, 0, 0, 0, 0, 0, 0, 814, 0, 0, 0, 0, 0, 0,
    1, 0, 817, 4, 816, 0, 0, 0, 0, 0, 0, 817, 0, 0, 0, 0, 0, 0, 1, 0, 817, 2, 0, 0, 0, 0, 0, 0, 0,
    817, 0, 0, 0, 0, 0, 0, 1, 0, 821, 4, 820, 0, 0, 0, 0, 0, 0, 833, 0, 0, 0, 0, 0, 0, 1, 0, 821,
    2, 0, 0, 0, 0, 0, 0, 0, 821, 0, 0, 0, 0, 0, 0, UINT32_MAX, 4, 0, 5, UINT32_MAX, 4, 1, 6,
    UINT32_MAX, 4, 2, 7, UINT32_MAX, 4, 3, 8, UINT32_MAX, 4, 4, 9, 0, 0, 0, 10, UINT32_MAX, 4, 5,
    13, 0, 0, 0, 14, UINT32_MAX, 4, 6, 17, UINT32_MAX, 4, 7, 18, 0, 0, 0, 19, 0, 18, 18, 17, 35,
    4, 39, 7, 46, 3, 49, 55, 104, 595, 699, 94, 834, 835, 836, 837, 838, 839, 840, 841, 842, 843,
    851, 852, 853, 854, 855, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27,
    28, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 48, 49, 50, 51, 53,
    54, 55, 56, 57, 58, 59, 61, 62, 63, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79,
    80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102,
    103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117, 118, 119, 120, 123,
    124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142,
    143, 144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161,
    162, 163, 164, 165, 166, 167, 168, 169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 179, 180,
    181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 192, 193, 194, 195, 196, 197, 198, 199,
    200, 201, 202, 203, 204, 205, 206, 207, 208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218,
    219, 220, 221, 222, 223, 224, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237,
    238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256,
    257, 258, 259, 260, 261, 262, 263, 264, 265, 266, 267, 268, 269, 270, 271, 272, 273, 274, 275,
    276, 277, 278, 279, 280, 281, 282, 283, 284, 285, 286, 287, 288, 289, 290, 291, 292, 293, 294,
    295, 296, 297, 298, 299, 300, 301, 302, 303, 304, 305, 306, 307, 308, 309, 310, 311, 312, 313,
    314, 315, 316, 317, 318, 319, 320, 321, 322, 323, 324, 325, 326, 327, 328, 329, 330, 331, 332,
    333, 334, 335, 336, 337, 338, 339, 340, 341, 342, 343, 344, 345, 346, 347, 348, 349, 350, 351,
    352, 353, 354, 355, 356, 357, 358, 359, 360, 361, 362, 363, 364, 365, 366, 367, 368, 369, 370,
    371, 372, 373, 374, 375, 376, 377, 378, 379, 380, 381, 382, 383, 384, 385, 386, 387, 388, 389,
    390, 391, 392, 393, 394, 395, 396, 397, 398, 399, 400, 401, 402, 403, 404, 405, 406, 407, 408,
    409, 410, 411, 412, 413, 414, 415, 416, 417, 418, 419, 420, 421, 422, 423, 424, 425, 426, 427,
    428, 429, 430, 431, 432, 433, 434, 435, 436, 437, 438, 439, 440, 441, 442, 443, 444, 445, 446,
    447, 448, 449, 450, 451, 452, 453, 454, 455, 456, 457, 458, 459, 460, 461, 462, 463, 464, 465,
    466, 467, 468, 469, 470, 471, 472, 473, 474, 475, 476, 477, 478, 479, 480, 481, 482, 483, 484,
    485, 486, 487, 488, 489, 490, 491, 492, 493, 494, 495, 496, 497, 498, 499, 500, 501, 502, 503,
    504, 505, 506, 507, 508, 509, 510, 511, 512, 513, 514, 515, 516, 517, 518, 519, 520, 521, 522,
    523, 524, 525, 526, 527, 528, 529, 530, 531, 532, 533, 534, 535, 536, 537, 538, 539, 540, 541,
    542, 543, 544, 545, 546, 547, 548, 549, 550, 551, 552, 553, 554, 555, 556, 557, 558, 559, 560,
    561, 562, 563, 564, 565, 566, 567, 568, 569, 570, 571, 572, 573, 574, 575, 576, 577, 578, 579,
    580, 581, 582, 583, 584, 585, 586, 587, 588, 589, 590, 591, 592, 593, 594, 595, 596, 597, 598,
    599, 600, 601, 602, 603, 604, 605, 606, 607, 608, 609, 610, 611, 612, 613, 614, 615, 616, 617,
    618, 619, 620, 621, 622, 623, 624, 625, 626, 627, 628, 629, 630, 631, 632, 633, 634, 635, 636,
    637, 638, 639, 640, 641, 642, 643, 644, 645, 646, 647, 648, 649, 650, 651, 652, 653, 654, 655,
    656, 657, 658, 659, 660, 661, 662, 663, 664, 665, 666, 667, 668, 669, 670, 671, 672, 673, 674,
    675, 676, 677, 678, 679, 680, 681, 682, 683, 684, 685, 686, 687, 688, 689, 690, 691, 692, 693,
    694, 695, 696, 697, 698, 699, 700, 701, 702, 703, 704, 705, 706, 707, 708, 709, 710, 711, 712,
    713, 714, 715, 716, 717, 718, 719, 720, 721, 722, 723, 724, 725, 726, 727, 728, 729, 730, 731,
    732, 733, 734, 735, 736, 737, 738, 739, 740, 741, 742, 743, 744, 745, 746, 747, 748, 749, 750,
    751, 752, 753, 754, 755, 756, 757, 758, 759, 760, 761, 762, 763, 764, 765, 766, 767, 768, 769,
    770, 771, 772, 773, 774, 775, 776, 777, 778, 779, 780, 781, 782, 783, 784, 785, 786, 787, 788,
    789, 790, 791, 792, 793, 794, 795, 796, 797, 798, 799, 800, 801, 802, 803, 804, 805, 806, 807,
    808, 809, 810, 811, 850, 0, 0, 834, 835, 0, 0, 0, 840, 841, 0, 0, 0, 837, 838, 0, 0, 1, 834,
    835, 0, 0, 1, 840, 841, 0, 0, 1, 837, 838, 0, 0, 2, 834, 835, 0, 0, 2, 840, 841, 0, 0, 2, 837,
    838, 0, 0, 3, 845, 845, 3, 0, 3, 834, 835, 3, 0, 3, 840, 841, 3, 0, 3, 837, 838, 3, 0, 4, 845,
    845, 3, 0, 4, 834, 835, 3, 0, 4, 840, 841, 3, 0, 4, 837, 838, 3, 0, 0, 844, 0, 846,
};

static const uint8_t text[] =
    "^(?:#\"[\\w \\.]+\")identifier.quote.pq^(?:\\d*\\.\\d+([eE][\\-+]?\\d+)?)number.float.pq^(?:"
    "0[xX][0-9a-fA-F]+)number.hex.pq^(?:\\d+([eE][\\-+]?\\d+)?)number.pq^(?:(#?[a-z]+)\\b)type.pq"
    "actionanyanynonnullnonenulllogicalnumbertimedatedatetimedatetimezonedurationtextbinarylistre"
    "cordtablefunctionkeyword.pqaseachelseerrorfalseifinisletmetaotherwisesectionsharedthentruetr"
    "ytypeconstant.pq#infinity#nan#sections#sharedconstructor.pq#binary#date#datetime#datetimezon"
    "e#duration#table#timeoperators.pqandnotoridentifier.pq^(?:\\b([A-Z][a-zA-Z0-9]+\\.Type)\\b)A"
    "ction.TypeAny.TypeBinary.TypeBinaryEncoding.TypeBinaryOccurrence.TypeByte.TypeByteOrder.Type"
    "Character.TypeCompression.TypeCsvStyle.TypeCurrency.TypeDate.TypeDateTime.TypeDateTimeZone.T"
    "ypeDay.TypeDecimal.TypeDouble.TypeDuration.TypeExtraValues.TypeFunction.TypeGroupKind.TypeGu"
    "id.TypeInt16.TypeInt32.TypeInt64.TypeInt8.TypeJoinAlgorithm.TypeJoinKind.TypeJoinSide.TypeLi"
    "st.TypeLogical.TypeMissingField.TypeNone.TypeNull.TypeNumber.TypeOccurrence.TypeOrder.TypePa"
    "ssword.TypePercentage.TypePrecision.TypeQuoteStyle.TypeRecord.TypeRelativePosition.TypeRound"
    "ingMode.TypeSapHanaDistribution.TypeSapHanaRangeOperator.TypeSingle.TypeTable.TypeText.TypeT"
    "extEncoding.TypeTime.TypeTraceLevel.TypeType.TypeUri.TypeWebMethod.Type^(?:\\b([A-Z][a-zA-Z0"
    "-9]+\\.[A-Z][a-zA-Z0-9]+)\\b)keyword.function.pqAccess.DatabaseAction.ReturnAction.SequenceA"
    "ction.TryActiveDirectory.DomainsAdoDotNet.DataSourceAdoDotNet.QueryAdobeAnalytics.CubesAnaly"
    "sisServices.DatabaseAnalysisServices.DatabasesAzureStorage.BlobContentsAzureStorage.BlobsAzu"
    "reStorage.TablesBinary.BufferBinary.CombineBinary.CompressBinary.DecompressBinary.EndBinary."
    "FromBinary.FromListBinary.FromTextBinary.InferContentTypeBinary.LengthBinary.ToListBinary.To"
    "TextBinaryFormat.7BitEncodedSignedIntegerBinaryFormat.7BitEncodedUnsignedIntegerBinaryFormat"
    ".BinaryBinaryFormat.ByteBinaryFormat.ByteOrderBinaryFormat.ChoiceBinaryFormat.DecimalBinaryF"
    "ormat.DoubleBinaryFormat.GroupBinaryFormat.LengthBinaryFormat.ListBinaryFormat.NullBinaryFor"
    "mat.RecordBinaryFormat.SignedInteger16BinaryFormat.SignedInteger32BinaryFormat.SignedInteger"
    "64BinaryFormat.SingleBinaryFormat.TextBinaryFormat.TransformBinaryFormat.UnsignedInteger16Bi"
    "naryFormat.UnsignedInteger32BinaryFormat.UnsignedInteger64Byte.FromCharacter.FromNumberChara"
    "cter.ToNumberCombiner.CombineTextByDelimiterCombiner.CombineTextByEachDelimiterCombiner.Comb"
    "ineTextByLengthsCombiner.CombineTextByPositionsCombiner.CombineTextByRangesComparer.EqualsCo"
    "mparer.FromCultureComparer.OrdinalComparer.OrdinalIgnoreCaseCsv.DocumentCube.AddAndExpandDim"
    "ensionColumnCube.AddMeasureColumnCube.ApplyParameterCube.AttributeMemberIdCube.AttributeMemb"
    "erPropertyCube.CollapseAndRemoveColumnsCube.DimensionsCube.DisplayFoldersCube.MeasuresCube.P"
    "arametersCube.PropertiesCube.PropertyKeyCube.ReplaceDimensionsCube.TransformCurrency.FromDB2"
    ".DatabaseDate.AddDaysDate.AddMonthsDate.AddQuartersDate.AddWeeksDate.AddYearsDate.DayDate.Da"
    "yOfWeekDate.DayOfWeekNameDate.DayOfYearDate.DaysInMonthDate.EndOfDayDate.EndOfMonthDate.EndO"
    "fQuarterDate.EndOfWeekDate.EndOfYearDate.FromDate.FromTextDate.IsInCurrentDayDate.IsInCurren"
    "tMonthDate.IsInCurrentQuarterDate.IsInCurrentWeekDate.IsInCurrentYearDate.IsInNextDayDate.Is"
    "InNextMonthDate.IsInNextNDaysDate.IsInNextNMonthsDate.IsInNextNQuartersDate.IsInNextNWeeksDa"
    "te.IsInNextNYearsDate.IsInNextQuarterDate.IsInNextWeekDate.IsInNextYearDate.IsInPreviousDayD"
    "ate.IsInPreviousMonthDate.IsInPreviousNDaysDate.IsInPreviousNMonthsDate.IsInPreviousNQuarter"
    "sDate.IsInPreviousNWeeksDate.IsInPreviousNYearsDate.IsInPreviousQuarterDate.IsInPreviousWeek"
    "Date.IsInPreviousYearDate.IsInYearToDateDate.IsLeapYearDate.MonthDate.MonthNameDate.QuarterO"
    "fYearDate.StartOfDayDate.StartOfMonthDate.StartOfQuarterDate.StartOfWeekDate.StartOfYearDate"
    ".ToRecordDate.ToTextDate.WeekOfMonthDate.WeekOfYearDate.YearDateTime.AddZoneDateTime.DateDat"
    "eTime.FixedLocalNowDateTime.FromDateTime.FromFileTimeDateTime.FromTextDateTime.IsInCurrentHo"
    "urDateTime.IsInCurrentMinuteDateTime.IsInCurrentSecondDateTime.IsInNextHourDateTime.IsInNext"
    "MinuteDateTime.IsInNextNHoursDateTime.IsInNextNMinutesDateTime.IsInNextNSecondsDateTime.IsIn"
    "NextSecondDateTime.IsInPreviousHourDateTime.IsInPreviousMinuteDateTime.IsInPreviousNHoursDat"
    "eTime.IsInPreviousNMinutesDateTime.IsInPreviousNSecondsDateTime.IsInPreviousSecondDateTime.L"
    "ocalNowDateTime.TimeDateTime.ToRecordDateTime.ToTextDateTimeZone.FixedLocalNowDateTimeZone.F"
    "ixedUtcNowDateTimeZone.FromDateTimeZone.FromFileTimeDateTimeZone.FromTextDateTimeZone.LocalN"
    "owDateTimeZone.RemoveZoneDateTimeZone.SwitchZoneDateTimeZone.ToLocalDateTimeZone.ToRecordDat"
    "eTimeZone.ToTextDateTimeZone.ToUtcDateTimeZone.UtcNowDateTimeZone.ZoneHoursDateTimeZone.Zone"
    "MinutesDecimal.FromDiagnostics.ActivityIdDiagnostics.TraceDirectQueryCapabilities.FromDouble"
    ".FromDuration.DaysDuration.FromDuration.FromTextDuration.HoursDuration.MinutesDuration.Secon"
    "dsDuration.ToRecordDuration.ToTextDuration.TotalDaysDuration.TotalHoursDuration.TotalMinutes"
    "Duration.TotalSecondsEmbedded.ValueError.RecordExcel.CurrentWorkbookExcel.WorkbookExchange.C"
    "ontentsExpression.ConstantExpression.EvaluateExpression.IdentifierFacebook.GraphFile.Content"
    "sFolder.ContentsFolder.FilesFunction.FromFunction.InvokeFunction.InvokeAfterFunction.IsDataS"
    "ourceGoogleAnalytics.AccountsGuid.FromHdInsight.ContainersHdInsight.ContentsHdInsight.FilesH"
    "dfs.ContentsHdfs.FilesInformix.DatabaseInt16.FromInt32.FromInt64.FromInt8.FromItemExpression"
    ".FromJson.DocumentJson.FromValueLines.FromBinaryLines.FromTextLines.ToBinaryLines.ToTextList"
    ".AccumulateList.AllTrueList.AlternateList.AnyTrueList.AverageList.BufferList.CombineList.Con"
    "tainsList.ContainsAllList.ContainsAnyList.CountList.CovarianceList.DateTimeZonesList.DateTim"
    "esList.DatesList.DifferenceList.DistinctList.DurationsList.FindTextList.FirstList.FirstNList"
    ".GenerateList.InsertRangeList.IntersectList.IsDistinctList.IsEmptyList.LastList.LastNList.Ma"
    "tchesAllList.MatchesAnyList.MaxList.MaxNList.MedianList.MinList.MinNList.ModeList.ModesList."
    "NonNullCountList.NumbersList.PositionOfList.PositionOfAnyList.PositionsList.ProductList.Rand"
    "omList.RangeList.RemoveFirstNList.RemoveItemsList.RemoveLastNList.RemoveMatchingItemsList.Re"
    "moveNullsList.RemoveRangeList.RepeatList.ReplaceMatchingItemsList.ReplaceRangeList.ReplaceVa"
    "lueList.ReverseList.SelectList.SingleList.SingleOrDefaultList.SkipList.SortList.StandardDevi"
    "ationList.SumList.TimesList.TransformList.TransformManyList.UnionList.ZipLogical.FromLogical"
    ".FromTextLogical.ToTextMQ.QueueMySQL.DatabaseNumber.AbsNumber.AcosNumber.AsinNumber.AtanNumb"
    "er.Atan2Number.BitwiseAndNumber.BitwiseNotNumber.BitwiseOrNumber.BitwiseShiftLeftNumber.Bitw"
    "iseShiftRightNumber.BitwiseXorNumber.CombinationsNumber.CosNumber.CoshNumber.ExpNumber.Facto"
    "rialNumber.FromNumber.FromTextNumber.IntegerDivideNumber.IsEvenNumber.IsNaNNumber.IsOddNumbe"
    "r.LnNumber.LogNumber.Log10Number.ModNumber.PermutationsNumber.PowerNumber.RandomNumber.Rando"
    "mBetweenNumber.RoundNumber.RoundAwayFromZeroNumber.RoundDownNumber.RoundTowardZeroNumber.Rou"
    "ndUpNumber.SignNumber.SinNumber.SinhNumber.SqrtNumber.TanNumber.TanhNumber.ToTextOData.FeedO"
    "dbc.DataSourceOdbc.QueryOleDb.DataSourceOleDb.QueryOracle.DatabasePercentage.FromPostgreSQL."
    "DatabaseRData.FromBinaryRecord.AddFieldRecord.CombineRecord.FieldRecord.FieldCountRecord.Fie"
    "ldNamesRecord.FieldOrDefaultRecord.FieldValuesRecord.FromListRecord.FromTableRecord.HasField"
    "sRecord.RemoveFieldsRecord.RenameFieldsRecord.ReorderFieldsRecord.SelectFieldsRecord.ToListR"
    "ecord.ToTableRecord.TransformFieldsReplacer.ReplaceTextReplacer.ReplaceValueRowExpression.Co"
    "lumnRowExpression.FromSalesforce.DataSalesforce.ReportsSapBusinessWarehouse.CubesSapHana.Dat"
    "abaseSharePoint.ContentsSharePoint.FilesSharePoint.TablesSingle.FromSoda.FeedSplitter.SplitB"
    "yNothingSplitter.SplitTextByAnyDelimiterSplitter.SplitTextByDelimiterSplitter.SplitTextByEac"
    "hDelimiterSplitter.SplitTextByLengthsSplitter.SplitTextByPositionsSplitter.SplitTextByRanges"
    "Splitter.SplitTextByRepeatedLengthsSplitter.SplitTextByWhitespaceSql.DatabaseSql.DatabasesSq"
    "lExpression.SchemaFromSqlExpression.ToExpressionSybase.DatabaseTable.AddColumnTable.AddIndex"
    "ColumnTable.AddJoinColumnTable.AddKeyTable.AggregateTableColumnTable.AlternateRowsTable.Buff"
    "erTable.ColumnTable.ColumnCountTable.ColumnNamesTable.ColumnsOfTypeTable.CombineTable.Combin"
    "eColumnsTable.ContainsTable.ContainsAllTable.ContainsAnyTable.DemoteHeadersTable.DistinctTab"
    "le.DuplicateColumnTable.ExpandListColumnTable.ExpandRecordColumnTable.ExpandTableColumnTable"
    ".FillDownTable.FillUpTable.FilterWithDataTableTable.FindTextTable.FirstTable.FirstNTable.Fir"
    "stValueTable.FromColumnsTable.FromListTable.FromPartitionsTable.FromRecordsTable.FromRowsTab"
    "le.FromValueTable.GroupTable.HasColumnsTable.InsertRowsTable.IsDistinctTable.IsEmptyTable.Jo"
    "inTable.KeysTable.LastTable.LastNTable.MatchesAllRowsTable.MatchesAnyRowsTable.MaxTable.MaxN"
    "Table.MinTable.MinNTable.NestedJoinTable.PartitionTable.PartitionValuesTable.PivotTable.Posi"
    "tionOfTable.PositionOfAnyTable.PrefixColumnsTable.ProfileTable.PromoteHeadersTable.RangeTabl"
    "e.RemoveColumnsTable.RemoveFirstNTable.RemoveLastNTable.RemoveMatchingRowsTable.RemoveRowsTa"
    "ble.RemoveRowsWithErrorsTable.RenameColumnsTable.ReorderColumnsTable.RepeatTable.ReplaceErro"
    "rValuesTable.ReplaceKeysTable.ReplaceMatchingRowsTable.ReplaceRelationshipIdentityTable.Repl"
    "aceRowsTable.ReplaceValueTable.ReverseRowsTable.RowCountTable.SchemaTable.SelectColumnsTable"
    ".SelectRowsTable.SelectRowsWithErrorsTable.SingleRowTable.SkipTable.SortTable.SplitColumnTab"
    "le.ToColumnsTable.ToListTable.ToRecordsTable.ToRowsTable.TransformColumnNamesTable.Transform"
    "ColumnTypesTable.TransformColumnsTable.TransformRowsTable.TransposeTable.UnpivotTable.Unpivo"
    "tOtherColumnsTable.ViewTable.ViewFunctionTableAction.DeleteRowsTableAction.InsertRowsTableAc"
    "tion.UpdateRowsTables.GetRelationshipsTeradata.DatabaseText.AfterDelimiterText.AtText.Before"
    "DelimiterText.BetweenDelimitersText.CleanText.CombineText.ContainsText.EndText.EndsWithText."
    "FormatText.FromText.FromBinaryText.InsertText.LengthText.LowerText.MiddleText.NewGuidText.Pa"
    "dEndText.PadStartText.PositionOfText.PositionOfAnyText.ProperText.RangeText.RemoveText.Remov"
    "eRangeText.RepeatText.ReplaceText.ReplaceRangeText.SelectText.SplitText.SplitAnyText.StartTe"
    "xt.StartsWithText.ToBinaryText.ToListText.TrimText.TrimEndText.TrimStartText.UpperTime.EndOf"
    "HourTime.FromTime.FromTextTime.HourTime.MinuteTime.SecondTime.StartOfHourTime.ToRecordTime.T"
    "oTextType.AddTableKeyType.ClosedRecordType.FacetsType.ForFunctionType.ForRecordType.Function"
    "ParametersType.FunctionRequiredParametersType.FunctionReturnType.IsType.IsNullableType.IsOpe"
    "nRecordType.ListItemType.NonNullableType.OpenRecordType.RecordFieldsType.ReplaceFacetsType.R"
    "eplaceTableKeysType.TableColumnType.TableKeysType.TableRowType.TableSchemaType.UnionUri.Buil"
    "dQueryStringUri.CombineUri.EscapeDataStringUri.PartsValue.AddValue.AsValue.CompareValue.Divi"
    "deValue.EqualsValue.FirewallValue.FromTextValue.IsValue.MetadataValue.MultiplyValue.NativeQu"
    "eryValue.NullableEqualsValue.RemoveMetadataValue.ReplaceMetadataValue.ReplaceTypeValue.Subtr"
    "actValue.TypeValueAction.NativeStatementValueAction.ReplaceVariable.ValueWeb.ContentsWeb.Pag"
    "eWebAction.RequestXml.DocumentXml.TablesBinaryEncoding.Base64BinaryEncoding.HexBinaryOccurre"
    "nce.OptionalBinaryOccurrence.RepeatingBinaryOccurrence.RequiredByteOrder.BigEndianByteOrder."
    "LittleEndianCompression.DeflateCompression.GZipCsvStyle.QuoteAfterDelimiterCsvStyle.QuoteAlw"
    "aysCulture.CurrentDay.FridayDay.MondayDay.SaturdayDay.SundayDay.ThursdayDay.TuesdayDay.Wedne"
    "sdayExtraValues.ErrorExtraValues.IgnoreExtraValues.ListGroupKind.GlobalGroupKind.LocalJoinAl"
    "gorithm.DynamicJoinAlgorithm.LeftHashJoinAlgorithm.LeftIndexJoinAlgorithm.PairwiseHashJoinAl"
    "gorithm.RightHashJoinAlgorithm.RightIndexJoinAlgorithm.SortMergeJoinKind.FullOuterJoinKind.I"
    "nnerJoinKind.LeftAntiJoinKind.LeftOuterJoinKind.RightAntiJoinKind.RightOuterJoinSide.LeftJoi"
    "nSide.RightMissingField.ErrorMissingField.IgnoreMissingField.UseNullNumber.ENumber.EpsilonNu"
    "mber.NaNNumber.NegativeInfinityNumber.PINumber.PositiveInfinityOccurrence.AllOccurrence.Firs"
    "tOccurrence.LastOccurrence.OptionalOccurrence.RepeatingOccurrence.RequiredOrder.AscendingOrd"
    "er.DescendingPrecision.DecimalPrecision.DoubleQuoteStyle.CsvQuoteStyle.NoneRelativePosition."
    "FromEndRelativePosition.FromStartRoundingMode.AwayFromZeroRoundingMode.DownRoundingMode.ToEv"
    "enRoundingMode.TowardZeroRoundingMode.UpSapHanaDistribution.AllSapHanaDistribution.Connectio"
    "nSapHanaDistribution.OffSapHanaDistribution.StatementSapHanaRangeOperator.EqualsSapHanaRange"
    "Operator.GreaterThanSapHanaRangeOperator.GreaterThanOrEqualsSapHanaRangeOperator.LessThanSap"
    "HanaRangeOperator.LessThanOrEqualsSapHanaRangeOperator.NotEqualsTextEncoding.AsciiTextEncodi"
    "ng.BigEndianUnicodeTextEncoding.UnicodeTextEncoding.Utf16TextEncoding.Utf8TextEncoding.Windo"
    "wsTraceLevel.CriticalTraceLevel.ErrorTraceLevel.InformationTraceLevel.VerboseTraceLevel.Warn"
    "ingWebMethod.DeleteWebMethod.GetWebMethod.HeadWebMethod.PatchWebMethod.PostWebMethod.Put^(?:"
    "\\b([a-zA-Z_][\\w\\.]*)\\b)^(?:\\s+)white.pq^(?:\\/\\*)commentcomment.pq^(?:\\/\\/+.*)^(?:\""
    ")stringstring.pq^(?:[{}()\\[\\]])^(?:([=\\+<>\\-\\*&@\\?\\/!])|([<>]=)|(<>)|(=>)|(\\.\\.\\.)"
    "|(\\.\\.))^(?:[,;])delimiter.pqrootwhitespacecomments^(?:\\*\\/)^(?:.)strings^(?:\"\")string"
    ".escape.pq[]delimiter.square.pq{}delimiter.brackets.pq()delimiter.parenthesis.pqpowerquery.p"
    "q\".pqm///**/(-?\\d*\\.\\d\\w*)|([^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\)\\-\\=\\+\\[\\{\\]\\}"
    "\\\\\\|\\;\\:\\'\\\"\\,\\.\\<\\>\\/\\?\\s]+)pqmpower querypower query mtext/x-powerquery";

const blk_grammar *blk_grammar_powerquery(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
