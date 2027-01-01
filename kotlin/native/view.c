// A view, over `blk_bridge_view`, and the function of the app that measures its letters.
#include "native.h"

#include "bridge/bridge.h"

#include <blinky.h>
#include <jni.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#define PIXELS_MAX 65535.0F

static jmethodID measure_method;

bool native_view_start(JNIEnv *env, jclass handle) {
    measure_method = (*env)->GetMethodID(env, handle, "measure", "(Ljava/lang/String;I)F");
    return measure_method != NULL;
}

// Measuring ---------------------------------------------------------------------------------------

void native_measuring_start(JNIEnv *env, jobject handle, const blk_bridge_view *view) {
    if (view == NULL) return;
    native_view *self = blk_bridge_view_context(view);
    self->env = env;
    self->handle = handle;
}

void native_measuring_end(const blk_bridge_view *view) {
    if (view == NULL) return;
    native_view *self = blk_bridge_view_context(view);
    self->env = NULL;
    self->handle = NULL;
}

static bool letter_measure(const native_view *self, blk_letter_width *letter) {
    JNIEnv *env = self->env;
    const uint32_t bytes = letter->text_bytes < sizeof(letter->text) ? letter->text_bytes
                                                                     : sizeof(letter->text);
    const jstring text = native_text(env, letter->text, bytes);
    if (text == NULL) return false;
    const jfloat pixels = (*env)->CallFloatMethod(
        env, self->handle, measure_method, text, (jint)letter->font);
    if ((*env)->ExceptionCheck(env) != JNI_FALSE) return false;
    (*env)->DeleteLocalRef(env, text);
    if (!(pixels >= 0 && pixels < PIXELS_MAX)) return native_check(env, NATIVE_BAD_WIDTH);
    letter->width = (uint32_t)((double)pixels * self->units + 0.5);
    return true;
}

bool native_measure(void *context, blk_letter_width *letters, uint32_t count) {
    const native_view *self = context;
    if (self->env == NULL) return false;
    for (uint32_t index = 0; index < count; index += 1) {
        if (!letter_measure(self, &letters[index])) return false;
    }
    return true;
}

// Making it ---------------------------------------------------------------------------------------

// `(width, height, row_height, wraps, column, wrap_indent, rows_around, flags)`.
static bool look_read(
    JNIEnv *env, jintArray numbers, jfloat letter_width, blk_view_settings *look) {
    jint all[8];
    if (!native_read(env, numbers, all, NATIVE_COUNT(all))) return false;
    *look = blk_bridge_look((uint32_t)all[2], (double)letter_width);
    look->width = (uint32_t)all[0];
    look->height = (uint32_t)all[1];
    if (all[3] != 0) blk_bridge_look_wrap(look, (uint32_t)all[4]);
    look->wrap_indent = (uint32_t)all[5];
    look->rows_around = (uint32_t)all[6];
    look->flags |= (uint32_t)all[7];
    return true;
}

static blk_bridge_view *view_in(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_view *view = NATIVE_AT(blk_bridge_view, address);
    if (!native_enter(env, blk_bridge_editor_document(blk_bridge_view_editor(view)))) return NULL;
    native_measuring_start(env, handle, view);
    return view;
}

static void view_out(const blk_bridge_view *view) {
    native_measuring_end(view);
    blk_bridge_exit(blk_bridge_editor_document(blk_bridge_view_editor(view)));
}

static jlong JNICALL view_open(JNIEnv *env, jobject handle, jlong address, jintArray numbers,
    jfloat letter_width, jboolean is_measured) {
    blk_bridge_editor *editor = NATIVE_AT(blk_bridge_editor, address);
    blk_bridge_document *document = blk_bridge_editor_document(editor);
    blk_view_settings look;
    blk_bridge_view *view = NULL;
    (void)handle;
    if (!look_read(env, numbers, letter_width, &look)) return 0;
    native_view *self = calloc(1, sizeof(*self));
    if (self == NULL) {
        (void)native_check(env, BLK_OUT_OF_MEMORY);
        return 0;
    }
    self->units = look.units;
    const blk_bridge_view_options options = {.settings = &look,
        .measure = is_measured != JNI_FALSE ? native_measure : NULL,
        .context = self,
        .forget = free}; // Somebody may be measuring when the collector leaves it.
    if (native_enter(env, document)) {
        const int32_t result = blk_bridge_view_open(editor, &options, &view);
        blk_bridge_exit(document);
        if (native_check(env, result)) return native_address(view);
    }
    free(self);
    return 0;
}

static void JNICALL view_close(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_view *view = NATIVE_AT(blk_bridge_view, address);
    blk_bridge_document *document = blk_bridge_editor_document(blk_bridge_view_editor(view));
    (void)handle;
    if (!native_enter(env, document)) return;
    blk_bridge_view_close(view);
    blk_bridge_exit(document);
}

static void JNICALL view_look_set(
    JNIEnv *env, jobject handle, jlong address, jintArray numbers, jfloat letter_width) {
    blk_view_settings look;
    if (!look_read(env, numbers, letter_width, &look)) return;
    blk_bridge_view *view = view_in(env, handle, address);
    if (view == NULL) return;
    const int32_t result = blk_bridge_view_settings_set(view, &look);
    view_out(view);
    (void)native_done(env, result);
}

static void JNICALL view_font_changed(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_view *view = view_in(env, handle, address);
    if (view == NULL) return;
    blk_bridge_view_font_changed(view);
    view_out(view);
}

// The screen --------------------------------------------------------------------------------------

static jobjectArray JNICALL view_frame(JNIEnv *env, jobject handle, jlong address) {
    const blk_frame *frame = NULL;
    blk_bridge_view *view = view_in(env, handle, address);
    if (view == NULL) return NULL;
    const int32_t result = blk_bridge_view_frame(view, &frame);
    const jobjectArray made = native_check(env, result) ? native_frame(env, view, frame) : NULL;
    view_out(view);
    return made;
}

// `[scroll_top, scroll_left, height, width, rows, page, rows_seen]`.
static jlongArray JNICALL view_info(JNIEnv *env, jobject handle, jlong address) {
    blk_view_info info;
    blk_bridge_view *view = view_in(env, handle, address);
    if (view == NULL) return NULL;
    const int32_t result = blk_bridge_view_info(view, &info);
    view_out(view);
    if (!native_check(env, result)) return NULL;
    const jlong all[] = {(jlong)info.scroll_top, info.scroll_left, (jlong)info.height, info.width,
        info.rows_count, info.page_size, info.rows_seen};
    const jlongArray made = (*env)->NewLongArray(env, NATIVE_COUNT(all));
    if (made != NULL) (*env)->SetLongArrayRegion(env, made, 0, NATIVE_COUNT(all), all);
    return made;
}

static void JNICALL view_scroll(JNIEnv *env, jobject handle, jlong address, jlong top, jint left) {
    blk_bridge_view *view = view_in(env, handle, address);
    if (view == NULL) return;
    const int32_t result = blk_bridge_view_scroll(
        view, top < 0 ? 0 : (uint64_t)top, left < 0 ? 0 : (uint64_t)left);
    view_out(view);
    (void)native_done(env, result);
}

static void JNICALL view_reveal(
    JNIEnv *env, jobject handle, jlong address, jint start, jint end, jint kind) {
    blk_bridge_view *view = view_in(env, handle, address);
    if (view == NULL) return;
    const int32_t result = blk_bridge_view_reveal(
        view, native_place(start), native_place(end), (uint32_t)kind);
    view_out(view);
    (void)native_done(env, result);
}

// `(place, line, visible, aside, is_past_row, is_past_end)`.
static jintArray JNICALL view_hit(JNIEnv *env, jobject handle, jlong address, jint x, jint y) {
    blk_view_hit hit = {.size = 0};
    native_list list = {.result = BLK_OK};
    blk_bridge_view *view = view_in(env, handle, address);
    if (view == NULL) return NULL;
    list.result = blk_bridge_view_hit(view, x, y, &hit);
    view_out(view);
    native_put_place(&list, hit.place);
    native_put(&list, hit.line);
    native_put(&list, hit.visible);
    native_put(&list, hit.aside);
    native_put(&list, hit.is_past_row);
    native_put(&list, hit.is_past_end);
    return native_ints(env, &list);
}

// `(left, y, height)`, from the top of the screen.
static jintArray JNICALL view_box(JNIEnv *env, jobject handle, jlong address, jint place) {
    blk_view_box box = {.size = 0};
    blk_view_info info = {.size = 0};
    native_list list = {.result = BLK_OK};
    blk_bridge_view *view = view_in(env, handle, address);
    if (view == NULL) return NULL;
    list.result = blk_bridge_view_box(view, native_place(place), &box);
    if (list.result == BLK_OK) list.result = blk_bridge_view_info(view, &info);
    view_out(view);
    native_put(&list, box.left);
    native_put(&list, (uint32_t)(box.top - info.scroll_top));
    native_put(&list, box.height);
    return native_ints(env, &list);
}

// Rows --------------------------------------------------------------------------------------------

// `(start, end, left, right)` for each letter: places of `text`, which is the one that the row had,
// and pixels, as the bits of a `Float`.
static jintArray JNICALL view_letters(
    JNIEnv *env, jobject handle, jlong address, jlong stamp, jstring text) {
    blk_bridge_bytes bytes = {.used = 0};
    blk_bridge_bytes letters = {.used = 0};
    blk_piece piece = {.text = NULL};
    native_list list = {.result = BLK_OK};
    blk_bridge_view *view = native_piece(env, text, &bytes, &piece) ? view_in(env, handle, address)
                                                                    : NULL;
    if (view == NULL) {
        blk_bridge_bytes_free(&bytes);
        return NULL;
    }
    const float units = (float)((const native_view *)blk_bridge_view_context(view))->units;
    list.result = blk_bridge_row_letters(view, (uint64_t)stamp, &letters);
    view_out(view);
    const blk_row_letter *all = (const blk_row_letter *)(const void *)letters.items;
    for (uint64_t index = 0; index < letters.used / sizeof(blk_row_letter); index += 1) {
        const blk_row_range range = all[index].range;
        if (range.end > piece.text_bytes) list.result = BLK_BRIDGE_STALE;
        if (list.result != BLK_OK) break;
        native_put(&list, blk_bridge_count(piece.text, range.start, BLK_BRIDGE_COUNTS_UNITS));
        native_put(&list, blk_bridge_count(piece.text, range.end, BLK_BRIDGE_COUNTS_UNITS));
        native_put_float(&list, (float)all[index].left / units);
        native_put_float(&list, (float)all[index].right / units);
    }
    blk_bridge_bytes_free(&letters);
    blk_bridge_bytes_free(&bytes);
    return native_ints(env, &list);
}

static jfloat JNICALL view_left_of(
    JNIEnv *env, jobject handle, jlong address, jlong stamp, jstring text, jint at) {
    blk_bridge_bytes bytes = {.used = 0};
    blk_piece piece = {.text = NULL};
    uint32_t byte = 0;
    uint64_t left = 0;
    float units = 1;
    if (!native_piece(env, text, &bytes, &piece)) {
        blk_bridge_bytes_free(&bytes);
        return 0;
    }
    int32_t result = BLK_INVALID;
    if (at >= 0 && blk_bridge_count_byte(piece, BLK_BRIDGE_COUNTS_UNITS, (uint32_t)at, &byte)) {
        blk_bridge_view *view = view_in(env, handle, address);
        if (view != NULL) {
            units = (float)((const native_view *)blk_bridge_view_context(view))->units;
            result = blk_bridge_row_left(view, (uint64_t)stamp, byte, &left);
            view_out(view);
        }
    }
    blk_bridge_bytes_free(&bytes);
    return native_check(env, result) ? (float)left / units : 0;
}

static jlong JNICALL view_raw(JNIEnv *env, jobject handle, jlong address) {
    (void)env;
    (void)handle;
    return native_address(blk_bridge_view_raw(NATIVE_AT(blk_bridge_view, address)));
}

static const native_method methods[] = {
    NATIVE_METHOD("viewBox", "(JI)[I", view_box),
    NATIVE_METHOD("viewClose", "(J)V", view_close),
    NATIVE_METHOD("viewFontChanged", "(J)V", view_font_changed),
    NATIVE_METHOD("viewFrame", "(J)[Ljava/lang/Object;", view_frame),
    NATIVE_METHOD("viewHit", "(JII)[I", view_hit),
    NATIVE_METHOD("viewInfo", "(J)[J", view_info),
    NATIVE_METHOD("viewLeftOf", "(JJLjava/lang/String;I)F", view_left_of),
    NATIVE_METHOD("viewLetters", "(JJLjava/lang/String;)[I", view_letters),
    NATIVE_METHOD("viewLookSet", "(J[IF)V", view_look_set),
    NATIVE_METHOD("viewOpen", "(J[IFZ)J", view_open),
    NATIVE_METHOD("viewRaw", "(J)J", view_raw),
    NATIVE_METHOD("viewReveal", "(JIII)V", view_reveal),
    NATIVE_METHOD("viewScroll", "(JJI)V", view_scroll),
};
const native_methods native_view_methods = {methods, NATIVE_COUNT(methods)};
