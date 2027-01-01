// An editor, over `blk_bridge_editor`.
#include "native.h"

#include "bridge/bridge.h"

#include <blinky.h>
#include <jni.h>

#include <stdbool.h>
#include <stdint.h>

// In the document of the editor, with somebody to ask for the width of a letter.
static blk_bridge_editor *editor_in(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_editor *editor = NATIVE_AT(blk_bridge_editor, address);
    if (!native_enter(env, blk_bridge_editor_document(editor))) return NULL;
    native_measuring_start(env, handle, blk_bridge_editor_view(editor));
    return editor;
}

static void editor_out(const blk_bridge_editor *editor) {
    native_measuring_end(blk_bridge_editor_view(editor));
    blk_bridge_exit(blk_bridge_editor_document(editor));
}

static jlong JNICALL editor_open(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_document *document = NATIVE_AT(blk_bridge_document, address);
    blk_bridge_editor *editor = NULL;
    (void)handle;
    if (!native_enter(env, document)) return 0;
    const blk_editor_settings settings = blk_bridge_settings_of(document);
    const int32_t result = blk_bridge_editor_open(document, &settings, &editor);
    blk_bridge_exit(document);
    return native_check(env, result) ? native_address(editor) : 0;
}

static void JNICALL editor_close(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_editor *editor = NATIVE_AT(blk_bridge_editor, address);
    blk_bridge_document *document = blk_bridge_editor_document(editor);
    (void)handle;
    if (!native_enter(env, document)) return;
    const int32_t result = blk_bridge_editor_close(editor);
    blk_bridge_exit(document);
    (void)native_check(env, result);
}

// Commands ----------------------------------------------------------------------------------------

// `(kind, flags, way, count, place, from, visible, aside, before, after, moved)`.
static jboolean JNICALL editor_run(JNIEnv *env, jobject handle, jlong address, jintArray numbers,
    jstring text, jobjectArray texts) {
    jint all[11];
    blk_bridge_bytes bytes = {.used = 0};
    blk_bridge_bytes more = {.used = 0};
    blk_bridge_bytes pieces = {.used = 0};
    blk_piece piece = {.text = NULL};
    jboolean is_done = JNI_FALSE;
    blk_bridge_editor *editor = NULL;
    if (native_read(env, numbers, all, NATIVE_COUNT(all)) &&
        native_piece(env, text, &bytes, &piece) && native_pieces(env, texts, &more, &pieces)) {
        editor = editor_in(env, handle, address);
    }
    if (editor != NULL) {
        const blk_editor_command command = {.size = sizeof(command),
            .kind = (uint32_t)all[0],
            .flags = (uint32_t)all[1],
            .way = (uint32_t)all[2],
            .count = (uint32_t)all[3],
            .place = native_place(all[4]),
            .from = native_place(all[5]),
            .visible = (uint32_t)all[6],
            .aside = (uint32_t)all[7],
            .units_before = (uint32_t)all[8],
            .units_after = (uint32_t)all[9],
            .units_moved = all[10],
            .text = piece.text,
            .text_bytes = piece.text_bytes,
            .texts = pieces.used == 0 ? NULL : (const blk_piece *)(const void *)pieces.items,
            .texts_count = (uint32_t)(pieces.used / sizeof(blk_piece))};
        const int32_t result = blk_bridge_editor_run(editor, &command);
        editor_out(editor);
        is_done = native_done(env, result);
    }
    blk_bridge_bytes_free(&pieces);
    blk_bridge_bytes_free(&more);
    blk_bridge_bytes_free(&bytes);
    return is_done;
}

// The text of each part that is copied, and if it is a line: `[texts, lines]`.
static jobjectArray copied_of(
    JNIEnv *env, blk_bridge_document *document, const blk_bridge_bytes *parts) {
    const blk_bridge_text text = blk_bridge_document_text(document);
    const blk_copied *all = (const blk_copied *)(const void *)parts->items;
    const uint32_t count = (uint32_t)(parts->used / sizeof(blk_copied));
    native_list lines = {.result = BLK_OK};
    blk_bridge_bytes copy = {.used = 0};
    const jclass strings = (*env)->FindClass(env, "java/lang/String");
    const jclass objects = (*env)->FindClass(env, "java/lang/Object");
    if (strings == NULL || objects == NULL) return NULL;
    const jobjectArray texts = (*env)->NewObjectArray(env, (jsize)count, strings, NULL);
    for (uint32_t index = 0; texts != NULL && index < count; index += 1) {
        const blk_range range = {.start = all[index].start, .end = all[index].end};
        const uint64_t bytes = range.end - range.start;
        copy.used = 0;
        if (!blk_bridge_bytes_grow(&copy, bytes + 1U)) lines.result = BLK_OUT_OF_MEMORY;
        if (lines.result != BLK_OK) break;
        blk_bridge_text_copy(&text, range, copy.items);
        const jstring one = native_text(env, copy.items, bytes);
        if (one == NULL) break;
        (*env)->SetObjectArrayElement(env, texts, (jsize)index, one);
        (*env)->DeleteLocalRef(env, one);
        native_put(&lines, all[index].is_line);
    }
    blk_bridge_bytes_free(&copy);
    const jintArray numbers = native_ints(env, &lines);
    if (texts == NULL || numbers == NULL) return NULL;
    const jobjectArray both = (*env)->NewObjectArray(env, 2, objects, NULL);
    if (both == NULL) return NULL;
    (*env)->SetObjectArrayElement(env, both, 0, texts);
    (*env)->SetObjectArrayElement(env, both, 1, numbers);
    return both;
}

static jobjectArray JNICALL editor_copied(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_bytes parts = {.used = 0};
    jobjectArray copied = NULL;
    blk_bridge_editor *editor = editor_in(env, handle, address);
    if (editor == NULL) return NULL;
    if (native_check(env, blk_bridge_editor_copied(editor, &parts))) {
        copied = copied_of(env, blk_bridge_editor_document(editor), &parts);
    }
    editor_out(editor);
    blk_bridge_bytes_free(&parts);
    return copied;
}

// Cursors -----------------------------------------------------------------------------------------

_Static_assert(sizeof(blk_selection) == sizeof(blk_range), "both are two places");

static jintArray JNICALL editor_selections(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_bytes found = {.used = 0};
    blk_bridge_editor *editor = editor_in(env, handle, address);
    if (editor == NULL) return NULL;
    const int32_t result = blk_bridge_editor_selections(editor, &found);
    editor_out(editor);
    return native_ranges(env, result, &found);
}

static void JNICALL editor_select(JNIEnv *env, jobject handle, jlong address, jintArray places) {
    const uint32_t count = (uint32_t)(*env)->GetArrayLength(env, places) / 2U;
    blk_bridge_bytes selections = {.used = 0};
    if (!blk_bridge_bytes_grow(&selections, count * sizeof(blk_selection))) {
        (void)native_check(env, BLK_OUT_OF_MEMORY);
        return;
    }
    blk_selection *all = (blk_selection *)(void *)selections.items;
    for (uint32_t index = 0; index < count; index += 1) {
        jint range[2] = {0, 0};
        (*env)->GetIntArrayRegion(env, places, (jsize)(index * 2U), 2, range);
        all[index] = (blk_selection){
            .anchor = native_place(range[0]), .cursor = native_place(range[1])};
    }
    blk_bridge_editor *editor = editor_in(env, handle, address);
    if (editor != NULL) {
        const int32_t result = blk_bridge_editor_select(editor, all, count);
        editor_out(editor);
        (void)native_done(env, result);
    }
    blk_bridge_bytes_free(&selections);
}

static jintArray JNICALL editor_word(JNIEnv *env, jobject handle, jlong address, jint place) {
    blk_range word = {.start = 0};
    native_list found = {.result = BLK_OK};
    blk_bridge_editor *editor = editor_in(env, handle, address);
    if (editor == NULL) return NULL;
    found.result = blk_bridge_editor_word(editor, native_place(place), &word);
    editor_out(editor);
    if (found.result == BLK_NOTHING_TO_DO) return NULL;
    native_put_place(&found, word.start);
    native_put_place(&found, word.end);
    return native_ints(env, &found);
}

// Settings ----------------------------------------------------------------------------------------

// `(flags, tab_size, auto_indent, close_brackets, close_quotes, close_comments, surround,
// multi_paste, cursors_limit)`.
static jintArray JNICALL editor_settings(JNIEnv *env, jobject handle, jlong address) {
    native_list list = {.result = BLK_OK};
    blk_bridge_editor *editor = editor_in(env, handle, address);
    if (editor == NULL) return NULL;
    const blk_editor_settings settings = blk_bridge_editor_settings(editor);
    editor_out(editor);
    native_put(&list, settings.flags);
    native_put(&list, settings.tab_size);
    native_put(&list, settings.auto_indent);
    native_put(&list, settings.close_brackets);
    native_put(&list, settings.close_quotes);
    native_put(&list, settings.close_comments);
    native_put(&list, settings.surround);
    native_put(&list, settings.multi_paste);
    native_put(&list, settings.cursors_limit);
    return native_ints(env, &list);
}

static void JNICALL editor_settings_set(
    JNIEnv *env, jobject handle, jlong address, jintArray numbers) {
    jint all[9];
    if (!native_read(env, numbers, all, NATIVE_COUNT(all))) return;
    blk_bridge_editor *editor = editor_in(env, handle, address);
    if (editor == NULL) return;
    blk_editor_settings settings = blk_bridge_editor_settings(editor);
    settings.flags = (uint32_t)all[0];
    settings.tab_size = (uint32_t)all[1];
    settings.auto_indent = (uint32_t)all[2];
    settings.close_brackets = (uint32_t)all[3];
    settings.close_quotes = (uint32_t)all[4];
    settings.close_comments = (uint32_t)all[5];
    settings.surround = (uint32_t)all[6];
    settings.multi_paste = (uint32_t)all[7];
    settings.cursors_limit = (uint32_t)all[8];
    const int32_t result = blk_bridge_editor_settings_set(editor, &settings);
    editor_out(editor);
    (void)native_done(env, result);
}

static void JNICALL editor_focus(JNIEnv *env, jobject handle, jlong address, jboolean has_focus) {
    blk_bridge_editor *editor = editor_in(env, handle, address);
    if (editor == NULL) return;
    blk_bridge_editor_focus_set(editor, has_focus != JNI_FALSE);
    editor_out(editor);
}

static jboolean JNICALL editor_rest(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_editor *editor = editor_in(env, handle, address);
    if (editor == NULL) return JNI_FALSE;
    const bool is_done = blk_bridge_editor_rest(editor);
    editor_out(editor);
    return is_done ? JNI_TRUE : JNI_FALSE;
}

// Folds -------------------------------------------------------------------------------------------

static jint JNICALL editor_fold_at(JNIEnv *env, jobject handle, jlong address, jint line) {
    blk_bridge_editor *editor = editor_in(env, handle, address);
    if (editor == NULL) return 0;
    const uint32_t fold = line < 0 ? BLK_BRIDGE_FOLD_NONE
                                   : blk_bridge_editor_fold_at(editor, (uint32_t)line);
    editor_out(editor);
    return (jint)fold;
}

// A negative line is none: where the cursors are.
static jboolean JNICALL editor_fold(
    JNIEnv *env, jobject handle, jlong address, jint kind, jint line) {
    const uint32_t start = (uint32_t)line;
    blk_bridge_editor *editor = editor_in(env, handle, address);
    if (editor == NULL) return JNI_FALSE;
    const int32_t result = blk_bridge_editor_fold(editor, (uint32_t)kind, line < 0 ? NULL : &start);
    editor_out(editor);
    return native_done(env, result);
}

// Find --------------------------------------------------------------------------------------------

static void JNICALL editor_find(
    JNIEnv *env, jobject handle, jlong address, jint flags, jstring text, jstring replacement) {
    blk_bridge_bytes bytes[2] = {{.used = 0}, {.used = 0}};
    blk_piece pieces[2];
    if (native_piece(env, text, &bytes[0], &pieces[0]) &&
        native_piece(env, replacement, &bytes[1], &pieces[1])) {
        blk_bridge_editor *editor = editor_in(env, handle, address);
        if (editor != NULL) {
            const int32_t result = blk_bridge_find(editor, (uint32_t)flags, pieces[0], pieces[1]);
            editor_out(editor);
            (void)native_done(env, result);
        }
    }
    blk_bridge_bytes_free(&bytes[0]);
    blk_bridge_bytes_free(&bytes[1]);
}

static jboolean JNICALL editor_find_do(
    JNIEnv *env, jobject handle, jlong address, jint command, jint index) {
    blk_bridge_editor *editor = editor_in(env, handle, address);
    if (editor == NULL) return JNI_FALSE;
    const int32_t result = blk_bridge_find_do(editor, (uint32_t)command, (uint32_t)index);
    editor_out(editor);
    return native_done(env, result);
}

// `(count, at, pattern)`, or NULL if nothing is searched.
static jintArray JNICALL editor_find_state(JNIEnv *env, jobject handle, jlong address) {
    blk_finding_state state = {.size = sizeof(state)};
    native_list list = {.result = BLK_OK};
    blk_bridge_editor *editor = editor_in(env, handle, address);
    if (editor == NULL) return NULL;
    list.result = blk_bridge_find_state(editor, &state);
    editor_out(editor);
    if (list.result == BLK_NOTHING_TO_DO) return NULL;
    native_put(&list, state.count);
    native_put(&list, state.at);
    native_put(&list, state.pattern);
    return native_ints(env, &list);
}

static jintArray JNICALL editor_find_matches(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_bytes matches = {.used = 0};
    blk_bridge_editor *editor = editor_in(env, handle, address);
    if (editor == NULL) return NULL;
    const int32_t result = blk_bridge_find_matches(editor, &matches);
    editor_out(editor);
    return native_ranges(env, result == BLK_NOTHING_TO_DO ? BLK_OK : result, &matches);
}

static void JNICALL editor_find_end(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_editor *editor = editor_in(env, handle, address);
    if (editor == NULL) return;
    blk_bridge_find_end(editor);
    editor_out(editor);
}

static jlong JNICALL editor_raw(JNIEnv *env, jobject handle, jlong address) {
    (void)env;
    (void)handle;
    return native_address(blk_bridge_editor_raw(NATIVE_AT(blk_bridge_editor, address)));
}

static const native_method methods[] = {
    NATIVE_METHOD("editorClose", "(J)V", editor_close),
    NATIVE_METHOD("editorCopied", "(J)[Ljava/lang/Object;", editor_copied),
    NATIVE_METHOD("editorFind", "(JILjava/lang/String;Ljava/lang/String;)V", editor_find),
    NATIVE_METHOD("editorFindDo", "(JII)Z", editor_find_do),
    NATIVE_METHOD("editorFindEnd", "(J)V", editor_find_end),
    NATIVE_METHOD("editorFindMatches", "(J)[I", editor_find_matches),
    NATIVE_METHOD("editorFindState", "(J)[I", editor_find_state),
    NATIVE_METHOD("editorFocus", "(JZ)V", editor_focus),
    NATIVE_METHOD("editorFold", "(JII)Z", editor_fold),
    NATIVE_METHOD("editorFoldAt", "(JI)I", editor_fold_at),
    NATIVE_METHOD("editorOpen", "(J)J", editor_open),
    NATIVE_METHOD("editorRaw", "(J)J", editor_raw),
    NATIVE_METHOD("editorRest", "(J)Z", editor_rest),
    NATIVE_METHOD("editorRun", "(J[ILjava/lang/String;[Ljava/lang/String;)Z", editor_run),
    NATIVE_METHOD("editorSelect", "(J[I)V", editor_select),
    NATIVE_METHOD("editorSelections", "(J)[I", editor_selections),
    NATIVE_METHOD("editorSettings", "(J)[I", editor_settings),
    NATIVE_METHOD("editorSettingsSet", "(J[I)V", editor_settings_set),
    NATIVE_METHOD("editorWord", "(JI)[I", editor_word),
};
const native_methods native_editor_methods = {methods, NATIVE_COUNT(methods)};
