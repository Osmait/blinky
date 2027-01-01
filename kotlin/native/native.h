// The layer of JNI over `bridge/`: it turns what the JVM has into what the bridge takes. The Kotlin
// over it, `Handle.kt`, says who may call: one thread at once for each document, and nobody after
// its end. So an address that comes here is always good.
#pragma once

#include "bridge/bridge.h"

#include <blinky.h>
#include <jni.h>

#include <stdbool.h>
#include <stdint.h>

// Besides the results of the core and of the bridge.
#define NATIVE_HALF_LETTER (-200) // One of the two units of an emoji, alone.
#define NATIVE_BAD_WIDTH (-201)   // What the function of the app gave for a letter.

#define NATIVE_COUNT(list) (sizeof(list) / sizeof((list)[0]))
#define NATIVE_METHOD(name, signature, function) {(name), (signature), (uintptr_t)(function)}

// An address of C is a number in Kotlin.
static inline void *native_pointer(jlong address) {
    return (void *)(uintptr_t)address; // NOLINT(performance-no-int-to-ptr): JNI has nothing else.
}

/// What an address of Kotlin is.
#define NATIVE_AT(type, address) ((type *)native_pointer(address))

static inline jlong native_address(const void *pointer) {
    return (jlong)(uintptr_t)pointer;
}

// Errors ------------------------------------------------------------------------------------------

/// True if it is BLK_OK and nothing was thrown. If not, there is an exception, and the function
/// goes back to the JVM.
bool native_check(JNIEnv *env, int32_t result);
/// The same, for what may have nothing to do: that is false, and no exception.
jboolean native_done(JNIEnv *env, int32_t result);

/// Until `blk_bridge_exit`. The guard of Kotlin let it in. For the bridge any thread is good, as
/// one of the JVM may be in another one of the system each time.
bool native_enter(JNIEnv *env, blk_bridge_document *document);

// Texts and lists ---------------------------------------------------------------------------------

/// The UTF-8 of a string, in `bytes`, which the caller frees. NULL is an empty one.
bool native_piece(JNIEnv *env, jstring text, blk_bridge_bytes *bytes, blk_piece *piece);
/// Several, one after another in `bytes`, and a `blk_piece` for each one in `pieces`.
bool native_pieces(
    JNIEnv *env, jobjectArray texts, blk_bridge_bytes *bytes, blk_bridge_bytes *pieces);
jstring native_text(JNIEnv *env, const uint8_t *text, uint64_t bytes);

/// A list of numbers for Kotlin. Without memory it says it at the end.
typedef struct native_list {
    blk_bridge_bytes numbers;
    int32_t result;
} native_list;

void native_put(native_list *self, uint32_t number);
void native_put_float(native_list *self, float number);
/// In two numbers, the low one first.
void native_put_long(native_list *self, uint64_t number);
/// A place, which has to fit in an `Int`.
void native_put_place(native_list *self, uint64_t place);
/// It frees the list.
jintArray native_ints(JNIEnv *env, native_list *self);
/// The `blk_range` of a list, which it frees too, or what went wrong.
jintArray native_ranges(JNIEnv *env, int32_t result, blk_bridge_bytes *ranges);

/// So many numbers of an array of Kotlin, which has them.
bool native_read(JNIEnv *env, jintArray from, jint *numbers, uint32_t count);
/// A negative one is out of any text.
uint64_t native_place(jint place);
/// A negative one is none.
uint32_t native_language(jint language);

// Views -------------------------------------------------------------------------------------------

/// What the bridge gives to who measures. Only during a call there is somebody to ask.
typedef struct native_view {
    JNIEnv *env;
    jobject handle;
    uint32_t units; // In a pixel.
} native_view;

/// `Handle.measure` asks the function of the app for the view of an editor, if there is one.
void native_measuring_start(JNIEnv *env, jobject handle, const blk_bridge_view *view);
void native_measuring_end(const blk_bridge_view *view);
bool native_measure(void *context, blk_letter_width *letters, uint32_t count);

/// `[numbers, text, colours]`: `Frame.kt` reads it.
jobjectArray native_frame(JNIEnv *env, const blk_bridge_view *view, const blk_frame *frame);

// The functions of each class ---------------------------------------------------------------------

/// As a `JNINativeMethod`, whose texts are not `const` and whose function is a `void *`, which C
/// does not promise that is as large as a function. `native_register` looks.
typedef struct native_method {
    const char *name;
    const char *signature;
    uintptr_t function;
} native_method;

typedef struct native_methods {
    const native_method *methods;
    uint32_t count;
} native_methods;

extern const native_methods native_document_methods; // Of `Handle`, as the three that follow.
extern const native_methods native_text_methods;
extern const native_methods native_editor_methods;
extern const native_methods native_view_methods;
extern const native_methods native_library_methods; // Of `Library`.

bool native_register(JNIEnv *env, jclass type, const native_methods *list);
/// What the calls below need from the JVM.
bool native_convert_start(JNIEnv *env);
bool native_view_start(JNIEnv *env, jclass handle);
