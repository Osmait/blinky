// The grammar of wgsl, of monaco-editor 0.57.0.
// Written by oracle/grammars-write.mjs.
#include "blinky_grammars.h"

#include <stdint.h>

static const uint32_t numbers[] = {
    2, 4, 489, 6, 49, 62, 11, 9, 4, 3, 427, 1, 15, 0, 1, 173, 482, 461, 32, 0, 483, 484, 485, 0,
    1, 0, 0, 0, 0, 0, 0, 0, 0, 31, 9, 12, 38, 24, 4, 5, 5, 5, 4, 5, 12, 8, 10, 7, 10, 7, 4, 6, 2,
    3, 2, 3, 4, 8, 8, 6, 6, 6, 3, 5, 12, 4, 4, 8, 6, 7, 7, 2, 3, 12, 5, 9, 4, 5, 6, 13, 4, 5, 5,
    8, 9, 8, 8, 12, 6, 7, 16, 7, 10, 9, 9, 9, 5, 8, 8, 6, 6, 16, 2, 12, 4, 8, 6, 7, 6, 8, 11, 6,
    5, 7, 6, 4, 7, 3, 4, 11, 5, 4, 10, 6, 6, 10, 9, 6, 4, 5, 11, 5, 7, 4, 3, 6, 4, 3, 7, 9, 3, 3,
    8, 8, 15, 13, 4, 7, 2, 8, 7, 10, 9, 4, 5, 13, 7, 9, 8, 4, 9, 3, 6, 8, 3, 10, 8, 16, 7, 8, 8,
    4, 3, 6, 6, 6, 5, 6, 13, 11, 3, 10, 5, 6, 8, 4, 12, 5, 5, 3, 4, 7, 6, 8, 6, 5, 6, 5, 6, 7, 3,
    5, 7, 7, 8, 4, 5, 4, 9, 5, 4, 5, 10, 8, 7, 9, 7, 7, 11, 6, 4, 6, 8, 6, 12, 14, 8, 12, 10, 19,
    22, 20, 12, 14, 12, 11, 10, 10, 9, 9, 10, 10, 11, 7, 7, 8, 8, 8, 9, 10, 10, 11, 10, 4, 3, 3,
    3, 7, 18, 16, 22, 18, 24, 29, 16, 3, 5, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 3, 10, 10, 16, 10, 12,
    18, 23, 18, 18, 24, 18, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 7, 7, 7, 7, 7, 7, 7, 7,
    7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 3, 3, 6, 11, 3, 4, 5, 4, 5, 4, 5, 5, 4, 5, 3, 4, 17, 12, 18,
    5, 7, 11, 8, 3, 3, 4, 11, 11, 15, 16, 5, 3, 5, 5, 11, 11, 5, 6, 3, 4, 3, 3, 3, 4, 9, 3, 13, 7,
    7, 7, 11, 5, 8, 4, 3, 4, 10, 4, 4, 3, 4, 9, 5, 4, 10, 8, 4, 10, 8, 6, 12, 10, 17, 13, 20, 11,
    16, 16, 17, 13, 17, 20, 25, 17, 18, 28, 12, 10, 11, 9, 9, 9, 9, 9, 8, 9, 14, 25, 12, 12, 13,
    13, 13, 14, 14, 15, 15, 15, 14, 16, 20, 15, 8, 10, 9, 12, 12, 12, 10, 17, 20, 42, 42, 31, 61,
    15, 61, 42, 27, 21, 11, 11, 15, 6, 15, 33, 13, 1, 2, 2, 1, 1, 2, 2, 1, 2, 1, 2, 1, 1, 2, 1, 2,
    1, 2, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 3, 14, 6, 4, 14, 12, 9, 10, 8, 9, 6, 17, 6, 7, 1, 1,
    20, 1, 1, 21, 1, 1, 26, 20, 5, 2, 2, 2, 85, 23, 11, 461, 0, 20, 462, 20, 3, 406, 23, 4, 43,
    27, 4, 2, 31, 7, 471, 38, 11, 1, 0, 0, 0, 4, 0, 0, 1, 403, 0, 0, 12, 405, 0, 0, 13, 408, 0, 0,
    14, 409, 0, 0, 15, 411, 0, 0, 16, 412, 0, 0, 17, 413, 0, 0, 18, 414, 0, 0, 19, 415, 0, 0, 20,
    417, 0, 0, 21, 418, 0, 0, 22, 419, 0, 0, 23, 420, 0, 0, 24, 422, 0, 0, 25, 423, 0, 0, 26, 424,
    0, 0, 27, 426, 0, 0, 28, 460, 0, 0, 32, 403, 0, 0, 33, 405, 0, 0, 34, 408, 0, 0, 35, 463, 0,
    0, 36, 405, 0, 0, 37, 464, 0, 0, 38, 465, 0, 0, 39, 403, 0, 0, 40, 405, 0, 0, 41, 408, 0, 0,
    42, 466, 0, 0, 43, 403, 0, 0, 44, 405, 0, 0, 45, 408, 0, 0, 46, 467, 0, 0, 47, 468, 0, 0, 48,
    4, 0, 0, 49, 470, 0, 0, 50, 409, 0, 0, 51, 411, 0, 0, 52, 412, 0, 0, 53, 413, 0, 0, 54, 414,
    0, 0, 55, 415, 0, 0, 56, 417, 0, 0, 57, 418, 0, 0, 58, 419, 0, 0, 59, 420, 0, 0, 60, 422, 0,
    0, 61, 1, 0, 3, 4, 2, 0, 0, 0, 0, 3, 0, 9, 11, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0, 0,
    3, 0, 0, 0, 0, 0, 0, 0, 0, 32, 0, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0,
    0, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 0,
    0, 402, 0, 0, 0, 0, 0, 0, 0, 0, 32, 0, 0, 0, 0, 0, 0, 0, 0, 404, 0, 0, 0, 0, 0, 0, 1, 0, 407,
    4, 406, 0, 0, 0, 0, 0, 0, 407, 0, 0, 0, 0, 0, 0, 0, 0, 410, 0, 0, 0, 0, 0, 0, 0, 0, 410, 0, 0,
    0, 0, 0, 0, 0, 0, 410, 0, 0, 0, 0, 0, 0, 0, 0, 410, 0, 0, 0, 0, 0, 0, 0, 0, 410, 0, 0, 0, 0,
    0, 0, 0, 0, 416, 0, 0, 0, 0, 0, 0, 0, 0, 416, 0, 0, 0, 0, 0, 0, 0, 0, 416, 0, 0, 0, 0, 0, 0,
    0, 0, 416, 0, 0, 0, 0, 0, 0, 0, 0, 421, 0, 0, 0, 0, 0, 0, 0, 0, 421, 0, 0, 0, 0, 0, 0, 0, 2,
    0, 0, 0, 0, 0, 0, 0, 1, 0, 425, 4, 43, 0, 0, 0, 0, 3, 9, 2, 31, 0, 0, 0, 0, 0, 0, 0, 427, 0,
    0, 0, 0, 0, 0, 0, 0, 459, 0, 0, 0, 0, 0, 0, 0, 0, 32, 0, 0, 0, 0, 0, 0, 0, 0, 32, 0, 0, 0, 0,
    0, 0, 0, 0, 404, 0, 0, 0, 0, 0, 0, 1, 0, 407, 4, 406, 0, 0, 0, 0, 0, 0, 407, 0, 0, 0, 0, 0, 0,
    0, 0, 407, 0, 0, 0, 0, 0, 0, 1, 0, 407, 1, 0, 0, 0, 0, 0, 1, 0, 407, 2, 0, 0, 0, 0, 0, 0, 0,
    407, 0, 0, 0, 0, 0, 0, 0, 0, 404, 0, 0, 0, 0, 0, 0, 1, 0, 407, 4, 406, 0, 0, 0, 0, 0, 0, 407,
    0, 0, 0, 0, 0, 0, 1, 0, 425, 2, 0, 0, 0, 0, 0, 0, 0, 404, 0, 0, 0, 0, 0, 0, 1, 0, 407, 4, 406,
    0, 0, 0, 0, 0, 0, 407, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 459, 0, 0, 0, 0, 0,
    0, 0, 0, 469, 0, 0, 0, 0, 0, 0, 1, 0, 459, 2, 0, 0, 0, 0, 0, 0, 0, 410, 0, 0, 0, 0, 0, 0, 0,
    0, 410, 0, 0, 0, 0, 0, 0, 0, 0, 410, 0, 0, 0, 0, 0, 0, 0, 0, 410, 0, 0, 0, 0, 0, 0, 0, 0, 410,
    0, 0, 0, 0, 0, 0, 0, 0, 416, 0, 0, 0, 0, 0, 0, 0, 0, 416, 0, 0, 0, 0, 0, 0, 0, 0, 416, 0, 0,
    0, 0, 0, 0, 0, 0, 416, 0, 0, 0, 0, 0, 0, 0, 0, 421, 0, 0, 0, 0, 0, 0, 0, 0, 421, 0, 0, 0, 0,
    0, 0, UINT32_MAX, 4, 0, 2, UINT32_MAX, 4, 1, 3, UINT32_MAX, 4, 2, 4, UINT32_MAX, 4, 3, 5,
    UINT32_MAX, 4, 4, 6, UINT32_MAX, 4, 5, 7, UINT32_MAX, 4, 6, 8, UINT32_MAX, 4, 7, 9, 0, 0, 0,
    10, UINT32_MAX, 4, 8, 29, 0, 0, 0, 30, 0, 2, 2, 24, 26, 145, 171, 43, 214, 14, 228, 26, 254,
    30, 284, 112, 396, 31, 472, 473, 474, 475, 476, 477, 478, 479, 480, 437, 435, 481, 173, 487,
    488, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28,
    29, 30, 31, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52,
    53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75,
    76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97, 98,
    99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116, 117,
    118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136,
    137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 149, 150, 151, 152, 153, 154, 155,
    156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 171, 172, 173, 174,
    175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 192, 193,
    194, 195, 196, 197, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209, 210, 211, 212,
    213, 214, 215, 216, 217, 218, 219, 220, 221, 222, 223, 224, 225, 226, 227, 228, 229, 230, 231,
    232, 232, 233, 234, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249,
    250, 251, 252, 253, 254, 255, 256, 257, 258, 259, 260, 261, 262, 263, 264, 265, 266, 267, 268,
    269, 270, 271, 272, 273, 274, 275, 276, 277, 278, 279, 280, 281, 282, 283, 284, 285, 286, 287,
    288, 289, 290, 291, 292, 293, 294, 295, 296, 297, 298, 299, 300, 301, 302, 303, 304, 305, 306,
    307, 308, 309, 310, 311, 312, 313, 314, 315, 316, 317, 318, 319, 320, 321, 322, 323, 324, 325,
    326, 327, 328, 329, 330, 331, 332, 333, 334, 335, 336, 337, 338, 339, 340, 341, 342, 343, 344,
    345, 346, 347, 348, 349, 350, 351, 352, 353, 354, 355, 356, 357, 358, 359, 360, 361, 362, 363,
    364, 365, 366, 367, 368, 369, 370, 371, 372, 373, 374, 375, 376, 377, 378, 379, 380, 381, 382,
    383, 384, 385, 386, 387, 388, 389, 390, 391, 392, 393, 394, 395, 396, 397, 398, 399, 400, 401,
    428, 429, 430, 431, 432, 433, 434, 435, 436, 437, 438, 439, 440, 441, 442, 443, 444, 445, 446,
    447, 448, 449, 450, 451, 452, 453, 454, 455, 456, 457, 458, 486, 0, 0, 472, 473, 0, 0, 0, 475,
    476, 0, 0, 0, 478, 479, 0, 0, 1, 472, 473, 0, 0, 1, 475, 476, 0, 0, 1, 478, 479, 0, 0, 2, 472,
    473, 0, 0, 2, 475, 476, 0, 0, 2, 478, 479, 0, 0, 3, 475, 476, 0, 0, 3, 472, 473, 0, 0, 3, 478,
    479, 0, 0, 4, 472, 473, 0, 0, 4, 475, 476, 0, 0, 4, 478, 479, 0, 0, 0, 482,
};

static const uint8_t text[] =
    "^(?:enable|requires|diagnostic)directivekeyword.wgsl^(?:[_\\p{XID_Start}]\\p{XID_Continue}*)"
    "variable.predefined.wgsltruefalsealiasbreakcaseconstconst_assertcontinuecontinuingdefaultdia"
    "gnosticdiscardelseenablefnforifletloopoverriderequiresreturnstructswitchvarwhileinvalid.wgsl"
    "NULLSelfabstractactivealignasalignofasasmasm_fragmentasyncattributeautoawaitbecomebinding_ar"
    "raycastcatchclassco_awaitco_returnco_yieldcoherentcolumn_majorcommoncompilecompile_fragmentc"
    "onceptconst_castconstevalconstexprconstinitcratedebuggerdecltypedeletedemotedemote_to_helper"
    "dodynamic_castenumexplicitexportextendsexternexternalfallthroughfilterfinalfinallyfriendfrom"
    "fxgroupgetgotogroupsharedhighpimplimplementsimportinlineinstanceofinterfacelayoutlowpmacroma"
    "cro_rulesmatchmediumpmetamodmodulemovemutmutablenamespacenewnilnoexceptnoinlinenointerpolati"
    "onnoperspectivenullnullptrofoperatorpackagepackoffsetpartitionpasspatchpixelfragmentprecisep"
    "recisionpremergeprivprotectedpubpublicreadonlyrefregardlessregisterreinterpret_castrequirere"
    "sourcerestrictselfsetsharedsizeofsmoothsnormstaticstatic_assertstatic_caststdsubroutinesuper"
    "targettemplatethisthread_localthrowtraittrytypetypedeftypeidtypenametypeofunionunlessunormun"
    "safeunsizeduseusingvaryingvirtualvolatilewgslwherewithwriteonlyyieldreadwriteread_writefunct"
    "ionprivateworkgroupuniformstorageperspectivelinearflatcentercentroidsamplevertex_indexinstan"
    "ce_indexpositionfront_facingfrag_depthlocal_invocation_idlocal_invocation_indexglobal_invoca"
    "tion_idworkgroup_idnum_workgroupssample_indexsample_maskrgba8unormrgba8snormrgba8uintrgba8si"
    "ntrgba16uintrgba16sintrgba16floatr32uintr32sintr32floatrg32uintrg32sintrg32floatrgba32uintrg"
    "ba32sintrgba32floatbgra8unormboolf16f32i32samplersampler_comparisontexture_depth_2dtexture_d"
    "epth_2d_arraytexture_depth_cubetexture_depth_cube_arraytexture_depth_multisampled_2dtexture_"
    "externalu32arrayatomicmat2x2mat2x3mat2x4mat3x2mat3x3mat3x4mat4x2mat4x3mat4x4ptrtexture_1dtex"
    "ture_2dtexture_2d_arraytexture_3dtexture_cubetexture_cube_arraytexture_multisampled_2dtextur"
    "e_storage_1dtexture_storage_2dtexture_storage_2d_arraytexture_storage_3dvec2vec3vec4vec2ivec"
    "3ivec4ivec2uvec3uvec4uvec2fvec3fvec4fvec2hvec3hvec4hmat2x2fmat2x3fmat2x4fmat3x2fmat3x3fmat3x"
    "4fmat4x2fmat4x3fmat4x4fmat2x2hmat2x3hmat2x4hmat3x2hmat3x3hmat3x4hmat4x2hmat4x3hmat4x4hbitcas"
    "tallanyselectarrayLengthabsacosacoshasinasinhatanatanhatan2ceilclampcoscoshcountLeadingZeros"
    "countOneBitscountTrailingZeroscrossdegreesdeterminantdistancedotexpexp2extractBitsfaceForwar"
    "dfirstLeadingBitfirstTrailingBitfloorfmafractfrexpinverseBitsinverseSqrtldexplengthloglog2ma"
    "xminmixmodfnormalizepowquantizeToF16radiansreflectrefractreverseBitsroundsaturatesignsinsinh"
    "smoothstepsqrtsteptantanhtransposetruncdpdxdpdxCoarsedpdxFinedpdydpdyCoarsedpdyFinefwidthfwi"
    "dthCoarsefwidthFinetextureDimensionstextureGathertextureGatherComparetextureLoadtextureNumLa"
    "yerstextureNumLevelstextureNumSamplestextureSampletextureSampleBiastextureSampleComparetextu"
    "reSampleCompareLeveltextureSampleGradtextureSampleLeveltextureSampleBaseClampToEdgetextureSt"
    "oreatomicLoadatomicStoreatomicAddatomicSubatomicMaxatomicMinatomicAndatomicOratomicXoratomic"
    "ExchangeatomicCompareExchangeWeakpack4x8snormpack4x8unormpack2x16snormpack2x16unormpack2x16f"
    "loatunpack4x8snormunpack4x8unormunpack2x16snormunpack2x16unormunpack2x16floatstorageBarrierw"
    "orkgroupBarrierworkgroupUniformLoadidentifier.wgsl^(?:\\s+)white.wgsl^(?:\\/\\*)blockComment"
    "comment.wgsl^(?:\\/\\/.*$)^(?:0[fh])number.float.wgsl^(?:[1-9][0-9]*[fh])^(?:[0-9]*\\.[0-9]+"
    "([eE][+-]?[0-9]+)?[fh]?)^(?:[0-9]+\\.[0-9]*([eE][+-]?[0-9]+)?[fh]?)^(?:[0-9]+[eE][+-]?[0-9]+"
    "[fh]?)^(?:0[xX][0-9a-fA-F]*\\.[0-9a-fA-F]+(?:[pP][+-]?[0-9]+[fh]?)?)number.hex.wgsl^(?:0[xX]"
    "[0-9a-fA-F]+\\.[0-9a-fA-F]*(?:[pP][+-]?[0-9]+[fh]?)?)^(?:0[xX][0-9a-fA-F]+[pP][+-]?[0-9]+[fh"
    "]?)^(?:0[xX][0-9a-fA-F]+[iu]?)^(?:[1-9][0-9]*[iu]?)number.wgsl^(?:0[iu]?)^(?:[{}()\\[\\]])^("
    "?:@)annotation.wgsl^(?:(?:[!%&*+\\-\\.\\/:;<=>^|_~,]+))operator.wgsl&&&->/===!=>>=<<=%---+++"
    "|||*<<>>+=-=*=/=%=&=|=^=>>=<<=delimiter.wgsl^(?:.)rootcommentOrSpace^(?:[^\\/*]+)^(?:\\*\\/)"
    "^(?:[\\/*])^(?:\\w+)^(?:[()])^(?:,)meta.content.wgsl^(?:;)numbers{}delimiter.curly.wgsl[]del"
    "imiter.square.wgsl()delimiter.parenthesis.wgsldelimiter.angle.wgsl.wgsl///**/(-?\\d*\\.\\d\\"
    "w*)|([^\\`\\~\\!\\@\\#\\$\\%\\^\\&\\*\\(\\)\\-\\=\\+\\[\\{\\]\\}\\\\\\|\\;\\:\\'\\\"\\,\\.\\"
    "<\\>\\/\\?\\s]+)webgpu shading languagetext/x-wgsl";

const blk_grammar *blk_grammar_wgsl(void) {
    static const blk_grammar grammar = {.size = sizeof(grammar),
        .numbers_count = sizeof(numbers) / sizeof(numbers[0]),
        .numbers = numbers,
        .text = text,
        .text_bytes = sizeof(text) - 1U};
    return &grammar;
}
