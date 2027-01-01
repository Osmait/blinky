// Written by `tools/bindings` from `include/`. Do not edit it.
// clang-format off
#include "native.h"
#include "raw.h"

#define BLK_UNSTABLE
#include <blinky.h>
#include <blinky_large.h>
#include <blinky_lsp.h>
#include <blinky_together.h>
#include <blinky_vim.h>

#include <jni.h>

#include <stddef.h>
#include <stdint.h>

static jint JNICALL raw_blk_document_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong document) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_create(native_pointer(options), native_pointer(document));
}

static jint JNICALL raw_blk_document_destroy(JNIEnv *env, jclass raw_class, jlong document) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_destroy(native_pointer(document));
}

static jint JNICALL raw_blk_document_reserve(JNIEnv *env, jclass raw_class, jlong document,
        jlong text_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_reserve(native_pointer(document), (uint64_t)text_bytes);
}

static jint JNICALL raw_blk_document_info_get(JNIEnv *env, jclass raw_class, jlong document,
        jlong info) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_info_get(native_pointer(document), native_pointer(info));
}

static jint JNICALL raw_blk_document_edit(JNIEnv *env, jclass raw_class, jlong document,
        jlong command, jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_edit(native_pointer(document), native_pointer(command),
        native_pointer(answer));
}

static jint JNICALL raw_blk_document_newline_set(JNIEnv *env, jclass raw_class, jlong document,
        jint newline, jint flags, jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_newline_set(native_pointer(document), (uint32_t)newline,
        (uint32_t)flags, native_pointer(answer));
}

static jint JNICALL raw_blk_document_undo(JNIEnv *env, jclass raw_class, jlong document,
        jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_undo(native_pointer(document), native_pointer(answer));
}

static jint JNICALL raw_blk_document_redo(JNIEnv *env, jclass raw_class, jlong document,
        jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_redo(native_pointer(document), native_pointer(answer));
}

static jint JNICALL raw_blk_document_undo_tag(JNIEnv *env, jclass raw_class, jlong document,
        jint is_redo, jlong tag) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_undo_tag(native_pointer(document), (uint32_t)is_redo,
        native_pointer(tag));
}

static jint JNICALL raw_blk_document_changes(JNIEnv *env, jclass raw_class, jlong document,
        jlong changes, jint changes_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_changes(native_pointer(document), native_pointer(changes),
        (uint32_t)changes_max);
}

static jint JNICALL raw_blk_document_changes_from(JNIEnv *env, jclass raw_class, jlong document,
        jint first, jlong changes, jint changes_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_changes_from(native_pointer(document), (uint32_t)first,
        native_pointer(changes), (uint32_t)changes_max);
}

static jlong JNICALL raw_blk_document_changes_since(JNIEnv *env, jclass raw_class,
        jlong document) {
    (void)env;
    (void)raw_class;
    return (jlong)blk_document_changes_since(native_pointer(document));
}

static jint JNICALL raw_blk_anchor_add(JNIEnv *env, jclass raw_class, jlong document,
        jlong byte, jint side, jlong anchor) {
    (void)env;
    (void)raw_class;
    return (jint)blk_anchor_add(native_pointer(document), (uint64_t)byte, (uint32_t)side,
        native_pointer(anchor));
}

static jint JNICALL raw_blk_anchor_remove(JNIEnv *env, jclass raw_class, jlong document,
        jlong anchor) {
    (void)env;
    (void)raw_class;
    return (jint)blk_anchor_remove(native_pointer(document),
        *NATIVE_AT(const blk_anchor, anchor));
}

static jint JNICALL raw_blk_anchor_place(JNIEnv *env, jclass raw_class, jlong document,
        jlong anchor, jlong byte) {
    (void)env;
    (void)raw_class;
    return (jint)blk_anchor_place(native_pointer(document),
        *NATIVE_AT(const blk_anchor, anchor), native_pointer(byte));
}

static jlong JNICALL raw_blk_document_text(JNIEnv *env, jclass raw_class, jlong document) {
    (void)env;
    (void)raw_class;
    return native_address(blk_document_text(native_pointer(document)));
}

static jint JNICALL raw_blk_snapshot_take(JNIEnv *env, jclass raw_class, jlong document,
        jlong snapshot) {
    (void)env;
    (void)raw_class;
    return (jint)blk_snapshot_take(native_pointer(document), native_pointer(snapshot));
}

static void JNICALL raw_blk_snapshot_release(JNIEnv *env, jclass raw_class, jlong snapshot) {
    (void)env;
    (void)raw_class;
    blk_snapshot_release(native_pointer(snapshot));
}

static jlong JNICALL raw_blk_snapshot_text(JNIEnv *env, jclass raw_class, jlong snapshot) {
    (void)env;
    (void)raw_class;
    return native_address(blk_snapshot_text(native_pointer(snapshot)));
}

static void JNICALL raw_blk_text_end(JNIEnv *env, jclass raw_class, jlong text, jlong answer) {
    (void)env;
    (void)raw_class;
    *NATIVE_AT(blk_place, answer) = blk_text_end(native_pointer(text));
}

static jint JNICALL raw_blk_text_chunk(JNIEnv *env, jclass raw_class, jlong text, jlong byte,
        jlong letters, jlong letters_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_text_chunk(native_pointer(text), (uint64_t)byte, native_pointer(letters),
        native_pointer(letters_bytes));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_text_read(JNIEnv *env, jclass raw_class, jlong text, jlong byte,
        jlong buffer, jlong buffer_bytes, jlong copied_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_text_read(native_pointer(text), (uint64_t)byte, native_pointer(buffer),
        (uint64_t)buffer_bytes, native_pointer(copied_bytes));
}

static jint JNICALL raw_blk_text_place(JNIEnv *env, jclass raw_class, jlong text, jlong byte,
        jlong place) {
    (void)env;
    (void)raw_class;
    return (jint)blk_text_place(native_pointer(text), (uint64_t)byte, native_pointer(place));
}

static jint JNICALL raw_blk_text_line(JNIEnv *env, jclass raw_class, jlong text, jlong line,
        jlong start_byte, jlong end_byte) {
    (void)env;
    (void)raw_class;
    return (jint)blk_text_line(native_pointer(text), (uint64_t)line, native_pointer(start_byte),
        native_pointer(end_byte));
}

static jint JNICALL raw_blk_text_has_unusual_breaks(JNIEnv *env, jclass raw_class, jlong text) {
    (void)env;
    (void)raw_class;
    return (jint)blk_text_has_unusual_breaks(native_pointer(text));
}

static void JNICALL raw_blk_text_guess_indentation(JNIEnv *env, jclass raw_class, jlong text,
        jlong tab_size, jlong inserts_spaces) {
    (void)env;
    (void)raw_class;
    blk_text_guess_indentation(native_pointer(text), native_pointer(tab_size),
        native_pointer(inserts_spaces));
}

static jint JNICALL raw_blk_text_position_find(JNIEnv *env, jclass raw_class, jlong text,
        jlong position, jint encoding, jlong byte) {
    (void)env;
    (void)raw_class;
    return (jint)blk_text_position_find(native_pointer(text),
        *NATIVE_AT(const blk_position, position), (uint32_t)encoding, native_pointer(byte));
}

static jint JNICALL raw_blk_text_position_of(JNIEnv *env, jclass raw_class, jlong text,
        jlong byte, jint encoding, jlong position) {
    (void)env;
    (void)raw_class;
    return (jint)blk_text_position_of(native_pointer(text), (uint64_t)byte, (uint32_t)encoding,
        native_pointer(position));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_text_range_find(JNIEnv *env, jclass raw_class, jlong text,
        jlong first, jlong last, jint encoding, jlong start_byte, jlong end_byte) {
    (void)env;
    (void)raw_class;
    return (jint)blk_text_range_find(native_pointer(text),
        *NATIVE_AT(const blk_position, first), *NATIVE_AT(const blk_position, last),
        (uint32_t)encoding, native_pointer(start_byte), native_pointer(end_byte));
}

static jint JNICALL raw_blk_text_grapheme_after(JNIEnv *env, jclass raw_class, jlong text,
        jlong byte, jlong after) {
    (void)env;
    (void)raw_class;
    return (jint)blk_text_grapheme_after(native_pointer(text), (uint64_t)byte,
        native_pointer(after));
}

static jint JNICALL raw_blk_text_grapheme_before(JNIEnv *env, jclass raw_class, jlong text,
        jlong byte, jlong before) {
    (void)env;
    (void)raw_class;
    return (jint)blk_text_grapheme_before(native_pointer(text), (uint64_t)byte,
        native_pointer(before));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_text_save(JNIEnv *env, jclass raw_class, jlong text, jlong save,
        jlong buffer, jlong buffer_bytes, jlong written_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_text_save(native_pointer(text), native_pointer(save),
        native_pointer(buffer), (uint64_t)buffer_bytes, native_pointer(written_bytes));
}

static jint JNICALL raw_blk_search_open(JNIEnv *env, jclass raw_class, jlong text,
        jlong options, jlong search) {
    (void)env;
    (void)raw_class;
    return (jint)blk_search_open(native_pointer(text), native_pointer(options),
        native_pointer(search));
}

static jint JNICALL raw_blk_search_next(JNIEnv *env, jclass raw_class, jlong search,
        jint work_bytes, jlong match) {
    (void)env;
    (void)raw_class;
    return (jint)blk_search_next(native_pointer(search), (uint32_t)work_bytes,
        native_pointer(match));
}

static jint JNICALL raw_blk_languages_create(JNIEnv *env, jclass raw_class, jlong allocator,
        jlong grammars, jint grammars_count, jlong languages) {
    (void)env;
    (void)raw_class;
    return (jint)blk_languages_create(native_pointer(allocator), native_pointer(grammars),
        (uint32_t)grammars_count, native_pointer(languages));
}

static void JNICALL raw_blk_languages_destroy(JNIEnv *env, jclass raw_class, jlong languages) {
    (void)env;
    (void)raw_class;
    blk_languages_destroy(native_pointer(languages));
}

static jint JNICALL raw_blk_language_find(JNIEnv *env, jclass raw_class, jlong languages,
        jlong name, jlong name_bytes, jlong language) {
    (void)env;
    (void)raw_class;
    return (jint)blk_language_find(native_pointer(languages), native_pointer(name),
        (uint64_t)name_bytes, native_pointer(language));
}

static jint JNICALL raw_blk_language_name(JNIEnv *env, jclass raw_class, jlong languages,
        jint language, jlong name, jlong name_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_language_name(native_pointer(languages), (uint32_t)language,
        native_pointer(name), native_pointer(name_bytes));
}

static jint JNICALL raw_blk_lexer_create(JNIEnv *env, jclass raw_class, jlong allocator,
        jlong languages, jlong lexer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lexer_create(native_pointer(allocator), native_pointer(languages),
        native_pointer(lexer));
}

static void JNICALL raw_blk_lexer_destroy(JNIEnv *env, jclass raw_class, jlong lexer) {
    (void)env;
    (void)raw_class;
    blk_lexer_destroy(native_pointer(lexer));
}

static void JNICALL raw_blk_lexer_clear(JNIEnv *env, jclass raw_class, jlong lexer) {
    (void)env;
    (void)raw_class;
    blk_lexer_clear(native_pointer(lexer));
}

static jint JNICALL raw_blk_lexer_start(JNIEnv *env, jclass raw_class, jlong lexer,
        jint language, jlong state) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lexer_start(native_pointer(lexer), (uint32_t)language,
        native_pointer(state));
}

static jint JNICALL raw_blk_lexer_line(JNIEnv *env, jclass raw_class, jlong lexer,
        jlong colours) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lexer_line(native_pointer(lexer), native_pointer(colours));
}

static jint JNICALL raw_blk_lexer_type(JNIEnv *env, jclass raw_class, jlong lexer, jint type,
        jlong name, jlong name_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lexer_type(native_pointer(lexer), (uint32_t)type, native_pointer(name),
        native_pointer(name_bytes));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_lexer_language_of_file(JNIEnv *env, jclass raw_class, jlong lexer,
        jlong path, jlong path_bytes, jlong first_line, jlong first_line_bytes, jlong language) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lexer_language_of_file(native_pointer(lexer), native_pointer(path),
        (uint64_t)path_bytes, native_pointer(first_line), (uint64_t)first_line_bytes,
        native_pointer(language));
}

static void JNICALL raw_blk_failure_handler_set(JNIEnv *env, jclass raw_class, jlong handler,
        jlong context) {
    (void)env;
    (void)raw_class;
    blk_failure_handler_set(
        // NOLINTNEXTLINE(performance-no-int-to-ptr): a function is a number here.
        (blk_failure_handler)(uintptr_t)handler, native_pointer(context));
}

static jint JNICALL raw_blk_version(JNIEnv *env, jclass raw_class) {
    (void)env;
    (void)raw_class;
    return (jint)blk_version();
}

static jlong JNICALL raw_blk_result_name(JNIEnv *env, jclass raw_class, jint result) {
    (void)env;
    (void)raw_class;
    return native_address(blk_result_name((blk_result)result));
}

static jlong JNICALL raw_blk_layout_json(JNIEnv *env, jclass raw_class, jlong buffer,
        jlong buffer_bytes) {
    (void)env;
    (void)raw_class;
    return (jlong)blk_layout_json(native_pointer(buffer), (uint64_t)buffer_bytes);
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_document_edit_room(JNIEnv *env, jclass raw_class, jlong document,
        jlong command, jint more_edits, jlong more_bytes, jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_edit_room(native_pointer(document), native_pointer(command),
        (uint32_t)more_edits, (uint64_t)more_bytes, native_pointer(answer));
}

static jint JNICALL raw_blk_document_undo_room(JNIEnv *env, jclass raw_class, jlong document,
        jint is_redo, jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_undo_room(native_pointer(document), (uint32_t)is_redo,
        native_pointer(answer));
}

static jint JNICALL raw_blk_document_undo_step(JNIEnv *env, jclass raw_class, jlong document,
        jint is_redo, jlong place, jlong tag) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_undo_step(native_pointer(document), (uint32_t)is_redo,
        native_pointer(place), native_pointer(tag));
}

static jint JNICALL raw_blk_document_author_set(JNIEnv *env, jclass raw_class, jlong document,
        jlong author) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_author_set(native_pointer(document), native_pointer(author));
}

static void JNICALL raw_blk_document_use_start(JNIEnv *env, jclass raw_class, jlong document) {
    (void)env;
    (void)raw_class;
    blk_document_use_start(native_pointer(document));
}

static void JNICALL raw_blk_document_use_end(JNIEnv *env, jclass raw_class, jlong document) {
    (void)env;
    (void)raw_class;
    blk_document_use_end(native_pointer(document));
}

static jint JNICALL raw_blk_editor_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong editor) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_create(native_pointer(options), native_pointer(editor));
}

static void JNICALL raw_blk_editor_destroy(JNIEnv *env, jclass raw_class, jlong editor) {
    (void)env;
    (void)raw_class;
    blk_editor_destroy(native_pointer(editor));
}

static jlong JNICALL raw_blk_editor_document(JNIEnv *env, jclass raw_class, jlong editor) {
    (void)env;
    (void)raw_class;
    return native_address(blk_editor_document(native_pointer(editor)));
}

static void JNICALL raw_blk_editor_use_start(JNIEnv *env, jclass raw_class, jlong editor) {
    (void)env;
    (void)raw_class;
    blk_editor_use_start(native_pointer(editor));
}

static void JNICALL raw_blk_editor_use_end(JNIEnv *env, jclass raw_class, jlong editor) {
    (void)env;
    (void)raw_class;
    blk_editor_use_end(native_pointer(editor));
}

static jint JNICALL raw_blk_editor_settings_set(JNIEnv *env, jclass raw_class, jlong editor,
        jlong settings) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_settings_set(native_pointer(editor), native_pointer(settings));
}

static jint JNICALL raw_blk_editor_settings_get(JNIEnv *env, jclass raw_class, jlong editor,
        jlong settings) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_settings_get(native_pointer(editor), native_pointer(settings));
}

static jint JNICALL raw_blk_editor_language_set(JNIEnv *env, jclass raw_class, jlong editor,
        jlong languages, jint language) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_language_set(native_pointer(editor), native_pointer(languages),
        (uint32_t)language);
}

static void JNICALL raw_blk_editor_focus_set(JNIEnv *env, jclass raw_class, jlong editor,
        jint has_focus) {
    (void)env;
    (void)raw_class;
    blk_editor_focus_set(native_pointer(editor), (uint32_t)has_focus);
}

static jint JNICALL raw_blk_editor_find_set(JNIEnv *env, jclass raw_class, jlong editor,
        jlong find) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_find_set(native_pointer(editor), native_pointer(find));
}

static jint JNICALL raw_blk_editor_find_get(JNIEnv *env, jclass raw_class, jlong editor,
        jlong find) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_find_get(native_pointer(editor), native_pointer(find));
}

static jint JNICALL raw_blk_editor_selections(JNIEnv *env, jclass raw_class, jlong editor,
        jlong selections, jint selections_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_selections(native_pointer(editor), native_pointer(selections),
        (uint32_t)selections_max);
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_editor_link(JNIEnv *env, jclass raw_class, jlong editor,
        jlong ranges, jint ranges_count, jlong first_word, jlong context) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_link(native_pointer(editor), native_pointer(ranges),
        (uint32_t)ranges_count,
        // NOLINTNEXTLINE(performance-no-int-to-ptr): a function is a number here.
        (blk_first_word)(uintptr_t)first_word, native_pointer(context));
}

static jint JNICALL raw_blk_editor_linked(JNIEnv *env, jclass raw_class, jlong editor,
        jlong ranges, jint ranges_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_linked(native_pointer(editor), native_pointer(ranges),
        (uint32_t)ranges_max);
}

static jint JNICALL raw_blk_editor_word(JNIEnv *env, jclass raw_class, jlong editor,
        jlong place, jlong word) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_word(native_pointer(editor), (uint64_t)place, native_pointer(word));
}

static jint JNICALL raw_blk_editor_block(JNIEnv *env, jclass raw_class, jlong editor,
        jlong place, jlong block) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_block(native_pointer(editor), (uint64_t)place,
        native_pointer(block));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_editor_new_line_indent(JNIEnv *env, jclass raw_class, jlong editor,
        jlong place, jint tab_size, jint indent_size, jint flags, jlong columns) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_new_line_indent(native_pointer(editor), (uint64_t)place,
        (uint32_t)tab_size, (uint32_t)indent_size, (uint32_t)flags, native_pointer(columns));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_editor_new_block_indent(JNIEnv *env, jclass raw_class, jlong editor,
        jlong place, jint tab_size, jint indent_size, jint flags, jlong indent) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_new_block_indent(native_pointer(editor), (uint64_t)place,
        (uint32_t)tab_size, (uint32_t)indent_size, (uint32_t)flags, native_pointer(indent));
}

static jint JNICALL raw_blk_editor_copied(JNIEnv *env, jclass raw_class, jlong editor,
        jlong copied, jint copied_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_copied(native_pointer(editor), native_pointer(copied),
        (uint32_t)copied_max);
}

static jint JNICALL raw_blk_editor_select(JNIEnv *env, jclass raw_class, jlong editor,
        jlong selections, jint count, jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_select(native_pointer(editor), native_pointer(selections),
        (uint32_t)count, native_pointer(answer));
}

static jint JNICALL raw_blk_editor_do(JNIEnv *env, jclass raw_class, jlong editor,
        jlong command, jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_do(native_pointer(editor), native_pointer(command),
        native_pointer(answer));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_editor_pair_typed(JNIEnv *env, jclass raw_class, jlong editor,
        jlong place, jlong letter, jint flags, jlong does, jlong close) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_pair_typed(native_pointer(editor), (uint64_t)place,
        *NATIVE_AT(const blk_piece, letter), (uint32_t)flags, native_pointer(does),
        native_pointer(close));
}

static jint JNICALL raw_blk_editor_pair_deleted(JNIEnv *env, jclass raw_class, jlong editor,
        jlong place, jlong pair) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_pair_deleted(native_pointer(editor), (uint64_t)place,
        native_pointer(pair));
}

static jint JNICALL raw_blk_editor_pair_closed(JNIEnv *env, jclass raw_class, jlong editor,
        jlong place, jlong pair) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_pair_closed(native_pointer(editor), (uint64_t)place,
        *NATIVE_AT(const blk_range, pair));
}

static jint JNICALL raw_blk_editor_pairs_count(JNIEnv *env, jclass raw_class, jlong editor) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_pairs_count(native_pointer(editor));
}

static jint JNICALL raw_blk_editor_command_next(JNIEnv *env, jclass raw_class, jlong command,
        jint result, jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_command_next(native_pointer(command), (blk_result)result,
        native_pointer(answer));
}

static jint JNICALL raw_blk_editor_edit(JNIEnv *env, jclass raw_class, jlong editor,
        jlong edits, jint count, jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_edit(native_pointer(editor), native_pointer(edits), (uint32_t)count,
        native_pointer(answer));
}

static jint JNICALL raw_blk_editor_typing_start(JNIEnv *env, jclass raw_class, jlong editor,
        jlong text) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_typing_start(native_pointer(editor),
        *NATIVE_AT(const blk_piece, text));
}

static void JNICALL raw_blk_editor_typing_end(JNIEnv *env, jclass raw_class, jlong editor) {
    (void)env;
    (void)raw_class;
    blk_editor_typing_end(native_pointer(editor));
}

static jint JNICALL raw_blk_editor_snippet(JNIEnv *env, jclass raw_class, jlong editor,
        jlong snippet, jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_snippet(native_pointer(editor), native_pointer(snippet),
        native_pointer(answer));
}

static jint JNICALL raw_blk_editor_snippet_state(JNIEnv *env, jclass raw_class, jlong editor,
        jlong state) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_snippet_state(native_pointer(editor), native_pointer(state));
}

static jint JNICALL raw_blk_editor_snippet_option(JNIEnv *env, jclass raw_class, jlong editor,
        jint index, jlong option) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_snippet_option(native_pointer(editor), (uint32_t)index,
        native_pointer(option));
}

static jint JNICALL raw_blk_document_colours_create(JNIEnv *env, jclass raw_class,
        jlong options, jlong colours) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_colours_create(native_pointer(options), native_pointer(colours));
}

static void JNICALL raw_blk_document_colours_destroy(JNIEnv *env, jclass raw_class,
        jlong colours) {
    (void)env;
    (void)raw_class;
    blk_document_colours_destroy(native_pointer(colours));
}

static jint JNICALL raw_blk_document_colours_language_set(JNIEnv *env, jclass raw_class,
        jlong colours, jint language) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_colours_language_set(native_pointer(colours), (uint32_t)language);
}

static jint JNICALL raw_blk_document_colours_run(JNIEnv *env, jclass raw_class, jlong colours,
        jint lines) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_colours_run(native_pointer(colours), (uint32_t)lines);
}

static jint JNICALL raw_blk_document_colours_info_get(JNIEnv *env, jclass raw_class,
        jlong colours, jlong info) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_colours_info_get(native_pointer(colours), native_pointer(info));
}

static jint JNICALL raw_blk_editor_colours_set(JNIEnv *env, jclass raw_class, jlong editor,
        jlong colours) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_colours_set(native_pointer(editor), native_pointer(colours));
}

static jint JNICALL raw_blk_document_colours_type(JNIEnv *env, jclass raw_class, jlong colours,
        jint type, jlong name, jlong name_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_colours_type(native_pointer(colours), (uint32_t)type,
        native_pointer(name), native_pointer(name_bytes));
}

static jint JNICALL raw_blk_document_brackets_create(JNIEnv *env, jclass raw_class,
        jlong options, jlong brackets) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_brackets_create(native_pointer(options), native_pointer(brackets));
}

static void JNICALL raw_blk_document_brackets_destroy(JNIEnv *env, jclass raw_class,
        jlong brackets) {
    (void)env;
    (void)raw_class;
    blk_document_brackets_destroy(native_pointer(brackets));
}

static jint JNICALL raw_blk_document_brackets_run(JNIEnv *env, jclass raw_class, jlong brackets,
        jint lines) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_brackets_run(native_pointer(brackets), (uint32_t)lines);
}

static jint JNICALL raw_blk_document_brackets_info_get(JNIEnv *env, jclass raw_class,
        jlong brackets, jlong info) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_brackets_info_get(native_pointer(brackets), native_pointer(info));
}

static jint JNICALL raw_blk_document_brackets_pair(JNIEnv *env, jclass raw_class,
        jlong brackets, jint how, jlong place, jlong pair) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_brackets_pair(native_pointer(brackets), (uint32_t)how,
        (uint64_t)place, native_pointer(pair));
}

static jint JNICALL raw_blk_document_brackets_next(JNIEnv *env, jclass raw_class,
        jlong brackets, jlong place, jint is_back, jlong bracket) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_brackets_next(native_pointer(brackets), (uint64_t)place,
        (uint32_t)is_back, native_pointer(bracket));
}

static jint JNICALL raw_blk_editor_brackets_set(JNIEnv *env, jclass raw_class, jlong editor,
        jlong brackets) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_brackets_set(native_pointer(editor), native_pointer(brackets));
}

static jint JNICALL raw_blk_editor_tokens_set(JNIEnv *env, jclass raw_class, jlong editor,
        jlong tokens) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_tokens_set(native_pointer(editor), native_pointer(tokens));
}

static jint JNICALL raw_blk_editor_tokens_need(JNIEnv *env, jclass raw_class, jlong editor,
        jlong need) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_tokens_need(native_pointer(editor), native_pointer(need));
}

static jint JNICALL raw_blk_document_brackets_tokens_set(JNIEnv *env, jclass raw_class,
        jlong brackets, jlong tokens, jint line_start, jint line_end) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_brackets_tokens_set(native_pointer(brackets),
        native_pointer(tokens), (uint32_t)line_start, (uint32_t)line_end);
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_given_create(JNIEnv *env, jclass raw_class, jlong allocator,
        jlong document, jint count_max, jint flags, jlong given) {
    (void)env;
    (void)raw_class;
    return (jint)blk_given_create(native_pointer(allocator), native_pointer(document),
        (uint32_t)count_max, (uint32_t)flags, native_pointer(given));
}

static void JNICALL raw_blk_given_destroy(JNIEnv *env, jclass raw_class, jlong given) {
    (void)env;
    (void)raw_class;
    blk_given_destroy(native_pointer(given));
}

static jint JNICALL raw_blk_given_set(JNIEnv *env, jclass raw_class, jlong given, jlong answer,
        jlong left_out) {
    (void)env;
    (void)raw_class;
    return (jint)blk_given_set(native_pointer(given), native_pointer(answer),
        native_pointer(left_out));
}

static void JNICALL raw_blk_given_clear(JNIEnv *env, jclass raw_class, jlong given) {
    (void)env;
    (void)raw_class;
    blk_given_clear(native_pointer(given));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_server_tokens_read(JNIEnv *env, jclass raw_class, jlong text,
        jlong said, jlong tokens, jlong tokens_count, jlong wrong) {
    (void)env;
    (void)raw_class;
    return (jint)blk_server_tokens_read(native_pointer(text), native_pointer(said),
        native_pointer(tokens), native_pointer(tokens_count), native_pointer(wrong));
}

static jint JNICALL raw_blk_server_tokens_change(JNIEnv *env, jclass raw_class, jlong change,
        jlong numbers, jint max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_server_tokens_change(native_pointer(change), native_pointer(numbers),
        (uint32_t)max, native_pointer(count));
}

static jint JNICALL raw_blk_decorations_create(JNIEnv *env, jclass raw_class, jlong allocator,
        jlong document, jint count_max, jlong decorations) {
    (void)env;
    (void)raw_class;
    return (jint)blk_decorations_create(native_pointer(allocator), native_pointer(document),
        (uint32_t)count_max, native_pointer(decorations));
}

static void JNICALL raw_blk_decorations_destroy(JNIEnv *env, jclass raw_class,
        jlong decorations) {
    (void)env;
    (void)raw_class;
    blk_decorations_destroy(native_pointer(decorations));
}

static jint JNICALL raw_blk_decorations_add(JNIEnv *env, jclass raw_class, jlong decorations,
        jlong options, jlong added) {
    (void)env;
    (void)raw_class;
    return (jint)blk_decorations_add(native_pointer(decorations), native_pointer(options),
        native_pointer(added));
}

static jint JNICALL raw_blk_decorations_change(JNIEnv *env, jclass raw_class, jlong decorations,
        jlong decoration, jlong options) {
    (void)env;
    (void)raw_class;
    return (jint)blk_decorations_change(native_pointer(decorations),
        *NATIVE_AT(const blk_mark, decoration), native_pointer(options));
}

static jint JNICALL raw_blk_decorations_remove(JNIEnv *env, jclass raw_class, jlong decorations,
        jlong decoration) {
    (void)env;
    (void)raw_class;
    return (jint)blk_decorations_remove(native_pointer(decorations),
        *NATIVE_AT(const blk_mark, decoration));
}

static void JNICALL raw_blk_decorations_clear(JNIEnv *env, jclass raw_class, jlong decorations,
        jint owner) {
    (void)env;
    (void)raw_class;
    blk_decorations_clear(native_pointer(decorations), (uint32_t)owner);
}

static jint JNICALL raw_blk_decorations_get(JNIEnv *env, jclass raw_class, jlong decorations,
        jlong decoration, jlong options) {
    (void)env;
    (void)raw_class;
    return (jint)blk_decorations_get(native_pointer(decorations),
        *NATIVE_AT(const blk_mark, decoration), native_pointer(options));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_decorations_find(JNIEnv *env, jclass raw_class, jlong decorations,
        jlong start, jlong end, jlong found, jint found_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_decorations_find(native_pointer(decorations), (uint64_t)start,
        (uint64_t)end, native_pointer(found), (uint32_t)found_max);
}

static jint JNICALL raw_blk_view_settings_usual(JNIEnv *env, jclass raw_class, jlong settings) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_settings_usual(native_pointer(settings));
}

static jint JNICALL raw_blk_view_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong view) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_create(native_pointer(options), native_pointer(view));
}

static void JNICALL raw_blk_view_destroy(JNIEnv *env, jclass raw_class, jlong view) {
    (void)env;
    (void)raw_class;
    blk_view_destroy(native_pointer(view));
}

static jlong JNICALL raw_blk_view_editor(JNIEnv *env, jclass raw_class, jlong view) {
    (void)env;
    (void)raw_class;
    return native_address(blk_view_editor(native_pointer(view)));
}

static void JNICALL raw_blk_view_use_start(JNIEnv *env, jclass raw_class, jlong view) {
    (void)env;
    (void)raw_class;
    blk_view_use_start(native_pointer(view));
}

static void JNICALL raw_blk_view_use_end(JNIEnv *env, jclass raw_class, jlong view) {
    (void)env;
    (void)raw_class;
    blk_view_use_end(native_pointer(view));
}

static jint JNICALL raw_blk_view_settings_set(JNIEnv *env, jclass raw_class, jlong view,
        jlong settings) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_settings_set(native_pointer(view), native_pointer(settings));
}

static jint JNICALL raw_blk_view_settings_get(JNIEnv *env, jclass raw_class, jlong view,
        jlong settings) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_settings_get(native_pointer(view), native_pointer(settings));
}

static jint JNICALL raw_blk_view_decorations_set(JNIEnv *env, jclass raw_class, jlong view,
        jlong decorations) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_decorations_set(native_pointer(view), native_pointer(decorations));
}

static jint JNICALL raw_blk_view_given_set(JNIEnv *env, jclass raw_class, jlong view,
        jint layer, jlong given) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_given_set(native_pointer(view), (uint32_t)layer,
        native_pointer(given));
}

static jint JNICALL raw_blk_view_brackets_set(JNIEnv *env, jclass raw_class, jlong view,
        jlong looks) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_brackets_set(native_pointer(view), native_pointer(looks));
}

static jint JNICALL raw_blk_view_brackets_get(JNIEnv *env, jclass raw_class, jlong view,
        jlong looks) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_brackets_get(native_pointer(view), native_pointer(looks));
}

static jint JNICALL raw_blk_view_info_get(JNIEnv *env, jclass raw_class, jlong view, jlong info) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_info_get(native_pointer(view), native_pointer(info));
}

static jint JNICALL raw_blk_view_guides(JNIEnv *env, jclass raw_class, jlong view, jlong guides) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_guides(native_pointer(view), native_pointer(guides));
}

static jint JNICALL raw_blk_view_step(JNIEnv *env, jclass raw_class, jlong view) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_step(native_pointer(view));
}

static jint JNICALL raw_blk_view_widths_missing(JNIEnv *env, jclass raw_class, jlong view,
        jlong letters, jint letters_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_widths_missing(native_pointer(view), native_pointer(letters),
        (uint32_t)letters_max);
}

static jint JNICALL raw_blk_view_widths_set(JNIEnv *env, jclass raw_class, jlong view,
        jlong letters, jint letters_count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_widths_set(native_pointer(view), native_pointer(letters),
        (uint32_t)letters_count);
}

static void JNICALL raw_blk_view_widths_clear(JNIEnv *env, jclass raw_class, jlong view) {
    (void)env;
    (void)raw_class;
    blk_view_widths_clear(native_pointer(view));
}

static jint JNICALL raw_blk_view_scroll_set(JNIEnv *env, jclass raw_class, jlong view,
        jlong top, jlong left) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_scroll_set(native_pointer(view), (uint64_t)top, (uint64_t)left);
}

static void JNICALL raw_blk_view_widest_add(JNIEnv *env, jclass raw_class, jlong view,
        jint width) {
    (void)env;
    (void)raw_class;
    blk_view_widest_add(native_pointer(view), (uint32_t)width);
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_view_reveal(JNIEnv *env, jclass raw_class, jlong view, jlong start,
        jlong end, jint kind, jint flags) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_reveal(native_pointer(view), (uint64_t)start, (uint64_t)end,
        (uint32_t)kind, (uint32_t)flags);
}

static jint JNICALL raw_blk_view_lines_hide(JNIEnv *env, jclass raw_class, jlong view,
        jint line, jint lines) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_lines_hide(native_pointer(view), (uint32_t)line, (uint32_t)lines);
}

static jint JNICALL raw_blk_view_lines_show(JNIEnv *env, jclass raw_class, jlong view,
        jint line, jint lines) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_lines_show(native_pointer(view), (uint32_t)line, (uint32_t)lines);
}

static jint JNICALL raw_blk_view_hint_add(JNIEnv *env, jclass raw_class, jlong view, jlong hint,
        jlong added) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_hint_add(native_pointer(view), native_pointer(hint),
        native_pointer(added));
}

static jint JNICALL raw_blk_view_hint_remove(JNIEnv *env, jclass raw_class, jlong view,
        jlong hint) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_hint_remove(native_pointer(view), *NATIVE_AT(const blk_mark, hint));
}

static jint JNICALL raw_blk_view_zone_add(JNIEnv *env, jclass raw_class, jlong view, jlong zone,
        jlong added) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_zone_add(native_pointer(view), native_pointer(zone),
        native_pointer(added));
}

static jint JNICALL raw_blk_view_zone_change(JNIEnv *env, jclass raw_class, jlong view,
        jlong zone, jint height) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_zone_change(native_pointer(view), *NATIVE_AT(const blk_mark, zone),
        (uint32_t)height);
}

static jint JNICALL raw_blk_view_zone_remove(JNIEnv *env, jclass raw_class, jlong view,
        jlong zone) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_zone_remove(native_pointer(view), *NATIVE_AT(const blk_mark, zone));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_view_tall_add(JNIEnv *env, jclass raw_class, jlong view,
        jlong start, jlong end, jint height, jlong added) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_tall_add(native_pointer(view), (uint64_t)start, (uint64_t)end,
        (uint32_t)height, native_pointer(added));
}

static jint JNICALL raw_blk_view_tall_remove(JNIEnv *env, jclass raw_class, jlong view,
        jlong tall) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_tall_remove(native_pointer(view), *NATIVE_AT(const blk_mark, tall));
}

static jint JNICALL raw_blk_view_hit_get(JNIEnv *env, jclass raw_class, jlong view, jint x,
        jint y, jlong hit) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_hit_get(native_pointer(view), (int32_t)x, (int32_t)y,
        native_pointer(hit));
}

static jint JNICALL raw_blk_view_box_get(JNIEnv *env, jclass raw_class, jlong view, jlong place,
        jint aside, jlong box) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_box_get(native_pointer(view), (uint64_t)place, (uint32_t)aside,
        native_pointer(box));
}

static jint JNICALL raw_blk_view_reader_page(JNIEnv *env, jclass raw_class, jlong view,
        jint rows, jlong page) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_reader_page(native_pointer(view), (uint32_t)rows,
        native_pointer(page));
}

static jint JNICALL raw_blk_view_frame(JNIEnv *env, jclass raw_class, jlong view, jlong frame) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_frame(native_pointer(view), native_pointer(frame));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_view_letters(JNIEnv *env, jclass raw_class, jlong view, jint row,
        jint first, jlong letters, jint letters_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_letters(native_pointer(view), (uint32_t)row, (uint32_t)first,
        native_pointer(letters), (uint32_t)letters_max, native_pointer(count));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_view_runs(JNIEnv *env, jclass raw_class, jlong view, jint row,
        jint first, jlong runs, jint runs_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_runs(native_pointer(view), (uint32_t)row, (uint32_t)first,
        native_pointer(runs), (uint32_t)runs_max, native_pointer(count));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_view_boxes(JNIEnv *env, jclass raw_class, jlong view, jint row,
        jlong range, jlong boxes, jint boxes_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_boxes(native_pointer(view), (uint32_t)row,
        *NATIVE_AT(const blk_row_range, range), native_pointer(boxes), (uint32_t)boxes_max,
        native_pointer(count));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_view_ruler(JNIEnv *env, jclass raw_class, jlong view, jint height,
        jint height_min, jlong marks, jint marks_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_ruler(native_pointer(view), (uint32_t)height, (uint32_t)height_min,
        native_pointer(marks), (uint32_t)marks_max);
}

static jint JNICALL raw_blk_view_lanes(JNIEnv *env, jclass raw_class, jlong view, jlong always) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_lanes(native_pointer(view), native_pointer(always));
}

static jint JNICALL raw_blk_view_lanes_at(JNIEnv *env, jclass raw_class, jlong view, jint line,
        jint always) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_lanes_at(native_pointer(view), (uint32_t)line, (uint32_t)always);
}

static jint JNICALL raw_blk_finding_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong finding) {
    (void)env;
    (void)raw_class;
    return (jint)blk_finding_create(native_pointer(options), native_pointer(finding));
}

static void JNICALL raw_blk_finding_destroy(JNIEnv *env, jclass raw_class, jlong finding) {
    (void)env;
    (void)raw_class;
    blk_finding_destroy(native_pointer(finding));
}

static jint JNICALL raw_blk_finding_open(JNIEnv *env, jclass raw_class, jlong finding,
        jlong editor) {
    (void)env;
    (void)raw_class;
    return (jint)blk_finding_open(native_pointer(finding), native_pointer(editor));
}

static void JNICALL raw_blk_finding_close(JNIEnv *env, jclass raw_class, jlong finding) {
    (void)env;
    (void)raw_class;
    blk_finding_close(native_pointer(finding));
}

static jint JNICALL raw_blk_finding_change(JNIEnv *env, jclass raw_class, jlong finding,
        jlong asked) {
    (void)env;
    (void)raw_class;
    return (jint)blk_finding_change(native_pointer(finding), native_pointer(asked));
}

static jint JNICALL raw_blk_finding_scopes_set(JNIEnv *env, jclass raw_class, jlong finding,
        jlong scopes, jint count, jint flags) {
    (void)env;
    (void)raw_class;
    return (jint)blk_finding_scopes_set(native_pointer(finding), native_pointer(scopes),
        (uint32_t)count, (uint32_t)flags);
}

static jint JNICALL raw_blk_finding_scopes_take(JNIEnv *env, jclass raw_class, jlong finding,
        jint flags) {
    (void)env;
    (void)raw_class;
    return (jint)blk_finding_scopes_take(native_pointer(finding), (uint32_t)flags);
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_editor_seed(JNIEnv *env, jclass raw_class, jlong editor, jint flags,
        jlong text, jint text_max, jlong text_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_seed(native_pointer(editor), (uint32_t)flags, native_pointer(text),
        (uint32_t)text_max, native_pointer(text_bytes));
}

static jint JNICALL raw_blk_finding_do(JNIEnv *env, jclass raw_class, jlong finding,
        jint command, jint index) {
    (void)env;
    (void)raw_class;
    return (jint)blk_finding_do(native_pointer(finding), (uint32_t)command, (uint32_t)index);
}

static jint JNICALL raw_blk_finding_moved(JNIEnv *env, jclass raw_class, jlong finding) {
    (void)env;
    (void)raw_class;
    return (jint)blk_finding_moved(native_pointer(finding));
}

static jint JNICALL raw_blk_finding_step(JNIEnv *env, jclass raw_class, jlong finding,
        jint work) {
    (void)env;
    (void)raw_class;
    return (jint)blk_finding_step(native_pointer(finding), (uint32_t)work);
}

static jint JNICALL raw_blk_finding_get(JNIEnv *env, jclass raw_class, jlong finding,
        jlong state) {
    (void)env;
    (void)raw_class;
    return (jint)blk_finding_get(native_pointer(finding), native_pointer(state));
}

static jint JNICALL raw_blk_finding_match(JNIEnv *env, jclass raw_class, jlong finding,
        jint index, jlong match) {
    (void)env;
    (void)raw_class;
    return (jint)blk_finding_match(native_pointer(finding), (uint32_t)index,
        native_pointer(match));
}

static void JNICALL raw_blk_view_finding_set(JNIEnv *env, jclass raw_class, jlong view,
        jlong finding) {
    (void)env;
    (void)raw_class;
    blk_view_finding_set(native_pointer(view), native_pointer(finding));
}

static jint JNICALL raw_blk_document_indents_create(JNIEnv *env, jclass raw_class,
        jlong options, jlong indents) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_indents_create(native_pointer(options), native_pointer(indents));
}

static void JNICALL raw_blk_document_indents_destroy(JNIEnv *env, jclass raw_class,
        jlong indents) {
    (void)env;
    (void)raw_class;
    blk_document_indents_destroy(native_pointer(indents));
}

static jint JNICALL raw_blk_document_indents_run(JNIEnv *env, jclass raw_class, jlong indents,
        jint lines) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_indents_run(native_pointer(indents), (uint32_t)lines);
}

static jint JNICALL raw_blk_document_indents_info_get(JNIEnv *env, jclass raw_class,
        jlong indents, jlong info) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_indents_info_get(native_pointer(indents), native_pointer(info));
}

static jint JNICALL raw_blk_document_indents_language_set(JNIEnv *env, jclass raw_class,
        jlong indents, jint language) {
    (void)env;
    (void)raw_class;
    return (jint)blk_document_indents_language_set(native_pointer(indents), (uint32_t)language);
}

static jint JNICALL raw_blk_editor_indents_set(JNIEnv *env, jclass raw_class, jlong editor,
        jlong indents) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_indents_set(native_pointer(editor), native_pointer(indents));
}

static jint JNICALL raw_blk_folds_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong folds) {
    (void)env;
    (void)raw_class;
    return (jint)blk_folds_create(native_pointer(options), native_pointer(folds));
}

static void JNICALL raw_blk_folds_destroy(JNIEnv *env, jclass raw_class, jlong folds) {
    (void)env;
    (void)raw_class;
    blk_folds_destroy(native_pointer(folds));
}

static jint JNICALL raw_blk_folds_settings_set(JNIEnv *env, jclass raw_class, jlong folds,
        jint flags, jint limit) {
    (void)env;
    (void)raw_class;
    return (jint)blk_folds_settings_set(native_pointer(folds), (uint32_t)flags, (uint32_t)limit);
}

static jint JNICALL raw_blk_folds_settings_get(JNIEnv *env, jclass raw_class, jlong folds,
        jlong limit) {
    (void)env;
    (void)raw_class;
    return (jint)blk_folds_settings_get(native_pointer(folds), native_pointer(limit));
}

static jint JNICALL raw_blk_folds_step(JNIEnv *env, jclass raw_class, jlong folds, jlong state) {
    (void)env;
    (void)raw_class;
    return (jint)blk_folds_step(native_pointer(folds), native_pointer(state));
}

static jint JNICALL raw_blk_folds_give(JNIEnv *env, jclass raw_class, jlong folds,
        jlong document_version, jlong ranges, jint count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_folds_give(native_pointer(folds), (uint64_t)document_version,
        native_pointer(ranges), (uint32_t)count);
}

static void JNICALL raw_blk_folds_forget_given(JNIEnv *env, jclass raw_class, jlong folds) {
    (void)env;
    (void)raw_class;
    blk_folds_forget_given(native_pointer(folds));
}

static jint JNICALL raw_blk_folds_do(JNIEnv *env, jclass raw_class, jlong folds, jlong command) {
    (void)env;
    (void)raw_class;
    return (jint)blk_folds_do(native_pointer(folds), native_pointer(command));
}

static jint JNICALL raw_blk_folds_press_do(JNIEnv *env, jclass raw_class, jlong folds,
        jlong press) {
    (void)env;
    (void)raw_class;
    return (jint)blk_folds_press_do(native_pointer(folds), native_pointer(press));
}

static jint JNICALL raw_blk_folds_reveal(JNIEnv *env, jclass raw_class, jlong folds) {
    (void)env;
    (void)raw_class;
    return (jint)blk_folds_reveal(native_pointer(folds));
}

static jint JNICALL raw_blk_folds_info_get(JNIEnv *env, jclass raw_class, jlong folds,
        jlong info) {
    (void)env;
    (void)raw_class;
    return (jint)blk_folds_info_get(native_pointer(folds), native_pointer(info));
}

static jint JNICALL raw_blk_folds_get(JNIEnv *env, jclass raw_class, jlong folds, jint at,
        jlong fold) {
    (void)env;
    (void)raw_class;
    return (jint)blk_folds_get(native_pointer(folds), (uint32_t)at, native_pointer(fold));
}

static jint JNICALL raw_blk_folds_from(JNIEnv *env, jclass raw_class, jlong folds, jint line) {
    (void)env;
    (void)raw_class;
    return (jint)blk_folds_from(native_pointer(folds), (uint32_t)line);
}

static jint JNICALL raw_blk_folds_at_line(JNIEnv *env, jclass raw_class, jlong folds, jint line,
        jlong fold) {
    (void)env;
    (void)raw_class;
    return (jint)blk_folds_at_line(native_pointer(folds), (uint32_t)line, native_pointer(fold));
}

static jint JNICALL raw_blk_folds_save(JNIEnv *env, jclass raw_class, jlong folds, jlong saved,
        jint saved_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_folds_save(native_pointer(folds), native_pointer(saved),
        (uint32_t)saved_max);
}

static jint JNICALL raw_blk_folds_restore(JNIEnv *env, jclass raw_class, jlong folds,
        jlong saved, jint count, jint has_folded_imports) {
    (void)env;
    (void)raw_class;
    return (jint)blk_folds_restore(native_pointer(folds), native_pointer(saved),
        (uint32_t)count, (uint32_t)has_folded_imports);
}

static jint JNICALL raw_blk_picks_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong picks) {
    (void)env;
    (void)raw_class;
    return (jint)blk_picks_create(native_pointer(options), native_pointer(picks));
}

static void JNICALL raw_blk_picks_destroy(JNIEnv *env, jclass raw_class, jlong picks) {
    (void)env;
    (void)raw_class;
    blk_picks_destroy(native_pointer(picks));
}

static jint JNICALL raw_blk_picks_selection_set(JNIEnv *env, jclass raw_class, jlong picks,
        jint selection) {
    (void)env;
    (void)raw_class;
    return (jint)blk_picks_selection_set(native_pointer(picks), (uint32_t)selection);
}

static jint JNICALL raw_blk_picks_selection_get(JNIEnv *env, jclass raw_class, jlong picks) {
    (void)env;
    (void)raw_class;
    return (jint)blk_picks_selection_get(native_pointer(picks));
}

static jint JNICALL raw_blk_picks_count(JNIEnv *env, jclass raw_class, jlong picks) {
    (void)env;
    (void)raw_class;
    return (jint)blk_picks_count(native_pointer(picks));
}

static jint JNICALL raw_blk_picks_get(JNIEnv *env, jclass raw_class, jlong picks, jint at,
        jlong pick) {
    (void)env;
    (void)raw_class;
    return (jint)blk_picks_get(native_pointer(picks), (uint32_t)at, native_pointer(pick));
}

static jint JNICALL raw_blk_picks_restore(JNIEnv *env, jclass raw_class, jlong picks,
        jlong pick) {
    (void)env;
    (void)raw_class;
    return (jint)blk_picks_restore(native_pointer(picks), native_pointer(pick));
}

static jint JNICALL raw_blk_completion_settings_usual(JNIEnv *env, jclass raw_class,
        jlong settings) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_settings_usual(native_pointer(settings));
}

static jint JNICALL raw_blk_completion_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong completion) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_create(native_pointer(options), native_pointer(completion));
}

static void JNICALL raw_blk_completion_destroy(JNIEnv *env, jclass raw_class, jlong completion) {
    (void)env;
    (void)raw_class;
    blk_completion_destroy(native_pointer(completion));
}

static jint JNICALL raw_blk_completion_settings_set(JNIEnv *env, jclass raw_class,
        jlong completion, jlong settings) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_settings_set(native_pointer(completion),
        native_pointer(settings));
}

static jint JNICALL raw_blk_completion_settings_get(JNIEnv *env, jclass raw_class,
        jlong completion, jlong settings) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_settings_get(native_pointer(completion),
        native_pointer(settings));
}

static jint JNICALL raw_blk_completion_sources_set(JNIEnv *env, jclass raw_class,
        jlong completion, jlong letters, jint count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_sources_set(native_pointer(completion), native_pointer(letters),
        (uint32_t)count);
}

static void JNICALL raw_blk_completion_ghost_set(JNIEnv *env, jclass raw_class,
        jlong completion, jint has_ghost) {
    (void)env;
    (void)raw_class;
    blk_completion_ghost_set(native_pointer(completion), (uint32_t)has_ghost);
}

static void JNICALL raw_blk_completion_follow(JNIEnv *env, jclass raw_class, jlong completion) {
    (void)env;
    (void)raw_class;
    blk_completion_follow(native_pointer(completion));
}

static jint JNICALL raw_blk_completion_tick(JNIEnv *env, jclass raw_class, jlong completion,
        jlong line_needed) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_tick(native_pointer(completion), native_pointer(line_needed));
}

static jint JNICALL raw_blk_completion_ask(JNIEnv *env, jclass raw_class, jlong completion,
        jint is_best) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_ask(native_pointer(completion), (uint32_t)is_best);
}

static void JNICALL raw_blk_completion_cancel(JNIEnv *env, jclass raw_class, jlong completion) {
    (void)env;
    (void)raw_class;
    blk_completion_cancel(native_pointer(completion));
}

static jint JNICALL raw_blk_completion_state_get(JNIEnv *env, jclass raw_class,
        jlong completion, jlong state) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_state_get(native_pointer(completion), native_pointer(state));
}

static jint JNICALL raw_blk_completion_answer_give(JNIEnv *env, jclass raw_class,
        jlong completion, jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_answer_give(native_pointer(completion), native_pointer(answer));
}

static jint JNICALL raw_blk_completion_get(JNIEnv *env, jclass raw_class, jlong completion,
        jint at, jlong item) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_get(native_pointer(completion), (uint32_t)at,
        native_pointer(item));
}

static jint JNICALL raw_blk_completion_letters(JNIEnv *env, jclass raw_class, jlong completion,
        jint at, jlong places, jint places_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_letters(native_pointer(completion), (uint32_t)at,
        native_pointer(places), (uint32_t)places_max);
}

static jint JNICALL raw_blk_completion_select(JNIEnv *env, jclass raw_class, jlong completion,
        jint go) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_select(native_pointer(completion), (uint32_t)go);
}

static jint JNICALL raw_blk_completion_select_at(JNIEnv *env, jclass raw_class,
        jlong completion, jint at) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_select_at(native_pointer(completion), (uint32_t)at);
}

static jint JNICALL raw_blk_completion_is_word_end(JNIEnv *env, jclass raw_class,
        jlong completion) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_is_word_end(native_pointer(completion));
}

static jint JNICALL raw_blk_completion_will_type(JNIEnv *env, jclass raw_class,
        jlong completion, jlong text, jlong commits, jlong accepts) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_will_type(native_pointer(completion),
        *NATIVE_AT(const blk_piece, text), *NATIVE_AT(const blk_piece, commits),
        native_pointer(accepts));
}

static jint JNICALL raw_blk_completion_accept_one(JNIEnv *env, jclass raw_class,
        jlong completion, jlong accept, jlong accepted) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_accept_one(native_pointer(completion), native_pointer(accept),
        native_pointer(accepted));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_completion_preview(JNIEnv *env, jclass raw_class, jlong completion,
        jint at, jint flags, jlong text, jlong text_bytes_max, jlong edit) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_preview(native_pointer(completion), (uint32_t)at,
        (uint32_t)flags, native_pointer(text), (uint64_t)text_bytes_max, native_pointer(edit));
}

static jint JNICALL raw_blk_completion_other(JNIEnv *env, jclass raw_class, jlong completion,
        jint is_next, jlong at) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_other(native_pointer(completion), (uint32_t)is_next,
        native_pointer(at));
}

static jint JNICALL raw_blk_completion_late_edits(JNIEnv *env, jclass raw_class,
        jlong completion, jlong edits, jint edits_count, jlong accepted) {
    (void)env;
    (void)raw_class;
    return (jint)blk_completion_late_edits(native_pointer(completion), native_pointer(edits),
        (uint32_t)edits_count, native_pointer(accepted));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_view_near(JNIEnv *env, jclass raw_class, jlong view,
        jint lines_more, jlong ranges, jint ranges_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_near(native_pointer(view), (uint32_t)lines_more,
        native_pointer(ranges), (uint32_t)ranges_max, native_pointer(count));
}

static jint JNICALL raw_blk_editor_hint_place(JNIEnv *env, jclass raw_class, jlong editor,
        jlong place, jlong found) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_hint_place(native_pointer(editor), (uint64_t)place,
        native_pointer(found));
}

static jint JNICALL raw_blk_hint_labels_fit(JNIEnv *env, jclass raw_class, jlong labels,
        jint count, jint units_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_hint_labels_fit(native_pointer(labels), (uint32_t)count,
        (uint32_t)units_max);
}

static jint JNICALL raw_blk_hint_labels_keep(JNIEnv *env, jclass raw_class, jlong now,
        jint now_count, jlong had, jint had_count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_hint_labels_keep(native_pointer(now), (uint32_t)now_count,
        native_pointer(had), (uint32_t)had_count);
}

static jint JNICALL raw_blk_formatting_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong formatting) {
    (void)env;
    (void)raw_class;
    return (jint)blk_formatting_create(native_pointer(options), native_pointer(formatting));
}

static void JNICALL raw_blk_formatting_destroy(JNIEnv *env, jclass raw_class, jlong formatting) {
    (void)env;
    (void)raw_class;
    blk_formatting_destroy(native_pointer(formatting));
}

static jint JNICALL raw_blk_formatting_flags_get(JNIEnv *env, jclass raw_class,
        jlong formatting) {
    (void)env;
    (void)raw_class;
    return (jint)blk_formatting_flags_get(native_pointer(formatting));
}

static jint JNICALL raw_blk_formatting_flags_set(JNIEnv *env, jclass raw_class,
        jlong formatting, jint flags) {
    (void)env;
    (void)raw_class;
    return (jint)blk_formatting_flags_set(native_pointer(formatting), (uint32_t)flags);
}

static jint JNICALL raw_blk_formatting_letters_set(JNIEnv *env, jclass raw_class,
        jlong formatting, jlong letters) {
    (void)env;
    (void)raw_class;
    return (jint)blk_formatting_letters_set(native_pointer(formatting),
        *NATIVE_AT(const blk_piece, letters));
}

static jint JNICALL raw_blk_formatting_ask(JNIEnv *env, jclass raw_class, jlong formatting,
        jlong range) {
    (void)env;
    (void)raw_class;
    return (jint)blk_formatting_ask(native_pointer(formatting), native_pointer(range));
}

static void JNICALL raw_blk_formatting_cancel(JNIEnv *env, jclass raw_class, jlong formatting) {
    (void)env;
    (void)raw_class;
    blk_formatting_cancel(native_pointer(formatting));
}

static jint JNICALL raw_blk_formatting_state_get(JNIEnv *env, jclass raw_class,
        jlong formatting, jlong state) {
    (void)env;
    (void)raw_class;
    return (jint)blk_formatting_state_get(native_pointer(formatting), native_pointer(state));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_formatting_answer(JNIEnv *env, jclass raw_class, jlong formatting,
        jint request, jlong edits, jint count, jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_formatting_answer(native_pointer(formatting), (uint32_t)request,
        native_pointer(edits), (uint32_t)count, native_pointer(answer));
}

static jint JNICALL raw_blk_signatures_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong signatures) {
    (void)env;
    (void)raw_class;
    return (jint)blk_signatures_create(native_pointer(options), native_pointer(signatures));
}

static void JNICALL raw_blk_signatures_destroy(JNIEnv *env, jclass raw_class, jlong signatures) {
    (void)env;
    (void)raw_class;
    blk_signatures_destroy(native_pointer(signatures));
}

static jint JNICALL raw_blk_signatures_flags_set(JNIEnv *env, jclass raw_class,
        jlong signatures, jint flags) {
    (void)env;
    (void)raw_class;
    return (jint)blk_signatures_flags_set(native_pointer(signatures), (uint32_t)flags);
}

static jint JNICALL raw_blk_signatures_flags_get(JNIEnv *env, jclass raw_class,
        jlong signatures) {
    (void)env;
    (void)raw_class;
    return (jint)blk_signatures_flags_get(native_pointer(signatures));
}

static jint JNICALL raw_blk_signatures_letters_set(JNIEnv *env, jclass raw_class,
        jlong signatures, jlong letters, jlong again) {
    (void)env;
    (void)raw_class;
    return (jint)blk_signatures_letters_set(native_pointer(signatures),
        *NATIVE_AT(const blk_piece, letters), *NATIVE_AT(const blk_piece, again));
}

static void JNICALL raw_blk_signatures_follow(JNIEnv *env, jclass raw_class, jlong signatures) {
    (void)env;
    (void)raw_class;
    blk_signatures_follow(native_pointer(signatures));
}

static void JNICALL raw_blk_signatures_tick(JNIEnv *env, jclass raw_class, jlong signatures) {
    (void)env;
    (void)raw_class;
    blk_signatures_tick(native_pointer(signatures));
}

static void JNICALL raw_blk_signatures_ask(JNIEnv *env, jclass raw_class, jlong signatures) {
    (void)env;
    (void)raw_class;
    blk_signatures_ask(native_pointer(signatures));
}

static void JNICALL raw_blk_signatures_cancel(JNIEnv *env, jclass raw_class, jlong signatures) {
    (void)env;
    (void)raw_class;
    blk_signatures_cancel(native_pointer(signatures));
}

static jint JNICALL raw_blk_signatures_state_get(JNIEnv *env, jclass raw_class,
        jlong signatures, jlong state) {
    (void)env;
    (void)raw_class;
    return (jint)blk_signatures_state_get(native_pointer(signatures), native_pointer(state));
}

static jint JNICALL raw_blk_signatures_answer(JNIEnv *env, jclass raw_class, jlong signatures,
        jint request, jint count, jint active) {
    (void)env;
    (void)raw_class;
    return (jint)blk_signatures_answer(native_pointer(signatures), (uint32_t)request,
        (uint32_t)count, (uint32_t)active);
}

static void JNICALL raw_blk_signatures_select(JNIEnv *env, jclass raw_class, jlong signatures,
        jint is_next) {
    (void)env;
    (void)raw_class;
    blk_signatures_select(native_pointer(signatures), (uint32_t)is_next);
}

static jint JNICALL raw_blk_suggestions_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong suggestions) {
    (void)env;
    (void)raw_class;
    return (jint)blk_suggestions_create(native_pointer(options), native_pointer(suggestions));
}

static void JNICALL raw_blk_suggestions_destroy(JNIEnv *env, jclass raw_class,
        jlong suggestions) {
    (void)env;
    (void)raw_class;
    blk_suggestions_destroy(native_pointer(suggestions));
}

static jint JNICALL raw_blk_suggestions_set(JNIEnv *env, jclass raw_class, jlong suggestions,
        jlong list, jint count, jint flags) {
    (void)env;
    (void)raw_class;
    return (jint)blk_suggestions_set(native_pointer(suggestions), native_pointer(list),
        (uint32_t)count, (uint32_t)flags);
}

static jint JNICALL raw_blk_suggestions_state_get(JNIEnv *env, jclass raw_class,
        jlong suggestions, jint cursor, jlong state) {
    (void)env;
    (void)raw_class;
    return (jint)blk_suggestions_state_get(native_pointer(suggestions), (uint32_t)cursor,
        native_pointer(state));
}

static void JNICALL raw_blk_suggestions_select(JNIEnv *env, jclass raw_class, jlong suggestions,
        jint is_next) {
    (void)env;
    (void)raw_class;
    blk_suggestions_select(native_pointer(suggestions), (uint32_t)is_next);
}

static jint JNICALL raw_blk_suggestions_behind(JNIEnv *env, jclass raw_class, jlong suggestions,
        jlong proposal, jint mode, jint is_preview) {
    (void)env;
    (void)raw_class;
    return (jint)blk_suggestions_behind(native_pointer(suggestions), native_pointer(proposal),
        (uint32_t)mode, (uint32_t)is_preview);
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_suggestions_accept(JNIEnv *env, jclass raw_class, jlong suggestions,
        jint part, jlong others, jint others_count, jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_suggestions_accept(native_pointer(suggestions), (uint32_t)part,
        native_pointer(others), (uint32_t)others_count, native_pointer(answer));
}

static jint JNICALL raw_blk_next_edit_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong next_edit) {
    (void)env;
    (void)raw_class;
    return (jint)blk_next_edit_create(native_pointer(options), native_pointer(next_edit));
}

static void JNICALL raw_blk_next_edit_destroy(JNIEnv *env, jclass raw_class, jlong next_edit) {
    (void)env;
    (void)raw_class;
    blk_next_edit_destroy(native_pointer(next_edit));
}

static jint JNICALL raw_blk_next_edit_set(JNIEnv *env, jclass raw_class, jlong next_edit,
        jlong edit) {
    (void)env;
    (void)raw_class;
    return (jint)blk_next_edit_set(native_pointer(next_edit), native_pointer(edit));
}

static jint JNICALL raw_blk_next_edit_state_get(JNIEnv *env, jclass raw_class, jlong next_edit,
        jlong state) {
    (void)env;
    (void)raw_class;
    return (jint)blk_next_edit_state_get(native_pointer(next_edit), native_pointer(state));
}

static jint JNICALL raw_blk_next_edit_accept(JNIEnv *env, jclass raw_class, jlong next_edit,
        jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_next_edit_accept(native_pointer(next_edit), native_pointer(answer));
}

static jint JNICALL raw_blk_next_edit_offer(JNIEnv *env, jclass raw_class, jlong next_edit,
        jlong offer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_next_edit_offer(native_pointer(next_edit), native_pointer(offer));
}

static jint JNICALL raw_blk_next_edit_show(JNIEnv *env, jclass raw_class, jlong next_edit,
        jint flags, jlong shown) {
    (void)env;
    (void)raw_class;
    return (jint)blk_next_edit_show(native_pointer(next_edit), (uint32_t)flags,
        native_pointer(shown));
}

static jint JNICALL raw_blk_next_edit_key(JNIEnv *env, jclass raw_class, jlong next_edit) {
    (void)env;
    (void)raw_class;
    return (jint)blk_next_edit_key(native_pointer(next_edit));
}

static jint JNICALL raw_blk_next_edit_jump(JNIEnv *env, jclass raw_class, jlong next_edit) {
    (void)env;
    (void)raw_class;
    return (jint)blk_next_edit_jump(native_pointer(next_edit));
}

static jint JNICALL raw_blk_next_edit_reject(JNIEnv *env, jclass raw_class, jlong next_edit) {
    (void)env;
    (void)raw_class;
    return (jint)blk_next_edit_reject(native_pointer(next_edit));
}

static jint JNICALL raw_blk_next_edit_end_get(JNIEnv *env, jclass raw_class, jlong next_edit,
        jlong end) {
    (void)env;
    (void)raw_class;
    return (jint)blk_next_edit_end_get(native_pointer(next_edit), native_pointer(end));
}

static jint JNICALL raw_blk_next_edit_rename(JNIEnv *env, jclass raw_class, jlong next_edit,
        jlong edit, jlong guess) {
    (void)env;
    (void)raw_class;
    return (jint)blk_next_edit_rename(native_pointer(next_edit), native_pointer(edit),
        native_pointer(guess));
}

static jint JNICALL raw_blk_echoes_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong echoes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_echoes_create(native_pointer(options), native_pointer(echoes));
}

static void JNICALL raw_blk_echoes_destroy(JNIEnv *env, jclass raw_class, jlong echoes) {
    (void)env;
    (void)raw_class;
    blk_echoes_destroy(native_pointer(echoes));
}

static jint JNICALL raw_blk_echoes_open(JNIEnv *env, jclass raw_class, jlong echoes,
        jlong editor) {
    (void)env;
    (void)raw_class;
    return (jint)blk_echoes_open(native_pointer(echoes), native_pointer(editor));
}

static void JNICALL raw_blk_echoes_close(JNIEnv *env, jclass raw_class, jlong echoes) {
    (void)env;
    (void)raw_class;
    blk_echoes_close(native_pointer(echoes));
}

static jint JNICALL raw_blk_echoes_of_selection(JNIEnv *env, jclass raw_class, jlong echoes,
        jint flags, jint units_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_echoes_of_selection(native_pointer(echoes), (uint32_t)flags,
        (uint32_t)units_max);
}

static jint JNICALL raw_blk_echoes_of_word(JNIEnv *env, jclass raw_class, jlong echoes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_echoes_of_word(native_pointer(echoes));
}

static jint JNICALL raw_blk_echoes_give(JNIEnv *env, jclass raw_class, jlong echoes,
        jlong given, jint count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_echoes_give(native_pointer(echoes), native_pointer(given), (uint32_t)count);
}

static void JNICALL raw_blk_echoes_clear(JNIEnv *env, jclass raw_class, jlong echoes) {
    (void)env;
    (void)raw_class;
    blk_echoes_clear(native_pointer(echoes));
}

static jint JNICALL raw_blk_echoes_step(JNIEnv *env, jclass raw_class, jlong echoes, jint work) {
    (void)env;
    (void)raw_class;
    return (jint)blk_echoes_step(native_pointer(echoes), (uint32_t)work);
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_echoes_find(JNIEnv *env, jclass raw_class, jlong echoes,
        jlong start, jlong end, jlong found, jint found_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_echoes_find(native_pointer(echoes), (uint64_t)start, (uint64_t)end,
        native_pointer(found), (uint32_t)found_max);
}

static jint JNICALL raw_blk_echoes_go(JNIEnv *env, jclass raw_class, jlong echoes, jint is_back) {
    (void)env;
    (void)raw_class;
    return (jint)blk_echoes_go(native_pointer(echoes), (uint32_t)is_back);
}

static jint JNICALL raw_blk_view_echoes_set(JNIEnv *env, jclass raw_class, jlong view,
        jint place, jlong echoes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_view_echoes_set(native_pointer(view), (uint32_t)place,
        native_pointer(echoes));
}

static jint JNICALL raw_blk_diff_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong diff) {
    (void)env;
    (void)raw_class;
    return (jint)blk_diff_create(native_pointer(options), native_pointer(diff));
}

static void JNICALL raw_blk_diff_destroy(JNIEnv *env, jclass raw_class, jlong diff) {
    (void)env;
    (void)raw_class;
    blk_diff_destroy(native_pointer(diff));
}

static jint JNICALL raw_blk_diff_open(JNIEnv *env, jclass raw_class, jlong diff, jlong question) {
    (void)env;
    (void)raw_class;
    return (jint)blk_diff_open(native_pointer(diff), native_pointer(question));
}

static jint JNICALL raw_blk_diff_run(JNIEnv *env, jclass raw_class, jlong diff, jint work) {
    (void)env;
    (void)raw_class;
    return (jint)blk_diff_run(native_pointer(diff), (uint32_t)work);
}

static jint JNICALL raw_blk_diff_info_get(JNIEnv *env, jclass raw_class, jlong diff, jlong info) {
    (void)env;
    (void)raw_class;
    return (jint)blk_diff_info_get(native_pointer(diff), native_pointer(info));
}

static jint JNICALL raw_blk_diff_changes(JNIEnv *env, jclass raw_class, jlong diff, jint first,
        jlong changes, jint changes_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_diff_changes(native_pointer(diff), (uint32_t)first,
        native_pointer(changes), (uint32_t)changes_max);
}

static jint JNICALL raw_blk_diff_parts(JNIEnv *env, jclass raw_class, jlong diff, jint first,
        jlong parts, jint parts_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_diff_parts(native_pointer(diff), (uint32_t)first, native_pointer(parts),
        (uint32_t)parts_max);
}

static jint JNICALL raw_blk_diff_moves(JNIEnv *env, jclass raw_class, jlong diff, jint first,
        jlong moves, jint moves_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_diff_moves(native_pointer(diff), (uint32_t)first, native_pointer(moves),
        (uint32_t)moves_max);
}

static jint JNICALL raw_blk_smaller_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong smaller) {
    (void)env;
    (void)raw_class;
    return (jint)blk_smaller_create(native_pointer(options), native_pointer(smaller));
}

static void JNICALL raw_blk_smaller_destroy(JNIEnv *env, jclass raw_class, jlong smaller) {
    (void)env;
    (void)raw_class;
    blk_smaller_destroy(native_pointer(smaller));
}

static jint JNICALL raw_blk_smaller_run(JNIEnv *env, jclass raw_class, jlong smaller,
        jlong document, jlong question, jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_smaller_run(native_pointer(smaller), native_pointer(document),
        native_pointer(question), native_pointer(answer));
}

static jint JNICALL raw_blk_symbols_at(JNIEnv *env, jclass raw_class, jlong symbols, jint count,
        jlong place, jlong found) {
    (void)env;
    (void)raw_class;
    return (jint)blk_symbols_at(native_pointer(symbols), (uint32_t)count, (uint64_t)place,
        native_pointer(found));
}

static jint JNICALL raw_blk_symbols_mark(JNIEnv *env, jclass raw_class, jlong symbols,
        jint count, jlong marks, jint marks_count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_symbols_mark(native_pointer(symbols), (uint32_t)count,
        native_pointer(marks), (uint32_t)marks_count);
}

static jint JNICALL raw_blk_problems_sort(JNIEnv *env, jclass raw_class, jlong problems,
        jint count, jint order) {
    (void)env;
    (void)raw_class;
    return (jint)blk_problems_sort(native_pointer(problems), (uint32_t)count, (uint32_t)order);
}

static jint JNICALL raw_blk_problems_next(JNIEnv *env, jclass raw_class, jlong problems,
        jint count, jlong question, jlong next) {
    (void)env;
    (void)raw_class;
    return (jint)blk_problems_next(native_pointer(problems), (uint32_t)count,
        native_pointer(question), native_pointer(next));
}

static jint JNICALL raw_blk_references_sort(JNIEnv *env, jclass raw_class, jlong references,
        jint count, jlong left) {
    (void)env;
    (void)raw_class;
    return (jint)blk_references_sort(native_pointer(references), (uint32_t)count,
        native_pointer(left));
}

static jint JNICALL raw_blk_references_nearest(JNIEnv *env, jclass raw_class, jlong references,
        jint count, jlong place, jlong nearest) {
    (void)env;
    (void)raw_class;
    return (jint)blk_references_nearest(native_pointer(references), (uint32_t)count,
        native_pointer(place), native_pointer(nearest));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_references_next(JNIEnv *env, jclass raw_class, jlong references,
        jint count, jint current, jint is_next, jlong next) {
    (void)env;
    (void)raw_class;
    return (jint)blk_references_next(native_pointer(references), (uint32_t)count,
        (uint32_t)current, (uint32_t)is_next, native_pointer(next));
}

static jint JNICALL raw_blk_actions_choose(JNIEnv *env, jclass raw_class, jlong actions,
        jint count, jlong filter, jlong info) {
    (void)env;
    (void)raw_class;
    return (jint)blk_actions_choose(native_pointer(actions), (uint32_t)count,
        native_pointer(filter), native_pointer(info));
}

static jint JNICALL raw_blk_actions_may_give(JNIEnv *env, jclass raw_class, jlong filter,
        jlong kind, jlong may) {
    (void)env;
    (void)raw_class;
    return (jint)blk_actions_may_give(native_pointer(filter), native_pointer(kind),
        native_pointer(may));
}

static jint JNICALL raw_blk_actions_on_code(JNIEnv *env, jclass raw_class, jlong editor,
        jlong is_on_code) {
    (void)env;
    (void)raw_class;
    return (jint)blk_actions_on_code(native_pointer(editor), native_pointer(is_on_code));
}

static jint JNICALL raw_blk_headings_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong headings) {
    (void)env;
    (void)raw_class;
    return (jint)blk_headings_create(native_pointer(options), native_pointer(headings));
}

static void JNICALL raw_blk_headings_destroy(JNIEnv *env, jclass raw_class, jlong headings) {
    (void)env;
    (void)raw_class;
    blk_headings_destroy(native_pointer(headings));
}

static jint JNICALL raw_blk_headings_open(JNIEnv *env, jclass raw_class, jlong headings,
        jlong text, jlong languages, jint language) {
    (void)env;
    (void)raw_class;
    return (jint)blk_headings_open(native_pointer(headings), native_pointer(text),
        native_pointer(languages), (uint32_t)language);
}

static jint JNICALL raw_blk_headings_next(JNIEnv *env, jclass raw_class, jlong headings,
        jint work, jlong heading) {
    (void)env;
    (void)raw_class;
    return (jint)blk_headings_next(native_pointer(headings), (uint32_t)work,
        native_pointer(heading));
}

static jint JNICALL raw_blk_lookalike_language(JNIEnv *env, jclass raw_class, jlong name,
        jlong name_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lookalike_language(native_pointer(name), (uint64_t)name_bytes);
}

static jint JNICALL raw_blk_lookalike_usual_in(JNIEnv *env, jclass raw_class, jlong options,
        jint letter) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lookalike_usual_in(native_pointer(options), (uint32_t)letter);
}

static jlong JNICALL raw_blk_lookalike_language_name(JNIEnv *env, jclass raw_class,
        jint language) {
    (void)env;
    (void)raw_class;
    return native_address(blk_lookalike_language_name((uint32_t)language));
}

static jint JNICALL raw_blk_scan_open(JNIEnv *env, jclass raw_class, jlong text, jint what,
        jint line, jlong scan) {
    (void)env;
    (void)raw_class;
    return (jint)blk_scan_open(native_pointer(text), (uint32_t)what, (uint32_t)line,
        native_pointer(scan));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_scan_next(JNIEnv *env, jclass raw_class, jlong text, jlong scan,
        jlong options, jlong to, jlong bytes, jlong found) {
    (void)env;
    (void)raw_class;
    return (jint)blk_scan_next(native_pointer(text), native_pointer(scan),
        native_pointer(options), (uint64_t)to, native_pointer(bytes), native_pointer(found));
}

static jint JNICALL raw_blk_tint_write(JNIEnv *env, jclass raw_class, jlong tint, jint form,
        jlong text, jlong text_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_tint_write(native_pointer(tint), (uint32_t)form, native_pointer(text),
        native_pointer(text_bytes));
}

static jint JNICALL raw_blk_growing_create(JNIEnv *env, jclass raw_class, jlong allocator,
        jint cursors_max, jlong growing) {
    (void)env;
    (void)raw_class;
    return (jint)blk_growing_create(native_pointer(allocator), (uint32_t)cursors_max,
        native_pointer(growing));
}

static void JNICALL raw_blk_growing_destroy(JNIEnv *env, jclass raw_class, jlong growing) {
    (void)env;
    (void)raw_class;
    blk_growing_destroy(native_pointer(growing));
}

static jint JNICALL raw_blk_editor_growing_set(JNIEnv *env, jclass raw_class, jlong editor,
        jlong growing, jint flags) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_growing_set(native_pointer(editor), native_pointer(growing),
        (uint32_t)flags);
}

static jint JNICALL raw_blk_editor_growing_get(JNIEnv *env, jclass raw_class, jlong editor) {
    (void)env;
    (void)raw_class;
    return (jint)blk_editor_growing_get(native_pointer(editor));
}

static jint JNICALL raw_blk_sticky_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong sticky) {
    (void)env;
    (void)raw_class;
    return (jint)blk_sticky_create(native_pointer(options), native_pointer(sticky));
}

static void JNICALL raw_blk_sticky_destroy(JNIEnv *env, jclass raw_class, jlong sticky) {
    (void)env;
    (void)raw_class;
    blk_sticky_destroy(native_pointer(sticky));
}

static jint JNICALL raw_blk_sticky_frame(JNIEnv *env, jclass raw_class, jlong sticky,
        jlong frame, jlong end_lines) {
    (void)env;
    (void)raw_class;
    return (jint)blk_sticky_frame(native_pointer(sticky), native_pointer(frame),
        native_pointer(end_lines));
}

static jint JNICALL raw_blk_pattern_create(JNIEnv *env, jclass raw_class, jlong allocator,
        jlong pattern) {
    (void)env;
    (void)raw_class;
    return (jint)blk_pattern_create(native_pointer(allocator), native_pointer(pattern));
}

static void JNICALL raw_blk_pattern_destroy(JNIEnv *env, jclass raw_class, jlong pattern) {
    (void)env;
    (void)raw_class;
    blk_pattern_destroy(native_pointer(pattern));
}

static void JNICALL raw_blk_pattern_words_set(JNIEnv *env, jclass raw_class, jlong pattern,
        jlong kind, jlong context) {
    (void)env;
    (void)raw_class;
    blk_pattern_words_set(native_pointer(pattern),
        // NOLINTNEXTLINE(performance-no-int-to-ptr): a function is a number here.
        (blk_letter_kind)(uintptr_t)kind, native_pointer(context));
}

static jint JNICALL raw_blk_pattern_set(JNIEnv *env, jclass raw_class, jlong pattern,
        jlong source, jlong source_bytes, jint flags) {
    (void)env;
    (void)raw_class;
    return (jint)blk_pattern_set(native_pointer(pattern), native_pointer(source),
        (uint64_t)source_bytes, (uint32_t)flags);
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_pattern_find(JNIEnv *env, jclass raw_class, jlong pattern,
        jlong text, jlong from, jlong groups, jlong groups_count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_pattern_find(native_pointer(pattern), native_pointer(text), (uint64_t)from,
        native_pointer(groups), native_pointer(groups_count));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_pattern_find_after(JNIEnv *env, jclass raw_class, jlong pattern,
        jlong text, jlong before, jlong from, jlong groups, jlong groups_count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_pattern_find_after(native_pointer(pattern), native_pointer(text),
        native_pointer(before), (uint64_t)from, native_pointer(groups),
        native_pointer(groups_count));
}

static jint JNICALL raw_blk_letter_columns(JNIEnv *env, jclass raw_class, jint point) {
    (void)env;
    (void)raw_class;
    return (jint)blk_letter_columns((uint32_t)point);
}

#ifndef BLINKY_WITHOUT_LARGE
static jint JNICALL raw_blk_large_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong large) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_create(native_pointer(options), native_pointer(large));
}

static jint JNICALL raw_blk_large_destroy(JNIEnv *env, jclass raw_class, jlong large) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_destroy(native_pointer(large));
}

static jlong JNICALL raw_blk_large_document(JNIEnv *env, jclass raw_class, jlong large) {
    (void)env;
    (void)raw_class;
    return native_address(blk_large_document(native_pointer(large)));
}

static jint JNICALL raw_blk_large_info_get(JNIEnv *env, jclass raw_class, jlong large,
        jlong info) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_info_get(native_pointer(large), native_pointer(info));
}

static jint JNICALL raw_blk_large_show(JNIEnv *env, jclass raw_class, jlong large, jlong byte,
        jlong place) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_show(native_pointer(large), (uint64_t)byte, native_pointer(place));
}

static jint JNICALL raw_blk_large_show_line(JNIEnv *env, jclass raw_class, jlong large,
        jlong line, jlong place) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_show_line(native_pointer(large), (uint64_t)line,
        native_pointer(place));
}

static jint JNICALL raw_blk_large_slide(JNIEnv *env, jclass raw_class, jlong large, jlong start,
        jlong end) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_slide(native_pointer(large), native_pointer(start),
        native_pointer(end));
}

static jint JNICALL raw_blk_large_place(JNIEnv *env, jclass raw_class, jlong large, jlong place,
        jlong info) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_place(native_pointer(large), (uint64_t)place, native_pointer(info));
}

static jint JNICALL raw_blk_large_edited(JNIEnv *env, jclass raw_class, jlong large, jint flags) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_edited(native_pointer(large), (uint32_t)flags);
}

static jint JNICALL raw_blk_large_undo(JNIEnv *env, jclass raw_class, jlong large, jint is_redo,
        jlong undone) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_undo(native_pointer(large), (uint32_t)is_redo,
        native_pointer(undone));
}

static jint JNICALL raw_blk_large_erase(JNIEnv *env, jclass raw_class, jlong large,
        jlong erased) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_erase(native_pointer(large), native_pointer(erased));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_large_copy(JNIEnv *env, jclass raw_class, jlong large, jlong byte,
        jlong buffer, jlong bytes, jlong copied) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_copy(native_pointer(large), (uint64_t)byte, native_pointer(buffer),
        (uint64_t)bytes, native_pointer(copied));
}

static jint JNICALL raw_blk_large_saved(JNIEnv *env, jclass raw_class, jlong large, jlong edits) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_saved(native_pointer(large), (uint64_t)edits);
}

static jint JNICALL raw_blk_large_file_set(JNIEnv *env, jclass raw_class, jlong large,
        jlong file_bytes, jint flags) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_file_set(native_pointer(large), (uint64_t)file_bytes,
        (uint32_t)flags);
}

static jint JNICALL raw_blk_large_find_create(JNIEnv *env, jclass raw_class, jlong large,
        jlong find) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_find_create(native_pointer(large), native_pointer(find));
}

static jint JNICALL raw_blk_large_find_destroy(JNIEnv *env, jclass raw_class, jlong find) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_find_destroy(native_pointer(find));
}

static jint JNICALL raw_blk_large_find_next(JNIEnv *env, jclass raw_class, jlong find,
        jlong options, jlong found) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_find_next(native_pointer(find), native_pointer(options),
        native_pointer(found));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_large_replace(JNIEnv *env, jclass raw_class, jlong find,
        jlong options, jlong text, jlong text_bytes, jlong replaced) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_replace(native_pointer(find), native_pointer(options),
        native_pointer(text), (uint64_t)text_bytes, native_pointer(replaced));
}

static jint JNICALL raw_blk_large_ask(JNIEnv *env, jclass raw_class, jlong large, jlong after,
        jlong page) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_ask(native_pointer(large), (uint64_t)after, native_pointer(page));
}

static jint JNICALL raw_blk_large_count(JNIEnv *env, jclass raw_class, jlong page, jlong bytes,
        jlong counts) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_count(native_pointer(page), native_pointer(bytes),
        native_pointer(counts));
}

static jint JNICALL raw_blk_large_counted(JNIEnv *env, jclass raw_class, jlong large,
        jlong counts) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_counted(native_pointer(large), native_pointer(counts));
}

static jint JNICALL raw_blk_large_count_run(JNIEnv *env, jclass raw_class, jlong large,
        jint pages) {
    (void)env;
    (void)raw_class;
    return (jint)blk_large_count_run(native_pointer(large), (uint32_t)pages);
}

#endif
#ifndef BLINKY_WITHOUT_LSP
static jint JNICALL raw_blk_lsp_create(JNIEnv *env, jclass raw_class, jlong options, jlong lsp) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_create(native_pointer(options), native_pointer(lsp));
}

static void JNICALL raw_blk_lsp_destroy(JNIEnv *env, jclass raw_class, jlong lsp) {
    (void)env;
    (void)raw_class;
    blk_lsp_destroy(native_pointer(lsp));
}

static jlong JNICALL raw_blk_lsp_pending(JNIEnv *env, jclass raw_class, jlong lsp, jlong bytes) {
    (void)env;
    (void)raw_class;
    return native_address(blk_lsp_pending(native_pointer(lsp), native_pointer(bytes)));
}

static jint JNICALL raw_blk_lsp_sent(JNIEnv *env, jclass raw_class, jlong lsp, jint bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_sent(native_pointer(lsp), (uint32_t)bytes);
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_lsp_read(JNIEnv *env, jclass raw_class, jlong lsp, jlong bytes,
        jlong bytes_count, jlong taken, jlong event) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_read(native_pointer(lsp), native_pointer(bytes), (uint64_t)bytes_count,
        native_pointer(taken), native_pointer(event));
}

static void JNICALL raw_blk_lsp_lose(JNIEnv *env, jclass raw_class, jlong lsp) {
    (void)env;
    (void)raw_class;
    blk_lsp_lose(native_pointer(lsp));
}

static jint JNICALL raw_blk_lsp_start_server(JNIEnv *env, jclass raw_class, jlong lsp,
        jlong start) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_start_server(native_pointer(lsp), native_pointer(start));
}

static jint JNICALL raw_blk_lsp_stop_server(JNIEnv *env, jclass raw_class, jlong lsp) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_stop_server(native_pointer(lsp));
}

static jint JNICALL raw_blk_lsp_has(JNIEnv *env, jclass raw_class, jlong lsp, jint method) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_has(native_pointer(lsp), (uint32_t)method);
}

static jint JNICALL raw_blk_lsp_encoding(JNIEnv *env, jclass raw_class, jlong lsp) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_encoding(native_pointer(lsp));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_lsp_document_open(JNIEnv *env, jclass raw_class, jlong lsp,
        jlong document, jlong address, jlong language, jlong document_number) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_document_open(native_pointer(lsp), native_pointer(document),
        *NATIVE_AT(const blk_piece, address), *NATIVE_AT(const blk_piece, language),
        native_pointer(document_number));
}

static jint JNICALL raw_blk_lsp_document_changed(JNIEnv *env, jclass raw_class, jlong lsp,
        jint document) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_document_changed(native_pointer(lsp), (uint32_t)document);
}

static jint JNICALL raw_blk_lsp_document_saved(JNIEnv *env, jclass raw_class, jlong lsp,
        jint document) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_document_saved(native_pointer(lsp), (uint32_t)document);
}

static jint JNICALL raw_blk_lsp_document_hold(JNIEnv *env, jclass raw_class, jlong lsp,
        jint document, jint request) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_document_hold(native_pointer(lsp), (uint32_t)document,
        (uint32_t)request);
}

static void JNICALL raw_blk_lsp_document_close(JNIEnv *env, jclass raw_class, jlong lsp,
        jint document) {
    (void)env;
    (void)raw_class;
    blk_lsp_document_close(native_pointer(lsp), (uint32_t)document);
}

static jint JNICALL raw_blk_lsp_document_find(JNIEnv *env, jclass raw_class, jlong lsp,
        jlong address) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_document_find(native_pointer(lsp),
        *NATIVE_AT(const blk_piece, address));
}

static jint JNICALL raw_blk_lsp_notebook_open(JNIEnv *env, jclass raw_class, jlong lsp,
        jlong notebook, jlong notebook_number) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_notebook_open(native_pointer(lsp), native_pointer(notebook),
        native_pointer(notebook_number));
}

static jint JNICALL raw_blk_lsp_notebook_changed(JNIEnv *env, jclass raw_class, jlong lsp,
        jlong change) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_notebook_changed(native_pointer(lsp), native_pointer(change));
}

static jint JNICALL raw_blk_lsp_notebook_saved(JNIEnv *env, jclass raw_class, jlong lsp,
        jint notebook) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_notebook_saved(native_pointer(lsp), (uint32_t)notebook);
}

static void JNICALL raw_blk_lsp_notebook_close(JNIEnv *env, jclass raw_class, jlong lsp,
        jint notebook) {
    (void)env;
    (void)raw_class;
    blk_lsp_notebook_close(native_pointer(lsp), (uint32_t)notebook);
}

static jint JNICALL raw_blk_lsp_question_ask(JNIEnv *env, jclass raw_class, jlong lsp,
        jlong question, jlong request) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_question_ask(native_pointer(lsp), native_pointer(question),
        native_pointer(request));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_lsp_ask(JNIEnv *env, jclass raw_class, jlong lsp, jint method,
        jlong params, jlong tag, jlong request) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_ask(native_pointer(lsp), (uint32_t)method,
        *NATIVE_AT(const blk_piece, params), (uint64_t)tag, native_pointer(request));
}

static jint JNICALL raw_blk_lsp_tell(JNIEnv *env, jclass raw_class, jlong lsp, jint method,
        jlong params) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_tell(native_pointer(lsp), (uint32_t)method,
        *NATIVE_AT(const blk_piece, params));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_lsp_ask_named(JNIEnv *env, jclass raw_class, jlong lsp, jlong name,
        jlong params, jlong tag, jlong request) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_ask_named(native_pointer(lsp), *NATIVE_AT(const blk_piece, name),
        *NATIVE_AT(const blk_piece, params), (uint64_t)tag, native_pointer(request));
}

static jint JNICALL raw_blk_lsp_tell_named(JNIEnv *env, jclass raw_class, jlong lsp, jlong name,
        jlong params) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_tell_named(native_pointer(lsp), *NATIVE_AT(const blk_piece, name),
        *NATIVE_AT(const blk_piece, params));
}

static jint JNICALL raw_blk_lsp_cancel(JNIEnv *env, jclass raw_class, jlong lsp, jint request) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_cancel(native_pointer(lsp), (uint32_t)request);
}

static jint JNICALL raw_blk_lsp_reply(JNIEnv *env, jclass raw_class, jlong lsp, jint request,
        jint code, jlong result) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_reply(native_pointer(lsp), (uint32_t)request, (int32_t)code,
        *NATIVE_AT(const blk_piece, result));
}

static jint JNICALL raw_blk_lsp_value_get(JNIEnv *env, jclass raw_class, jlong lsp, jint value,
        jlong what) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_value_get(native_pointer(lsp), (uint32_t)value, native_pointer(what));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_lsp_value_json(JNIEnv *env, jclass raw_class, jlong lsp, jint value,
        jlong json, jint json_max, jlong json_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_value_json(native_pointer(lsp), (uint32_t)value, native_pointer(json),
        (uint32_t)json_max, native_pointer(json_bytes));
}

static jint JNICALL raw_blk_lsp_value_of(JNIEnv *env, jclass raw_class, jlong lsp, jint value,
        jlong key) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_value_of(native_pointer(lsp), (uint32_t)value, native_pointer(key));
}

static jint JNICALL raw_blk_lsp_value_integer(JNIEnv *env, jclass raw_class, jlong lsp,
        jint value, jlong number) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_value_integer(native_pointer(lsp), (uint32_t)value,
        native_pointer(number));
}

static jint JNICALL raw_blk_lsp_items_get(JNIEnv *env, jclass raw_class, jlong from,
        jlong items, jint items_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_items_get(native_pointer(from), native_pointer(items),
        (uint32_t)items_max, native_pointer(count));
}

static jint JNICALL raw_blk_lsp_around_get(JNIEnv *env, jclass raw_class, jlong from,
        jlong ranges, jint ranges_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_around_get(native_pointer(from), native_pointer(ranges),
        (uint32_t)ranges_max, native_pointer(count));
}

static jint JNICALL raw_blk_lsp_edits_get(JNIEnv *env, jclass raw_class, jlong from,
        jlong edits, jint edits_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_edits_get(native_pointer(from), native_pointer(edits),
        (uint32_t)edits_max, native_pointer(count));
}

static jint JNICALL raw_blk_lsp_files_get(JNIEnv *env, jclass raw_class, jlong from,
        jlong files, jint files_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_files_get(native_pointer(from), native_pointer(files),
        (uint32_t)files_max, native_pointer(count));
}

static jint JNICALL raw_blk_lsp_references_get(JNIEnv *env, jclass raw_class, jlong from,
        jlong references, jint references_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_references_get(native_pointer(from), native_pointer(references),
        (uint32_t)references_max, native_pointer(count));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_lsp_symbols_get(JNIEnv *env, jclass raw_class, jlong from,
        jlong symbols, jlong values, jint symbols_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_symbols_get(native_pointer(from), native_pointer(symbols),
        native_pointer(values), (uint32_t)symbols_max, native_pointer(count));
}

static jint JNICALL raw_blk_lsp_folds_get(JNIEnv *env, jclass raw_class, jlong from,
        jlong folds, jint folds_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_folds_get(native_pointer(from), native_pointer(folds),
        (uint32_t)folds_max, native_pointer(count));
}

static jint JNICALL raw_blk_lsp_numbers_get(JNIEnv *env, jclass raw_class, jlong from,
        jlong numbers, jint numbers_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_numbers_get(native_pointer(from), native_pointer(numbers),
        (uint32_t)numbers_max, native_pointer(count));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_lsp_token_edits_get(JNIEnv *env, jclass raw_class, jlong from,
        jlong edits, jint edits_max, jlong count, jlong numbers, jint numbers_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_token_edits_get(native_pointer(from), native_pointer(edits),
        (uint32_t)edits_max, native_pointer(count), native_pointer(numbers),
        (uint32_t)numbers_max);
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_lsp_proposals_get(JNIEnv *env, jclass raw_class, jlong from,
        jlong proposals, jint proposals_max, jlong count, jlong is_incomplete) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_proposals_get(native_pointer(from), native_pointer(proposals),
        (uint32_t)proposals_max, native_pointer(count), native_pointer(is_incomplete));
}

static jint JNICALL raw_blk_lsp_suggestions_get(JNIEnv *env, jclass raw_class, jlong from,
        jlong suggestions, jint suggestions_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_suggestions_get(native_pointer(from), native_pointer(suggestions),
        (uint32_t)suggestions_max, native_pointer(count));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_lsp_problems_get(JNIEnv *env, jclass raw_class, jlong from,
        jint file, jlong problems, jint problems_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_problems_get(native_pointer(from), (uint32_t)file,
        native_pointer(problems), (uint32_t)problems_max, native_pointer(count));
}

static jint JNICALL raw_blk_lsp_actions_get(JNIEnv *env, jclass raw_class, jlong from,
        jlong actions, jint actions_max, jlong count) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_actions_get(native_pointer(from), native_pointer(actions),
        (uint32_t)actions_max, native_pointer(count));
}

static jint JNICALL raw_blk_lsp_signatures_get(JNIEnv *env, jclass raw_class, jlong from,
        jlong signatures) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_signatures_get(native_pointer(from), native_pointer(signatures));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_lsp_words_get(JNIEnv *env, jclass raw_class, jlong from,
        jlong words, jint words_max, jlong words_bytes, jlong is_markdown) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_words_get(native_pointer(from), native_pointer(words),
        (uint32_t)words_max, native_pointer(words_bytes), native_pointer(is_markdown));
}

static jint JNICALL raw_blk_lsp_pattern_has(JNIEnv *env, jclass raw_class, jlong from,
        jlong address) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_pattern_has(native_pointer(from), *NATIVE_AT(const blk_piece, address));
}

static jint JNICALL raw_blk_lsp_selector_score(JNIEnv *env, jclass raw_class, jlong from,
        jlong address, jlong language) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_selector_score(native_pointer(from),
        *NATIVE_AT(const blk_piece, address), *NATIVE_AT(const blk_piece, language));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_lsp_selector_score_cell(JNIEnv *env, jclass raw_class, jlong from,
        jlong address, jlong language, jlong notebook, jlong type) {
    (void)env;
    (void)raw_class;
    return (jint)blk_lsp_selector_score_cell(native_pointer(from),
        *NATIVE_AT(const blk_piece, address), *NATIVE_AT(const blk_piece, language),
        *NATIVE_AT(const blk_piece, notebook), *NATIVE_AT(const blk_piece, type));
}

#endif
#ifndef BLINKY_WITHOUT_TOGETHER
static jint JNICALL raw_blk_together_create(JNIEnv *env, jclass raw_class, jlong options,
        jlong together) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_create(native_pointer(options), native_pointer(together));
}

static jint JNICALL raw_blk_together_destroy(JNIEnv *env, jclass raw_class, jlong together) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_destroy(native_pointer(together));
}

static jint JNICALL raw_blk_together_reserve(JNIEnv *env, jclass raw_class, jlong together,
        jlong limits) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_reserve(native_pointer(together), native_pointer(limits));
}

static jint JNICALL raw_blk_together_info_get(JNIEnv *env, jclass raw_class, jlong together,
        jlong info) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_info_get(native_pointer(together), native_pointer(info));
}

static jint JNICALL raw_blk_together_mark_set(JNIEnv *env, jclass raw_class, jlong together,
        jint has_mark) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_mark_set(native_pointer(together), (uint32_t)has_mark);
}

static jint JNICALL raw_blk_together_message_kind(JNIEnv *env, jclass raw_class, jlong together,
        jlong message, jlong message_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_message_kind(native_pointer(together), native_pointer(message),
        (uint64_t)message_bytes);
}

static jint JNICALL raw_blk_together_send(JNIEnv *env, jclass raw_class, jlong together,
        jlong message, jlong message_max, jlong message_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_send(native_pointer(together), native_pointer(message),
        (uint64_t)message_max, native_pointer(message_bytes));
}

static jint JNICALL raw_blk_together_receive(JNIEnv *env, jclass raw_class, jlong together,
        jlong message, jlong message_bytes, jint tag) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_receive(native_pointer(together), native_pointer(message),
        (uint64_t)message_bytes, (uint32_t)tag);
}

static jint JNICALL raw_blk_together_step(JNIEnv *env, jclass raw_class, jlong together,
        jint work, jlong answer) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_step(native_pointer(together), (uint32_t)work,
        native_pointer(answer));
}

static void JNICALL raw_blk_together_forget_waiting(JNIEnv *env, jclass raw_class,
        jlong together) {
    (void)env;
    (void)raw_class;
    blk_together_forget_waiting(native_pointer(together));
}

static jint JNICALL raw_blk_together_seen(JNIEnv *env, jclass raw_class, jlong together,
        jlong message, jlong message_max, jlong message_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_seen(native_pointer(together), native_pointer(message),
        (uint64_t)message_max, native_pointer(message_bytes));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_together_missing(JNIEnv *env, jclass raw_class, jlong together,
        jlong seen, jlong from, jlong message, jlong message_max, jlong message_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_missing(native_pointer(together),
        *NATIVE_AT(const blk_piece, seen), native_pointer(from), native_pointer(message),
        (uint64_t)message_max, native_pointer(message_bytes));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_together_cursors_write(JNIEnv *env, jclass raw_class,
        jlong together, jlong cursors, jlong message, jlong message_max, jlong message_bytes) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_cursors_write(native_pointer(together), native_pointer(cursors),
        native_pointer(message), (uint64_t)message_max, native_pointer(message_bytes));
}

static jint JNICALL raw_blk_together_present_get(JNIEnv *env, jclass raw_class, jlong together,
        jint index, jlong present) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_present_get(native_pointer(together), (uint32_t)index,
        native_pointer(present));
}

static jint JNICALL raw_blk_together_selections(JNIEnv *env, jclass raw_class, jlong together,
        jint index, jlong selections, jint selections_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_selections(native_pointer(together), (uint32_t)index,
        native_pointer(selections), (uint32_t)selections_max);
}

static jint JNICALL raw_blk_together_gone(JNIEnv *env, jclass raw_class, jlong together,
        jlong person) {
    (void)env;
    (void)raw_class;
    return (jint)blk_together_gone(native_pointer(together), (uint64_t)person);
}

#endif
#ifndef BLINKY_WITHOUT_VIM
static jint JNICALL raw_blk_vim_create(JNIEnv *env, jclass raw_class, jlong options, jlong vim) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_create(native_pointer(options), native_pointer(vim));
}

static void JNICALL raw_blk_vim_destroy(JNIEnv *env, jclass raw_class, jlong vim) {
    (void)env;
    (void)raw_class;
    blk_vim_destroy(native_pointer(vim));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_vim_window_open(JNIEnv *env, jclass raw_class, jlong vim,
        jlong document, jlong editor, jlong view, jlong window_number) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_window_open(native_pointer(vim), native_pointer(document),
        native_pointer(editor), native_pointer(view), native_pointer(window_number));
}

static jint JNICALL raw_blk_vim_window_close(JNIEnv *env, jclass raw_class, jlong vim,
        jint window_number) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_window_close(native_pointer(vim), (uint32_t)window_number);
}

static jint JNICALL raw_blk_vim_window_name(JNIEnv *env, jclass raw_class, jlong vim,
        jint window_number, jlong name) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_window_name(native_pointer(vim), (uint32_t)window_number,
        *NATIVE_AT(const blk_piece, name));
}

static jint JNICALL raw_blk_vim_window_follow(JNIEnv *env, jclass raw_class, jlong vim,
        jint window_number, jint is_jump) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_window_follow(native_pointer(vim), (uint32_t)window_number,
        (uint32_t)is_jump);
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_vim_key(JNIEnv *env, jclass raw_class, jlong vim,
        jint window_number, jint key, jlong time_ms, jlong is_unused) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_key(native_pointer(vim), (uint32_t)window_number, (uint32_t)key,
        (uint64_t)time_ms, native_pointer(is_unused));
}

static jint JNICALL raw_blk_vim_text(JNIEnv *env, jclass raw_class, jlong vim,
        jint window_number, jlong text, jlong time_ms) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_text(native_pointer(vim), (uint32_t)window_number,
        *NATIVE_AT(const blk_piece, text), (uint64_t)time_ms);
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_vim_keys(JNIEnv *env, jclass raw_class, jlong vim,
        jint window_number, jlong keys, jint flags, jlong time_ms) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_keys(native_pointer(vim), (uint32_t)window_number,
        *NATIVE_AT(const blk_piece, keys), (uint32_t)flags, (uint64_t)time_ms);
}

static jlong JNICALL raw_blk_vim_wait_until(JNIEnv *env, jclass raw_class, jlong vim) {
    (void)env;
    (void)raw_class;
    return (jlong)blk_vim_wait_until(native_pointer(vim));
}

static jint JNICALL raw_blk_vim_wait_end(JNIEnv *env, jclass raw_class, jlong vim,
        jlong time_ms) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_wait_end(native_pointer(vim), (uint64_t)time_ms);
}

static jint JNICALL raw_blk_vim_escape(JNIEnv *env, jclass raw_class, jlong vim,
        jint window_number, jlong time_ms) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_escape(native_pointer(vim), (uint32_t)window_number, (uint64_t)time_ms);
}

static jint JNICALL raw_blk_vim_state_get(JNIEnv *env, jclass raw_class, jlong vim,
        jint window_number, jlong state) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_state_get(native_pointer(vim), (uint32_t)window_number,
        native_pointer(state));
}

// NOLINTNEXTLINE(readability-function-size): the JVM gives two more.
static jint JNICALL raw_blk_vim_matches(JNIEnv *env, jclass raw_class, jlong vim,
        jint window_number, jlong start, jlong end, jlong matches, jint matches_max) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_matches(native_pointer(vim), (uint32_t)window_number, (uint64_t)start,
        (uint64_t)end, native_pointer(matches), (uint32_t)matches_max);
}

static jint JNICALL raw_blk_vim_event_next(JNIEnv *env, jclass raw_class, jlong vim,
        jlong event) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_event_next(native_pointer(vim), native_pointer(event));
}

static jint JNICALL raw_blk_vim_answer(JNIEnv *env, jclass raw_class, jlong vim,
        jint request_number, jlong reply, jlong time_ms) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_answer(native_pointer(vim), (uint32_t)request_number,
        native_pointer(reply), (uint64_t)time_ms);
}

static jint JNICALL raw_blk_vim_command(JNIEnv *env, jclass raw_class, jlong vim,
        jint window_number, jlong line, jlong time_ms) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_command(native_pointer(vim), (uint32_t)window_number,
        *NATIVE_AT(const blk_piece, line), (uint64_t)time_ms);
}

static jint JNICALL raw_blk_vim_map(JNIEnv *env, jclass raw_class, jlong vim, jint flags,
        jlong from, jlong to) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_map(native_pointer(vim), (uint32_t)flags,
        *NATIVE_AT(const blk_piece, from), *NATIVE_AT(const blk_piece, to));
}

static jint JNICALL raw_blk_vim_unmap(JNIEnv *env, jclass raw_class, jlong vim, jint flags,
        jlong from) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_unmap(native_pointer(vim), (uint32_t)flags,
        *NATIVE_AT(const blk_piece, from));
}

static jint JNICALL raw_blk_vim_action_define(JNIEnv *env, jclass raw_class, jlong vim,
        jlong name, jint flags, jlong question) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_action_define(native_pointer(vim), *NATIVE_AT(const blk_piece, name),
        (uint32_t)flags, *NATIVE_AT(const blk_piece, question));
}

static jint JNICALL raw_blk_vim_command_define(JNIEnv *env, jclass raw_class, jlong vim,
        jlong name, jint name_bytes_min, jint flags) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_command_define(native_pointer(vim), *NATIVE_AT(const blk_piece, name),
        (uint32_t)name_bytes_min, (uint32_t)flags);
}

static jint JNICALL raw_blk_vim_register_get(JNIEnv *env, jclass raw_class, jlong vim,
        jint name, jlong text, jlong text_kind) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_register_get(native_pointer(vim), (uint32_t)name, native_pointer(text),
        native_pointer(text_kind));
}

static jint JNICALL raw_blk_vim_register_set(JNIEnv *env, jclass raw_class, jlong vim,
        jint name, jlong text, jint text_kind) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_register_set(native_pointer(vim), (uint32_t)name,
        *NATIVE_AT(const blk_piece, text), (uint32_t)text_kind);
}

static jint JNICALL raw_blk_vim_option_get(JNIEnv *env, jclass raw_class, jlong vim,
        jint window_number, jlong name, jlong value) {
    (void)env;
    (void)raw_class;
    return (jint)blk_vim_option_get(native_pointer(vim), (uint32_t)window_number,
        *NATIVE_AT(const blk_piece, name), native_pointer(value));
}

#endif
static const native_method methods[] = {
    NATIVE_METHOD("blk_document_create", "(JJ)I", raw_blk_document_create),
    NATIVE_METHOD("blk_document_destroy", "(J)I", raw_blk_document_destroy),
    NATIVE_METHOD("blk_document_reserve", "(JJ)I", raw_blk_document_reserve),
    NATIVE_METHOD("blk_document_info_get", "(JJ)I", raw_blk_document_info_get),
    NATIVE_METHOD("blk_document_edit", "(JJJ)I", raw_blk_document_edit),
    NATIVE_METHOD("blk_document_newline_set", "(JIIJ)I", raw_blk_document_newline_set),
    NATIVE_METHOD("blk_document_undo", "(JJ)I", raw_blk_document_undo),
    NATIVE_METHOD("blk_document_redo", "(JJ)I", raw_blk_document_redo),
    NATIVE_METHOD("blk_document_undo_tag", "(JIJ)I", raw_blk_document_undo_tag),
    NATIVE_METHOD("blk_document_changes", "(JJI)I", raw_blk_document_changes),
    NATIVE_METHOD("blk_document_changes_from", "(JIJI)I", raw_blk_document_changes_from),
    NATIVE_METHOD("blk_document_changes_since", "(J)J", raw_blk_document_changes_since),
    NATIVE_METHOD("blk_anchor_add", "(JJIJ)I", raw_blk_anchor_add),
    NATIVE_METHOD("blk_anchor_remove", "(JJ)I", raw_blk_anchor_remove),
    NATIVE_METHOD("blk_anchor_place", "(JJJ)I", raw_blk_anchor_place),
    NATIVE_METHOD("blk_document_text", "(J)J", raw_blk_document_text),
    NATIVE_METHOD("blk_snapshot_take", "(JJ)I", raw_blk_snapshot_take),
    NATIVE_METHOD("blk_snapshot_release", "(J)V", raw_blk_snapshot_release),
    NATIVE_METHOD("blk_snapshot_text", "(J)J", raw_blk_snapshot_text),
    NATIVE_METHOD("blk_text_end", "(JJ)V", raw_blk_text_end),
    NATIVE_METHOD("blk_text_chunk", "(JJJJ)I", raw_blk_text_chunk),
    NATIVE_METHOD("blk_text_read", "(JJJJJ)I", raw_blk_text_read),
    NATIVE_METHOD("blk_text_place", "(JJJ)I", raw_blk_text_place),
    NATIVE_METHOD("blk_text_line", "(JJJJ)I", raw_blk_text_line),
    NATIVE_METHOD("blk_text_has_unusual_breaks", "(J)I", raw_blk_text_has_unusual_breaks),
    NATIVE_METHOD("blk_text_guess_indentation", "(JJJ)V", raw_blk_text_guess_indentation),
    NATIVE_METHOD("blk_text_position_find", "(JJIJ)I", raw_blk_text_position_find),
    NATIVE_METHOD("blk_text_position_of", "(JJIJ)I", raw_blk_text_position_of),
    NATIVE_METHOD("blk_text_range_find", "(JJJIJJ)I", raw_blk_text_range_find),
    NATIVE_METHOD("blk_text_grapheme_after", "(JJJ)I", raw_blk_text_grapheme_after),
    NATIVE_METHOD("blk_text_grapheme_before", "(JJJ)I", raw_blk_text_grapheme_before),
    NATIVE_METHOD("blk_text_save", "(JJJJJ)I", raw_blk_text_save),
    NATIVE_METHOD("blk_search_open", "(JJJ)I", raw_blk_search_open),
    NATIVE_METHOD("blk_search_next", "(JIJ)I", raw_blk_search_next),
    NATIVE_METHOD("blk_languages_create", "(JJIJ)I", raw_blk_languages_create),
    NATIVE_METHOD("blk_languages_destroy", "(J)V", raw_blk_languages_destroy),
    NATIVE_METHOD("blk_language_find", "(JJJJ)I", raw_blk_language_find),
    NATIVE_METHOD("blk_language_name", "(JIJJ)I", raw_blk_language_name),
    NATIVE_METHOD("blk_lexer_create", "(JJJ)I", raw_blk_lexer_create),
    NATIVE_METHOD("blk_lexer_destroy", "(J)V", raw_blk_lexer_destroy),
    NATIVE_METHOD("blk_lexer_clear", "(J)V", raw_blk_lexer_clear),
    NATIVE_METHOD("blk_lexer_start", "(JIJ)I", raw_blk_lexer_start),
    NATIVE_METHOD("blk_lexer_line", "(JJ)I", raw_blk_lexer_line),
    NATIVE_METHOD("blk_lexer_type", "(JIJJ)I", raw_blk_lexer_type),
    NATIVE_METHOD("blk_lexer_language_of_file", "(JJJJJJ)I", raw_blk_lexer_language_of_file),
    NATIVE_METHOD("blk_failure_handler_set", "(JJ)V", raw_blk_failure_handler_set),
    NATIVE_METHOD("blk_version", "()I", raw_blk_version),
    NATIVE_METHOD("blk_result_name", "(I)J", raw_blk_result_name),
    NATIVE_METHOD("blk_layout_json", "(JJ)J", raw_blk_layout_json),
    NATIVE_METHOD("blk_document_edit_room", "(JJIJJ)I", raw_blk_document_edit_room),
    NATIVE_METHOD("blk_document_undo_room", "(JIJ)I", raw_blk_document_undo_room),
    NATIVE_METHOD("blk_document_undo_step", "(JIJJ)I", raw_blk_document_undo_step),
    NATIVE_METHOD("blk_document_author_set", "(JJ)I", raw_blk_document_author_set),
    NATIVE_METHOD("blk_document_use_start", "(J)V", raw_blk_document_use_start),
    NATIVE_METHOD("blk_document_use_end", "(J)V", raw_blk_document_use_end),
    NATIVE_METHOD("blk_editor_create", "(JJ)I", raw_blk_editor_create),
    NATIVE_METHOD("blk_editor_destroy", "(J)V", raw_blk_editor_destroy),
    NATIVE_METHOD("blk_editor_document", "(J)J", raw_blk_editor_document),
    NATIVE_METHOD("blk_editor_use_start", "(J)V", raw_blk_editor_use_start),
    NATIVE_METHOD("blk_editor_use_end", "(J)V", raw_blk_editor_use_end),
    NATIVE_METHOD("blk_editor_settings_set", "(JJ)I", raw_blk_editor_settings_set),
    NATIVE_METHOD("blk_editor_settings_get", "(JJ)I", raw_blk_editor_settings_get),
    NATIVE_METHOD("blk_editor_language_set", "(JJI)I", raw_blk_editor_language_set),
    NATIVE_METHOD("blk_editor_focus_set", "(JI)V", raw_blk_editor_focus_set),
    NATIVE_METHOD("blk_editor_find_set", "(JJ)I", raw_blk_editor_find_set),
    NATIVE_METHOD("blk_editor_find_get", "(JJ)I", raw_blk_editor_find_get),
    NATIVE_METHOD("blk_editor_selections", "(JJI)I", raw_blk_editor_selections),
    NATIVE_METHOD("blk_editor_link", "(JJIJJ)I", raw_blk_editor_link),
    NATIVE_METHOD("blk_editor_linked", "(JJI)I", raw_blk_editor_linked),
    NATIVE_METHOD("blk_editor_word", "(JJJ)I", raw_blk_editor_word),
    NATIVE_METHOD("blk_editor_block", "(JJJ)I", raw_blk_editor_block),
    NATIVE_METHOD("blk_editor_new_line_indent", "(JJIIIJ)I", raw_blk_editor_new_line_indent),
    NATIVE_METHOD("blk_editor_new_block_indent", "(JJIIIJ)I", raw_blk_editor_new_block_indent),
    NATIVE_METHOD("blk_editor_copied", "(JJI)I", raw_blk_editor_copied),
    NATIVE_METHOD("blk_editor_select", "(JJIJ)I", raw_blk_editor_select),
    NATIVE_METHOD("blk_editor_do", "(JJJ)I", raw_blk_editor_do),
    NATIVE_METHOD("blk_editor_pair_typed", "(JJJIJJ)I", raw_blk_editor_pair_typed),
    NATIVE_METHOD("blk_editor_pair_deleted", "(JJJ)I", raw_blk_editor_pair_deleted),
    NATIVE_METHOD("blk_editor_pair_closed", "(JJJ)I", raw_blk_editor_pair_closed),
    NATIVE_METHOD("blk_editor_pairs_count", "(J)I", raw_blk_editor_pairs_count),
    NATIVE_METHOD("blk_editor_command_next", "(JIJ)I", raw_blk_editor_command_next),
    NATIVE_METHOD("blk_editor_edit", "(JJIJ)I", raw_blk_editor_edit),
    NATIVE_METHOD("blk_editor_typing_start", "(JJ)I", raw_blk_editor_typing_start),
    NATIVE_METHOD("blk_editor_typing_end", "(J)V", raw_blk_editor_typing_end),
    NATIVE_METHOD("blk_editor_snippet", "(JJJ)I", raw_blk_editor_snippet),
    NATIVE_METHOD("blk_editor_snippet_state", "(JJ)I", raw_blk_editor_snippet_state),
    NATIVE_METHOD("blk_editor_snippet_option", "(JIJ)I", raw_blk_editor_snippet_option),
    NATIVE_METHOD("blk_document_colours_create", "(JJ)I", raw_blk_document_colours_create),
    NATIVE_METHOD("blk_document_colours_destroy", "(J)V", raw_blk_document_colours_destroy),
    NATIVE_METHOD("blk_document_colours_language_set", "(JI)I",
        raw_blk_document_colours_language_set),
    NATIVE_METHOD("blk_document_colours_run", "(JI)I", raw_blk_document_colours_run),
    NATIVE_METHOD("blk_document_colours_info_get", "(JJ)I", raw_blk_document_colours_info_get),
    NATIVE_METHOD("blk_editor_colours_set", "(JJ)I", raw_blk_editor_colours_set),
    NATIVE_METHOD("blk_document_colours_type", "(JIJJ)I", raw_blk_document_colours_type),
    NATIVE_METHOD("blk_document_brackets_create", "(JJ)I", raw_blk_document_brackets_create),
    NATIVE_METHOD("blk_document_brackets_destroy", "(J)V", raw_blk_document_brackets_destroy),
    NATIVE_METHOD("blk_document_brackets_run", "(JI)I", raw_blk_document_brackets_run),
    NATIVE_METHOD("blk_document_brackets_info_get", "(JJ)I", raw_blk_document_brackets_info_get),
    NATIVE_METHOD("blk_document_brackets_pair", "(JIJJ)I", raw_blk_document_brackets_pair),
    NATIVE_METHOD("blk_document_brackets_next", "(JJIJ)I", raw_blk_document_brackets_next),
    NATIVE_METHOD("blk_editor_brackets_set", "(JJ)I", raw_blk_editor_brackets_set),
    NATIVE_METHOD("blk_editor_tokens_set", "(JJ)I", raw_blk_editor_tokens_set),
    NATIVE_METHOD("blk_editor_tokens_need", "(JJ)I", raw_blk_editor_tokens_need),
    NATIVE_METHOD("blk_document_brackets_tokens_set", "(JJII)I",
        raw_blk_document_brackets_tokens_set),
    NATIVE_METHOD("blk_given_create", "(JJIIJ)I", raw_blk_given_create),
    NATIVE_METHOD("blk_given_destroy", "(J)V", raw_blk_given_destroy),
    NATIVE_METHOD("blk_given_set", "(JJJ)I", raw_blk_given_set),
    NATIVE_METHOD("blk_given_clear", "(J)V", raw_blk_given_clear),
    NATIVE_METHOD("blk_server_tokens_read", "(JJJJJ)I", raw_blk_server_tokens_read),
    NATIVE_METHOD("blk_server_tokens_change", "(JJIJ)I", raw_blk_server_tokens_change),
    NATIVE_METHOD("blk_decorations_create", "(JJIJ)I", raw_blk_decorations_create),
    NATIVE_METHOD("blk_decorations_destroy", "(J)V", raw_blk_decorations_destroy),
    NATIVE_METHOD("blk_decorations_add", "(JJJ)I", raw_blk_decorations_add),
    NATIVE_METHOD("blk_decorations_change", "(JJJ)I", raw_blk_decorations_change),
    NATIVE_METHOD("blk_decorations_remove", "(JJ)I", raw_blk_decorations_remove),
    NATIVE_METHOD("blk_decorations_clear", "(JI)V", raw_blk_decorations_clear),
    NATIVE_METHOD("blk_decorations_get", "(JJJ)I", raw_blk_decorations_get),
    NATIVE_METHOD("blk_decorations_find", "(JJJJI)I", raw_blk_decorations_find),
    NATIVE_METHOD("blk_view_settings_usual", "(J)I", raw_blk_view_settings_usual),
    NATIVE_METHOD("blk_view_create", "(JJ)I", raw_blk_view_create),
    NATIVE_METHOD("blk_view_destroy", "(J)V", raw_blk_view_destroy),
    NATIVE_METHOD("blk_view_editor", "(J)J", raw_blk_view_editor),
    NATIVE_METHOD("blk_view_use_start", "(J)V", raw_blk_view_use_start),
    NATIVE_METHOD("blk_view_use_end", "(J)V", raw_blk_view_use_end),
    NATIVE_METHOD("blk_view_settings_set", "(JJ)I", raw_blk_view_settings_set),
    NATIVE_METHOD("blk_view_settings_get", "(JJ)I", raw_blk_view_settings_get),
    NATIVE_METHOD("blk_view_decorations_set", "(JJ)I", raw_blk_view_decorations_set),
    NATIVE_METHOD("blk_view_given_set", "(JIJ)I", raw_blk_view_given_set),
    NATIVE_METHOD("blk_view_brackets_set", "(JJ)I", raw_blk_view_brackets_set),
    NATIVE_METHOD("blk_view_brackets_get", "(JJ)I", raw_blk_view_brackets_get),
    NATIVE_METHOD("blk_view_info_get", "(JJ)I", raw_blk_view_info_get),
    NATIVE_METHOD("blk_view_guides", "(JJ)I", raw_blk_view_guides),
    NATIVE_METHOD("blk_view_step", "(J)I", raw_blk_view_step),
    NATIVE_METHOD("blk_view_widths_missing", "(JJI)I", raw_blk_view_widths_missing),
    NATIVE_METHOD("blk_view_widths_set", "(JJI)I", raw_blk_view_widths_set),
    NATIVE_METHOD("blk_view_widths_clear", "(J)V", raw_blk_view_widths_clear),
    NATIVE_METHOD("blk_view_scroll_set", "(JJJ)I", raw_blk_view_scroll_set),
    NATIVE_METHOD("blk_view_widest_add", "(JI)V", raw_blk_view_widest_add),
    NATIVE_METHOD("blk_view_reveal", "(JJJII)I", raw_blk_view_reveal),
    NATIVE_METHOD("blk_view_lines_hide", "(JII)I", raw_blk_view_lines_hide),
    NATIVE_METHOD("blk_view_lines_show", "(JII)I", raw_blk_view_lines_show),
    NATIVE_METHOD("blk_view_hint_add", "(JJJ)I", raw_blk_view_hint_add),
    NATIVE_METHOD("blk_view_hint_remove", "(JJ)I", raw_blk_view_hint_remove),
    NATIVE_METHOD("blk_view_zone_add", "(JJJ)I", raw_blk_view_zone_add),
    NATIVE_METHOD("blk_view_zone_change", "(JJI)I", raw_blk_view_zone_change),
    NATIVE_METHOD("blk_view_zone_remove", "(JJ)I", raw_blk_view_zone_remove),
    NATIVE_METHOD("blk_view_tall_add", "(JJJIJ)I", raw_blk_view_tall_add),
    NATIVE_METHOD("blk_view_tall_remove", "(JJ)I", raw_blk_view_tall_remove),
    NATIVE_METHOD("blk_view_hit_get", "(JIIJ)I", raw_blk_view_hit_get),
    NATIVE_METHOD("blk_view_box_get", "(JJIJ)I", raw_blk_view_box_get),
    NATIVE_METHOD("blk_view_reader_page", "(JIJ)I", raw_blk_view_reader_page),
    NATIVE_METHOD("blk_view_frame", "(JJ)I", raw_blk_view_frame),
    NATIVE_METHOD("blk_view_letters", "(JIIJIJ)I", raw_blk_view_letters),
    NATIVE_METHOD("blk_view_runs", "(JIIJIJ)I", raw_blk_view_runs),
    NATIVE_METHOD("blk_view_boxes", "(JIJJIJ)I", raw_blk_view_boxes),
    NATIVE_METHOD("blk_view_ruler", "(JIIJI)I", raw_blk_view_ruler),
    NATIVE_METHOD("blk_view_lanes", "(JJ)I", raw_blk_view_lanes),
    NATIVE_METHOD("blk_view_lanes_at", "(JII)I", raw_blk_view_lanes_at),
    NATIVE_METHOD("blk_finding_create", "(JJ)I", raw_blk_finding_create),
    NATIVE_METHOD("blk_finding_destroy", "(J)V", raw_blk_finding_destroy),
    NATIVE_METHOD("blk_finding_open", "(JJ)I", raw_blk_finding_open),
    NATIVE_METHOD("blk_finding_close", "(J)V", raw_blk_finding_close),
    NATIVE_METHOD("blk_finding_change", "(JJ)I", raw_blk_finding_change),
    NATIVE_METHOD("blk_finding_scopes_set", "(JJII)I", raw_blk_finding_scopes_set),
    NATIVE_METHOD("blk_finding_scopes_take", "(JI)I", raw_blk_finding_scopes_take),
    NATIVE_METHOD("blk_editor_seed", "(JIJIJ)I", raw_blk_editor_seed),
    NATIVE_METHOD("blk_finding_do", "(JII)I", raw_blk_finding_do),
    NATIVE_METHOD("blk_finding_moved", "(J)I", raw_blk_finding_moved),
    NATIVE_METHOD("blk_finding_step", "(JI)I", raw_blk_finding_step),
    NATIVE_METHOD("blk_finding_get", "(JJ)I", raw_blk_finding_get),
    NATIVE_METHOD("blk_finding_match", "(JIJ)I", raw_blk_finding_match),
    NATIVE_METHOD("blk_view_finding_set", "(JJ)V", raw_blk_view_finding_set),
    NATIVE_METHOD("blk_document_indents_create", "(JJ)I", raw_blk_document_indents_create),
    NATIVE_METHOD("blk_document_indents_destroy", "(J)V", raw_blk_document_indents_destroy),
    NATIVE_METHOD("blk_document_indents_run", "(JI)I", raw_blk_document_indents_run),
    NATIVE_METHOD("blk_document_indents_info_get", "(JJ)I", raw_blk_document_indents_info_get),
    NATIVE_METHOD("blk_document_indents_language_set", "(JI)I",
        raw_blk_document_indents_language_set),
    NATIVE_METHOD("blk_editor_indents_set", "(JJ)I", raw_blk_editor_indents_set),
    NATIVE_METHOD("blk_folds_create", "(JJ)I", raw_blk_folds_create),
    NATIVE_METHOD("blk_folds_destroy", "(J)V", raw_blk_folds_destroy),
    NATIVE_METHOD("blk_folds_settings_set", "(JII)I", raw_blk_folds_settings_set),
    NATIVE_METHOD("blk_folds_settings_get", "(JJ)I", raw_blk_folds_settings_get),
    NATIVE_METHOD("blk_folds_step", "(JJ)I", raw_blk_folds_step),
    NATIVE_METHOD("blk_folds_give", "(JJJI)I", raw_blk_folds_give),
    NATIVE_METHOD("blk_folds_forget_given", "(J)V", raw_blk_folds_forget_given),
    NATIVE_METHOD("blk_folds_do", "(JJ)I", raw_blk_folds_do),
    NATIVE_METHOD("blk_folds_press_do", "(JJ)I", raw_blk_folds_press_do),
    NATIVE_METHOD("blk_folds_reveal", "(J)I", raw_blk_folds_reveal),
    NATIVE_METHOD("blk_folds_info_get", "(JJ)I", raw_blk_folds_info_get),
    NATIVE_METHOD("blk_folds_get", "(JIJ)I", raw_blk_folds_get),
    NATIVE_METHOD("blk_folds_from", "(JI)I", raw_blk_folds_from),
    NATIVE_METHOD("blk_folds_at_line", "(JIJ)I", raw_blk_folds_at_line),
    NATIVE_METHOD("blk_folds_save", "(JJI)I", raw_blk_folds_save),
    NATIVE_METHOD("blk_folds_restore", "(JJII)I", raw_blk_folds_restore),
    NATIVE_METHOD("blk_picks_create", "(JJ)I", raw_blk_picks_create),
    NATIVE_METHOD("blk_picks_destroy", "(J)V", raw_blk_picks_destroy),
    NATIVE_METHOD("blk_picks_selection_set", "(JI)I", raw_blk_picks_selection_set),
    NATIVE_METHOD("blk_picks_selection_get", "(J)I", raw_blk_picks_selection_get),
    NATIVE_METHOD("blk_picks_count", "(J)I", raw_blk_picks_count),
    NATIVE_METHOD("blk_picks_get", "(JIJ)I", raw_blk_picks_get),
    NATIVE_METHOD("blk_picks_restore", "(JJ)I", raw_blk_picks_restore),
    NATIVE_METHOD("blk_completion_settings_usual", "(J)I", raw_blk_completion_settings_usual),
    NATIVE_METHOD("blk_completion_create", "(JJ)I", raw_blk_completion_create),
    NATIVE_METHOD("blk_completion_destroy", "(J)V", raw_blk_completion_destroy),
    NATIVE_METHOD("blk_completion_settings_set", "(JJ)I", raw_blk_completion_settings_set),
    NATIVE_METHOD("blk_completion_settings_get", "(JJ)I", raw_blk_completion_settings_get),
    NATIVE_METHOD("blk_completion_sources_set", "(JJI)I", raw_blk_completion_sources_set),
    NATIVE_METHOD("blk_completion_ghost_set", "(JI)V", raw_blk_completion_ghost_set),
    NATIVE_METHOD("blk_completion_follow", "(J)V", raw_blk_completion_follow),
    NATIVE_METHOD("blk_completion_tick", "(JJ)I", raw_blk_completion_tick),
    NATIVE_METHOD("blk_completion_ask", "(JI)I", raw_blk_completion_ask),
    NATIVE_METHOD("blk_completion_cancel", "(J)V", raw_blk_completion_cancel),
    NATIVE_METHOD("blk_completion_state_get", "(JJ)I", raw_blk_completion_state_get),
    NATIVE_METHOD("blk_completion_answer_give", "(JJ)I", raw_blk_completion_answer_give),
    NATIVE_METHOD("blk_completion_get", "(JIJ)I", raw_blk_completion_get),
    NATIVE_METHOD("blk_completion_letters", "(JIJI)I", raw_blk_completion_letters),
    NATIVE_METHOD("blk_completion_select", "(JI)I", raw_blk_completion_select),
    NATIVE_METHOD("blk_completion_select_at", "(JI)I", raw_blk_completion_select_at),
    NATIVE_METHOD("blk_completion_is_word_end", "(J)I", raw_blk_completion_is_word_end),
    NATIVE_METHOD("blk_completion_will_type", "(JJJJ)I", raw_blk_completion_will_type),
    NATIVE_METHOD("blk_completion_accept_one", "(JJJ)I", raw_blk_completion_accept_one),
    NATIVE_METHOD("blk_completion_preview", "(JIIJJJ)I", raw_blk_completion_preview),
    NATIVE_METHOD("blk_completion_other", "(JIJ)I", raw_blk_completion_other),
    NATIVE_METHOD("blk_completion_late_edits", "(JJIJ)I", raw_blk_completion_late_edits),
    NATIVE_METHOD("blk_view_near", "(JIJIJ)I", raw_blk_view_near),
    NATIVE_METHOD("blk_editor_hint_place", "(JJJ)I", raw_blk_editor_hint_place),
    NATIVE_METHOD("blk_hint_labels_fit", "(JII)I", raw_blk_hint_labels_fit),
    NATIVE_METHOD("blk_hint_labels_keep", "(JIJI)I", raw_blk_hint_labels_keep),
    NATIVE_METHOD("blk_formatting_create", "(JJ)I", raw_blk_formatting_create),
    NATIVE_METHOD("blk_formatting_destroy", "(J)V", raw_blk_formatting_destroy),
    NATIVE_METHOD("blk_formatting_flags_get", "(J)I", raw_blk_formatting_flags_get),
    NATIVE_METHOD("blk_formatting_flags_set", "(JI)I", raw_blk_formatting_flags_set),
    NATIVE_METHOD("blk_formatting_letters_set", "(JJ)I", raw_blk_formatting_letters_set),
    NATIVE_METHOD("blk_formatting_ask", "(JJ)I", raw_blk_formatting_ask),
    NATIVE_METHOD("blk_formatting_cancel", "(J)V", raw_blk_formatting_cancel),
    NATIVE_METHOD("blk_formatting_state_get", "(JJ)I", raw_blk_formatting_state_get),
    NATIVE_METHOD("blk_formatting_answer", "(JIJIJ)I", raw_blk_formatting_answer),
    NATIVE_METHOD("blk_signatures_create", "(JJ)I", raw_blk_signatures_create),
    NATIVE_METHOD("blk_signatures_destroy", "(J)V", raw_blk_signatures_destroy),
    NATIVE_METHOD("blk_signatures_flags_set", "(JI)I", raw_blk_signatures_flags_set),
    NATIVE_METHOD("blk_signatures_flags_get", "(J)I", raw_blk_signatures_flags_get),
    NATIVE_METHOD("blk_signatures_letters_set", "(JJJ)I", raw_blk_signatures_letters_set),
    NATIVE_METHOD("blk_signatures_follow", "(J)V", raw_blk_signatures_follow),
    NATIVE_METHOD("blk_signatures_tick", "(J)V", raw_blk_signatures_tick),
    NATIVE_METHOD("blk_signatures_ask", "(J)V", raw_blk_signatures_ask),
    NATIVE_METHOD("blk_signatures_cancel", "(J)V", raw_blk_signatures_cancel),
    NATIVE_METHOD("blk_signatures_state_get", "(JJ)I", raw_blk_signatures_state_get),
    NATIVE_METHOD("blk_signatures_answer", "(JIII)I", raw_blk_signatures_answer),
    NATIVE_METHOD("blk_signatures_select", "(JI)V", raw_blk_signatures_select),
    NATIVE_METHOD("blk_suggestions_create", "(JJ)I", raw_blk_suggestions_create),
    NATIVE_METHOD("blk_suggestions_destroy", "(J)V", raw_blk_suggestions_destroy),
    NATIVE_METHOD("blk_suggestions_set", "(JJII)I", raw_blk_suggestions_set),
    NATIVE_METHOD("blk_suggestions_state_get", "(JIJ)I", raw_blk_suggestions_state_get),
    NATIVE_METHOD("blk_suggestions_select", "(JI)V", raw_blk_suggestions_select),
    NATIVE_METHOD("blk_suggestions_behind", "(JJII)I", raw_blk_suggestions_behind),
    NATIVE_METHOD("blk_suggestions_accept", "(JIJIJ)I", raw_blk_suggestions_accept),
    NATIVE_METHOD("blk_next_edit_create", "(JJ)I", raw_blk_next_edit_create),
    NATIVE_METHOD("blk_next_edit_destroy", "(J)V", raw_blk_next_edit_destroy),
    NATIVE_METHOD("blk_next_edit_set", "(JJ)I", raw_blk_next_edit_set),
    NATIVE_METHOD("blk_next_edit_state_get", "(JJ)I", raw_blk_next_edit_state_get),
    NATIVE_METHOD("blk_next_edit_accept", "(JJ)I", raw_blk_next_edit_accept),
    NATIVE_METHOD("blk_next_edit_offer", "(JJ)I", raw_blk_next_edit_offer),
    NATIVE_METHOD("blk_next_edit_show", "(JIJ)I", raw_blk_next_edit_show),
    NATIVE_METHOD("blk_next_edit_key", "(J)I", raw_blk_next_edit_key),
    NATIVE_METHOD("blk_next_edit_jump", "(J)I", raw_blk_next_edit_jump),
    NATIVE_METHOD("blk_next_edit_reject", "(J)I", raw_blk_next_edit_reject),
    NATIVE_METHOD("blk_next_edit_end_get", "(JJ)I", raw_blk_next_edit_end_get),
    NATIVE_METHOD("blk_next_edit_rename", "(JJJ)I", raw_blk_next_edit_rename),
    NATIVE_METHOD("blk_echoes_create", "(JJ)I", raw_blk_echoes_create),
    NATIVE_METHOD("blk_echoes_destroy", "(J)V", raw_blk_echoes_destroy),
    NATIVE_METHOD("blk_echoes_open", "(JJ)I", raw_blk_echoes_open),
    NATIVE_METHOD("blk_echoes_close", "(J)V", raw_blk_echoes_close),
    NATIVE_METHOD("blk_echoes_of_selection", "(JII)I", raw_blk_echoes_of_selection),
    NATIVE_METHOD("blk_echoes_of_word", "(J)I", raw_blk_echoes_of_word),
    NATIVE_METHOD("blk_echoes_give", "(JJI)I", raw_blk_echoes_give),
    NATIVE_METHOD("blk_echoes_clear", "(J)V", raw_blk_echoes_clear),
    NATIVE_METHOD("blk_echoes_step", "(JI)I", raw_blk_echoes_step),
    NATIVE_METHOD("blk_echoes_find", "(JJJJI)I", raw_blk_echoes_find),
    NATIVE_METHOD("blk_echoes_go", "(JI)I", raw_blk_echoes_go),
    NATIVE_METHOD("blk_view_echoes_set", "(JIJ)I", raw_blk_view_echoes_set),
    NATIVE_METHOD("blk_diff_create", "(JJ)I", raw_blk_diff_create),
    NATIVE_METHOD("blk_diff_destroy", "(J)V", raw_blk_diff_destroy),
    NATIVE_METHOD("blk_diff_open", "(JJ)I", raw_blk_diff_open),
    NATIVE_METHOD("blk_diff_run", "(JI)I", raw_blk_diff_run),
    NATIVE_METHOD("blk_diff_info_get", "(JJ)I", raw_blk_diff_info_get),
    NATIVE_METHOD("blk_diff_changes", "(JIJI)I", raw_blk_diff_changes),
    NATIVE_METHOD("blk_diff_parts", "(JIJI)I", raw_blk_diff_parts),
    NATIVE_METHOD("blk_diff_moves", "(JIJI)I", raw_blk_diff_moves),
    NATIVE_METHOD("blk_smaller_create", "(JJ)I", raw_blk_smaller_create),
    NATIVE_METHOD("blk_smaller_destroy", "(J)V", raw_blk_smaller_destroy),
    NATIVE_METHOD("blk_smaller_run", "(JJJJ)I", raw_blk_smaller_run),
    NATIVE_METHOD("blk_symbols_at", "(JIJJ)I", raw_blk_symbols_at),
    NATIVE_METHOD("blk_symbols_mark", "(JIJI)I", raw_blk_symbols_mark),
    NATIVE_METHOD("blk_problems_sort", "(JII)I", raw_blk_problems_sort),
    NATIVE_METHOD("blk_problems_next", "(JIJJ)I", raw_blk_problems_next),
    NATIVE_METHOD("blk_references_sort", "(JIJ)I", raw_blk_references_sort),
    NATIVE_METHOD("blk_references_nearest", "(JIJJ)I", raw_blk_references_nearest),
    NATIVE_METHOD("blk_references_next", "(JIIIJ)I", raw_blk_references_next),
    NATIVE_METHOD("blk_actions_choose", "(JIJJ)I", raw_blk_actions_choose),
    NATIVE_METHOD("blk_actions_may_give", "(JJJ)I", raw_blk_actions_may_give),
    NATIVE_METHOD("blk_actions_on_code", "(JJ)I", raw_blk_actions_on_code),
    NATIVE_METHOD("blk_headings_create", "(JJ)I", raw_blk_headings_create),
    NATIVE_METHOD("blk_headings_destroy", "(J)V", raw_blk_headings_destroy),
    NATIVE_METHOD("blk_headings_open", "(JJJI)I", raw_blk_headings_open),
    NATIVE_METHOD("blk_headings_next", "(JIJ)I", raw_blk_headings_next),
    NATIVE_METHOD("blk_lookalike_language", "(JJ)I", raw_blk_lookalike_language),
    NATIVE_METHOD("blk_lookalike_usual_in", "(JI)I", raw_blk_lookalike_usual_in),
    NATIVE_METHOD("blk_lookalike_language_name", "(I)J", raw_blk_lookalike_language_name),
    NATIVE_METHOD("blk_scan_open", "(JIIJ)I", raw_blk_scan_open),
    NATIVE_METHOD("blk_scan_next", "(JJJJJJ)I", raw_blk_scan_next),
    NATIVE_METHOD("blk_tint_write", "(JIJJ)I", raw_blk_tint_write),
    NATIVE_METHOD("blk_growing_create", "(JIJ)I", raw_blk_growing_create),
    NATIVE_METHOD("blk_growing_destroy", "(J)V", raw_blk_growing_destroy),
    NATIVE_METHOD("blk_editor_growing_set", "(JJI)I", raw_blk_editor_growing_set),
    NATIVE_METHOD("blk_editor_growing_get", "(J)I", raw_blk_editor_growing_get),
    NATIVE_METHOD("blk_sticky_create", "(JJ)I", raw_blk_sticky_create),
    NATIVE_METHOD("blk_sticky_destroy", "(J)V", raw_blk_sticky_destroy),
    NATIVE_METHOD("blk_sticky_frame", "(JJJ)I", raw_blk_sticky_frame),
    NATIVE_METHOD("blk_pattern_create", "(JJ)I", raw_blk_pattern_create),
    NATIVE_METHOD("blk_pattern_destroy", "(J)V", raw_blk_pattern_destroy),
    NATIVE_METHOD("blk_pattern_words_set", "(JJJ)V", raw_blk_pattern_words_set),
    NATIVE_METHOD("blk_pattern_set", "(JJJI)I", raw_blk_pattern_set),
    NATIVE_METHOD("blk_pattern_find", "(JJJJJ)I", raw_blk_pattern_find),
    NATIVE_METHOD("blk_pattern_find_after", "(JJJJJJ)I", raw_blk_pattern_find_after),
    NATIVE_METHOD("blk_letter_columns", "(I)I", raw_blk_letter_columns),
#ifndef BLINKY_WITHOUT_LARGE
    NATIVE_METHOD("blk_large_create", "(JJ)I", raw_blk_large_create),
    NATIVE_METHOD("blk_large_destroy", "(J)I", raw_blk_large_destroy),
    NATIVE_METHOD("blk_large_document", "(J)J", raw_blk_large_document),
    NATIVE_METHOD("blk_large_info_get", "(JJ)I", raw_blk_large_info_get),
    NATIVE_METHOD("blk_large_show", "(JJJ)I", raw_blk_large_show),
    NATIVE_METHOD("blk_large_show_line", "(JJJ)I", raw_blk_large_show_line),
    NATIVE_METHOD("blk_large_slide", "(JJJ)I", raw_blk_large_slide),
    NATIVE_METHOD("blk_large_place", "(JJJ)I", raw_blk_large_place),
    NATIVE_METHOD("blk_large_edited", "(JI)I", raw_blk_large_edited),
    NATIVE_METHOD("blk_large_undo", "(JIJ)I", raw_blk_large_undo),
    NATIVE_METHOD("blk_large_erase", "(JJ)I", raw_blk_large_erase),
    NATIVE_METHOD("blk_large_copy", "(JJJJJ)I", raw_blk_large_copy),
    NATIVE_METHOD("blk_large_saved", "(JJ)I", raw_blk_large_saved),
    NATIVE_METHOD("blk_large_file_set", "(JJI)I", raw_blk_large_file_set),
    NATIVE_METHOD("blk_large_find_create", "(JJ)I", raw_blk_large_find_create),
    NATIVE_METHOD("blk_large_find_destroy", "(J)I", raw_blk_large_find_destroy),
    NATIVE_METHOD("blk_large_find_next", "(JJJ)I", raw_blk_large_find_next),
    NATIVE_METHOD("blk_large_replace", "(JJJJJ)I", raw_blk_large_replace),
    NATIVE_METHOD("blk_large_ask", "(JJJ)I", raw_blk_large_ask),
    NATIVE_METHOD("blk_large_count", "(JJJ)I", raw_blk_large_count),
    NATIVE_METHOD("blk_large_counted", "(JJ)I", raw_blk_large_counted),
    NATIVE_METHOD("blk_large_count_run", "(JI)I", raw_blk_large_count_run),
#endif
#ifndef BLINKY_WITHOUT_LSP
    NATIVE_METHOD("blk_lsp_create", "(JJ)I", raw_blk_lsp_create),
    NATIVE_METHOD("blk_lsp_destroy", "(J)V", raw_blk_lsp_destroy),
    NATIVE_METHOD("blk_lsp_pending", "(JJ)J", raw_blk_lsp_pending),
    NATIVE_METHOD("blk_lsp_sent", "(JI)I", raw_blk_lsp_sent),
    NATIVE_METHOD("blk_lsp_read", "(JJJJJ)I", raw_blk_lsp_read),
    NATIVE_METHOD("blk_lsp_lose", "(J)V", raw_blk_lsp_lose),
    NATIVE_METHOD("blk_lsp_start_server", "(JJ)I", raw_blk_lsp_start_server),
    NATIVE_METHOD("blk_lsp_stop_server", "(J)I", raw_blk_lsp_stop_server),
    NATIVE_METHOD("blk_lsp_has", "(JI)I", raw_blk_lsp_has),
    NATIVE_METHOD("blk_lsp_encoding", "(J)I", raw_blk_lsp_encoding),
    NATIVE_METHOD("blk_lsp_document_open", "(JJJJJ)I", raw_blk_lsp_document_open),
    NATIVE_METHOD("blk_lsp_document_changed", "(JI)I", raw_blk_lsp_document_changed),
    NATIVE_METHOD("blk_lsp_document_saved", "(JI)I", raw_blk_lsp_document_saved),
    NATIVE_METHOD("blk_lsp_document_hold", "(JII)I", raw_blk_lsp_document_hold),
    NATIVE_METHOD("blk_lsp_document_close", "(JI)V", raw_blk_lsp_document_close),
    NATIVE_METHOD("blk_lsp_document_find", "(JJ)I", raw_blk_lsp_document_find),
    NATIVE_METHOD("blk_lsp_notebook_open", "(JJJ)I", raw_blk_lsp_notebook_open),
    NATIVE_METHOD("blk_lsp_notebook_changed", "(JJ)I", raw_blk_lsp_notebook_changed),
    NATIVE_METHOD("blk_lsp_notebook_saved", "(JI)I", raw_blk_lsp_notebook_saved),
    NATIVE_METHOD("blk_lsp_notebook_close", "(JI)V", raw_blk_lsp_notebook_close),
    NATIVE_METHOD("blk_lsp_question_ask", "(JJJ)I", raw_blk_lsp_question_ask),
    NATIVE_METHOD("blk_lsp_ask", "(JIJJJ)I", raw_blk_lsp_ask),
    NATIVE_METHOD("blk_lsp_tell", "(JIJ)I", raw_blk_lsp_tell),
    NATIVE_METHOD("blk_lsp_ask_named", "(JJJJJ)I", raw_blk_lsp_ask_named),
    NATIVE_METHOD("blk_lsp_tell_named", "(JJJ)I", raw_blk_lsp_tell_named),
    NATIVE_METHOD("blk_lsp_cancel", "(JI)I", raw_blk_lsp_cancel),
    NATIVE_METHOD("blk_lsp_reply", "(JIIJ)I", raw_blk_lsp_reply),
    NATIVE_METHOD("blk_lsp_value_get", "(JIJ)I", raw_blk_lsp_value_get),
    NATIVE_METHOD("blk_lsp_value_json", "(JIJIJ)I", raw_blk_lsp_value_json),
    NATIVE_METHOD("blk_lsp_value_of", "(JIJ)I", raw_blk_lsp_value_of),
    NATIVE_METHOD("blk_lsp_value_integer", "(JIJ)I", raw_blk_lsp_value_integer),
    NATIVE_METHOD("blk_lsp_items_get", "(JJIJ)I", raw_blk_lsp_items_get),
    NATIVE_METHOD("blk_lsp_around_get", "(JJIJ)I", raw_blk_lsp_around_get),
    NATIVE_METHOD("blk_lsp_edits_get", "(JJIJ)I", raw_blk_lsp_edits_get),
    NATIVE_METHOD("blk_lsp_files_get", "(JJIJ)I", raw_blk_lsp_files_get),
    NATIVE_METHOD("blk_lsp_references_get", "(JJIJ)I", raw_blk_lsp_references_get),
    NATIVE_METHOD("blk_lsp_symbols_get", "(JJJIJ)I", raw_blk_lsp_symbols_get),
    NATIVE_METHOD("blk_lsp_folds_get", "(JJIJ)I", raw_blk_lsp_folds_get),
    NATIVE_METHOD("blk_lsp_numbers_get", "(JJIJ)I", raw_blk_lsp_numbers_get),
    NATIVE_METHOD("blk_lsp_token_edits_get", "(JJIJJI)I", raw_blk_lsp_token_edits_get),
    NATIVE_METHOD("blk_lsp_proposals_get", "(JJIJJ)I", raw_blk_lsp_proposals_get),
    NATIVE_METHOD("blk_lsp_suggestions_get", "(JJIJ)I", raw_blk_lsp_suggestions_get),
    NATIVE_METHOD("blk_lsp_problems_get", "(JIJIJ)I", raw_blk_lsp_problems_get),
    NATIVE_METHOD("blk_lsp_actions_get", "(JJIJ)I", raw_blk_lsp_actions_get),
    NATIVE_METHOD("blk_lsp_signatures_get", "(JJ)I", raw_blk_lsp_signatures_get),
    NATIVE_METHOD("blk_lsp_words_get", "(JJIJJ)I", raw_blk_lsp_words_get),
    NATIVE_METHOD("blk_lsp_pattern_has", "(JJ)I", raw_blk_lsp_pattern_has),
    NATIVE_METHOD("blk_lsp_selector_score", "(JJJ)I", raw_blk_lsp_selector_score),
    NATIVE_METHOD("blk_lsp_selector_score_cell", "(JJJJJ)I", raw_blk_lsp_selector_score_cell),
#endif
#ifndef BLINKY_WITHOUT_TOGETHER
    NATIVE_METHOD("blk_together_create", "(JJ)I", raw_blk_together_create),
    NATIVE_METHOD("blk_together_destroy", "(J)I", raw_blk_together_destroy),
    NATIVE_METHOD("blk_together_reserve", "(JJ)I", raw_blk_together_reserve),
    NATIVE_METHOD("blk_together_info_get", "(JJ)I", raw_blk_together_info_get),
    NATIVE_METHOD("blk_together_mark_set", "(JI)I", raw_blk_together_mark_set),
    NATIVE_METHOD("blk_together_message_kind", "(JJJ)I", raw_blk_together_message_kind),
    NATIVE_METHOD("blk_together_send", "(JJJJ)I", raw_blk_together_send),
    NATIVE_METHOD("blk_together_receive", "(JJJI)I", raw_blk_together_receive),
    NATIVE_METHOD("blk_together_step", "(JIJ)I", raw_blk_together_step),
    NATIVE_METHOD("blk_together_forget_waiting", "(J)V", raw_blk_together_forget_waiting),
    NATIVE_METHOD("blk_together_seen", "(JJJJ)I", raw_blk_together_seen),
    NATIVE_METHOD("blk_together_missing", "(JJJJJJ)I", raw_blk_together_missing),
    NATIVE_METHOD("blk_together_cursors_write", "(JJJJJ)I", raw_blk_together_cursors_write),
    NATIVE_METHOD("blk_together_present_get", "(JIJ)I", raw_blk_together_present_get),
    NATIVE_METHOD("blk_together_selections", "(JIJI)I", raw_blk_together_selections),
    NATIVE_METHOD("blk_together_gone", "(JJ)I", raw_blk_together_gone),
#endif
#ifndef BLINKY_WITHOUT_VIM
    NATIVE_METHOD("blk_vim_create", "(JJ)I", raw_blk_vim_create),
    NATIVE_METHOD("blk_vim_destroy", "(J)V", raw_blk_vim_destroy),
    NATIVE_METHOD("blk_vim_window_open", "(JJJJJ)I", raw_blk_vim_window_open),
    NATIVE_METHOD("blk_vim_window_close", "(JI)I", raw_blk_vim_window_close),
    NATIVE_METHOD("blk_vim_window_name", "(JIJ)I", raw_blk_vim_window_name),
    NATIVE_METHOD("blk_vim_window_follow", "(JII)I", raw_blk_vim_window_follow),
    NATIVE_METHOD("blk_vim_key", "(JIIJJ)I", raw_blk_vim_key),
    NATIVE_METHOD("blk_vim_text", "(JIJJ)I", raw_blk_vim_text),
    NATIVE_METHOD("blk_vim_keys", "(JIJIJ)I", raw_blk_vim_keys),
    NATIVE_METHOD("blk_vim_wait_until", "(J)J", raw_blk_vim_wait_until),
    NATIVE_METHOD("blk_vim_wait_end", "(JJ)I", raw_blk_vim_wait_end),
    NATIVE_METHOD("blk_vim_escape", "(JIJ)I", raw_blk_vim_escape),
    NATIVE_METHOD("blk_vim_state_get", "(JIJ)I", raw_blk_vim_state_get),
    NATIVE_METHOD("blk_vim_matches", "(JIJJJI)I", raw_blk_vim_matches),
    NATIVE_METHOD("blk_vim_event_next", "(JJ)I", raw_blk_vim_event_next),
    NATIVE_METHOD("blk_vim_answer", "(JIJJ)I", raw_blk_vim_answer),
    NATIVE_METHOD("blk_vim_command", "(JIJJ)I", raw_blk_vim_command),
    NATIVE_METHOD("blk_vim_map", "(JIJJ)I", raw_blk_vim_map),
    NATIVE_METHOD("blk_vim_unmap", "(JIJ)I", raw_blk_vim_unmap),
    NATIVE_METHOD("blk_vim_action_define", "(JJIJ)I", raw_blk_vim_action_define),
    NATIVE_METHOD("blk_vim_command_define", "(JJII)I", raw_blk_vim_command_define),
    NATIVE_METHOD("blk_vim_register_get", "(JIJJ)I", raw_blk_vim_register_get),
    NATIVE_METHOD("blk_vim_register_set", "(JIJI)I", raw_blk_vim_register_set),
    NATIVE_METHOD("blk_vim_option_get", "(JIJJ)I", raw_blk_vim_option_get),
#endif
};

// Its size, and where each field is.
static const jint layout_blk_allocator[] = {
    (jint)sizeof(blk_allocator),
    (jint)offsetof(blk_allocator, context),
    (jint)offsetof(blk_allocator, allocate),
    (jint)offsetof(blk_allocator, release),
};
static const jint layout_blk_document_options[] = {
    (jint)sizeof(blk_document_options),
    (jint)offsetof(blk_document_options, size),
    (jint)offsetof(blk_document_options, flags),
    (jint)offsetof(blk_document_options, allocator),
    (jint)offsetof(blk_document_options, text),
    (jint)offsetof(blk_document_options, text_bytes),
    (jint)offsetof(blk_document_options, text_bytes_max),
    (jint)offsetof(blk_document_options, undo_steps_max),
    (jint)offsetof(blk_document_options, edits_max),
    (jint)offsetof(blk_document_options, anchors_max),
    (jint)offsetof(blk_document_options, reserved),
};
static const jint layout_blk_document_info[] = {
    (jint)sizeof(blk_document_info),
    (jint)offsetof(blk_document_info, size),
    (jint)offsetof(blk_document_info, newline),
    (jint)offsetof(blk_document_info, version),
    (jint)offsetof(blk_document_info, content),
    (jint)offsetof(blk_document_info, has_mark),
    (jint)offsetof(blk_document_info, newline_mixed),
    (jint)offsetof(blk_document_info, can_undo),
    (jint)offsetof(blk_document_info, can_redo),
    (jint)offsetof(blk_document_info, reserved_bytes),
};
static const jint layout_blk_edit[] = {
    (jint)sizeof(blk_edit),
    (jint)offsetof(blk_edit, start),
    (jint)offsetof(blk_edit, end),
    (jint)offsetof(blk_edit, text),
    (jint)offsetof(blk_edit, text_bytes),
    (jint)offsetof(blk_edit, flags),
    (jint)offsetof(blk_edit, reserved),
};
static const jint layout_blk_command[] = {
    (jint)sizeof(blk_command),
    (jint)offsetof(blk_command, size),
    (jint)offsetof(blk_command, flags),
    (jint)offsetof(blk_command, edits),
    (jint)offsetof(blk_command, count),
    (jint)offsetof(blk_command, tag),
};
static const jint layout_blk_answer[] = {
    (jint)sizeof(blk_answer),
    (jint)offsetof(blk_answer, size),
    (jint)offsetof(blk_answer, undo_forgotten),
    (jint)offsetof(blk_answer, missing_bytes),
    (jint)offsetof(blk_answer, tag),
    (jint)offsetof(blk_answer, is_almost_full),
};
static const jint layout_blk_place[] = {
    (jint)sizeof(blk_place),
    (jint)offsetof(blk_place, byte),
    (jint)offsetof(blk_place, line),
    (jint)offsetof(blk_place, point),
    (jint)offsetof(blk_place, unit),
};
static const jint layout_blk_change[] = {
    (jint)sizeof(blk_change),
    (jint)offsetof(blk_change, start),
    (jint)offsetof(blk_change, end_old),
    (jint)offsetof(blk_change, end_new),
};
static const jint layout_blk_anchor[] = {
    (jint)sizeof(blk_anchor),
    (jint)offsetof(blk_anchor, index),
    (jint)offsetof(blk_anchor, age),
};
static const jint layout_blk_position[] = {
    (jint)sizeof(blk_position),
    (jint)offsetof(blk_position, line),
    (jint)offsetof(blk_position, column),
};
static const jint layout_blk_save[] = {
    (jint)sizeof(blk_save),
    (jint)offsetof(blk_save, size),
    (jint)offsetof(blk_save, newline),
    (jint)offsetof(blk_save, flags),
    (jint)offsetof(blk_save, stage),
    (jint)offsetof(blk_save, byte),
};
static const jint layout_blk_search_options[] = {
    (jint)sizeof(blk_search_options),
    (jint)offsetof(blk_search_options, size),
    (jint)offsetof(blk_search_options, flags),
    (jint)offsetof(blk_search_options, pattern),
    (jint)offsetof(blk_search_options, pattern_bytes),
    (jint)offsetof(blk_search_options, separators),
    (jint)offsetof(blk_search_options, separators_bytes),
    (jint)offsetof(blk_search_options, start),
    (jint)offsetof(blk_search_options, end),
};
static const jint layout_blk_search[] = {
    (jint)sizeof(blk_search),
    (jint)offsetof(blk_search, inside),
};
static const jint layout_blk_match[] = {
    (jint)sizeof(blk_match),
    (jint)offsetof(blk_match, start),
    (jint)offsetof(blk_match, end),
};
static const jint layout_blk_grammar[] = {
    (jint)sizeof(blk_grammar),
    (jint)offsetof(blk_grammar, size),
    (jint)offsetof(blk_grammar, numbers_count),
    (jint)offsetof(blk_grammar, numbers),
    (jint)offsetof(blk_grammar, text),
    (jint)offsetof(blk_grammar, text_bytes),
};
static const jint layout_blk_token[] = {
    (jint)sizeof(blk_token),
    (jint)offsetof(blk_token, start),
    (jint)offsetof(blk_token, type),
    (jint)offsetof(blk_token, language),
};
static const jint layout_blk_line_colours[] = {
    (jint)sizeof(blk_line_colours),
    (jint)offsetof(blk_line_colours, size),
    (jint)offsetof(blk_line_colours, state),
    (jint)offsetof(blk_line_colours, text_bytes),
    (jint)offsetof(blk_line_colours, text),
    (jint)offsetof(blk_line_colours, tokens),
    (jint)offsetof(blk_line_colours, tokens_max),
    (jint)offsetof(blk_line_colours, tokens_count),
    (jint)offsetof(blk_line_colours, outcome),
    (jint)offsetof(blk_line_colours, is_cut),
};
static const jint layout_blk_author[] = {
    (jint)sizeof(blk_author),
    (jint)offsetof(blk_author, size),
    (jint)offsetof(blk_author, reserved),
    (jint)offsetof(blk_author, context),
    (jint)offsetof(blk_author, fits),
    (jint)offsetof(blk_author, change),
    (jint)offsetof(blk_author, undo),
};
static const jint layout_blk_selection[] = {
    (jint)sizeof(blk_selection),
    (jint)offsetof(blk_selection, anchor),
    (jint)offsetof(blk_selection, cursor),
};
static const jint layout_blk_editor_settings[] = {
    (jint)sizeof(blk_editor_settings),
    (jint)offsetof(blk_editor_settings, size),
    (jint)offsetof(blk_editor_settings, flags),
    (jint)offsetof(blk_editor_settings, tab_size),
    (jint)offsetof(blk_editor_settings, indent_size),
    (jint)offsetof(blk_editor_settings, cursors_limit),
    (jint)offsetof(blk_editor_settings, page_size),
    (jint)offsetof(blk_editor_settings, auto_indent),
    (jint)offsetof(blk_editor_settings, close_brackets),
    (jint)offsetof(blk_editor_settings, close_quotes),
    (jint)offsetof(blk_editor_settings, close_comments),
    (jint)offsetof(blk_editor_settings, overtype_closed),
    (jint)offsetof(blk_editor_settings, delete_closed),
    (jint)offsetof(blk_editor_settings, surround),
    (jint)offsetof(blk_editor_settings, multi_paste),
    (jint)offsetof(blk_editor_settings, match_mode),
    (jint)offsetof(blk_editor_settings, reserved),
    (jint)offsetof(blk_editor_settings, word_separators_bytes),
    (jint)offsetof(blk_editor_settings, word_separators),
    (jint)offsetof(blk_editor_settings, compare),
    (jint)offsetof(blk_editor_settings, compare_context),
};
static const jint layout_blk_editor_options[] = {
    (jint)sizeof(blk_editor_options),
    (jint)offsetof(blk_editor_options, size),
    (jint)offsetof(blk_editor_options, cursors_max),
    (jint)offsetof(blk_editor_options, allocator),
    (jint)offsetof(blk_editor_options, document),
    (jint)offsetof(blk_editor_options, edits_max),
    (jint)offsetof(blk_editor_options, text_bytes_max),
    (jint)offsetof(blk_editor_options, undo_groups_max),
    (jint)offsetof(blk_editor_options, undo_selections_max),
    (jint)offsetof(blk_editor_options, line_bytes_max),
    (jint)offsetof(blk_editor_options, closed_max),
    (jint)offsetof(blk_editor_options, compose_bytes_max),
    (jint)offsetof(blk_editor_options, sort_lines_max),
    (jint)offsetof(blk_editor_options, cursor_undo_selections_max),
    (jint)offsetof(blk_editor_options, find_bytes_max),
    (jint)offsetof(blk_editor_options, snippet_markers_max),
    (jint)offsetof(blk_editor_options, snippet_bytes_max),
    (jint)offsetof(blk_editor_options, snippet_edits_max),
    (jint)offsetof(blk_editor_options, linked_ranges_max),
    (jint)offsetof(blk_editor_options, settings),
};
static const jint layout_blk_find[] = {
    (jint)sizeof(blk_find),
    (jint)offsetof(blk_find, size),
    (jint)offsetof(blk_find, fields),
    (jint)offsetof(blk_find, text_bytes),
    (jint)offsetof(blk_find, text),
    (jint)offsetof(blk_find, is_revealed),
    (jint)offsetof(blk_find, is_regex),
    (jint)offsetof(blk_find, is_whole_word),
    (jint)offsetof(blk_find, is_matching_case),
};
static const jint layout_blk_range[] = {
    (jint)sizeof(blk_range),
    (jint)offsetof(blk_range, start),
    (jint)offsetof(blk_range, end),
};
static const jint layout_blk_line_range[] = {
    (jint)sizeof(blk_line_range),
    (jint)offsetof(blk_line_range, start),
    (jint)offsetof(blk_line_range, end),
};
static const jint layout_blk_block_indent[] = {
    (jint)sizeof(blk_block_indent),
    (jint)offsetof(blk_block_indent, inside),
    (jint)offsetof(blk_block_indent, after),
};
static const jint layout_blk_copied[] = {
    (jint)sizeof(blk_copied),
    (jint)offsetof(blk_copied, start),
    (jint)offsetof(blk_copied, end),
    (jint)offsetof(blk_copied, is_line),
    (jint)offsetof(blk_copied, reserved),
};
static const jint layout_blk_editor_answer[] = {
    (jint)sizeof(blk_editor_answer),
    (jint)offsetof(blk_editor_answer, size),
    (jint)offsetof(blk_editor_answer, cursors_left_out),
    (jint)offsetof(blk_editor_answer, missing_bytes),
    (jint)offsetof(blk_editor_answer, undo_forgotten),
    (jint)offsetof(blk_editor_answer, is_almost_full),
    (jint)offsetof(blk_editor_answer, line_needed),
    (jint)offsetof(blk_editor_answer, is_open),
    (jint)offsetof(blk_editor_answer, is_showing_find_options),
    (jint)offsetof(blk_editor_answer, text_done),
    (jint)offsetof(blk_editor_answer, transforms_left_out),
    (jint)offsetof(blk_editor_answer, reserved),
    (jint)offsetof(blk_editor_answer, is_edited),
    (jint)offsetof(blk_editor_answer, limit_full),
};
static const jint layout_blk_piece[] = {
    (jint)sizeof(blk_piece),
    (jint)offsetof(blk_piece, text),
    (jint)offsetof(blk_piece, text_bytes),
};
static const jint layout_blk_editor_command[] = {
    (jint)sizeof(blk_editor_command),
    (jint)offsetof(blk_editor_command, size),
    (jint)offsetof(blk_editor_command, kind),
    (jint)offsetof(blk_editor_command, flags),
    (jint)offsetof(blk_editor_command, count),
    (jint)offsetof(blk_editor_command, place),
    (jint)offsetof(blk_editor_command, from),
    (jint)offsetof(blk_editor_command, text_bytes),
    (jint)offsetof(blk_editor_command, visible),
    (jint)offsetof(blk_editor_command, way),
    (jint)offsetof(blk_editor_command, texts_count),
    (jint)offsetof(blk_editor_command, units_before),
    (jint)offsetof(blk_editor_command, units_after),
    (jint)offsetof(blk_editor_command, units_moved),
    (jint)offsetof(blk_editor_command, aside),
    (jint)offsetof(blk_editor_command, reserved),
    (jint)offsetof(blk_editor_command, text),
    (jint)offsetof(blk_editor_command, texts),
};
static const jint layout_blk_snippet_edit[] = {
    (jint)sizeof(blk_snippet_edit),
    (jint)offsetof(blk_snippet_edit, start),
    (jint)offsetof(blk_snippet_edit, end),
    (jint)offsetof(blk_snippet_edit, text),
    (jint)offsetof(blk_snippet_edit, blanks),
    (jint)offsetof(blk_snippet_edit, reserved),
};
static const jint layout_blk_snippet[] = {
    (jint)sizeof(blk_snippet),
    (jint)offsetof(blk_snippet, size),
    (jint)offsetof(blk_snippet, flags),
    (jint)offsetof(blk_snippet, text),
    (jint)offsetof(blk_snippet, edits),
    (jint)offsetof(blk_snippet, edits_count),
    (jint)offsetof(blk_snippet, units_before),
    (jint)offsetof(blk_snippet, units_after),
    (jint)offsetof(blk_snippet, offset_minutes),
    (jint)offsetof(blk_snippet, time_ms),
    (jint)offsetof(blk_snippet, random_first),
    (jint)offsetof(blk_snippet, random_second),
    (jint)offsetof(blk_snippet, path),
    (jint)offsetof(blk_snippet, relative_path),
    (jint)offsetof(blk_snippet, workspace_name),
    (jint)offsetof(blk_snippet, workspace_folder),
    (jint)offsetof(blk_snippet, clipboard),
    (jint)offsetof(blk_snippet, timezone),
};
static const jint layout_blk_snippet_state[] = {
    (jint)sizeof(blk_snippet_state),
    (jint)offsetof(blk_snippet_state, size),
    (jint)offsetof(blk_snippet_state, is_open),
    (jint)offsetof(blk_snippet_state, has_previous),
    (jint)offsetof(blk_snippet_state, has_next),
    (jint)offsetof(blk_snippet_state, options_count),
    (jint)offsetof(blk_snippet_state, reserved),
    (jint)offsetof(blk_snippet_state, choice_start),
    (jint)offsetof(blk_snippet_state, choice_end),
};
static const jint layout_blk_document_colours_options[] = {
    (jint)sizeof(blk_document_colours_options),
    (jint)offsetof(blk_document_colours_options, size),
    (jint)offsetof(blk_document_colours_options, lines_max),
    (jint)offsetof(blk_document_colours_options, command_lines),
    (jint)offsetof(blk_document_colours_options, language),
    (jint)offsetof(blk_document_colours_options, allocator),
    (jint)offsetof(blk_document_colours_options, languages),
    (jint)offsetof(blk_document_colours_options, document),
};
static const jint layout_blk_document_colours_info[] = {
    (jint)sizeof(blk_document_colours_info),
    (jint)offsetof(blk_document_colours_info, size),
    (jint)offsetof(blk_document_colours_info, lines_known),
    (jint)offsetof(blk_document_colours_info, lines_max),
    (jint)offsetof(blk_document_colours_info, is_full),
};
static const jint layout_blk_document_brackets_options[] = {
    (jint)sizeof(blk_document_brackets_options),
    (jint)offsetof(blk_document_brackets_options, size),
    (jint)offsetof(blk_document_brackets_options, brackets_max),
    (jint)offsetof(blk_document_brackets_options, allocator),
    (jint)offsetof(blk_document_brackets_options, colours),
    (jint)offsetof(blk_document_brackets_options, languages),
    (jint)offsetof(blk_document_brackets_options, document),
    (jint)offsetof(blk_document_brackets_options, language),
    (jint)offsetof(blk_document_brackets_options, reserved),
};
static const jint layout_blk_document_brackets_info[] = {
    (jint)sizeof(blk_document_brackets_info),
    (jint)offsetof(blk_document_brackets_info, size),
    (jint)offsetof(blk_document_brackets_info, lines_known),
    (jint)offsetof(blk_document_brackets_info, version),
    (jint)offsetof(blk_document_brackets_info, is_full),
    (jint)offsetof(blk_document_brackets_info, reserved),
};
static const jint layout_blk_bracket_pair[] = {
    (jint)sizeof(blk_bracket_pair),
    (jint)offsetof(blk_bracket_pair, open),
    (jint)offsetof(blk_bracket_pair, close),
    (jint)offsetof(blk_bracket_pair, end),
    (jint)offsetof(blk_bracket_pair, level),
    (jint)offsetof(blk_bracket_pair, level_same),
    (jint)offsetof(blk_bracket_pair, is_closed),
    (jint)offsetof(blk_bracket_pair, reserved),
};
static const jint layout_blk_code_token[] = {
    (jint)sizeof(blk_code_token),
    (jint)offsetof(blk_code_token, start),
    (jint)offsetof(blk_code_token, language),
    (jint)offsetof(blk_code_token, kind),
    (jint)offsetof(blk_code_token, type),
    (jint)offsetof(blk_code_token, has_brackets),
};
static const jint layout_blk_code_inserted[] = {
    (jint)sizeof(blk_code_inserted),
    (jint)offsetof(blk_code_inserted, line),
    (jint)offsetof(blk_code_inserted, column),
    (jint)offsetof(blk_code_inserted, letter),
    (jint)offsetof(blk_code_inserted, kind),
};
static const jint layout_blk_code_tokens[] = {
    (jint)sizeof(blk_code_tokens),
    (jint)offsetof(blk_code_tokens, size),
    (jint)offsetof(blk_code_tokens, lines_count),
    (jint)offsetof(blk_code_tokens, version),
    (jint)offsetof(blk_code_tokens, tokens),
    (jint)offsetof(blk_code_tokens, line_first),
    (jint)offsetof(blk_code_tokens, inserted),
    (jint)offsetof(blk_code_tokens, tokens_count),
    (jint)offsetof(blk_code_tokens, inserted_count),
};
static const jint layout_blk_code_need[] = {
    (jint)sizeof(blk_code_need),
    (jint)offsetof(blk_code_need, size),
    (jint)offsetof(blk_code_need, line),
    (jint)offsetof(blk_code_need, column),
    (jint)offsetof(blk_code_need, letter),
};
static const jint layout_blk_mark[] = {
    (jint)sizeof(blk_mark),
    (jint)offsetof(blk_mark, index),
    (jint)offsetof(blk_mark, age),
};
static const jint layout_blk_given_token[] = {
    (jint)sizeof(blk_given_token),
    (jint)offsetof(blk_given_token, start),
    (jint)offsetof(blk_given_token, end),
    (jint)offsetof(blk_given_token, value),
};
static const jint layout_blk_given_answer[] = {
    (jint)sizeof(blk_given_answer),
    (jint)offsetof(blk_given_answer, size),
    (jint)offsetof(blk_given_answer, count),
    (jint)offsetof(blk_given_answer, version),
    (jint)offsetof(blk_given_answer, start),
    (jint)offsetof(blk_given_answer, end),
    (jint)offsetof(blk_given_answer, tokens),
};
static const jint layout_blk_server_tokens[] = {
    (jint)sizeof(blk_server_tokens),
    (jint)offsetof(blk_server_tokens, size),
    (jint)offsetof(blk_server_tokens, encoding),
    (jint)offsetof(blk_server_tokens, numbers),
    (jint)offsetof(blk_server_tokens, count),
    (jint)offsetof(blk_server_tokens, reserved),
    (jint)offsetof(blk_server_tokens, value_of),
    (jint)offsetof(blk_server_tokens, context),
};
static const jint layout_blk_server_edit[] = {
    (jint)sizeof(blk_server_edit),
    (jint)offsetof(blk_server_edit, start),
    (jint)offsetof(blk_server_edit, removed),
    (jint)offsetof(blk_server_edit, numbers),
    (jint)offsetof(blk_server_edit, count),
    (jint)offsetof(blk_server_edit, reserved),
};
static const jint layout_blk_server_change[] = {
    (jint)sizeof(blk_server_change),
    (jint)offsetof(blk_server_change, size),
    (jint)offsetof(blk_server_change, count),
    (jint)offsetof(blk_server_change, numbers),
    (jint)offsetof(blk_server_change, edits),
    (jint)offsetof(blk_server_change, edits_count),
    (jint)offsetof(blk_server_change, reserved),
};
static const jint layout_blk_decoration[] = {
    (jint)sizeof(blk_decoration),
    (jint)offsetof(blk_decoration, look),
    (jint)offsetof(blk_decoration, owner),
    (jint)offsetof(blk_decoration, order),
    (jint)offsetof(blk_decoration, paint),
    (jint)offsetof(blk_decoration, flags),
    (jint)offsetof(blk_decoration, lane),
};
static const jint layout_blk_decoration_options[] = {
    (jint)sizeof(blk_decoration_options),
    (jint)offsetof(blk_decoration_options, size),
    (jint)offsetof(blk_decoration_options, marks),
    (jint)offsetof(blk_decoration_options, start),
    (jint)offsetof(blk_decoration_options, end),
    (jint)offsetof(blk_decoration_options, decoration),
};
static const jint layout_blk_decoration_found[] = {
    (jint)sizeof(blk_decoration_found),
    (jint)offsetof(blk_decoration_found, mark),
    (jint)offsetof(blk_decoration_found, start),
    (jint)offsetof(blk_decoration_found, end),
    (jint)offsetof(blk_decoration_found, decoration),
};
static const jint layout_blk_view_settings[] = {
    (jint)sizeof(blk_view_settings),
    (jint)offsetof(blk_view_settings, size),
    (jint)offsetof(blk_view_settings, flags),
    (jint)offsetof(blk_view_settings, width),
    (jint)offsetof(blk_view_settings, height),
    (jint)offsetof(blk_view_settings, row_height),
    (jint)offsetof(blk_view_settings, units),
    (jint)offsetof(blk_view_settings, narrow),
    (jint)offsetof(blk_view_settings, wide),
    (jint)offsetof(blk_view_settings, control),
    (jint)offsetof(blk_view_settings, wrap),
    (jint)offsetof(blk_view_settings, wrap_override_first),
    (jint)offsetof(blk_view_settings, wrap_override_last),
    (jint)offsetof(blk_view_settings, wrap_column),
    (jint)offsetof(blk_view_settings, wrap_indent),
    (jint)offsetof(blk_view_settings, space_top),
    (jint)offsetof(blk_view_settings, space_bottom),
    (jint)offsetof(blk_view_settings, bar_width),
    (jint)offsetof(blk_view_settings, bar_height),
    (jint)offsetof(blk_view_settings, columns_after),
    (jint)offsetof(blk_view_settings, rows_around),
    (jint)offsetof(blk_view_settings, reveal_left),
    (jint)offsetof(blk_view_settings, reveal_right),
    (jint)offsetof(blk_view_settings, whitespace),
    (jint)offsetof(blk_view_settings, row_bytes_max),
    (jint)offsetof(blk_view_settings, colour_lines),
    (jint)offsetof(blk_view_settings, owner),
    (jint)offsetof(blk_view_settings, break_before),
    (jint)offsetof(blk_view_settings, break_after),
    (jint)offsetof(blk_view_settings, direction),
    (jint)offsetof(blk_view_settings, reserved),
};
static const jint layout_blk_view_options[] = {
    (jint)sizeof(blk_view_options),
    (jint)offsetof(blk_view_options, size),
    (jint)offsetof(blk_view_options, spans_max),
    (jint)offsetof(blk_view_options, zones_max),
    (jint)offsetof(blk_view_options, tall_max),
    (jint)offsetof(blk_view_options, hints_max),
    (jint)offsetof(blk_view_options, hint_bytes_max),
    (jint)offsetof(blk_view_options, letters_max),
    (jint)offsetof(blk_view_options, rows_max),
    (jint)offsetof(blk_view_options, text_bytes_max),
    (jint)offsetof(blk_view_options, row_bytes_max),
    (jint)offsetof(blk_view_options, pieces_max),
    (jint)offsetof(blk_view_options, tokens_max),
    (jint)offsetof(blk_view_options, decorations_max),
    (jint)offsetof(blk_view_options, selections_max),
    (jint)offsetof(blk_view_options, guides_max),
    (jint)offsetof(blk_view_options, reserved),
    (jint)offsetof(blk_view_options, allocator),
    (jint)offsetof(blk_view_options, editor),
    (jint)offsetof(blk_view_options, settings),
    (jint)offsetof(blk_view_options, bidi_bytes_max),
    (jint)offsetof(blk_view_options, reserved_more),
};
static const jint layout_blk_bracket_looks[] = {
    (jint)sizeof(blk_bracket_looks),
    (jint)offsetof(blk_bracket_looks, size),
    (jint)offsetof(blk_bracket_looks, shows),
    (jint)offsetof(blk_bracket_looks, match),
    (jint)offsetof(blk_bracket_looks, look_first),
    (jint)offsetof(blk_bracket_looks, looks_count),
    (jint)offsetof(blk_bracket_looks, look_unexpected),
    (jint)offsetof(blk_bracket_looks, order),
    (jint)offsetof(blk_bracket_looks, is_by_kind),
};
static const jint layout_blk_view_info[] = {
    (jint)sizeof(blk_view_info),
    (jint)offsetof(blk_view_info, size),
    (jint)offsetof(blk_view_info, rows_count),
    (jint)offsetof(blk_view_info, height),
    (jint)offsetof(blk_view_info, scroll_top),
    (jint)offsetof(blk_view_info, width),
    (jint)offsetof(blk_view_info, scroll_left),
    (jint)offsetof(blk_view_info, columns_seen),
    (jint)offsetof(blk_view_info, wrap_column),
    (jint)offsetof(blk_view_info, is_wrapping_at_width),
    (jint)offsetof(blk_view_info, page_size),
    (jint)offsetof(blk_view_info, zones_width),
    (jint)offsetof(blk_view_info, rows_seen),
};
static const jint layout_blk_guide[] = {
    (jint)sizeof(blk_guide),
    (jint)offsetof(blk_guide, row),
    (jint)offsetof(blk_guide, kind),
    (jint)offsetof(blk_guide, level),
    (jint)offsetof(blk_guide, is_active),
    (jint)offsetof(blk_guide, x),
    (jint)offsetof(blk_guide, width),
};
static const jint layout_blk_guides[] = {
    (jint)sizeof(blk_guides),
    (jint)offsetof(blk_guides, size),
    (jint)offsetof(blk_guides, flags),
    (jint)offsetof(blk_guides, row_first),
    (jint)offsetof(blk_guides, rows_count),
    (jint)offsetof(blk_guides, guides),
    (jint)offsetof(blk_guides, guides_max),
    (jint)offsetof(blk_guides, guides_count),
    (jint)offsetof(blk_guides, has_more),
    (jint)offsetof(blk_guides, is_guess),
};
static const jint layout_blk_letter_width[] = {
    (jint)sizeof(blk_letter_width),
    (jint)offsetof(blk_letter_width, text),
    (jint)offsetof(blk_letter_width, text_bytes),
    (jint)offsetof(blk_letter_width, font),
    (jint)offsetof(blk_letter_width, width),
    (jint)offsetof(blk_letter_width, reserved),
};
static const jint layout_blk_hint[] = {
    (jint)sizeof(blk_hint),
    (jint)offsetof(blk_hint, size),
    (jint)offsetof(blk_hint, marks),
    (jint)offsetof(blk_hint, start),
    (jint)offsetof(blk_hint, end),
    (jint)offsetof(blk_hint, is_after),
    (jint)offsetof(blk_hint, stops),
    (jint)offsetof(blk_hint, look),
    (jint)offsetof(blk_hint, width),
    (jint)offsetof(blk_hint, text),
};
static const jint layout_blk_zone[] = {
    (jint)sizeof(blk_zone),
    (jint)offsetof(blk_zone, size),
    (jint)offsetof(blk_zone, flags),
    (jint)offsetof(blk_zone, place),
    (jint)offsetof(blk_zone, height),
    (jint)offsetof(blk_zone, min_width),
    (jint)offsetof(blk_zone, ordinal),
    (jint)offsetof(blk_zone, look),
};
static const jint layout_blk_view_hit[] = {
    (jint)sizeof(blk_view_hit),
    (jint)offsetof(blk_view_hit, size),
    (jint)offsetof(blk_view_hit, aside),
    (jint)offsetof(blk_view_hit, place),
    (jint)offsetof(blk_view_hit, visible),
    (jint)offsetof(blk_view_hit, row),
    (jint)offsetof(blk_view_hit, line),
    (jint)offsetof(blk_view_hit, is_past_row),
    (jint)offsetof(blk_view_hit, is_past_end),
    (jint)offsetof(blk_view_hit, is_in_zone),
    (jint)offsetof(blk_view_hit, zone),
};
static const jint layout_blk_view_box[] = {
    (jint)sizeof(blk_view_box),
    (jint)offsetof(blk_view_box, size),
    (jint)offsetof(blk_view_box, left),
    (jint)offsetof(blk_view_box, top),
    (jint)offsetof(blk_view_box, height),
    (jint)offsetof(blk_view_box, row),
    (jint)offsetof(blk_view_box, flags),
    (jint)offsetof(blk_view_box, reserved),
};
static const jint layout_blk_reader_page[] = {
    (jint)sizeof(blk_reader_page),
    (jint)offsetof(blk_reader_page, size),
    (jint)offsetof(blk_reader_page, rows_before),
    (jint)offsetof(blk_reader_page, start),
    (jint)offsetof(blk_reader_page, end),
    (jint)offsetof(blk_reader_page, selection),
    (jint)offsetof(blk_reader_page, skipped_start),
    (jint)offsetof(blk_reader_page, skipped_end),
    (jint)offsetof(blk_reader_page, is_last_line_empty),
    (jint)offsetof(blk_reader_page, reserved),
};
static const jint layout_blk_row_range[] = {
    (jint)sizeof(blk_row_range),
    (jint)offsetof(blk_row_range, start),
    (jint)offsetof(blk_row_range, end),
};
static const jint layout_blk_frame_row[] = {
    (jint)sizeof(blk_frame_row),
    (jint)offsetof(blk_frame_row, stamp),
    (jint)offsetof(blk_frame_row, top),
    (jint)offsetof(blk_frame_row, height),
    (jint)offsetof(blk_frame_row, row),
    (jint)offsetof(blk_frame_row, line),
    (jint)offsetof(blk_frame_row, row_in_line),
    (jint)offsetof(blk_frame_row, start_width),
    (jint)offsetof(blk_frame_row, width_before),
    (jint)offsetof(blk_frame_row, width),
    (jint)offsetof(blk_frame_row, text),
    (jint)offsetof(blk_frame_row, bytes),
    (jint)offsetof(blk_frame_row, pieces),
    (jint)offsetof(blk_frame_row, pieces_count),
    (jint)offsetof(blk_frame_row, decorations),
    (jint)offsetof(blk_frame_row, decorations_count),
    (jint)offsetof(blk_frame_row, flags),
    (jint)offsetof(blk_frame_row, reserved),
};
static const jint layout_blk_row_piece[] = {
    (jint)sizeof(blk_row_piece),
    (jint)offsetof(blk_row_piece, range),
    (jint)offsetof(blk_row_piece, token),
    (jint)offsetof(blk_row_piece, flags),
    (jint)offsetof(blk_row_piece, looks),
    (jint)offsetof(blk_row_piece, looks_count),
    (jint)offsetof(blk_row_piece, given),
};
static const jint layout_blk_row_decoration[] = {
    (jint)sizeof(blk_row_decoration),
    (jint)offsetof(blk_row_decoration, range),
    (jint)offsetof(blk_row_decoration, decoration),
    (jint)offsetof(blk_row_decoration, row_flags),
};
static const jint layout_blk_frame_zone[] = {
    (jint)sizeof(blk_frame_zone),
    (jint)offsetof(blk_frame_zone, zone),
    (jint)offsetof(blk_frame_zone, look),
    (jint)offsetof(blk_frame_zone, height),
    (jint)offsetof(blk_frame_zone, top),
};
static const jint layout_blk_frame_selection[] = {
    (jint)sizeof(blk_frame_selection),
    (jint)offsetof(blk_frame_selection, selection),
    (jint)offsetof(blk_frame_selection, row),
    (jint)offsetof(blk_frame_selection, range),
    (jint)offsetof(blk_frame_selection, row_flags),
};
static const jint layout_blk_frame_cursor[] = {
    (jint)sizeof(blk_frame_cursor),
    (jint)offsetof(blk_frame_cursor, selection),
    (jint)offsetof(blk_frame_cursor, row),
    (jint)offsetof(blk_frame_cursor, at),
};
static const jint layout_blk_frame[] = {
    (jint)sizeof(blk_frame),
    (jint)offsetof(blk_frame, size),
    (jint)offsetof(blk_frame, left_out),
    (jint)offsetof(blk_frame, scroll_top),
    (jint)offsetof(blk_frame, scroll_left),
    (jint)offsetof(blk_frame, is_late),
    (jint)offsetof(blk_frame, rows_count),
    (jint)offsetof(blk_frame, text_bytes),
    (jint)offsetof(blk_frame, pieces_count),
    (jint)offsetof(blk_frame, looks_count),
    (jint)offsetof(blk_frame, decorations_count),
    (jint)offsetof(blk_frame, zones_count),
    (jint)offsetof(blk_frame, selections_count),
    (jint)offsetof(blk_frame, cursors_count),
    (jint)offsetof(blk_frame, rows),
    (jint)offsetof(blk_frame, text),
    (jint)offsetof(blk_frame, pieces),
    (jint)offsetof(blk_frame, looks),
    (jint)offsetof(blk_frame, decorations),
    (jint)offsetof(blk_frame, zones),
    (jint)offsetof(blk_frame, selections),
    (jint)offsetof(blk_frame, cursors),
    (jint)offsetof(blk_frame, widths_left_out),
    (jint)offsetof(blk_frame, reserved),
};
static const jint layout_blk_row_letter[] = {
    (jint)sizeof(blk_row_letter),
    (jint)offsetof(blk_row_letter, range),
    (jint)offsetof(blk_row_letter, left),
    (jint)offsetof(blk_row_letter, right),
};
static const jint layout_blk_row_run[] = {
    (jint)sizeof(blk_row_run),
    (jint)offsetof(blk_row_run, range),
    (jint)offsetof(blk_row_run, left),
    (jint)offsetof(blk_row_run, right),
    (jint)offsetof(blk_row_run, level),
    (jint)offsetof(blk_row_run, reserved),
};
static const jint layout_blk_row_box[] = {
    (jint)sizeof(blk_row_box),
    (jint)offsetof(blk_row_box, left),
    (jint)offsetof(blk_row_box, right),
};
static const jint layout_blk_ruler_part[] = {
    (jint)sizeof(blk_ruler_part),
    (jint)offsetof(blk_ruler_part, from),
    (jint)offsetof(blk_ruler_part, to),
};
static const jint layout_blk_ruler_mark[] = {
    (jint)sizeof(blk_ruler_mark),
    (jint)offsetof(blk_ruler_mark, part),
    (jint)offsetof(blk_ruler_mark, look),
    (jint)offsetof(blk_ruler_mark, order),
    (jint)offsetof(blk_ruler_mark, lane),
};
static const jint layout_blk_finding_looks[] = {
    (jint)sizeof(blk_finding_looks),
    (jint)offsetof(blk_finding_looks, match),
    (jint)offsetof(blk_finding_looks, current),
    (jint)offsetof(blk_finding_looks, current_line),
    (jint)offsetof(blk_finding_looks, scope),
};
static const jint layout_blk_finding_options[] = {
    (jint)sizeof(blk_finding_options),
    (jint)offsetof(blk_finding_options, size),
    (jint)offsetof(blk_finding_options, text_bytes_max),
    (jint)offsetof(blk_finding_options, allocator),
    (jint)offsetof(blk_finding_options, matches_max),
    (jint)offsetof(blk_finding_options, shown_max),
    (jint)offsetof(blk_finding_options, scopes_max),
    (jint)offsetof(blk_finding_options, edits_max),
    (jint)offsetof(blk_finding_options, written_bytes_max),
    (jint)offsetof(blk_finding_options, selections_max),
    (jint)offsetof(blk_finding_options, looks),
};
static const jint layout_blk_finding_asked[] = {
    (jint)sizeof(blk_finding_asked),
    (jint)offsetof(blk_finding_asked, size),
    (jint)offsetof(blk_finding_asked, flags),
    (jint)offsetof(blk_finding_asked, text),
    (jint)offsetof(blk_finding_asked, replacement),
};
static const jint layout_blk_finding_state[] = {
    (jint)sizeof(blk_finding_state),
    (jint)offsetof(blk_finding_state, size),
    (jint)offsetof(blk_finding_state, flags),
    (jint)offsetof(blk_finding_state, count),
    (jint)offsetof(blk_finding_state, at),
    (jint)offsetof(blk_finding_state, pattern),
    (jint)offsetof(blk_finding_state, lines_left),
    (jint)offsetof(blk_finding_state, left_out),
    (jint)offsetof(blk_finding_state, result),
    (jint)offsetof(blk_finding_state, missing_bytes),
    (jint)offsetof(blk_finding_state, undo_forgotten),
    (jint)offsetof(blk_finding_state, reserved),
};
static const jint layout_blk_document_indents_options[] = {
    (jint)sizeof(blk_document_indents_options),
    (jint)offsetof(blk_document_indents_options, size),
    (jint)offsetof(blk_document_indents_options, lines_max),
    (jint)offsetof(blk_document_indents_options, line_bytes_max),
    (jint)offsetof(blk_document_indents_options, language),
    (jint)offsetof(blk_document_indents_options, allocator),
    (jint)offsetof(blk_document_indents_options, document),
    (jint)offsetof(blk_document_indents_options, languages),
    (jint)offsetof(blk_document_indents_options, reserved),
};
static const jint layout_blk_document_indents_info[] = {
    (jint)sizeof(blk_document_indents_info),
    (jint)offsetof(blk_document_indents_info, size),
    (jint)offsetof(blk_document_indents_info, lines_known),
    (jint)offsetof(blk_document_indents_info, lines_max),
    (jint)offsetof(blk_document_indents_info, is_full),
};
static const jint layout_blk_folds_options[] = {
    (jint)sizeof(blk_folds_options),
    (jint)offsetof(blk_folds_options, size),
    (jint)offsetof(blk_folds_options, flags),
    (jint)offsetof(blk_folds_options, limit),
    (jint)offsetof(blk_folds_options, limit_max),
    (jint)offsetof(blk_folds_options, kept_max),
    (jint)offsetof(blk_folds_options, reserved),
    (jint)offsetof(blk_folds_options, allocator),
    (jint)offsetof(blk_folds_options, editor),
};
static const jint layout_blk_fold_given[] = {
    (jint)sizeof(blk_fold_given),
    (jint)offsetof(blk_fold_given, start_line),
    (jint)offsetof(blk_fold_given, end_line),
    (jint)offsetof(blk_fold_given, reserved),
    (jint)offsetof(blk_fold_given, kind),
};
static const jint layout_blk_folds_command[] = {
    (jint)sizeof(blk_folds_command),
    (jint)offsetof(blk_folds_command, size),
    (jint)offsetof(blk_folds_command, kind),
    (jint)offsetof(blk_folds_command, levels),
    (jint)offsetof(blk_folds_command, lines_count),
    (jint)offsetof(blk_folds_command, lines),
};
static const jint layout_blk_folds_press[] = {
    (jint)sizeof(blk_folds_press),
    (jint)offsetof(blk_folds_press, size),
    (jint)offsetof(blk_folds_press, line),
    (jint)offsetof(blk_folds_press, where),
    (jint)offsetof(blk_folds_press, is_around),
    (jint)offsetof(blk_folds_press, is_recursive),
};
static const jint layout_blk_folds_info[] = {
    (jint)sizeof(blk_folds_info),
    (jint)offsetof(blk_folds_info, size),
    (jint)offsetof(blk_folds_info, count),
    (jint)offsetof(blk_folds_info, found),
    (jint)offsetof(blk_folds_info, left_out),
    (jint)offsetof(blk_folds_info, hidden_left_out),
    (jint)offsetof(blk_folds_info, is_stale),
    (jint)offsetof(blk_folds_info, has_folded_imports),
    (jint)offsetof(blk_folds_info, reserved),
    (jint)offsetof(blk_folds_info, version),
};
static const jint layout_blk_fold[] = {
    (jint)sizeof(blk_fold),
    (jint)offsetof(blk_fold, start_line),
    (jint)offsetof(blk_fold, end_line),
    (jint)offsetof(blk_fold, kind),
    (jint)offsetof(blk_fold, source),
    (jint)offsetof(blk_fold, is_collapsed),
};
static const jint layout_blk_fold_saved[] = {
    (jint)sizeof(blk_fold_saved),
    (jint)offsetof(blk_fold_saved, start_line),
    (jint)offsetof(blk_fold_saved, end_line),
    (jint)offsetof(blk_fold_saved, checksum),
    (jint)offsetof(blk_fold_saved, source),
    (jint)offsetof(blk_fold_saved, is_collapsed),
};
static const jint layout_blk_unit_range[] = {
    (jint)sizeof(blk_unit_range),
    (jint)offsetof(blk_unit_range, line),
    (jint)offsetof(blk_unit_range, start),
    (jint)offsetof(blk_unit_range, line_end),
    (jint)offsetof(blk_unit_range, end),
};
static const jint layout_blk_unit_edit[] = {
    (jint)sizeof(blk_unit_edit),
    (jint)offsetof(blk_unit_edit, range),
    (jint)offsetof(blk_unit_edit, text),
};
static const jint layout_blk_picks_options[] = {
    (jint)sizeof(blk_picks_options),
    (jint)offsetof(blk_picks_options, size),
    (jint)offsetof(blk_picks_options, picks_max),
    (jint)offsetof(blk_picks_options, text_bytes_max),
    (jint)offsetof(blk_picks_options, selection),
    (jint)offsetof(blk_picks_options, allocator),
    (jint)offsetof(blk_picks_options, reserved),
};
static const jint layout_blk_pick[] = {
    (jint)sizeof(blk_pick),
    (jint)offsetof(blk_pick, key),
    (jint)offsetof(blk_pick, insert),
    (jint)offsetof(blk_pick, kind),
    (jint)offsetof(blk_pick, reserved),
};
static const jint layout_blk_completion_settings[] = {
    (jint)sizeof(blk_completion_settings),
    (jint)offsetof(blk_completion_settings, size),
    (jint)offsetof(blk_completion_settings, flags),
    (jint)offsetof(blk_completion_settings, quick_plain),
    (jint)offsetof(blk_completion_settings, quick_comments),
    (jint)offsetof(blk_completion_settings, quick_strings),
    (jint)offsetof(blk_completion_settings, snippets),
    (jint)offsetof(blk_completion_settings, focus),
    (jint)offsetof(blk_completion_settings, enter),
    (jint)offsetof(blk_completion_settings, hidden_kinds),
    (jint)offsetof(blk_completion_settings, reserved),
};
static const jint layout_blk_completion_options[] = {
    (jint)sizeof(blk_completion_options),
    (jint)offsetof(blk_completion_options, size),
    (jint)offsetof(blk_completion_options, items_max),
    (jint)offsetof(blk_completion_options, text_bytes_max),
    (jint)offsetof(blk_completion_options, near_max),
    (jint)offsetof(blk_completion_options, insert_bytes_max),
    (jint)offsetof(blk_completion_options, edits_max),
    (jint)offsetof(blk_completion_options, typed_bytes_max),
    (jint)offsetof(blk_completion_options, letters_max),
    (jint)offsetof(blk_completion_options, allocator),
    (jint)offsetof(blk_completion_options, editor),
    (jint)offsetof(blk_completion_options, picks),
    (jint)offsetof(blk_completion_options, settings),
};
static const jint layout_blk_completion_state[] = {
    (jint)sizeof(blk_completion_state),
    (jint)offsetof(blk_completion_state, size),
    (jint)offsetof(blk_completion_state, seen),
    (jint)offsetof(blk_completion_state, count),
    (jint)offsetof(blk_completion_state, selected),
    (jint)offsetof(blk_completion_state, is_quick),
    (jint)offsetof(blk_completion_state, is_enter),
    (jint)offsetof(blk_completion_state, task),
    (jint)offsetof(blk_completion_state, best),
    (jint)offsetof(blk_completion_state, left_out),
    (jint)offsetof(blk_completion_state, others_are_ready),
    (jint)offsetof(blk_completion_state, request),
    (jint)offsetof(blk_completion_state, cause),
    (jint)offsetof(blk_completion_state, letter),
    (jint)offsetof(blk_completion_state, line),
    (jint)offsetof(blk_completion_state, unit),
    (jint)offsetof(blk_completion_state, reserved),
    (jint)offsetof(blk_completion_state, sources),
};
static const jint layout_blk_proposal[] = {
    (jint)sizeof(blk_proposal),
    (jint)offsetof(blk_proposal, label),
    (jint)offsetof(blk_proposal, filter),
    (jint)offsetof(blk_proposal, sort),
    (jint)offsetof(blk_proposal, insert),
    (jint)offsetof(blk_proposal, range_insert),
    (jint)offsetof(blk_proposal, range_replace),
    (jint)offsetof(blk_proposal, kind),
    (jint)offsetof(blk_proposal, id),
    (jint)offsetof(blk_proposal, flags),
    (jint)offsetof(blk_proposal, reserved),
};
static const jint layout_blk_completion_list[] = {
    (jint)sizeof(blk_completion_list),
    (jint)offsetof(blk_completion_list, source),
    (jint)offsetof(blk_completion_list, is_incomplete),
    (jint)offsetof(blk_completion_list, proposals),
    (jint)offsetof(blk_completion_list, count),
    (jint)offsetof(blk_completion_list, reserved),
};
static const jint layout_blk_completion_answer[] = {
    (jint)sizeof(blk_completion_answer),
    (jint)offsetof(blk_completion_answer, size),
    (jint)offsetof(blk_completion_answer, request),
    (jint)offsetof(blk_completion_answer, lists),
    (jint)offsetof(blk_completion_answer, blocks),
    (jint)offsetof(blk_completion_answer, lists_count),
    (jint)offsetof(blk_completion_answer, blocks_count),
    (jint)offsetof(blk_completion_answer, reserved),
};
static const jint layout_blk_completion_item[] = {
    (jint)sizeof(blk_completion_item),
    (jint)offsetof(blk_completion_item, label),
    (jint)offsetof(blk_completion_item, id),
    (jint)offsetof(blk_completion_item, source),
    (jint)offsetof(blk_completion_item, kind),
    (jint)offsetof(blk_completion_item, reserved),
};
static const jint layout_blk_completion_accept[] = {
    (jint)sizeof(blk_completion_accept),
    (jint)offsetof(blk_completion_accept, size),
    (jint)offsetof(blk_completion_accept, at),
    (jint)offsetof(blk_completion_accept, flags),
    (jint)offsetof(blk_completion_accept, edits_count),
    (jint)offsetof(blk_completion_accept, edits),
    (jint)offsetof(blk_completion_accept, values),
};
static const jint layout_blk_completion_accepted[] = {
    (jint)sizeof(blk_completion_accepted),
    (jint)offsetof(blk_completion_accepted, size),
    (jint)offsetof(blk_completion_accepted, id),
    (jint)offsetof(blk_completion_accepted, source),
    (jint)offsetof(blk_completion_accepted, line_needed),
    (jint)offsetof(blk_completion_accepted, missing_bytes),
    (jint)offsetof(blk_completion_accepted, undo_forgotten),
    (jint)offsetof(blk_completion_accepted, is_almost_full),
};
static const jint layout_blk_hint_place[] = {
    (jint)sizeof(blk_hint_place),
    (jint)offsetof(blk_hint_place, size),
    (jint)offsetof(blk_hint_place, is_after),
    (jint)offsetof(blk_hint_place, start),
    (jint)offsetof(blk_hint_place, end),
};
static const jint layout_blk_hint_label[] = {
    (jint)sizeof(blk_hint_label),
    (jint)offsetof(blk_hint_label, text),
    (jint)offsetof(blk_hint_label, line),
    (jint)offsetof(blk_hint_label, hint),
    (jint)offsetof(blk_hint_label, room),
    (jint)offsetof(blk_hint_label, shown),
    (jint)offsetof(blk_hint_label, shown_bytes),
    (jint)offsetof(blk_hint_label, shown_units),
    (jint)offsetof(blk_hint_label, pad),
    (jint)offsetof(blk_hint_label, reserved),
};
static const jint layout_blk_formatting_options[] = {
    (jint)sizeof(blk_formatting_options),
    (jint)offsetof(blk_formatting_options, size),
    (jint)offsetof(blk_formatting_options, flags),
    (jint)offsetof(blk_formatting_options, allocator),
    (jint)offsetof(blk_formatting_options, editor),
};
static const jint layout_blk_formatting_state[] = {
    (jint)sizeof(blk_formatting_state),
    (jint)offsetof(blk_formatting_state, size),
    (jint)offsetof(blk_formatting_state, request),
    (jint)offsetof(blk_formatting_state, cause),
    (jint)offsetof(blk_formatting_state, letter),
    (jint)offsetof(blk_formatting_state, start),
    (jint)offsetof(blk_formatting_state, end),
};
static const jint layout_blk_signatures_options[] = {
    (jint)sizeof(blk_signatures_options),
    (jint)offsetof(blk_signatures_options, size),
    (jint)offsetof(blk_signatures_options, flags),
    (jint)offsetof(blk_signatures_options, allocator),
    (jint)offsetof(blk_signatures_options, editor),
};
static const jint layout_blk_signatures_state[] = {
    (jint)sizeof(blk_signatures_state),
    (jint)offsetof(blk_signatures_state, size),
    (jint)offsetof(blk_signatures_state, seen),
    (jint)offsetof(blk_signatures_state, count),
    (jint)offsetof(blk_signatures_state, active),
    (jint)offsetof(blk_signatures_state, is_waiting),
    (jint)offsetof(blk_signatures_state, turn),
    (jint)offsetof(blk_signatures_state, request),
    (jint)offsetof(blk_signatures_state, cause),
    (jint)offsetof(blk_signatures_state, letter),
    (jint)offsetof(blk_signatures_state, is_again),
    (jint)offsetof(blk_signatures_state, line),
    (jint)offsetof(blk_signatures_state, unit),
};
static const jint layout_blk_suggestions_options[] = {
    (jint)sizeof(blk_suggestions_options),
    (jint)offsetof(blk_suggestions_options, size),
    (jint)offsetof(blk_suggestions_options, mode),
    (jint)offsetof(blk_suggestions_options, allocator),
    (jint)offsetof(blk_suggestions_options, editor),
    (jint)offsetof(blk_suggestions_options, count_max),
    (jint)offsetof(blk_suggestions_options, text_bytes_max),
    (jint)offsetof(blk_suggestions_options, parts_max),
    (jint)offsetof(blk_suggestions_options, edits_max),
    (jint)offsetof(blk_suggestions_options, proposal_bytes_max),
    (jint)offsetof(blk_suggestions_options, reserved),
};
static const jint layout_blk_suggestion[] = {
    (jint)sizeof(blk_suggestion),
    (jint)offsetof(blk_suggestion, start),
    (jint)offsetof(blk_suggestion, end),
    (jint)offsetof(blk_suggestion, text),
    (jint)offsetof(blk_suggestion, id),
    (jint)offsetof(blk_suggestion, reserved),
};
static const jint layout_blk_ghost_part[] = {
    (jint)sizeof(blk_ghost_part),
    (jint)offsetof(blk_ghost_part, place),
    (jint)offsetof(blk_ghost_part, text),
    (jint)offsetof(blk_ghost_part, is_further),
    (jint)offsetof(blk_ghost_part, reserved),
};
static const jint layout_blk_suggestions_state[] = {
    (jint)sizeof(blk_suggestions_state),
    (jint)offsetof(blk_suggestions_state, size),
    (jint)offsetof(blk_suggestions_state, count),
    (jint)offsetof(blk_suggestions_state, index),
    (jint)offsetof(blk_suggestions_state, id),
    (jint)offsetof(blk_suggestions_state, parts_count),
    (jint)offsetof(blk_suggestions_state, reserved),
    (jint)offsetof(blk_suggestions_state, parts),
};
static const jint layout_blk_next_edit_options[] = {
    (jint)sizeof(blk_next_edit_options),
    (jint)offsetof(blk_next_edit_options, size),
    (jint)offsetof(blk_next_edit_options, reserved),
    (jint)offsetof(blk_next_edit_options, allocator),
    (jint)offsetof(blk_next_edit_options, editor),
    (jint)offsetof(blk_next_edit_options, pieces_max),
    (jint)offsetof(blk_next_edit_options, text_bytes_max),
    (jint)offsetof(blk_next_edit_options, lines_max),
    (jint)offsetof(blk_next_edit_options, reserved_more),
    (jint)offsetof(blk_next_edit_options, boxes_max),
    (jint)offsetof(blk_next_edit_options, lines_bytes_max),
};
static const jint layout_blk_next_edit_state[] = {
    (jint)sizeof(blk_next_edit_state),
    (jint)offsetof(blk_next_edit_state, size),
    (jint)offsetof(blk_next_edit_state, pieces_count),
    (jint)offsetof(blk_next_edit_state, pieces),
    (jint)offsetof(blk_next_edit_state, is_near),
    (jint)offsetof(blk_next_edit_state, is_typed),
};
static const jint layout_blk_offer[] = {
    (jint)sizeof(blk_offer),
    (jint)offsetof(blk_offer, size),
    (jint)offsetof(blk_offer, flags),
    (jint)offsetof(blk_offer, edit),
    (jint)offsetof(blk_offer, label),
};
static const jint layout_blk_next_edit_box[] = {
    (jint)sizeof(blk_next_edit_box),
    (jint)offsetof(blk_next_edit_box, top),
    (jint)offsetof(blk_next_edit_box, left),
    (jint)offsetof(blk_next_edit_box, width),
    (jint)offsetof(blk_next_edit_box, height),
    (jint)offsetof(blk_next_edit_box, kind),
    (jint)offsetof(blk_next_edit_box, text),
    (jint)offsetof(blk_next_edit_box, text_bytes),
    (jint)offsetof(blk_next_edit_box, colours_first),
    (jint)offsetof(blk_next_edit_box, colours_count),
};
static const jint layout_blk_next_edit_colour[] = {
    (jint)sizeof(blk_next_edit_colour),
    (jint)offsetof(blk_next_edit_colour, end),
    (jint)offsetof(blk_next_edit_colour, type),
};
static const jint layout_blk_next_edit_shown[] = {
    (jint)sizeof(blk_next_edit_shown),
    (jint)offsetof(blk_next_edit_shown, size),
    (jint)offsetof(blk_next_edit_shown, way),
    (jint)offsetof(blk_next_edit_shown, room_place),
    (jint)offsetof(blk_next_edit_shown, boxes),
    (jint)offsetof(blk_next_edit_shown, text),
    (jint)offsetof(blk_next_edit_shown, colours),
    (jint)offsetof(blk_next_edit_shown, boxes_count),
    (jint)offsetof(blk_next_edit_shown, left_out),
    (jint)offsetof(blk_next_edit_shown, room_line),
    (jint)offsetof(blk_next_edit_shown, room_height),
    (jint)offsetof(blk_next_edit_shown, room_width),
    (jint)offsetof(blk_next_edit_shown, line),
    (jint)offsetof(blk_next_edit_shown, side),
    (jint)offsetof(blk_next_edit_shown, is_first),
};
static const jint layout_blk_next_edit_end[] = {
    (jint)sizeof(blk_next_edit_end),
    (jint)offsetof(blk_next_edit_end, size),
    (jint)offsetof(blk_next_edit_end, id),
    (jint)offsetof(blk_next_edit_end, ending),
    (jint)offsetof(blk_next_edit_end, way),
    (jint)offsetof(blk_next_edit_end, is_typed_over),
    (jint)offsetof(blk_next_edit_end, next),
    (jint)offsetof(blk_next_edit_end, lost),
    (jint)offsetof(blk_next_edit_end, reserved),
};
static const jint layout_blk_rename_guess[] = {
    (jint)sizeof(blk_rename_guess),
    (jint)offsetof(blk_rename_guess, size),
    (jint)offsetof(blk_rename_guess, names_count),
    (jint)offsetof(blk_rename_guess, place),
    (jint)offsetof(blk_rename_guess, name_old),
    (jint)offsetof(blk_rename_guess, name_new),
    (jint)offsetof(blk_rename_guess, names),
    (jint)offsetof(blk_rename_guess, others),
    (jint)offsetof(blk_rename_guess, others_count),
    (jint)offsetof(blk_rename_guess, reserved),
};
static const jint layout_blk_echoes_options[] = {
    (jint)sizeof(blk_echoes_options),
    (jint)offsetof(blk_echoes_options, size),
    (jint)offsetof(blk_echoes_options, text_bytes_max),
    (jint)offsetof(blk_echoes_options, matches_max),
    (jint)offsetof(blk_echoes_options, reserved),
    (jint)offsetof(blk_echoes_options, allocator),
    (jint)offsetof(blk_echoes_options, looks),
};
static const jint layout_blk_echo[] = {
    (jint)sizeof(blk_echo),
    (jint)offsetof(blk_echo, range),
    (jint)offsetof(blk_echo, kind),
    (jint)offsetof(blk_echo, reserved),
};
static const jint layout_blk_diff_options[] = {
    (jint)sizeof(blk_diff_options),
    (jint)offsetof(blk_diff_options, size),
    (jint)offsetof(blk_diff_options, lines_max),
    (jint)offsetof(blk_diff_options, text_bytes_max),
    (jint)offsetof(blk_diff_options, allocator),
};
static const jint layout_blk_diff_question[] = {
    (jint)sizeof(blk_diff_question),
    (jint)offsetof(blk_diff_question, size),
    (jint)offsetof(blk_diff_question, flags),
    (jint)offsetof(blk_diff_question, original),
    (jint)offsetof(blk_diff_question, modified),
    (jint)offsetof(blk_diff_question, steps_max),
};
static const jint layout_blk_diff_info[] = {
    (jint)sizeof(blk_diff_info),
    (jint)offsetof(blk_diff_info, size),
    (jint)offsetof(blk_diff_info, changes_count),
    (jint)offsetof(blk_diff_info, moves_count),
    (jint)offsetof(blk_diff_info, is_late),
    (jint)offsetof(blk_diff_info, is_coarse),
    (jint)offsetof(blk_diff_info, lacks_moves),
};
static const jint layout_blk_diff_lines[] = {
    (jint)sizeof(blk_diff_lines),
    (jint)offsetof(blk_diff_lines, original),
    (jint)offsetof(blk_diff_lines, modified),
};
static const jint layout_blk_diff_change[] = {
    (jint)sizeof(blk_diff_change),
    (jint)offsetof(blk_diff_change, lines),
    (jint)offsetof(blk_diff_change, parts_first),
    (jint)offsetof(blk_diff_change, parts_count),
};
static const jint layout_blk_diff_part[] = {
    (jint)sizeof(blk_diff_part),
    (jint)offsetof(blk_diff_part, original),
    (jint)offsetof(blk_diff_part, modified),
};
static const jint layout_blk_diff_move[] = {
    (jint)sizeof(blk_diff_move),
    (jint)offsetof(blk_diff_move, lines),
    (jint)offsetof(blk_diff_move, changes_first),
    (jint)offsetof(blk_diff_move, changes_count),
};
static const jint layout_blk_smaller_options[] = {
    (jint)sizeof(blk_smaller_options),
    (jint)offsetof(blk_smaller_options, size),
    (jint)offsetof(blk_smaller_options, letters_max),
    (jint)offsetof(blk_smaller_options, allocator),
    (jint)offsetof(blk_smaller_options, edits_max),
    (jint)offsetof(blk_smaller_options, text_bytes_max),
    (jint)offsetof(blk_smaller_options, rounds_max),
    (jint)offsetof(blk_smaller_options, reserved),
};
static const jint layout_blk_smaller_question[] = {
    (jint)sizeof(blk_smaller_question),
    (jint)offsetof(blk_smaller_question, size),
    (jint)offsetof(blk_smaller_question, flags),
    (jint)offsetof(blk_smaller_question, edits),
    (jint)offsetof(blk_smaller_question, count),
    (jint)offsetof(blk_smaller_question, reserved),
    (jint)offsetof(blk_smaller_question, steps_max),
};
static const jint layout_blk_smaller_answer[] = {
    (jint)sizeof(blk_smaller_answer),
    (jint)offsetof(blk_smaller_answer, size),
    (jint)offsetof(blk_smaller_answer, count),
    (jint)offsetof(blk_smaller_answer, edits),
    (jint)offsetof(blk_smaller_answer, is_coarse),
    (jint)offsetof(blk_smaller_answer, reserved),
};
static const jint layout_blk_symbol[] = {
    (jint)sizeof(blk_symbol),
    (jint)offsetof(blk_symbol, start),
    (jint)offsetof(blk_symbol, end),
    (jint)offsetof(blk_symbol, depth),
    (jint)offsetof(blk_symbol, parent),
    (jint)offsetof(blk_symbol, marks),
    (jint)offsetof(blk_symbol, severity),
};
static const jint layout_blk_outline_mark[] = {
    (jint)sizeof(blk_outline_mark),
    (jint)offsetof(blk_outline_mark, start),
    (jint)offsetof(blk_outline_mark, end),
    (jint)offsetof(blk_outline_mark, reach),
    (jint)offsetof(blk_outline_mark, severity),
    (jint)offsetof(blk_outline_mark, symbol),
};
static const jint layout_blk_problem[] = {
    (jint)sizeof(blk_problem),
    (jint)offsetof(blk_problem, start),
    (jint)offsetof(blk_problem, end),
    (jint)offsetof(blk_problem, file),
    (jint)offsetof(blk_problem, severity),
    (jint)offsetof(blk_problem, id),
    (jint)offsetof(blk_problem, reserved),
};
static const jint layout_blk_problems_question[] = {
    (jint)sizeof(blk_problems_question),
    (jint)offsetof(blk_problems_question, place),
    (jint)offsetof(blk_problems_question, file),
    (jint)offsetof(blk_problems_question, current),
    (jint)offsetof(blk_problems_question, is_next),
    (jint)offsetof(blk_problems_question, reserved),
};
static const jint layout_blk_reference[] = {
    (jint)sizeof(blk_reference),
    (jint)offsetof(blk_reference, file),
    (jint)offsetof(blk_reference, line),
    (jint)offsetof(blk_reference, unit),
    (jint)offsetof(blk_reference, line_end),
    (jint)offsetof(blk_reference, unit_end),
    (jint)offsetof(blk_reference, id),
    (jint)offsetof(blk_reference, reserved),
};
static const jint layout_blk_action[] = {
    (jint)sizeof(blk_action),
    (jint)offsetof(blk_action, kind),
    (jint)offsetof(blk_action, id),
    (jint)offsetof(blk_action, flags),
};
static const jint layout_blk_actions_filter[] = {
    (jint)sizeof(blk_actions_filter),
    (jint)offsetof(blk_actions_filter, size),
    (jint)offsetof(blk_actions_filter, flags),
    (jint)offsetof(blk_actions_filter, include),
    (jint)offsetof(blk_actions_filter, excludes),
    (jint)offsetof(blk_actions_filter, excludes_count),
    (jint)offsetof(blk_actions_filter, reserved),
};
static const jint layout_blk_actions_info[] = {
    (jint)sizeof(blk_actions_info),
    (jint)offsetof(blk_actions_info, count),
    (jint)offsetof(blk_actions_info, good),
    (jint)offsetof(blk_actions_info, has_fix),
    (jint)offsetof(blk_actions_info, has_ai),
    (jint)offsetof(blk_actions_info, is_all_ai),
    (jint)offsetof(blk_actions_info, reserved),
};
static const jint layout_blk_headings_options[] = {
    (jint)sizeof(blk_headings_options),
    (jint)offsetof(blk_headings_options, size),
    (jint)offsetof(blk_headings_options, flags),
    (jint)offsetof(blk_headings_options, allocator),
    (jint)offsetof(blk_headings_options, pattern),
};
static const jint layout_blk_heading[] = {
    (jint)sizeof(blk_heading),
    (jint)offsetof(blk_heading, range),
    (jint)offsetof(blk_heading, label),
    (jint)offsetof(blk_heading, has_line),
    (jint)offsetof(blk_heading, is_mark),
};
static const jint layout_blk_lookalike_options[] = {
    (jint)sizeof(blk_lookalike_options),
    (jint)offsetof(blk_lookalike_options, size),
    (jint)offsetof(blk_lookalike_options, kinds),
    (jint)offsetof(blk_lookalike_options, languages),
    (jint)offsetof(blk_lookalike_options, allowed_count),
    (jint)offsetof(blk_lookalike_options, allowed),
};
static const jint layout_blk_tint[] = {
    (jint)sizeof(blk_tint),
    (jint)offsetof(blk_tint, red),
    (jint)offsetof(blk_tint, green),
    (jint)offsetof(blk_tint, blue),
    (jint)offsetof(blk_tint, reserved),
    (jint)offsetof(blk_tint, alpha),
};
static const jint layout_blk_scan[] = {
    (jint)sizeof(blk_scan),
    (jint)offsetof(blk_scan, size),
    (jint)offsetof(blk_scan, what),
    (jint)offsetof(blk_scan, inside),
};
static const jint layout_blk_scan_found[] = {
    (jint)sizeof(blk_scan_found),
    (jint)offsetof(blk_scan_found, range),
    (jint)offsetof(blk_scan_found, tint),
    (jint)offsetof(blk_scan_found, lookalike),
    (jint)offsetof(blk_scan_found, looks_like),
};
static const jint layout_blk_sticky_options[] = {
    (jint)sizeof(blk_sticky_options),
    (jint)offsetof(blk_sticky_options, size),
    (jint)offsetof(blk_sticky_options, lines_max),
    (jint)offsetof(blk_sticky_options, allocator),
    (jint)offsetof(blk_sticky_options, view),
};
static const jint layout_blk_pattern_before[] = {
    (jint)sizeof(blk_pattern_before),
    (jint)offsetof(blk_pattern_before, text),
    (jint)offsetof(blk_pattern_before, start),
};
#ifndef BLINKY_WITHOUT_LARGE
static const jint layout_blk_large_options[] = {
    (jint)sizeof(blk_large_options),
    (jint)offsetof(blk_large_options, size),
    (jint)offsetof(blk_large_options, window_bytes),
    (jint)offsetof(blk_large_options, allocator),
    (jint)offsetof(blk_large_options, read),
    (jint)offsetof(blk_large_options, read_context),
    (jint)offsetof(blk_large_options, file_bytes),
    (jint)offsetof(blk_large_options, file_bytes_max),
    (jint)offsetof(blk_large_options, edited_bytes_max),
    (jint)offsetof(blk_large_options, undo_bytes_max),
    (jint)offsetof(blk_large_options, anchors_max),
    (jint)offsetof(blk_large_options, reserved),
};
static const jint layout_blk_large_info[] = {
    (jint)sizeof(blk_large_info),
    (jint)offsetof(blk_large_info, size),
    (jint)offsetof(blk_large_info, newline),
    (jint)offsetof(blk_large_info, bytes),
    (jint)offsetof(blk_large_info, lines),
    (jint)offsetof(blk_large_info, counted_bytes),
    (jint)offsetof(blk_large_info, window_start),
    (jint)offsetof(blk_large_info, window_end),
    (jint)offsetof(blk_large_info, reserved_bytes),
    (jint)offsetof(blk_large_info, edits),
    (jint)offsetof(blk_large_info, edited_bytes_left),
    (jint)offsetof(blk_large_info, has_mark),
    (jint)offsetof(blk_large_info, has_invalid),
    (jint)offsetof(blk_large_info, can_undo),
    (jint)offsetof(blk_large_info, can_redo),
    (jint)offsetof(blk_large_info, newline_mixed),
    (jint)offsetof(blk_large_info, reserved),
};
static const jint layout_blk_large_place_info[] = {
    (jint)sizeof(blk_large_place_info),
    (jint)offsetof(blk_large_place_info, size),
    (jint)offsetof(blk_large_place_info, is_line_known),
    (jint)offsetof(blk_large_place_info, byte),
    (jint)offsetof(blk_large_place_info, line),
};
static const jint layout_blk_large_undone[] = {
    (jint)sizeof(blk_large_undone),
    (jint)offsetof(blk_large_undone, size),
    (jint)offsetof(blk_large_undone, is_more),
    (jint)offsetof(blk_large_undone, start),
    (jint)offsetof(blk_large_undone, end),
};
static const jint layout_blk_large_erased[] = {
    (jint)sizeof(blk_large_erased),
    (jint)offsetof(blk_large_erased, size),
    (jint)offsetof(blk_large_erased, has_changed),
    (jint)offsetof(blk_large_erased, start),
    (jint)offsetof(blk_large_erased, end),
    (jint)offsetof(blk_large_erased, reserved),
};
static const jint layout_blk_large_find_options[] = {
    (jint)sizeof(blk_large_find_options),
    (jint)offsetof(blk_large_find_options, size),
    (jint)offsetof(blk_large_find_options, flags),
    (jint)offsetof(blk_large_find_options, pattern),
    (jint)offsetof(blk_large_find_options, pattern_bytes),
    (jint)offsetof(blk_large_find_options, separators),
    (jint)offsetof(blk_large_find_options, separators_bytes),
    (jint)offsetof(blk_large_find_options, from),
    (jint)offsetof(blk_large_find_options, pages),
    (jint)offsetof(blk_large_find_options, reserved),
};
static const jint layout_blk_large_found[] = {
    (jint)sizeof(blk_large_found),
    (jint)offsetof(blk_large_found, size),
    (jint)offsetof(blk_large_found, text_bytes),
    (jint)offsetof(blk_large_found, start),
    (jint)offsetof(blk_large_found, end),
    (jint)offsetof(blk_large_found, next),
    (jint)offsetof(blk_large_found, reserved),
};
static const jint layout_blk_large_replaced[] = {
    (jint)sizeof(blk_large_replaced),
    (jint)offsetof(blk_large_replaced, size),
    (jint)offsetof(blk_large_replaced, has_changed),
    (jint)offsetof(blk_large_replaced, next),
    (jint)offsetof(blk_large_replaced, count),
    (jint)offsetof(blk_large_replaced, skipped),
    (jint)offsetof(blk_large_replaced, reserved),
};
static const jint layout_blk_large_page[] = {
    (jint)sizeof(blk_large_page),
    (jint)offsetof(blk_large_page, size),
    (jint)offsetof(blk_large_page, flags),
    (jint)offsetof(blk_large_page, number),
    (jint)offsetof(blk_large_page, age),
    (jint)offsetof(blk_large_page, from),
    (jint)offsetof(blk_large_page, to),
    (jint)offsetof(blk_large_page, read_from),
    (jint)offsetof(blk_large_page, read_to),
    (jint)offsetof(blk_large_page, next),
};
static const jint layout_blk_large_counts[] = {
    (jint)sizeof(blk_large_counts),
    (jint)offsetof(blk_large_counts, size),
    (jint)offsetof(blk_large_counts, lines),
    (jint)offsetof(blk_large_counts, sum),
    (jint)offsetof(blk_large_counts, flags),
    (jint)offsetof(blk_large_counts, number),
    (jint)offsetof(blk_large_counts, age),
    (jint)offsetof(blk_large_counts, from),
    (jint)offsetof(blk_large_counts, to),
};
#endif
#ifndef BLINKY_WITHOUT_LSP
static const jint layout_blk_lsp_options[] = {
    (jint)sizeof(blk_lsp_options),
    (jint)offsetof(blk_lsp_options, size),
    (jint)offsetof(blk_lsp_options, message_bytes_max),
    (jint)offsetof(blk_lsp_options, values_max),
    (jint)offsetof(blk_lsp_options, out_bytes_max),
    (jint)offsetof(blk_lsp_options, requests_max),
    (jint)offsetof(blk_lsp_options, registrations_max),
    (jint)offsetof(blk_lsp_options, documents_max),
    (jint)offsetof(blk_lsp_options, notebooks_max),
    (jint)offsetof(blk_lsp_options, allocator),
    (jint)offsetof(blk_lsp_options, flags),
    (jint)offsetof(blk_lsp_options, reserved),
};
static const jint layout_blk_lsp_event[] = {
    (jint)sizeof(blk_lsp_event),
    (jint)offsetof(blk_lsp_event, size),
    (jint)offsetof(blk_lsp_event, kind),
    (jint)offsetof(blk_lsp_event, method),
    (jint)offsetof(blk_lsp_event, request),
    (jint)offsetof(blk_lsp_event, tag),
    (jint)offsetof(blk_lsp_event, value),
    (jint)offsetof(blk_lsp_event, code),
    (jint)offsetof(blk_lsp_event, document),
    (jint)offsetof(blk_lsp_event, version),
    (jint)offsetof(blk_lsp_event, is_old),
    (jint)offsetof(blk_lsp_event, is_own_code),
    (jint)offsetof(blk_lsp_event, message),
};
static const jint layout_blk_lsp_start[] = {
    (jint)sizeof(blk_lsp_start),
    (jint)offsetof(blk_lsp_start, size),
    (jint)offsetof(blk_lsp_start, flags),
    (jint)offsetof(blk_lsp_start, process),
    (jint)offsetof(blk_lsp_start, name),
    (jint)offsetof(blk_lsp_start, version),
    (jint)offsetof(blk_lsp_start, folder),
    (jint)offsetof(blk_lsp_start, folder_name),
    (jint)offsetof(blk_lsp_start, options_json),
    (jint)offsetof(blk_lsp_start, locale),
    (jint)offsetof(blk_lsp_start, experimental_json),
};
static const jint layout_blk_lsp_cell[] = {
    (jint)sizeof(blk_lsp_cell),
    (jint)offsetof(blk_lsp_cell, document),
    (jint)offsetof(blk_lsp_cell, address),
    (jint)offsetof(blk_lsp_cell, language),
    (jint)offsetof(blk_lsp_cell, kind),
    (jint)offsetof(blk_lsp_cell, number),
};
static const jint layout_blk_lsp_notebook[] = {
    (jint)sizeof(blk_lsp_notebook),
    (jint)offsetof(blk_lsp_notebook, size),
    (jint)offsetof(blk_lsp_notebook, cells_count),
    (jint)offsetof(blk_lsp_notebook, cells),
    (jint)offsetof(blk_lsp_notebook, address),
    (jint)offsetof(blk_lsp_notebook, type),
};
static const jint layout_blk_lsp_cells_change[] = {
    (jint)sizeof(blk_lsp_cells_change),
    (jint)offsetof(blk_lsp_cells_change, size),
    (jint)offsetof(blk_lsp_cells_change, notebook),
    (jint)offsetof(blk_lsp_cells_change, first),
    (jint)offsetof(blk_lsp_cells_change, removed),
    (jint)offsetof(blk_lsp_cells_change, cells),
    (jint)offsetof(blk_lsp_cells_change, cells_count),
    (jint)offsetof(blk_lsp_cells_change, reserved),
};
static const jint layout_blk_lsp_question[] = {
    (jint)sizeof(blk_lsp_question),
    (jint)offsetof(blk_lsp_question, size),
    (jint)offsetof(blk_lsp_question, method),
    (jint)offsetof(blk_lsp_question, document),
    (jint)offsetof(blk_lsp_question, tab_size),
    (jint)offsetof(blk_lsp_question, start),
    (jint)offsetof(blk_lsp_question, end),
    (jint)offsetof(blk_lsp_question, ranges),
    (jint)offsetof(blk_lsp_question, ranges_count),
    (jint)offsetof(blk_lsp_question, uses_tabs),
    (jint)offsetof(blk_lsp_question, text),
    (jint)offsetof(blk_lsp_question, json),
    (jint)offsetof(blk_lsp_question, tag),
};
static const jint layout_blk_lsp_value[] = {
    (jint)sizeof(blk_lsp_value),
    (jint)offsetof(blk_lsp_value, size),
    (jint)offsetof(blk_lsp_value, kind),
    (jint)offsetof(blk_lsp_value, count),
    (jint)offsetof(blk_lsp_value, first),
    (jint)offsetof(blk_lsp_value, next),
    (jint)offsetof(blk_lsp_value, reserved),
    (jint)offsetof(blk_lsp_value, text),
};
static const jint layout_blk_lsp_answer[] = {
    (jint)sizeof(blk_lsp_answer),
    (jint)offsetof(blk_lsp_answer, lsp),
    (jint)offsetof(blk_lsp_answer, text),
    (jint)offsetof(blk_lsp_answer, place),
    (jint)offsetof(blk_lsp_answer, value),
    (jint)offsetof(blk_lsp_answer, reserved),
};
static const jint layout_blk_lsp_item[] = {
    (jint)sizeof(blk_lsp_item),
    (jint)offsetof(blk_lsp_item, start),
    (jint)offsetof(blk_lsp_item, end),
    (jint)offsetof(blk_lsp_item, value),
    (jint)offsetof(blk_lsp_item, kind),
};
static const jint layout_blk_lsp_file_edit[] = {
    (jint)sizeof(blk_lsp_file_edit),
    (jint)offsetof(blk_lsp_file_edit, address),
    (jint)offsetof(blk_lsp_file_edit, address_new),
    (jint)offsetof(blk_lsp_file_edit, kind),
    (jint)offsetof(blk_lsp_file_edit, flags),
    (jint)offsetof(blk_lsp_file_edit, document),
    (jint)offsetof(blk_lsp_file_edit, is_old),
    (jint)offsetof(blk_lsp_file_edit, edits),
    (jint)offsetof(blk_lsp_file_edit, reserved),
};
static const jint layout_blk_lsp_signatures[] = {
    (jint)sizeof(blk_lsp_signatures),
    (jint)offsetof(blk_lsp_signatures, size),
    (jint)offsetof(blk_lsp_signatures, count),
    (jint)offsetof(blk_lsp_signatures, active),
    (jint)offsetof(blk_lsp_signatures, signature),
    (jint)offsetof(blk_lsp_signatures, parameter),
    (jint)offsetof(blk_lsp_signatures, reserved),
};
#endif
#ifndef BLINKY_WITHOUT_TOGETHER
static const jint layout_blk_together_limits[] = {
    (jint)sizeof(blk_together_limits),
    (jint)offsetof(blk_together_limits, size),
    (jint)offsetof(blk_together_limits, runs_max),
    (jint)offsetof(blk_together_limits, edits_max),
    (jint)offsetof(blk_together_limits, kept_bytes_max),
    (jint)offsetof(blk_together_limits, inbox_bytes_max),
    (jint)offsetof(blk_together_limits, messages_max),
    (jint)offsetof(blk_together_limits, writes_max),
    (jint)offsetof(blk_together_limits, people_max),
    (jint)offsetof(blk_together_limits, present_max),
    (jint)offsetof(blk_together_limits, selections_max),
};
static const jint layout_blk_together_options[] = {
    (jint)sizeof(blk_together_options),
    (jint)offsetof(blk_together_options, size),
    (jint)offsetof(blk_together_options, flags),
    (jint)offsetof(blk_together_options, allocator),
    (jint)offsetof(blk_together_options, document),
    (jint)offsetof(blk_together_options, limits),
    (jint)offsetof(blk_together_options, session),
    (jint)offsetof(blk_together_options, person),
};
static const jint layout_blk_together_info[] = {
    (jint)sizeof(blk_together_info),
    (jint)offsetof(blk_together_info, size),
    (jint)offsetof(blk_together_info, full),
    (jint)offsetof(blk_together_info, runs),
    (jint)offsetof(blk_together_info, runs_max),
    (jint)offsetof(blk_together_info, edits),
    (jint)offsetof(blk_together_info, edits_max),
    (jint)offsetof(blk_together_info, kept_bytes),
    (jint)offsetof(blk_together_info, kept_bytes_max),
    (jint)offsetof(blk_together_info, inbox_bytes),
    (jint)offsetof(blk_together_info, inbox_bytes_max),
    (jint)offsetof(blk_together_info, messages),
    (jint)offsetof(blk_together_info, messages_max),
    (jint)offsetof(blk_together_info, people),
    (jint)offsetof(blk_together_info, people_max),
    (jint)offsetof(blk_together_info, present),
    (jint)offsetof(blk_together_info, present_max),
    (jint)offsetof(blk_together_info, has_unsent),
    (jint)offsetof(blk_together_info, has_unseen),
    (jint)offsetof(blk_together_info, reserved_bytes),
    (jint)offsetof(blk_together_info, newline),
    (jint)offsetof(blk_together_info, has_mark),
    (jint)offsetof(blk_together_info, writes_max),
    (jint)offsetof(blk_together_info, reserved),
};
static const jint layout_blk_together_answer[] = {
    (jint)sizeof(blk_together_answer),
    (jint)offsetof(blk_together_answer, size),
    (jint)offsetof(blk_together_answer, is_more),
    (jint)offsetof(blk_together_answer, waiting),
    (jint)offsetof(blk_together_answer, full),
    (jint)offsetof(blk_together_answer, tag),
    (jint)offsetof(blk_together_answer, changed),
    (jint)offsetof(blk_together_answer, missing_bytes),
};
static const jint layout_blk_together_cursors[] = {
    (jint)sizeof(blk_together_cursors),
    (jint)offsetof(blk_together_cursors, size),
    (jint)offsetof(blk_together_cursors, count),
    (jint)offsetof(blk_together_cursors, selections),
    (jint)offsetof(blk_together_cursors, name),
    (jint)offsetof(blk_together_cursors, name_bytes),
};
static const jint layout_blk_together_present[] = {
    (jint)sizeof(blk_together_present),
    (jint)offsetof(blk_together_present, size),
    (jint)offsetof(blk_together_present, name_bytes),
    (jint)offsetof(blk_together_present, person),
    (jint)offsetof(blk_together_present, name),
    (jint)offsetof(blk_together_present, selections),
};
#endif
#ifndef BLINKY_WITHOUT_VIM
static const jint layout_blk_vim_options[] = {
    (jint)sizeof(blk_vim_options),
    (jint)offsetof(blk_vim_options, size),
    (jint)offsetof(blk_vim_options, work_bytes_max),
    (jint)offsetof(blk_vim_options, text_bytes_max),
    (jint)offsetof(blk_vim_options, keys_max),
    (jint)offsetof(blk_vim_options, repeat_keys_max),
    (jint)offsetof(blk_vim_options, mappings_max),
    (jint)offsetof(blk_vim_options, mapping_keys_max),
    (jint)offsetof(blk_vim_options, insert_bytes_max),
    (jint)offsetof(blk_vim_options, block_rows_max),
    (jint)offsetof(blk_vim_options, windows_max),
    (jint)offsetof(blk_vim_options, events_max),
    (jint)offsetof(blk_vim_options, event_bytes_max),
    (jint)offsetof(blk_vim_options, actions_max),
    (jint)offsetof(blk_vim_options, commands_max),
    (jint)offsetof(blk_vim_options, history_bytes_max),
    (jint)offsetof(blk_vim_options, flags),
    (jint)offsetof(blk_vim_options, allocator),
};
static const jint layout_blk_vim_state[] = {
    (jint)sizeof(blk_vim_state),
    (jint)offsetof(blk_vim_state, size),
    (jint)offsetof(blk_vim_state, mode),
    (jint)offsetof(blk_vim_state, cursor_shape),
    (jint)offsetof(blk_vim_state, flags),
    (jint)offsetof(blk_vim_state, cursor),
    (jint)offsetof(blk_vim_state, anchor),
    (jint)offsetof(blk_vim_state, recording),
    (jint)offsetof(blk_vim_state, find_letter),
    (jint)offsetof(blk_vim_state, line_kind),
    (jint)offsetof(blk_vim_state, line_cursor),
    (jint)offsetof(blk_vim_state, line),
    (jint)offsetof(blk_vim_state, question),
    (jint)offsetof(blk_vim_state, keys),
    (jint)offsetof(blk_vim_state, message),
    (jint)offsetof(blk_vim_state, message_level),
    (jint)offsetof(blk_vim_state, reserved),
    (jint)offsetof(blk_vim_state, missing_bytes),
};
static const jint layout_blk_vim_match[] = {
    (jint)sizeof(blk_vim_match),
    (jint)offsetof(blk_vim_match, start),
    (jint)offsetof(blk_vim_match, end),
    (jint)offsetof(blk_vim_match, is_current),
    (jint)offsetof(blk_vim_match, reserved),
};
static const jint layout_blk_vim_event[] = {
    (jint)sizeof(blk_vim_event),
    (jint)offsetof(blk_vim_event, size),
    (jint)offsetof(blk_vim_event, kind),
    (jint)offsetof(blk_vim_event, window_number),
    (jint)offsetof(blk_vim_event, request),
    (jint)offsetof(blk_vim_event, request_number),
    (jint)offsetof(blk_vim_event, flags),
    (jint)offsetof(blk_vim_event, count),
    (jint)offsetof(blk_vim_event, reg),
    (jint)offsetof(blk_vim_event, letter),
    (jint)offsetof(blk_vim_event, level),
    (jint)offsetof(blk_vim_event, text_kind),
    (jint)offsetof(blk_vim_event, reserved),
    (jint)offsetof(blk_vim_event, start),
    (jint)offsetof(blk_vim_event, end),
    (jint)offsetof(blk_vim_event, line_first),
    (jint)offsetof(blk_vim_event, line_last),
    (jint)offsetof(blk_vim_event, name),
    (jint)offsetof(blk_vim_event, text),
    (jint)offsetof(blk_vim_event, missing_bytes),
    (jint)offsetof(blk_vim_event, column),
};
static const jint layout_blk_vim_reply[] = {
    (jint)sizeof(blk_vim_reply),
    (jint)offsetof(blk_vim_reply, size),
    (jint)offsetof(blk_vim_reply, is_failed),
    (jint)offsetof(blk_vim_reply, text_kind),
    (jint)offsetof(blk_vim_reply, reserved),
    (jint)offsetof(blk_vim_reply, text),
    (jint)offsetof(blk_vim_reply, message),
    (jint)offsetof(blk_vim_reply, window_number),
    (jint)offsetof(blk_vim_reply, reserved_more),
};
#endif

static const raw_layout layouts[] = {
    [0] = RAW_LAYOUT(layout_blk_allocator),
    [1] = RAW_LAYOUT(layout_blk_document_options),
    [2] = RAW_LAYOUT(layout_blk_document_info),
    [3] = RAW_LAYOUT(layout_blk_edit),
    [4] = RAW_LAYOUT(layout_blk_command),
    [5] = RAW_LAYOUT(layout_blk_answer),
    [6] = RAW_LAYOUT(layout_blk_place),
    [7] = RAW_LAYOUT(layout_blk_change),
    [8] = RAW_LAYOUT(layout_blk_anchor),
    [9] = RAW_LAYOUT(layout_blk_position),
    [10] = RAW_LAYOUT(layout_blk_save),
    [11] = RAW_LAYOUT(layout_blk_search_options),
    [12] = RAW_LAYOUT(layout_blk_search),
    [13] = RAW_LAYOUT(layout_blk_match),
    [14] = RAW_LAYOUT(layout_blk_grammar),
    [15] = RAW_LAYOUT(layout_blk_token),
    [16] = RAW_LAYOUT(layout_blk_line_colours),
    [17] = RAW_LAYOUT(layout_blk_author),
    [18] = RAW_LAYOUT(layout_blk_selection),
    [19] = RAW_LAYOUT(layout_blk_editor_settings),
    [20] = RAW_LAYOUT(layout_blk_editor_options),
    [21] = RAW_LAYOUT(layout_blk_find),
    [22] = RAW_LAYOUT(layout_blk_range),
    [23] = RAW_LAYOUT(layout_blk_line_range),
    [24] = RAW_LAYOUT(layout_blk_block_indent),
    [25] = RAW_LAYOUT(layout_blk_copied),
    [26] = RAW_LAYOUT(layout_blk_editor_answer),
    [27] = RAW_LAYOUT(layout_blk_piece),
    [28] = RAW_LAYOUT(layout_blk_editor_command),
    [29] = RAW_LAYOUT(layout_blk_snippet_edit),
    [30] = RAW_LAYOUT(layout_blk_snippet),
    [31] = RAW_LAYOUT(layout_blk_snippet_state),
    [32] = RAW_LAYOUT(layout_blk_document_colours_options),
    [33] = RAW_LAYOUT(layout_blk_document_colours_info),
    [34] = RAW_LAYOUT(layout_blk_document_brackets_options),
    [35] = RAW_LAYOUT(layout_blk_document_brackets_info),
    [36] = RAW_LAYOUT(layout_blk_bracket_pair),
    [37] = RAW_LAYOUT(layout_blk_code_token),
    [38] = RAW_LAYOUT(layout_blk_code_inserted),
    [39] = RAW_LAYOUT(layout_blk_code_tokens),
    [40] = RAW_LAYOUT(layout_blk_code_need),
    [41] = RAW_LAYOUT(layout_blk_mark),
    [42] = RAW_LAYOUT(layout_blk_given_token),
    [43] = RAW_LAYOUT(layout_blk_given_answer),
    [44] = RAW_LAYOUT(layout_blk_server_tokens),
    [45] = RAW_LAYOUT(layout_blk_server_edit),
    [46] = RAW_LAYOUT(layout_blk_server_change),
    [47] = RAW_LAYOUT(layout_blk_decoration),
    [48] = RAW_LAYOUT(layout_blk_decoration_options),
    [49] = RAW_LAYOUT(layout_blk_decoration_found),
    [50] = RAW_LAYOUT(layout_blk_view_settings),
    [51] = RAW_LAYOUT(layout_blk_view_options),
    [52] = RAW_LAYOUT(layout_blk_bracket_looks),
    [53] = RAW_LAYOUT(layout_blk_view_info),
    [54] = RAW_LAYOUT(layout_blk_guide),
    [55] = RAW_LAYOUT(layout_blk_guides),
    [56] = RAW_LAYOUT(layout_blk_letter_width),
    [57] = RAW_LAYOUT(layout_blk_hint),
    [58] = RAW_LAYOUT(layout_blk_zone),
    [59] = RAW_LAYOUT(layout_blk_view_hit),
    [60] = RAW_LAYOUT(layout_blk_view_box),
    [61] = RAW_LAYOUT(layout_blk_reader_page),
    [62] = RAW_LAYOUT(layout_blk_row_range),
    [63] = RAW_LAYOUT(layout_blk_frame_row),
    [64] = RAW_LAYOUT(layout_blk_row_piece),
    [65] = RAW_LAYOUT(layout_blk_row_decoration),
    [66] = RAW_LAYOUT(layout_blk_frame_zone),
    [67] = RAW_LAYOUT(layout_blk_frame_selection),
    [68] = RAW_LAYOUT(layout_blk_frame_cursor),
    [69] = RAW_LAYOUT(layout_blk_frame),
    [70] = RAW_LAYOUT(layout_blk_row_letter),
    [71] = RAW_LAYOUT(layout_blk_row_run),
    [72] = RAW_LAYOUT(layout_blk_row_box),
    [73] = RAW_LAYOUT(layout_blk_ruler_part),
    [74] = RAW_LAYOUT(layout_blk_ruler_mark),
    [75] = RAW_LAYOUT(layout_blk_finding_looks),
    [76] = RAW_LAYOUT(layout_blk_finding_options),
    [77] = RAW_LAYOUT(layout_blk_finding_asked),
    [78] = RAW_LAYOUT(layout_blk_finding_state),
    [79] = RAW_LAYOUT(layout_blk_document_indents_options),
    [80] = RAW_LAYOUT(layout_blk_document_indents_info),
    [81] = RAW_LAYOUT(layout_blk_folds_options),
    [82] = RAW_LAYOUT(layout_blk_fold_given),
    [83] = RAW_LAYOUT(layout_blk_folds_command),
    [84] = RAW_LAYOUT(layout_blk_folds_press),
    [85] = RAW_LAYOUT(layout_blk_folds_info),
    [86] = RAW_LAYOUT(layout_blk_fold),
    [87] = RAW_LAYOUT(layout_blk_fold_saved),
    [88] = RAW_LAYOUT(layout_blk_unit_range),
    [89] = RAW_LAYOUT(layout_blk_unit_edit),
    [90] = RAW_LAYOUT(layout_blk_picks_options),
    [91] = RAW_LAYOUT(layout_blk_pick),
    [92] = RAW_LAYOUT(layout_blk_completion_settings),
    [93] = RAW_LAYOUT(layout_blk_completion_options),
    [94] = RAW_LAYOUT(layout_blk_completion_state),
    [95] = RAW_LAYOUT(layout_blk_proposal),
    [96] = RAW_LAYOUT(layout_blk_completion_list),
    [97] = RAW_LAYOUT(layout_blk_completion_answer),
    [98] = RAW_LAYOUT(layout_blk_completion_item),
    [99] = RAW_LAYOUT(layout_blk_completion_accept),
    [100] = RAW_LAYOUT(layout_blk_completion_accepted),
    [101] = RAW_LAYOUT(layout_blk_hint_place),
    [102] = RAW_LAYOUT(layout_blk_hint_label),
    [103] = RAW_LAYOUT(layout_blk_formatting_options),
    [104] = RAW_LAYOUT(layout_blk_formatting_state),
    [105] = RAW_LAYOUT(layout_blk_signatures_options),
    [106] = RAW_LAYOUT(layout_blk_signatures_state),
    [107] = RAW_LAYOUT(layout_blk_suggestions_options),
    [108] = RAW_LAYOUT(layout_blk_suggestion),
    [109] = RAW_LAYOUT(layout_blk_ghost_part),
    [110] = RAW_LAYOUT(layout_blk_suggestions_state),
    [111] = RAW_LAYOUT(layout_blk_next_edit_options),
    [112] = RAW_LAYOUT(layout_blk_next_edit_state),
    [113] = RAW_LAYOUT(layout_blk_offer),
    [114] = RAW_LAYOUT(layout_blk_next_edit_box),
    [115] = RAW_LAYOUT(layout_blk_next_edit_colour),
    [116] = RAW_LAYOUT(layout_blk_next_edit_shown),
    [117] = RAW_LAYOUT(layout_blk_next_edit_end),
    [118] = RAW_LAYOUT(layout_blk_rename_guess),
    [119] = RAW_LAYOUT(layout_blk_echoes_options),
    [120] = RAW_LAYOUT(layout_blk_echo),
    [121] = RAW_LAYOUT(layout_blk_diff_options),
    [122] = RAW_LAYOUT(layout_blk_diff_question),
    [123] = RAW_LAYOUT(layout_blk_diff_info),
    [124] = RAW_LAYOUT(layout_blk_diff_lines),
    [125] = RAW_LAYOUT(layout_blk_diff_change),
    [126] = RAW_LAYOUT(layout_blk_diff_part),
    [127] = RAW_LAYOUT(layout_blk_diff_move),
    [128] = RAW_LAYOUT(layout_blk_smaller_options),
    [129] = RAW_LAYOUT(layout_blk_smaller_question),
    [130] = RAW_LAYOUT(layout_blk_smaller_answer),
    [131] = RAW_LAYOUT(layout_blk_symbol),
    [132] = RAW_LAYOUT(layout_blk_outline_mark),
    [133] = RAW_LAYOUT(layout_blk_problem),
    [134] = RAW_LAYOUT(layout_blk_problems_question),
    [135] = RAW_LAYOUT(layout_blk_reference),
    [136] = RAW_LAYOUT(layout_blk_action),
    [137] = RAW_LAYOUT(layout_blk_actions_filter),
    [138] = RAW_LAYOUT(layout_blk_actions_info),
    [139] = RAW_LAYOUT(layout_blk_headings_options),
    [140] = RAW_LAYOUT(layout_blk_heading),
    [141] = RAW_LAYOUT(layout_blk_lookalike_options),
    [142] = RAW_LAYOUT(layout_blk_tint),
    [143] = RAW_LAYOUT(layout_blk_scan),
    [144] = RAW_LAYOUT(layout_blk_scan_found),
    [145] = RAW_LAYOUT(layout_blk_sticky_options),
    [146] = RAW_LAYOUT(layout_blk_pattern_before),
#ifndef BLINKY_WITHOUT_LARGE
    [147] = RAW_LAYOUT(layout_blk_large_options),
    [148] = RAW_LAYOUT(layout_blk_large_info),
    [149] = RAW_LAYOUT(layout_blk_large_place_info),
    [150] = RAW_LAYOUT(layout_blk_large_undone),
    [151] = RAW_LAYOUT(layout_blk_large_erased),
    [152] = RAW_LAYOUT(layout_blk_large_find_options),
    [153] = RAW_LAYOUT(layout_blk_large_found),
    [154] = RAW_LAYOUT(layout_blk_large_replaced),
    [155] = RAW_LAYOUT(layout_blk_large_page),
    [156] = RAW_LAYOUT(layout_blk_large_counts),
#endif
#ifndef BLINKY_WITHOUT_LSP
    [157] = RAW_LAYOUT(layout_blk_lsp_options),
    [158] = RAW_LAYOUT(layout_blk_lsp_event),
    [159] = RAW_LAYOUT(layout_blk_lsp_start),
    [160] = RAW_LAYOUT(layout_blk_lsp_cell),
    [161] = RAW_LAYOUT(layout_blk_lsp_notebook),
    [162] = RAW_LAYOUT(layout_blk_lsp_cells_change),
    [163] = RAW_LAYOUT(layout_blk_lsp_question),
    [164] = RAW_LAYOUT(layout_blk_lsp_value),
    [165] = RAW_LAYOUT(layout_blk_lsp_answer),
    [166] = RAW_LAYOUT(layout_blk_lsp_item),
    [167] = RAW_LAYOUT(layout_blk_lsp_file_edit),
    [168] = RAW_LAYOUT(layout_blk_lsp_signatures),
#endif
#ifndef BLINKY_WITHOUT_TOGETHER
    [169] = RAW_LAYOUT(layout_blk_together_limits),
    [170] = RAW_LAYOUT(layout_blk_together_options),
    [171] = RAW_LAYOUT(layout_blk_together_info),
    [172] = RAW_LAYOUT(layout_blk_together_answer),
    [173] = RAW_LAYOUT(layout_blk_together_cursors),
    [174] = RAW_LAYOUT(layout_blk_together_present),
#endif
#ifndef BLINKY_WITHOUT_VIM
    [175] = RAW_LAYOUT(layout_blk_vim_options),
    [176] = RAW_LAYOUT(layout_blk_vim_state),
    [177] = RAW_LAYOUT(layout_blk_vim_match),
    [178] = RAW_LAYOUT(layout_blk_vim_event),
    [179] = RAW_LAYOUT(layout_blk_vim_reply),
#endif
};

const native_method *raw_methods(uint32_t *count) {
    *count = sizeof(methods) / sizeof(methods[0]);
    return methods;
}

const raw_layout *raw_layout_of(uint32_t index) {
    const uint32_t count = sizeof(layouts) / sizeof(layouts[0]);
    return index < count ? &layouts[index] : NULL;
}
