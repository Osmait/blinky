#include "help.h"

#include "bridge/bridge.h"
#include "test.h"

#include <blinky.h>

#include <stdint.h>
#include <string.h>

static uint64_t memory_of_languages;

blk_piece piece_of(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static blk_bridge_document *document_open(
    const char *text, const char *language, uint32_t counts, uint32_t callers) {
    TEST_CHECK(blk_bridge_languages() != NULL);
    if (memory_of_languages == 0) memory_of_languages = blk_bridge_memory_taken();
    const blk_bridge_document_options options = {.text = piece_of(text),
        .language = blk_bridge_language_find(piece_of(language)),
        .counts = counts,
        .callers = callers,
        .cursors_max = 100};
    blk_bridge_document *document = NULL;
    TEST_CHECK(blk_bridge_document_open(&options, &document) == BLK_OK);
    return document;
}

blk_bridge_document *document_of(const char *text, const char *language, uint32_t counts) {
    return document_open(text, language, counts, BLK_BRIDGE_CALLERS_ONE_THREAD);
}

blk_bridge_document *shared_document_of(const char *text, const char *language, uint32_t counts) {
    return document_open(text, language, counts, BLK_BRIDGE_CALLERS_ONE_AT_A_TIME);
}

void enter(blk_bridge_document *document) {
    TEST_CHECK(blk_bridge_enter(document) == BLK_OK);
}

blk_bridge_editor *editor_of(blk_bridge_document *document) {
    blk_bridge_editor *editor = NULL;
    const blk_editor_settings settings = blk_bridge_settings_of(document);
    TEST_CHECK(blk_bridge_editor_open(document, &settings, &editor) == BLK_OK);
    return editor;
}

blk_bridge_view *view_of(blk_bridge_editor *editor) {
    blk_view_settings look = blk_bridge_look(1, 0);
    look.width = 40;
    look.height = 10;
    blk_bridge_view *view = NULL;
    const blk_bridge_view_options options = {.settings = &look};
    TEST_CHECK(blk_bridge_view_open(editor, &options, &view) == BLK_OK);
    return view;
}

void text_is(blk_bridge_document *document, const char *expected) {
    const blk_bridge_text text = blk_bridge_document_text(document);
    const size_t bytes = strlen(expected);
    TEST_CHECK(blk_text_end(text.text).byte == bytes);
    blk_bridge_bytes copy = {.used = 0};
    TEST_CHECK(blk_bridge_bytes_grow(&copy, bytes + 1U));
    blk_bridge_text_copy(&text, (blk_range){.end = bytes}, copy.items);
    TEST_CHECK(memcmp(copy.items, expected, bytes) == 0);
    blk_bridge_bytes_free(&copy);
}

blk_result run(blk_bridge_editor *editor, uint32_t kind, const char *text) {
    const blk_piece piece = piece_of(text);
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = kind == BLK_DO_TYPE ? BLK_HOW_KEYBOARD : 0U,
        .text = piece.text,
        .text_bytes = piece.text_bytes};
    return blk_bridge_editor_run(editor, &command);
}

void cursor_is(blk_bridge_editor *editor, uint64_t place) {
    blk_bridge_bytes found = {.used = 0};
    TEST_CHECK(blk_bridge_editor_selections(editor, &found) == BLK_OK);
    TEST_CHECK(found.used == sizeof(blk_selection));
    const blk_selection *selection = (const blk_selection *)(const void *)found.items;
    TEST_CHECK(selection->anchor == place && selection->cursor == place);
    blk_bridge_bytes_free(&found);
}

void memory_is_back(void) {
    TEST_CHECK(blk_bridge_memory_taken() == memory_of_languages);
}
