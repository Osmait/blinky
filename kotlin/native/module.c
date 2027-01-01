// How the JVM starts it, the errors, and what is of no document: languages, and who left something.
#include "native.h"

#include "bridge/bridge.h"
#include "raw.h"

#include <blinky.h>
#include <jni.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PACKAGE "io/github/osmait/blinky/"

static jclass errors;
static jmethodID raise_method;

// Errors ------------------------------------------------------------------------------------------

bool native_check(JNIEnv *env, int32_t result) {
    // The one of a function of the app says more.
    if ((*env)->ExceptionCheck(env) != JNI_FALSE) return false;
    if (result == BLK_OK) return true;
    (*env)->CallStaticVoidMethod(env, errors, raise_method, (jint)result);
    return false;
}

jboolean native_done(JNIEnv *env, int32_t result) {
    const bool is_done = result != BLK_NOTHING_TO_DO;
    return native_check(env, is_done ? result : BLK_OK) && is_done ? JNI_TRUE : JNI_FALSE;
}

bool native_enter(JNIEnv *env, blk_bridge_document *document) {
    return native_check(env, blk_bridge_enter(document));
}

// The program stops after this: it is a mistake in the core or in the bridge, or in what an app
// does with `Raw`.
static void failed(void *context, const char *condition, const char *file, uint32_t line) {
    (void)context;
    (void)fprintf(stderr, "blinky: %s:%u: %s\n", file, (unsigned)line, condition);
}

// Languages ---------------------------------------------------------------------------------------

static jobjectArray JNICALL languages(JNIEnv *env, jclass type) {
    const uint32_t count = blk_bridge_languages_count();
    (void)type;
    const jclass strings = (*env)->FindClass(env, "java/lang/String");
    if (strings == NULL) return NULL;
    const jobjectArray names = (*env)->NewObjectArray(env, (jsize)count, strings, NULL);
    for (uint32_t index = 0; names != NULL && index < count; index += 1) {
        const blk_piece name = blk_bridge_language_name(index);
        const jstring one = native_text(env, name.text, name.text_bytes);
        if (one == NULL) return NULL;
        (*env)->SetObjectArrayElement(env, names, (jsize)index, one);
        (*env)->DeleteLocalRef(env, one);
    }
    return names;
}

// Its number in the list, or -1.
static jint language_number(uint32_t language) {
    return language == BLK_LANGUAGE_UNKNOWN ? -1 : (jint)language;
}

static jint JNICALL language_of(JNIEnv *env, jclass type, jstring path, jstring first_line) {
    blk_bridge_bytes bytes[2] = {{.used = 0}, {.used = 0}};
    blk_piece pieces[2];
    jint found = -1;
    (void)type;
    if (native_piece(env, path, &bytes[0], &pieces[0]) &&
        native_piece(env, first_line, &bytes[1], &pieces[1])) {
        found = language_number(blk_bridge_language_of_file(pieces[0], pieces[1]));
    }
    blk_bridge_bytes_free(&bytes[0]);
    blk_bridge_bytes_free(&bytes[1]);
    return found;
}

// Documents ---------------------------------------------------------------------------------------

// `limits` is `(cursors, marks, lines)`. A negative language is none.
static jlong document_open(
    JNIEnv *env, blk_piece text, jint language, jintArray limits, jlong room) {
    jint all[3];
    blk_bridge_document *document = NULL;
    if (!native_read(env, limits, all, NATIVE_COUNT(all))) return 0;
    const blk_bridge_document_options options = {.text = text,
        .language = native_language(language),
        .counts = BLK_BRIDGE_COUNTS_UNITS,
        .cursors_max = (uint32_t)all[0],
        .marks_max = (uint32_t)all[1],
        .lines_max = (uint32_t)all[2],
        .room_bytes = (uint64_t)room,
        .callers = BLK_BRIDGE_CALLERS_ONE_AT_A_TIME}; // `Guard` says which thread.
    const int32_t result = blk_bridge_document_open(&options, &document);
    return native_check(env, result) ? native_address(document) : 0;
}

static jlong JNICALL open_text(
    JNIEnv *env, jclass type, jstring text, jint language, jintArray limits, jlong room) {
    blk_bridge_bytes bytes = {.used = 0};
    blk_piece piece = {.text = NULL};
    jlong document = 0;
    (void)type;
    if (native_piece(env, text, &bytes, &piece)) {
        document = document_open(env, piece, language, limits, room);
    }
    blk_bridge_bytes_free(&bytes);
    return document;
}

static jlong JNICALL open_bytes(
    JNIEnv *env, jclass type, jbyteArray file, jint language, jintArray limits, jlong room) {
    blk_bridge_bytes bytes = {.used = 0};
    const jsize count = (*env)->GetArrayLength(env, file);
    jlong document = 0;
    (void)type;
    if (!native_check(env,
            blk_bridge_bytes_grow(&bytes, (uint64_t)count + 1U) ? BLK_OK : BLK_OUT_OF_MEMORY)) {
        return 0;
    }
    (*env)->GetByteArrayRegion(env, file, 0, count, (jbyte *)(void *)bytes.items);
    if (native_check(env, BLK_OK)) {
        const blk_piece piece = {.text = bytes.items, .text_bytes = (uint64_t)count};
        document = document_open(env, piece, language, limits, room);
    }
    blk_bridge_bytes_free(&bytes);
    return document;
}

// The kinds of `Handle.kt`.
enum { KIND_DOCUMENT, KIND_EDITOR, KIND_VIEW, KIND_SNAPSHOT };

// From any thread: the object of the JVM is not there any more.
static void JNICALL leave(JNIEnv *env, jclass type, jint kind, jlong address) {
    (void)env;
    (void)type;
    if (kind == KIND_DOCUMENT) blk_bridge_document_leave(NATIVE_AT(blk_bridge_document, address));
    if (kind == KIND_EDITOR) blk_bridge_editor_leave(NATIVE_AT(blk_bridge_editor, address));
    if (kind == KIND_SNAPSHOT) blk_bridge_snapshot_leave(NATIVE_AT(blk_bridge_snapshot, address));
    if (kind == KIND_VIEW) blk_bridge_view_leave(NATIVE_AT(blk_bridge_view, address));
}

// Raw ---------------------------------------------------------------------------------------------

static jintArray JNICALL layout(JNIEnv *env, jclass type, jint index) {
    const raw_layout *found = raw_layout_of((uint32_t)index);
    (void)type;
    if (found == NULL || found->numbers == NULL) {
        (void)native_check(env, BLK_UNSUPPORTED);
        return NULL;
    }
    const jintArray made = (*env)->NewIntArray(env, found->count);
    if (made != NULL) (*env)->SetIntArrayRegion(env, made, 0, found->count, found->numbers);
    return made;
}

static void JNICALL raw_start(JNIEnv *env, jclass type, jclass raw) {
    native_methods list = {.methods = NULL};
    (void)type;
    list.methods = raw_methods(&list.count);
    (void)native_register(env, raw, &list);
}

static jlong JNICALL buffer_address(JNIEnv *env, jclass type, jobject buffer) {
    (void)type;
    return native_address((*env)->GetDirectBufferAddress(env, buffer));
}

static jobject JNICALL buffer_at(JNIEnv *env, jclass type, jlong address, jlong bytes) {
    (void)type;
    return (*env)->NewDirectByteBuffer(env, NATIVE_AT(void, address), bytes);
}

static jlong JNICALL allocator(JNIEnv *env, jclass type) {
    (void)env;
    (void)type;
    return native_address(&blk_bridge_allocator);
}

// For the tests -----------------------------------------------------------------------------------

static jlong JNICALL memory_taken(JNIEnv *env, jclass type) {
    (void)env;
    (void)type;
    return (jlong)blk_bridge_memory_taken();
}

static void JNICALL memory_limit(JNIEnv *env, jclass type, jlong bytes) {
    (void)env;
    (void)type;
    blk_bridge_memory_limit((uint64_t)bytes);
}

static const native_method methods[] = {
    NATIVE_METHOD("allocator", "()J", allocator),
    NATIVE_METHOD("bufferAddress", "(Ljava/nio/ByteBuffer;)J", buffer_address),
    NATIVE_METHOD("bufferAt", "(JJ)Ljava/nio/ByteBuffer;", buffer_at),
    NATIVE_METHOD("languageOf", "(Ljava/lang/String;Ljava/lang/String;)I", language_of),
    NATIVE_METHOD("languages", "()[Ljava/lang/String;", languages),
    NATIVE_METHOD("layout", "(I)[I", layout),
    NATIVE_METHOD("leave", "(IJ)V", leave),
    NATIVE_METHOD("memoryLimit", "(J)V", memory_limit),
    NATIVE_METHOD("memoryTaken", "()J", memory_taken),
    NATIVE_METHOD("openBytes", "([BI[IJ)J", open_bytes),
    NATIVE_METHOD("openText", "(Ljava/lang/String;I[IJ)J", open_text),
    NATIVE_METHOD("rawStart", "(Ljava/lang/Class;)V", raw_start),
};
const native_methods native_library_methods = {methods, NATIVE_COUNT(methods)};

// Its start ---------------------------------------------------------------------------------------

bool native_register(JNIEnv *env, jclass type, const native_methods *list) {
    for (uint32_t index = 0; index < list->count; index += 1) {
        const native_method *from = &list->methods[index];
        JNINativeMethod to;
        _Static_assert(sizeof(to.fnPtr) == sizeof(from->function), "an address of a function fits");
        (void)memcpy(&to.name, &from->name, sizeof(to.name));
        (void)memcpy(&to.signature, &from->signature, sizeof(to.signature));
        (void)memcpy(&to.fnPtr, &from->function, sizeof(to.fnPtr));
        if ((*env)->RegisterNatives(env, type, &to, 1) != JNI_OK) return false;
    }
    return true;
}

static bool start(JNIEnv *env) {
    const jclass found = (*env)->FindClass(env, PACKAGE "Errors");
    if (found == NULL) return false;
    errors = (*env)->NewGlobalRef(env, found);
    raise_method = (*env)->GetStaticMethodID(env, found, "raise", "(I)V");
    const jclass library = (*env)->FindClass(env, PACKAGE "Library");
    const jclass handle = (*env)->FindClass(env, PACKAGE "Handle");
    if (errors == NULL || raise_method == NULL || library == NULL || handle == NULL) return false;
    return native_convert_start(env) && native_view_start(env, handle) &&
           native_register(env, library, &native_library_methods) &&
           native_register(env, handle, &native_document_methods) &&
           native_register(env, handle, &native_text_methods) &&
           native_register(env, handle, &native_editor_methods) &&
           native_register(env, handle, &native_view_methods);
}

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *machine, void *reserved) {
    JNIEnv *env = NULL;
    (void)reserved;
    if ((*machine)->GetEnv(machine, (void **)&env, JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    blk_failure_handler_set(failed, NULL);
    return start(env) ? JNI_VERSION_1_6 : JNI_ERR;
}
