// The structs with `size` of the headers. The app fills `size` with its `sizeof`, and it may have
// been built with an older version than this library, whose struct ended before. So nobody looks at
// a struct of the app in its place:
//
//     blk_thing_options own;
//     if (!bk_app_thing_options_read(&own, options)) return BLK_INVALID;
//
// `own` has zeros where the one of the app ended. An answer is made apart, and written at the end:
//
//     if (!bk_app_thing_info_fits(info)) return BLK_INVALID;
//     const blk_thing_info own = {.count = 1};
//     bk_app_thing_info_write(info, &own);
//
// An app that is newer than the library is refused, as what it asks for may not be here.
//
// `app_structs.h` has the ones of `blinky.h`, and each module the ones of its header.
#pragma once

#include "base/assert.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/// Whether `given` is from the first version of its struct up to the one of now. It starts with
/// its `size`.
bool bk_app_struct_fits(const void *given, uint32_t first_bytes, uint32_t now_bytes);

/// Copies what there is in `given` to `own`, which is as the struct of now, and the rest is zero.
/// False if it does not fit, and then `own` is all zeros.
bool bk_app_struct_read(void *own, const void *given, uint32_t first_bytes, uint32_t now_bytes);

/// Copies `own` to `answer`, up to where the one of the app ends. Its `size` stays as it was.
void bk_app_struct_write(void *answer, const void *own, uint32_t now_bytes);

/// Where a field ends in its struct.
#define BK_APP_END_OF(type, field) (offsetof(type, field) + sizeof(((type *)NULL)->field))

/// The functions of `blk_NAME`. LAST is its last field in its first version, and BYTES how much it
/// took then in 64 bits. A field that is added later goes at the end, and does not change them.
#define BK_APP_STRUCT(name, last, bytes)                                                           \
    _Static_assert(offsetof(blk_##name, size) == 0, "`size` is the first field");                  \
    _Static_assert(sizeof(void *) != 8 || BK_APP_END_OF(blk_##name, last) == (bytes),              \
        "a new field goes at the end, and no field changes");                                      \
    static inline bool bk_app_##name##_fits(const blk_##name *given) {                             \
        BK_ASSERT(given != NULL);                                                                  \
        return bk_app_struct_fits(given, BK_APP_END_OF(blk_##name, last), sizeof(blk_##name));     \
    }                                                                                              \
    static inline bool bk_app_##name##_read(blk_##name *own, const blk_##name *given) {            \
        BK_ASSERT(given != NULL);                                                                  \
        return bk_app_struct_read(                                                                 \
            own, given, BK_APP_END_OF(blk_##name, last), sizeof(blk_##name));                      \
    }                                                                                              \
    static inline void bk_app_##name##_write(blk_##name *answer, const blk_##name *own) {          \
        BK_ASSERT(answer != NULL);                                                                 \
        bk_app_struct_write(answer, own, sizeof(blk_##name));                                      \
    }
