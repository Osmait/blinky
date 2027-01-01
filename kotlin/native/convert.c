// Strings and lists. The strings of Java are UTF-16. JNI also gives something that it calls UTF-8,
// where an emoji has six bytes and a zero has two: it is never used here.
#include "native.h"

#include "bridge/bridge.h"

#include <blinky.h>
#include <jni.h>

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define HIGH_FIRST 0xD800U
#define LOW_FIRST 0xDC00U
#define LOW_END 0xE000U
#define PLANE_ONE 0x10000U
#define BYTES_PER_UNIT 3U // Of UTF-8, at most: two units are four bytes.

static jclass string_type;

bool native_convert_start(JNIEnv *env) {
    const jclass found = (*env)->FindClass(env, "java/lang/String");
    if (found == NULL) return false;
    string_type = (*env)->NewGlobalRef(env, found);
    return string_type != NULL;
}

// From Java ---------------------------------------------------------------------------------------

static bool is_low(uint32_t unit) {
    return unit >= LOW_FIRST && unit < LOW_END;
}

static uint32_t point_write(uint8_t *to, uint32_t point) {
    if (point < 0x80U) {
        to[0] = (uint8_t)point;
        return 1U;
    }
    if (point < 0x800U) {
        to[0] = (uint8_t)(0xC0U | point >> 6U);
        to[1] = (uint8_t)(0x80U | (point & 0x3FU));
        return 2U;
    }
    if (point < PLANE_ONE) {
        to[0] = (uint8_t)(0xE0U | point >> 12U);
        to[1] = (uint8_t)(0x80U | (point >> 6U & 0x3FU));
        to[2] = (uint8_t)(0x80U | (point & 0x3FU));
        return 3U;
    }
    to[0] = (uint8_t)(0xF0U | point >> 18U);
    to[1] = (uint8_t)(0x80U | (point >> 12U & 0x3FU));
    to[2] = (uint8_t)(0x80U | (point >> 6U & 0x3FU));
    to[3] = (uint8_t)(0x80U | (point & 0x3FU));
    return 4U;
}

// False if there is half of a letter. There is room for BYTES_PER_UNIT of each unit.
static bool units_read(const jchar *units, uint32_t count, blk_bridge_bytes *bytes) {
    for (uint32_t index = 0; index < count; index += 1) {
        uint32_t point = units[index];
        if (point >= HIGH_FIRST && point < LOW_END) {
            if (is_low(point) || index + 1U == count || !is_low(units[index + 1U])) return false;
            index += 1U;
            point = PLANE_ONE + ((point - HIGH_FIRST) << 10U) + (units[index] - LOW_FIRST);
        }
        bytes->used += point_write(&bytes->items[bytes->used], point);
    }
    return true;
}

// Adds its bytes, and answers what went wrong. It throws nothing.
static int32_t string_read(JNIEnv *env, jstring text, blk_bridge_bytes *bytes) {
    const uint32_t count = (uint32_t)(*env)->GetStringLength(env, text);
    if (!blk_bridge_bytes_grow(bytes, (uint64_t)count * BYTES_PER_UNIT + 1U))
        return BLK_OUT_OF_MEMORY;
    // Nothing of the JVM is called until it is given back.
    const jchar *units = (*env)->GetStringCritical(env, text, NULL);
    if (units == NULL) return BLK_OUT_OF_MEMORY;
    const bool is_done = units_read(units, count, bytes);
    (*env)->ReleaseStringCritical(env, text, units);
    return is_done ? BLK_OK : NATIVE_HALF_LETTER;
}

bool native_piece(JNIEnv *env, jstring text, blk_bridge_bytes *bytes, blk_piece *piece) {
    const uint64_t start = bytes->used;
    *piece = (blk_piece){.text = NULL};
    if (text == NULL) return true;
    if (!native_check(env, string_read(env, text, bytes))) return false;
    *piece = (blk_piece){.text = &bytes->items[start], .text_bytes = bytes->used - start};
    return true;
}

bool native_pieces(
    JNIEnv *env, jobjectArray texts, blk_bridge_bytes *bytes, blk_bridge_bytes *pieces) {
    const uint32_t count = texts == NULL ? 0 : (uint32_t)(*env)->GetArrayLength(env, texts);
    if (count == 0) return true;
    if (!blk_bridge_bytes_grow(pieces, count * sizeof(blk_piece))) {
        return native_check(env, BLK_OUT_OF_MEMORY);
    }
    blk_piece *all = (blk_piece *)(void *)pieces->items;
    for (uint32_t index = 0; index < count; index += 1) {
        const jstring text = (*env)->GetObjectArrayElement(env, texts, (jsize)index);
        const uint64_t start = bytes->used;
        const int32_t result = text == NULL ? BLK_OK : string_read(env, text, bytes);
        if (!native_check(env, result)) return false;
        (*env)->DeleteLocalRef(env, text);
        all[index] = (blk_piece){.text_bytes = bytes->used - start};
    }
    // The bytes may have moved while they grew.
    uint64_t at = 0;
    for (uint32_t index = 0; index < count; index += 1) {
        all[index].text = &bytes->items[at];
        at += all[index].text_bytes;
    }
    pieces->used = count * sizeof(blk_piece);
    return true;
}

// To Java -----------------------------------------------------------------------------------------

static uint32_t point_bytes(uint8_t first) {
    if (first < 0x80U) return 1U;
    if (first < 0xE0U) return 2U;
    return first < 0xF0U ? 3U : 4U;
}

// The core only gives good UTF-8, but a letter that is measured may be cut.
static uint32_t units_write(jchar *units, const uint8_t *text, uint64_t bytes) {
    static const uint8_t firsts[] = {0x7FU, 0x1FU, 0x0FU, 0x07U};
    uint32_t used = 0;
    uint64_t at = 0;
    while (at < bytes) {
        const uint32_t length = point_bytes(text[at]);
        if (length > bytes - at) break;
        uint32_t point = text[at] & firsts[length - 1U];
        for (uint32_t index = 1; index < length; index += 1) {
            point = point << 6U | (text[at + index] & 0x3FU);
        }
        at += length;
        if (point < PLANE_ONE) {
            units[used] = (jchar)point;
            used += 1U;
        } else {
            units[used] = (jchar)(HIGH_FIRST + ((point - PLANE_ONE) >> 10U));
            units[used + 1U] = (jchar)(LOW_FIRST + ((point - PLANE_ONE) & 0x3FFU));
            used += 2U;
        }
    }
    return used;
}

jstring native_text(JNIEnv *env, const uint8_t *text, uint64_t bytes) {
    jchar few[256];
    blk_bridge_bytes many = {.used = 0};
    jchar *units = few;
    if (bytes > INT32_MAX / 2) {
        (void)native_check(env, BLK_OUT_OF_MEMORY);
        return NULL;
    }
    if (bytes > NATIVE_COUNT(few)) {
        if (!blk_bridge_bytes_grow(&many, bytes * sizeof(jchar))) {
            (void)native_check(env, BLK_OUT_OF_MEMORY);
            return NULL;
        }
        units = (jchar *)(void *)many.items;
    }
    const uint32_t count = units_write(units, text, bytes);
    const jstring made = (*env)->NewString(env, units, (jsize)count);
    blk_bridge_bytes_free(&many);
    return made;
}

// Lists -------------------------------------------------------------------------------------------

void native_put(native_list *self, uint32_t number) {
    if (self->result != BLK_OK) return;
    if (!blk_bridge_bytes_grow(&self->numbers, sizeof(number))) {
        self->result = BLK_OUT_OF_MEMORY;
        return;
    }
    (void)memcpy(&self->numbers.items[self->numbers.used], &number, sizeof(number));
    self->numbers.used += sizeof(number);
}

void native_put_float(native_list *self, float number) {
    uint32_t bits = 0;
    (void)memcpy(&bits, &number, sizeof(bits));
    native_put(self, bits);
}

void native_put_long(native_list *self, uint64_t number) {
    native_put(self, (uint32_t)number);
    native_put(self, (uint32_t)(number >> 32U));
}

void native_put_place(native_list *self, uint64_t place) {
    if (place > INT32_MAX && self->result == BLK_OK) self->result = BLK_LIMIT_REACHED;
    native_put(self, (uint32_t)place);
}

jintArray native_ints(JNIEnv *env, native_list *self) {
    jintArray made = NULL;
    if (native_check(env, self->result)) {
        const jsize count = (jsize)(self->numbers.used / sizeof(jint));
        made = (*env)->NewIntArray(env, count);
        if (made != NULL && count > 0) {
            const jint *numbers = (const jint *)(const void *)self->numbers.items;
            (*env)->SetIntArrayRegion(env, made, 0, count, numbers);
        }
    }
    blk_bridge_bytes_free(&self->numbers);
    return made;
}

jintArray native_ranges(JNIEnv *env, int32_t result, blk_bridge_bytes *ranges) {
    native_list list = {.result = result};
    const blk_range *all = (const blk_range *)(const void *)ranges->items;
    for (uint64_t index = 0; index < ranges->used / sizeof(blk_range); index += 1) {
        native_put_place(&list, all[index].start);
        native_put_place(&list, all[index].end);
    }
    blk_bridge_bytes_free(ranges);
    return native_ints(env, &list);
}

bool native_read(JNIEnv *env, jintArray from, jint *numbers, uint32_t count) {
    // It throws if there are not so many.
    (*env)->GetIntArrayRegion(env, from, 0, (jsize)count, numbers);
    return native_check(env, BLK_OK);
}

uint64_t native_place(jint place) {
    return place < 0 ? UINT64_MAX / 2U : (uint64_t)place;
}

uint32_t native_language(jint language) {
    return language < 0 ? BLK_LANGUAGE_UNKNOWN : (uint32_t)language;
}
