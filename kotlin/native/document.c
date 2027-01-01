// A document, over `blk_bridge_document`.
#include "native.h"

#include "bridge/bridge.h"

#include <blinky.h>
#include <jni.h>

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// Adds what a list of places and a list of texts say, as edits in the order that they have.
static bool edits_read(JNIEnv *env, jintArray places, jobjectArray texts, blk_bridge_bytes *bytes,
    blk_bridge_bytes *edits) {
    blk_bridge_bytes pieces = {.used = 0};
    bool is_done = native_pieces(env, texts, bytes, &pieces);
    const uint32_t count = (uint32_t)(pieces.used / sizeof(blk_piece));
    if (is_done && !blk_bridge_bytes_grow(edits, count * sizeof(blk_edit))) {
        is_done = native_check(env, BLK_OUT_OF_MEMORY);
    }
    const blk_piece *all = (const blk_piece *)(const void *)pieces.items;
    for (uint32_t index = 0; is_done && index < count; index += 1) {
        jint range[2] = {0, 0};
        (*env)->GetIntArrayRegion(env, places, (jsize)(index * 2U), 2, range);
        is_done = native_check(env, BLK_OK);
        const blk_edit edit = {.start = native_place(range[0]),
            .end = native_place(range[1]),
            .text = all[index].text,
            .text_bytes = all[index].text_bytes};
        (void)memcpy(&edits->items[edits->used], &edit, sizeof(edit));
        edits->used += sizeof(edit);
    }
    blk_bridge_bytes_free(&pieces);
    return is_done;
}

// Both a document and an editor take edits.
static jboolean edit_with(JNIEnv *env, blk_bridge_document *document, blk_bridge_editor *editor,
    jintArray places, jobjectArray texts) {
    blk_bridge_bytes bytes = {.used = 0};
    blk_bridge_bytes edits = {.used = 0};
    jboolean is_done = JNI_FALSE;
    if (edits_read(env, places, texts, &bytes, &edits) && native_enter(env, document)) {
        blk_edit *all = (blk_edit *)(void *)edits.items;
        const uint32_t count = (uint32_t)(edits.used / sizeof(blk_edit));
        const int32_t result = editor == NULL ? blk_bridge_document_edit(document, all, count)
                                              : blk_bridge_editor_edit(editor, all, count);
        blk_bridge_exit(document);
        is_done = native_done(env, result);
    }
    blk_bridge_bytes_free(&edits);
    blk_bridge_bytes_free(&bytes);
    return is_done;
}

static jboolean JNICALL document_edit(
    JNIEnv *env, jobject handle, jlong address, jintArray places, jobjectArray texts) {
    (void)handle;
    return edit_with(env, NATIVE_AT(blk_bridge_document, address), NULL, places, texts);
}

static jboolean JNICALL editor_edit(
    JNIEnv *env, jobject handle, jlong address, jintArray places, jobjectArray texts) {
    blk_bridge_editor *editor = NATIVE_AT(blk_bridge_editor, address);
    (void)handle;
    return edit_with(env, blk_bridge_editor_document(editor), editor, places, texts);
}

static void JNICALL document_close(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_document *document = NATIVE_AT(blk_bridge_document, address);
    (void)handle;
    if (!native_enter(env, document)) return;
    const int32_t result = blk_bridge_document_close(document);
    if (result != BLK_OK) blk_bridge_exit(document);
    (void)native_check(env, result);
}

// `[version, content, newline, has_mark, can_undo, can_redo, replaced, language]`.
static jlongArray JNICALL document_info(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_document *document = NATIVE_AT(blk_bridge_document, address);
    (void)handle;
    if (!native_enter(env, document)) return NULL;
    const blk_document_info info = blk_bridge_document_info(document);
    const jlong all[] = {(jlong)info.version, info.content, info.newline, info.has_mark,
        info.can_undo, info.can_redo, blk_bridge_document_replaced_invalid(document) ? 1 : 0,
        blk_bridge_document_language(document)};
    blk_bridge_exit(document);
    const jlongArray made = (*env)->NewLongArray(env, NATIVE_COUNT(all));
    if (made != NULL) (*env)->SetLongArrayRegion(env, made, 0, NATIVE_COUNT(all), all);
    return made;
}

static jboolean JNICALL document_undo(
    JNIEnv *env, jobject handle, jlong address, jboolean is_redo) {
    blk_bridge_document *document = NATIVE_AT(blk_bridge_document, address);
    (void)handle;
    if (!native_enter(env, document)) return JNI_FALSE;
    const int32_t result = blk_bridge_document_undo(document, is_redo != JNI_FALSE);
    blk_bridge_exit(document);
    return native_done(env, result);
}

static void JNICALL document_newline_set(JNIEnv *env, jobject handle, jlong address, jint newline) {
    blk_bridge_document *document = NATIVE_AT(blk_bridge_document, address);
    (void)handle;
    if (!native_enter(env, document)) return;
    const int32_t result = blk_bridge_document_newline_set(document, (uint32_t)newline);
    blk_bridge_exit(document);
    (void)native_done(env, result);
}

static void JNICALL document_language_set(
    JNIEnv *env, jobject handle, jlong address, jint language) {
    blk_bridge_document *document = NATIVE_AT(blk_bridge_document, address);
    (void)handle;
    if (!native_enter(env, document)) return;
    const int32_t result = blk_bridge_document_language_set(document, native_language(language));
    blk_bridge_exit(document);
    (void)native_done(env, result);
}

// `(start, end_old, end_new)` for each one.
static jintArray JNICALL document_changes(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_document *document = NATIVE_AT(blk_bridge_document, address);
    blk_bridge_bytes changes = {.used = 0};
    native_list list = {.result = BLK_OK};
    (void)handle;
    if (!native_enter(env, document)) return NULL;
    const blk_bridge_text text = blk_bridge_document_text(document);
    list.result = blk_bridge_document_changes(document, &changes);
    const blk_change *all = (const blk_change *)(const void *)changes.items;
    for (uint64_t index = 0; index < changes.used / sizeof(blk_change); index += 1) {
        native_put_place(&list, blk_bridge_text_place(&text, &all[index].start));
        native_put_place(&list, blk_bridge_text_place(&text, &all[index].end_old));
        native_put_place(&list, blk_bridge_text_place(&text, &all[index].end_new));
    }
    blk_bridge_exit(document);
    blk_bridge_bytes_free(&changes);
    return native_ints(env, &list);
}

// Marks -------------------------------------------------------------------------------------------

static jlong mark_number(blk_mark mark) {
    return (jlong)((uint64_t)mark.age << 32U | mark.index);
}

static blk_mark mark_of(jlong number) {
    return (blk_mark){.index = (uint32_t)number, .age = (uint32_t)((uint64_t)number >> 32U)};
}

// `(start, end, look, owner, order, paint, flags, ends)`.
static jlong JNICALL document_mark_add(
    JNIEnv *env, jobject handle, jlong address, jintArray numbers) {
    blk_bridge_document *document = NATIVE_AT(blk_bridge_document, address);
    jint all[8];
    blk_mark added = {.index = 0};
    (void)handle;
    if (!native_read(env, numbers, all, NATIVE_COUNT(all)) || !native_enter(env, document)) {
        return 0;
    }
    const blk_decoration_options mark = {.size = sizeof(mark),
        .start = native_place(all[0]),
        .end = native_place(all[1]),
        .marks = (uint32_t)all[7],
        .decoration = {.look = (uint32_t)all[2],
            .owner = (uint32_t)all[3],
            .order = all[4],
            .paint = (uint32_t)all[5],
            .flags = (uint32_t)all[6]}};
    // The last looks are of the bridge.
    const int32_t result = mark.decoration.look >= BLK_BRIDGE_LOOK_BRACKET_MATCH
                               ? BLK_INVALID
                               : blk_bridge_mark_add(document, &mark, &added);
    blk_bridge_exit(document);
    return native_check(env, result) ? mark_number(added) : 0;
}

// Where it is, or NULL if it was removed.
static jintArray JNICALL document_mark_get(JNIEnv *env, jobject handle, jlong address, jlong mark) {
    blk_bridge_document *document = NATIVE_AT(blk_bridge_document, address);
    blk_range places = {.start = 0};
    native_list found = {.result = BLK_OK};
    (void)handle;
    if (!native_enter(env, document)) return NULL;
    found.result = blk_bridge_mark_get(document, mark_of(mark), &places);
    blk_bridge_exit(document);
    if (found.result == BLK_NOTHING_TO_DO) return NULL;
    native_put_place(&found, places.start);
    native_put_place(&found, places.end);
    return native_ints(env, &found);
}

static jboolean JNICALL document_mark_remove(
    JNIEnv *env, jobject handle, jlong address, jlong mark) {
    blk_bridge_document *document = NATIVE_AT(blk_bridge_document, address);
    (void)handle;
    if (!native_enter(env, document)) return JNI_FALSE;
    const int32_t result = blk_bridge_mark_remove(document, mark_of(mark));
    blk_bridge_exit(document);
    return native_done(env, result);
}

static void JNICALL document_marks_clear(JNIEnv *env, jobject handle, jlong address, jint owner) {
    blk_bridge_document *document = NATIVE_AT(blk_bridge_document, address);
    (void)handle;
    if (!native_enter(env, document)) return;
    blk_bridge_marks_clear(document, (uint32_t)owner);
    blk_bridge_exit(document);
}

// The others that a document makes ----------------------------------------------------------------

static jlong JNICALL document_snapshot(JNIEnv *env, jobject handle, jlong address) {
    blk_bridge_document *document = NATIVE_AT(blk_bridge_document, address);
    blk_bridge_snapshot *snapshot = NULL;
    (void)handle;
    if (!native_enter(env, document)) return 0;
    const int32_t result = blk_bridge_snapshot_take(document, &snapshot);
    blk_bridge_exit(document);
    return native_check(env, result) ? native_address(snapshot) : 0;
}

static jlong JNICALL document_raw(JNIEnv *env, jobject handle, jlong address) {
    (void)env;
    (void)handle;
    return native_address(blk_bridge_document_raw(NATIVE_AT(blk_bridge_document, address)));
}

static const native_method methods[] = {
    NATIVE_METHOD("documentChanges", "(J)[I", document_changes),
    NATIVE_METHOD("documentClose", "(J)V", document_close),
    NATIVE_METHOD("documentEdit", "(J[I[Ljava/lang/String;)Z", document_edit),
    NATIVE_METHOD("documentInfo", "(J)[J", document_info),
    NATIVE_METHOD("documentLanguageSet", "(JI)V", document_language_set),
    NATIVE_METHOD("documentMarkAdd", "(J[I)J", document_mark_add),
    NATIVE_METHOD("documentMarkGet", "(JJ)[I", document_mark_get),
    NATIVE_METHOD("documentMarkRemove", "(JJ)Z", document_mark_remove),
    NATIVE_METHOD("documentMarksClear", "(JI)V", document_marks_clear),
    NATIVE_METHOD("documentNewlineSet", "(JI)V", document_newline_set),
    NATIVE_METHOD("documentRaw", "(J)J", document_raw),
    NATIVE_METHOD("documentSnapshot", "(J)J", document_snapshot),
    NATIVE_METHOD("documentUndo", "(JZ)Z", document_undo),
    NATIVE_METHOD("editorEdit", "(J[I[Ljava/lang/String;)Z", editor_edit),
};
const native_methods native_document_methods = {methods, NATIVE_COUNT(methods)};
