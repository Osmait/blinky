// The structs with `size` of the headers. The app fills `size` with its `sizeof`, and it may have
// been built with an older version than this library, whose struct ended before. So nobody looks at
// a struct of the app in its place:
//
//     blk_thing_options own;
//     const blk_result known = bk_app_thing_options_read(&own, options);
//     if (known != BLK_OK) return known;
//
// `own` has zeros where the one of the app ended. An answer is made apart, and written at the end:
//
//     const blk_result known = bk_app_thing_info_fits(info);
//     if (known != BLK_OK) return known;
//     const blk_thing_info own = {.count = 1};
//     bk_app_thing_info_write(info, &own);
//
// An app that is newer than the library gets BLK_UNSUPPORTED, as what it asks for may not be here.
//
// `app_structs.h` has the ones of `blinky.h`, and each module the ones of its header.
#pragma once

#include "base/assert.h"
#include "blinky.h"

#include <stddef.h>
#include <stdint.h>

/// BLK_OK if `given` is from the first version of its struct up to the one of now, BLK_UNSUPPORTED
/// if it is of a later one, and BLK_INVALID if there never was one so small. It starts with its
/// `size`.
blk_result bk_app_struct_fits(const void *given, uint32_t first_bytes, uint32_t now_bytes);

/// Copies what there is in `given` to `own`, which is as the struct of now, and the rest is zero.
/// If it does not fit, `own` is all zeros.
blk_result bk_app_struct_read(
    void *own, const void *given, uint32_t first_bytes, uint32_t now_bytes);

/// Copies `own` to `answer`, up to where the one of the app ends. Its `size` stays as it was.
void bk_app_struct_write(void *answer, const void *own, uint32_t now_bytes);

/// Where a field ends in its struct.
#define BK_APP_END_OF(type, field) (offsetof(type, field) + sizeof(((type *)NULL)->field))

/// The bytes at the end of a struct that no field has, where 8 bytes are aligned to 8 and a pointer
/// takes 4, as in wasm32. An app that is older has anything there, and `size` counts them.
#define BK_APP_HOLE_BYTES (sizeof(void *) == 4 && _Alignof(uint64_t) == 8 ? 4U : 0U)

/// The functions of `blk_NAME`. LAST is its last field in its first version, and BYTES how much it
/// took then in 64 bits. A field that is added later goes at the end, and does not change them.
///
/// The first one is for a struct that is as it was. BK_APP_STRUCT_WITH_HOLE is the same with a hole
/// at the end in wasm32: the first field that is added to it takes 8 bytes. BK_APP_STRUCT_GROWN is
/// for one with more fields, and NOW is the last one of them.
#define BK_APP_STRUCT(name, last, bytes) BK_APP_STRUCT_OF(name, last, bytes, last, 0U)
#define BK_APP_STRUCT_WITH_HOLE(name, last, bytes)                                                 \
    BK_APP_STRUCT_OF(name, last, bytes, last, BK_APP_HOLE_BYTES)
#define BK_APP_STRUCT_GROWN(name, last, bytes, now) BK_APP_STRUCT_OF(name, last, bytes, now, 0U)

// Only `cmake/grown.cmake` says so, which adds a field to every struct to see that apps still work.
#ifndef BK_APP_ALL_HAVE_MORE
#define BK_APP_ALL_HAVE_MORE 0
#endif

#define BK_APP_STRUCT_OF(name, last, bytes, now, hole)                                             \
    _Static_assert(offsetof(blk_##name, size) == 0, "`size` is the first field");                  \
    _Static_assert(                                                                                \
        BK_APP_ALL_HAVE_MORE || sizeof(blk_##name) == BK_APP_END_OF(blk_##name, now) + (hole),     \
        "it has a hole at the end, or fields that its row does not say");                          \
    _Static_assert(sizeof(void *) != 8 || BK_APP_END_OF(blk_##name, last) == (bytes),              \
        "a new field goes at the end, and no field changes");                                      \
    static inline blk_result bk_app_##name##_fits(const blk_##name *given) {                       \
        BK_ASSERT(given != NULL);                                                                  \
        return bk_app_struct_fits(given, BK_APP_END_OF(blk_##name, last), sizeof(blk_##name));     \
    }                                                                                              \
    static inline blk_result bk_app_##name##_read(blk_##name *own, const blk_##name *given) {      \
        BK_ASSERT(given != NULL);                                                                  \
        return bk_app_struct_read(                                                                 \
            own, given, BK_APP_END_OF(blk_##name, last), sizeof(blk_##name));                      \
    }                                                                                              \
    static inline void bk_app_##name##_write(blk_##name *answer, const blk_##name *own) {          \
        BK_ASSERT(answer != NULL);                                                                 \
        bk_app_struct_write(answer, own, sizeof(blk_##name));                                      \
    }
