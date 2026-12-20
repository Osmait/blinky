// The grammar of apex of monaco-editor 0.57.0, as data. Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    1, 0, 524, 5, 36, 51, 8, 3, 4, 4, 886, 520, 521, 498, 0, 0, 18, 10, 8, 8, 8, 8, 8, 8, 3, 3, 3,
    3, 3, 3, 5, 5, 5, 2, 2, 2, 3, 3, 3, 6, 6, 6, 10, 10, 10, 5, 5, 5, 10, 10, 10, 4, 4, 4, 7, 7,
    7, 5, 5, 5, 4, 4, 4, 2, 2, 2, 4, 4, 4, 4, 4, 4, 5, 5, 5, 4, 4, 4, 5, 5, 5, 7, 7, 7, 6, 6, 6,
    5, 5, 5, 8, 8, 8, 15, 15, 15, 7, 7, 7, 7, 7, 7, 6, 6, 6, 4, 4, 4, 2, 2, 2, 6, 6, 6, 4, 4, 4,
    3, 3, 3, 4, 4, 4, 9, 9, 9, 4, 4, 4, 6, 6, 6, 7, 7, 7, 5, 5, 5, 5, 5, 5, 7, 7, 7, 5, 5, 5, 3,
    3, 3, 4, 4, 4, 6, 6, 6, 3, 3, 3, 6, 6, 6, 4, 4, 4, 5, 5, 5, 6, 6, 6, 4, 4, 4, 2, 2, 2, 10, 10,
    10, 6, 6, 6, 2, 2, 2, 5, 5, 5, 6, 6, 6, 10, 10, 10, 3, 3, 3, 9, 9, 9, 4, 4, 4, 4, 4, 4, 12,
    12, 12, 10, 10, 10, 11, 11, 11, 9, 9, 9, 4, 4, 4, 5, 5, 5, 4, 4, 4, 4, 4, 4, 4, 4, 4, 3, 3, 3,
    5, 5, 5, 6, 6, 6, 3, 3, 3, 12, 12, 12, 10, 10, 10, 11, 11, 11, 9, 9, 9, 3, 3, 3, 4, 4, 4, 5,
    5, 5, 6, 6, 6, 6, 6, 6, 2, 2, 2, 2, 2, 2, 2, 2, 2, 5, 5, 5, 8, 8, 8, 7, 7, 7, 8, 8, 8, 6, 6,
    6, 7, 7, 7, 9, 9, 9, 6, 6, 6, 8, 8, 8, 6, 6, 6, 9, 9, 9, 8, 8, 8, 9, 9, 9, 6, 6, 6, 6, 6, 6,
    3, 3, 3, 5, 5, 5, 4, 4, 4, 4, 4, 4, 6, 6, 6, 8, 8, 8, 5, 5, 5, 6, 6, 6, 12, 12, 12, 6, 6, 6,
    10, 10, 10, 4, 4, 4, 4, 4, 4, 10, 10, 10, 9, 9, 9, 5, 5, 5, 6, 6, 6, 5, 5, 5, 7, 7, 7, 8, 8,
    8, 11, 11, 11, 9, 9, 9, 7, 7, 7, 4, 4, 4, 3, 3, 3, 4, 4, 4, 8, 8, 8, 6, 6, 6, 6, 6, 6, 5, 5,
    5, 7, 7, 7, 4, 4, 4, 8, 8, 8, 10, 10, 10, 4, 4, 4, 5, 5, 5, 5, 5, 5, 9, 9, 9, 15, 17, 20, 15,
    17, 7, 16, 9, 7, 12, 12, 15, 38, 30, 14, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1,
    1, 1, 1, 1, 1, 2, 2, 3, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 4, 27, 15, 59, 17, 78, 28, 27, 11, 10,
    20, 19, 20, 6, 8, 11, 6, 8, 13, 86, 18, 4, 10, 12, 9, 10, 13, 78, 8, 26, 9, 3, 6, 1, 1, 20, 1,
    1, 21, 1, 1, 26, 20, 4, 5, 18, 11, 498, 0, 22, 499, 22, 4, 434, 26, 3, 431, 29, 3, 509, 32, 4,
    1, 0, 0, 0, 427, 0, 0, 4, 429, 0, 0, 8, 430, 0, 0, 9, 433, 0, 0, 10, 436, 0, 0, 11, 437, 0, 0,
    12, 438, 0, 0, 13, 439, 0, 0, 14, 478, 0, 0, 18, 480, 0, 0, 19, 482, 0, 0, 20, 483, 0, 0, 21,
    484, 0, 0, 22, 486, 0, 0, 23, 487, 0, 0, 24, 489, 0, 0, 25, 490, 0, 0, 26, 493, 0, 0, 27, 495,
    0, 0, 28, 496, 0, 0, 29, 493, 0, 0, 33, 429, 0, 0, 34, 430, 0, 0, 35, 433, 0, 0, 36, 436, 0,
    0, 37, 500, 0, 0, 38, 501, 0, 0, 39, 502, 0, 0, 40, 500, 0, 0, 41, 501, 0, 0, 42, 502, 0, 0,
    43, 503, 0, 0, 44, 504, 0, 0, 45, 505, 0, 0, 46, 507, 0, 0, 47, 3, 0, 2, 3, 0, 0, 0, 0, 0, 1,
    3, 2, 0, 0, 0, 0, 0, 0, 0, 0, 426, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 2, 2, 7, 0,
    0, 0, 0, 0, 1, 3, 2, 0, 0, 0, 0, 0, 0, 0, 0, 428, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 432, 4, 431, 0, 0, 0, 0, 1, 0, 435, 4, 434, 0, 0, 0, 0, 0, 0,
    435, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 3, 4, 2, 17, 0,
    0, 0, 0, 0, 0, 0, 440, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 479, 0, 0, 0, 0, 0, 0, 0, 0, 481, 0, 0, 0, 0, 0, 0, 0, 0, 481, 0, 0, 0, 0, 0, 0, 0, 0,
    481, 0, 0, 0, 0, 0, 0, 0, 0, 485, 0, 0, 0, 0, 0, 0, 0, 0, 440, 0, 0, 0, 0, 0, 0, 0, 0, 488, 0,
    0, 0, 0, 0, 0, 0, 0, 488, 0, 0, 0, 0, 0, 0, 1, 0, 492, 4, 491, 0, 0, 0, 0, 1, 0, 492, 4, 494,
    0, 0, 0, 0, 0, 0, 492, 0, 0, 0, 0, 0, 0, 2, 883, 3, 0, 0, 0, 0, 0, 0, 0, 0, 492, 0, 0, 0, 0,
    0, 0, 0, 0, 497, 0, 0, 0, 0, 0, 0, 0, 0, 492, 0, 0, 0, 0, 0, 0, 0, 0, 488, 0, 0, 0, 0, 0, 0,
    1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 432, 4, 431, 0, 0, 0, 0, 1, 0, 435, 4, 434, 0, 0, 0, 0, 0, 0,
    435, 0, 0, 0, 0, 0, 0, 0, 0, 435, 0, 0, 0, 0, 0, 0, 1, 0, 435, 2, 0, 0, 0, 0, 0, 0, 0, 435, 0,
    0, 0, 0, 0, 0, 0, 0, 432, 0, 0, 0, 0, 0, 0, 1, 0, 432, 2, 0, 0, 0, 0, 0, 0, 0, 432, 0, 0, 0,
    0, 0, 0, 0, 0, 492, 0, 0, 0, 0, 0, 0, 0, 0, 497, 0, 0, 0, 0, 0, 0, 0, 0, 506, 0, 0, 0, 0, 0,
    0, 3, 6, 2, 50, 0, 0, 0, 0, 0, 1, 0, 492, 2, 0, 0, 0, 0, 0, 0, 0, 492, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, UINT32_MAX, 4, 0, 1, 0, 0, 0, 2, UINT32_MAX, 4, 1, 5, 0, 0, 0, 6,
    UINT32_MAX, 4, 2, 15, 0, 0, 0, 16, UINT32_MAX, 10, 508, 48, 0, 0, 0, 49, 0, 423, 423, 423,
    846, 37, 510, 511, 512, 513, 514, 515, 516, 517, 518, 443, 442, 519, 520, 522, 523, 520, 3, 4,
    5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29,
    30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52,
    53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75,
    76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98,
    99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117,
    118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136,
    137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155,
    156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171, 172, 173, 174,
    175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 192, 193,
    194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209, 210, 211, 212,
    213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 223, 224, 225, 226, 227, 228, 229, 230, 231,
    232, 233, 234, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249, 250,
    251, 252, 253, 254, 255, 256, 257, 258, 259, 260, 261, 262, 263, 264, 265, 266, 267, 268, 269,
    270, 271, 272, 273, 274, 275, 276, 277, 278, 279, 280, 281, 282, 283, 284, 285, 286, 287, 288,
    289, 290, 291, 292, 293, 294, 295, 296, 297, 298, 299, 300, 301, 302, 303, 304, 305, 306, 307,
    308, 309, 310, 311, 312, 313, 314, 315, 316, 317, 318, 319, 320, 321, 322, 323, 324, 325, 326,
    327, 328, 329, 330, 331, 332, 333, 334, 335, 336, 337, 338, 339, 340, 341, 342, 343, 344, 345,
    346, 347, 348, 349, 350, 351, 352, 353, 354, 355, 356, 357, 358, 359, 360, 361, 362, 363, 364,
    365, 366, 367, 368, 369, 370, 371, 372, 373, 374, 375, 376, 377, 378, 379, 380, 381, 382, 383,
    384, 385, 386, 387, 388, 389, 390, 391, 392, 393, 394, 395, 396, 397, 398, 399, 400, 401, 402,
    403, 404, 405, 406, 407, 408, 409, 410, 411, 412, 413, 414, 415, 416, 417, 418, 419, 420, 421,
    422, 423, 424, 425, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22,
    23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45,
    46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68,
    69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91,
    92, 93, 94, 95, 96, 97, 98, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111,
    112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130,
    131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149,
    150, 151, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168,
    169, 170, 171, 172, 173, 174, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187,
    188, 189, 190, 191, 192, 193, 194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206,
    207, 208, 209, 210, 211, 212, 213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 223, 224, 225,
    226, 227, 228, 229, 230, 231, 232, 233, 234, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244,
    245, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256, 257, 258, 259, 260, 261, 262, 263,
    264, 265, 266, 267, 268, 269, 270, 271, 272, 273, 274, 275, 276, 277, 278, 279, 280, 281, 282,
    283, 284, 285, 286, 287, 288, 289, 290, 291, 292, 293, 294, 295, 296, 297, 298, 299, 300, 301,
    302, 303, 304, 305, 306, 307, 308, 309, 310, 311, 312, 313, 314, 315, 316, 317, 318, 319, 320,
    321, 322, 323, 324, 325, 326, 327, 328, 329, 330, 331, 332, 333, 334, 335, 336, 337, 338, 339,
    340, 341, 342, 343, 344, 345, 346, 347, 348, 349, 350, 351, 352, 353, 354, 355, 356, 357, 358,
    359, 360, 361, 362, 363, 364, 365, 366, 367, 368, 369, 370, 371, 372, 373, 374, 375, 376, 377,
    378, 379, 380, 381, 382, 383, 384, 385, 386, 387, 388, 389, 390, 391, 392, 393, 394, 395, 396,
    397, 398, 399, 400, 401, 402, 403, 404, 405, 406, 407, 408, 409, 410, 411, 412, 413, 414, 415,
    416, 417, 418, 419, 420, 421, 422, 423, 424, 425, 441, 442, 443, 444, 445, 446, 447, 448, 449,
    450, 451, 452, 453, 454, 455, 456, 457, 458, 459, 460, 461, 462, 463, 464, 465, 466, 467, 468,
    469, 470, 471, 472, 473, 474, 475, 476, 477, 30, 31, 32,
};

static const uint8_t text[] =
    "^(?:[a-z_$][\\w$]*)keyword.$0abstractABSTRACTAbstractactivateACTIVATEActivateandANDAndanyANY"
    "AnyarrayARRAYArrayasASAsascASCAscassertASSERTAssertautonomousAUTONOMOUSAutonomousbeginBEGINB"
    "eginbigdecimalBIGDECIMALBigdecimalblobBLOBBlobbooleanBOOLEANBooleanbreakBREAKBreakbulkBULKBu"
    "lkbyBYBycaseCASECasecastCASTCastcatchCATCHCatchcharCHARCharclassCLASSClasscollectCOLLECTColl"
    "ectcommitCOMMITCommitconstCONSTConstcontinueCONTINUEContinueconvertcurrencyCONVERTCURRENCYCo"
    "nvertcurrencydecimalDECIMALDecimaldefaultDEFAULTDefaultdeleteDELETEDeletedescDESCDescdoDODod"
    "oubleDOUBLEDoubleelseELSEElseendENDEndenumENUMEnumexceptionEXCEPTIONExceptionexitEXITExitexp"
    "ortEXPORTExportextendsEXTENDSExtendsfalseFALSEFalsefinalFINALFinalfinallyFINALLYFinallyfloat"
    "FLOATFloatforFORForfromFROMFromfutureFUTUREFuturegetGETGetglobalGLOBALGlobalgotoGOTOGotogrou"
    "pGROUPGrouphavingHAVINGHavinghintHINTHintifIFIfimplementsIMPLEMENTSImplementsimportIMPORTImp"
    "ortinINIninnerINNERInnerinsertINSERTInsertinstanceofINSTANCEOFInstanceofintINTIntinterfaceIN"
    "TERFACEInterfaceintoINTOIntojoinJOINJoinlast_90_daysLAST_90_DAYSLast_90_dayslast_monthLAST_M"
    "ONTHLast_monthlast_n_daysLAST_N_DAYSLast_n_dayslast_weekLAST_WEEKLast_weeklikeLIKELikelimitL"
    "IMITLimitlistLISTListlongLONGLongloopLOOPLoopmapMAPMapmergeMERGEMergenativeNATIVENativenewNE"
    "WNewnext_90_daysNEXT_90_DAYSNext_90_daysnext_monthNEXT_MONTHNext_monthnext_n_daysNEXT_N_DAYS"
    "Next_n_daysnext_weekNEXT_WEEKNext_weeknotNOTNotnullNULLNullnullsNULLSNullsnumberNUMBERNumber"
    "objectOBJECTObjectofOFOfonONOnorOROrouterOUTEROuteroverrideOVERRIDEOverridepackagePACKAGEPac"
    "kageparallelPARALLELParallelpragmaPRAGMAPragmaprivatePRIVATEPrivateprotectedPROTECTEDProtect"
    "edpublicPUBLICPublicretrieveRETRIEVERetrievereturnRETURNReturnreturningRETURNINGReturningrol"
    "lbackROLLBACKRollbacksavepointSAVEPOINTSavepointsearchSEARCHSearchselectSELECTSelectsetSETSe"
    "tshortSHORTShortsortSORTSortstatSTATStatstaticSTATICStaticstrictfpSTRICTFPStrictfpsuperSUPER"
    "SuperswitchSWITCHSwitchsynchronizedSYNCHRONIZEDSynchronizedsystemSYSTEMSystemtestmethodTESTM"
    "ETHODTestmethodthenTHENThenthisTHISThisthis_monthTHIS_MONTHThis_monththis_weekTHIS_WEEKThis_"
    "weekthrowTHROWThrowthrowsTHROWSThrowstodayTODAYTodaytolabelTOLABELTolabeltomorrowTOMORROWTom"
    "orrowtransactionTRANSACTIONTransactiontransientTRANSIENTTransienttriggerTRIGGERTriggertrueTR"
    "UETruetryTRYTrytypeTYPETypeundeleteUNDELETEUndeleteupdateUPDATEUpdateupsertUPSERTUpsertusing"
    "USINGUsingvirtualVIRTUALVirtualvoidVOIDVoidvolatileVOLATILEVolatilewebserviceWEBSERVICEWebse"
    "rvicewhenWHENWhenwhereWHEREWherewhileWHILEWhileyesterdayYESTERDAYYesterdayidentifier.apex^(?"
    ":[A-Z][\\w\\$]*)type.identifier.apex^(?:[ \\t\\r\\n]+)^(?:\\/\\*\\*(?!\\/))apexdoccomment.do"
    "c.apex^(?:\\/\\*)commentcomment.apex^(?:\\/\\/.*$)^(?:[{}()\\[\\]])^(?:[<>](?!(?:[=><!~?:&|+"
    "\\-*\\/\\^%]+)))^(?:(?:[=><!~?:&|+\\-*\\/\\^%]+))delimiter.apex=><!~?:==<=>=!=&&||++--+-*/&|"
    "^%<<>>>>>+=-=*=/=&=|=^=%=<<=>>=>>>=^(?:@\\s*[a-zA-Z_\\$][\\w\\$]*)annotation.apex^(?:((?:\\d"
    "+(_+\\d+)*))[eE]([\\-+]?((?:\\d+(_+\\d+)*)))?[fFdD]?)number.float.apex^(?:((?:\\d+(_+\\d+)*)"
    ")\\.((?:\\d+(_+\\d+)*))([eE][\\-+]?((?:\\d+(_+\\d+)*)))?[fFdD]?)^(?:((?:\\d+(_+\\d+)*))[fFdD"
    "])^(?:((?:\\d+(_+\\d+)*))[lL]?)number.apex^(?:[;,.])^(?:\"([^\"\\\\]|\\\\.)*$)string.invalid"
    ".apex^(?:'([^'\\\\]|\\\\.)*$)^(?:\")string.\"string.apex^(?:')string.'^(?:'[^\\\\']')^(?:(')"
    "((?:\\\\(?:[abfnrtv\\\\\"']|x[0-9A-Fa-f]{1,4}|u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{8})))('))string.e"
    "scape.apexrootwhitespace^(?:[^\\/*]+)^(?:\\*\\/)^(?:[\\/*])^(?:[^\\\\\"']+)^(?:(?:\\\\(?:[ab"
    "fnrtv\\\\\"']|x[0-9A-Fa-f]{1,4}|u[0-9A-Fa-f]{4}|U[0-9A-Fa-f]{8})))^(?:\\\\.)string.escape.in"
    "valid.apex^(?:[\"'])$S2string{}delimiter.curly.apex[]delimiter.square.apex()delimiter.parent"
    "hesis.apexdelimiter.angle.apexapex.apextext/x-apex-sourcetext/x-apex";

const blk_grammar *blk_grammar_apex(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
