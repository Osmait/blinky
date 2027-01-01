// Reading a text, the one of a document or of a snapshot, which any thread may read.
#include "native.h"

#include "bridge/bridge.h"

#include <blinky.h>
#include <jni.h>

#include <stdbool.h>
#include <stdint.h>

typedef struct reading {
    blk_bridge_document *document; // NULL for a snapshot.
    blk_bridge_text text;
} reading;

static bool reading_start(JNIEnv *env, jlong address, jboolean is_snapshot, reading *self) {
    *self = (reading){.document = NULL};
    if (is_snapshot != JNI_FALSE) {
        self->text = blk_bridge_snapshot_text(NATIVE_AT(blk_bridge_snapshot, address));
        return true;
    }
    blk_bridge_document *document = NATIVE_AT(blk_bridge_document, address);
    if (!native_enter(env, document)) return false;
    self->document = document;
    self->text = blk_bridge_document_text(document);
    return true;
}

static void reading_end(const reading *self) {
    if (self->document != NULL) blk_bridge_exit(self->document);
}

// Its length and its lines.
static jintArray JNICALL text_size(
    JNIEnv *env, jobject handle, jlong address, jboolean is_snapshot) {
    reading self;
    native_list size = {.result = BLK_OK};
    (void)handle;
    if (!reading_start(env, address, is_snapshot, &self)) return NULL;
    const blk_place end = blk_text_end(self.text.text);
    native_put_place(&size, blk_bridge_text_place(&self.text, &end));
    native_put_place(&size, (uint64_t)end.line + 1U);
    reading_end(&self);
    return native_ints(env, &size);
}

static jstring JNICALL text_read(
    JNIEnv *env, jobject handle, jlong address, jboolean is_snapshot, jint start, jint end) {
    reading self;
    blk_range range = {.start = 0};
    blk_bridge_bytes copy = {.used = 0};
    (void)handle;
    if (!reading_start(env, address, is_snapshot, &self)) return NULL;
    int32_t result = blk_bridge_text_range(
        &self.text, native_place(start), native_place(end), &range);
    const uint64_t bytes = range.end - range.start;
    if (result == BLK_OK && !blk_bridge_bytes_grow(&copy, bytes + 1U)) result = BLK_OUT_OF_MEMORY;
    if (result == BLK_OK) blk_bridge_text_copy(&self.text, range, copy.items);
    reading_end(&self);
    const jstring read = native_check(env, result) ? native_text(env, copy.items, bytes) : NULL;
    blk_bridge_bytes_free(&copy);
    return read;
}

static jintArray JNICALL text_line(
    JNIEnv *env, jobject handle, jlong address, jboolean is_snapshot, jint line) {
    reading self;
    blk_range places = {.start = 0};
    native_list found = {.result = BLK_OK};
    (void)handle;
    if (!reading_start(env, address, is_snapshot, &self)) return NULL;
    found.result = blk_bridge_text_line(&self.text, native_place(line), &places);
    reading_end(&self);
    native_put_place(&found, places.start);
    native_put_place(&found, places.end);
    return native_ints(env, &found);
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL text_place(JNIEnv *env, jobject handle, jlong address, jboolean is_snapshot,
    jint line, jint column, jint encoding) {
    reading self;
    uint64_t place = 0;
    const blk_position position = {.line = native_place(line), .column = native_place(column)};
    (void)handle;
    if (!reading_start(env, address, is_snapshot, &self)) return 0;
    const int32_t result = blk_bridge_text_position_find(
        &self.text, position, (uint32_t)encoding, &place);
    reading_end(&self);
    return native_check(env, result) ? (jint)place : 0;
}

static jintArray JNICALL text_position(
    JNIEnv *env, jobject handle, jlong address, jboolean is_snapshot, jint place, jint encoding) {
    reading self;
    uint64_t byte = 0;
    blk_position position = {.line = 0};
    native_list found = {.result = BLK_OK};
    (void)handle;
    if (!reading_start(env, address, is_snapshot, &self)) return NULL;
    found.result = blk_bridge_text_byte(&self.text, native_place(place), &byte);
    if (found.result == BLK_OK) {
        found.result = blk_text_position_of(self.text.text, byte, (uint32_t)encoding, &position);
    }
    reading_end(&self);
    native_put_place(&found, position.line);
    native_put_place(&found, position.column);
    return native_ints(env, &found);
}

static jlong JNICALL text_byte_of(
    JNIEnv *env, jobject handle, jlong address, jboolean is_snapshot, jint place) {
    reading self;
    uint64_t byte = 0;
    (void)handle;
    if (!reading_start(env, address, is_snapshot, &self)) return 0;
    const int32_t result = blk_bridge_text_byte(&self.text, native_place(place), &byte);
    reading_end(&self);
    return native_check(env, result) ? (jlong)byte : 0;
}

static jint JNICALL text_place_of_byte(
    JNIEnv *env, jobject handle, jlong address, jboolean is_snapshot, jlong byte) {
    reading self;
    uint64_t place = 0;
    (void)handle;
    if (!reading_start(env, address, is_snapshot, &self)) return 0;
    const int32_t result = byte < 0 ? BLK_INVALID
                                    : blk_bridge_text_count(&self.text, (uint64_t)byte, &place);
    reading_end(&self);
    return native_check(env, result) ? (jint)place : 0;
}

static jintArray JNICALL text_search(
    JNIEnv *env, jobject handle, jlong address, jboolean is_snapshot, jstring pattern, jint flags) {
    reading self;
    blk_bridge_bytes bytes = {.used = 0};
    blk_bridge_bytes found = {.used = 0};
    blk_piece piece = {.text = NULL};
    jintArray ranges = NULL;
    (void)handle;
    if (native_piece(env, pattern, &bytes, &piece) &&
        reading_start(env, address, is_snapshot, &self)) {
        const int32_t result = blk_bridge_text_search(&self.text, piece, (uint32_t)flags, &found);
        reading_end(&self);
        ranges = native_ranges(env, result, &found);
    }
    blk_bridge_bytes_free(&bytes);
    return ranges;
}

static jbyteArray JNICALL text_save(JNIEnv *env, jobject handle, jlong address,
    jboolean is_snapshot, jint newline, jboolean has_mark) {
    reading self;
    blk_bridge_bytes file = {.used = 0};
    jbyteArray saved = NULL;
    (void)handle;
    if (!reading_start(env, address, is_snapshot, &self)) return NULL;
    int32_t result = blk_bridge_text_save(
        &self.text, (uint32_t)newline, has_mark != JNI_FALSE, &file);
    reading_end(&self);
    if (file.used > INT32_MAX) result = BLK_OUT_OF_MEMORY;
    if (native_check(env, result)) saved = (*env)->NewByteArray(env, (jsize)file.used);
    if (saved != NULL && file.used > 0) {
        (*env)->SetByteArrayRegion(
            env, saved, 0, (jsize)file.used, (const jbyte *)(const void *)file.items);
    }
    blk_bridge_bytes_free(&file);
    return saved;
}

static const native_method methods[] = {
    NATIVE_METHOD("textSize", "(JZ)[I", text_size),
    NATIVE_METHOD("textRead", "(JZII)Ljava/lang/String;", text_read),
    NATIVE_METHOD("textLine", "(JZI)[I", text_line),
    NATIVE_METHOD("textPlace", "(JZIII)I", text_place),
    NATIVE_METHOD("textPosition", "(JZII)[I", text_position),
    NATIVE_METHOD("textByteOf", "(JZI)J", text_byte_of),
    NATIVE_METHOD("textPlaceOfByte", "(JZJ)I", text_place_of_byte),
    NATIVE_METHOD("textSearch", "(JZLjava/lang/String;I)[I", text_search),
    NATIVE_METHOD("textSave", "(JZIZ)[B", text_save),
};
const native_methods native_text_methods = {methods, NATIVE_COUNT(methods)};
