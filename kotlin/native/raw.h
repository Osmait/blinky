// What `raw.c` has, which `tools/bindings` writes: every function of the headers for JNI, and where
// the fields of their structs are.
#pragma once

#include "native.h"

#include <jni.h>

#include <stdint.h>

/// The size of a struct, and then the place of each field. NULL if its module was left out.
typedef struct raw_layout {
    const jint *numbers;
    jint count;
} raw_layout;

#define RAW_LAYOUT(list) {.numbers = (list), .count = (jint)(sizeof(list) / sizeof((list)[0]))}

const native_method *raw_methods(uint32_t *count);
const raw_layout *raw_layout_of(uint32_t index);
