#include "api/view_world.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LINES_MAX 500U
#define TEXT_USUAL (1U << 20U)

blk_view_settings view_world_settings(void) {
    blk_view_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_view_settings_usual(&settings) == BLK_OK);
    settings.width = (uint32_t)(20U * WORLD_COLUMN);
    settings.height = (uint32_t)(5U * WORLD_ROW);
    settings.row_height = (uint32_t)WORLD_ROW;
    settings.units = 4;
    settings.narrow = 8;
    settings.wide = 16;
    settings.control = 8;
    settings.reveal_right = 0;
    settings.columns_after = 0;
    return settings;
}

blk_view_options view_world_options(view_world *self) {
    return (blk_view_options){.size = sizeof(blk_view_options),
        .spans_max = 2048,
        .zones_max = 16,
        .tall_max = 16,
        .hints_max = 16,
        .hint_bytes_max = 4096,
        .letters_max = 128,
        .rows_max = 32,
        .text_bytes_max = 16384,
        .row_bytes_max = 1000,
        .pieces_max = 1024,
        .tokens_max = 256,
        .decorations_max = 256,
        .selections_max = 64,
        .allocator = app_allocator(&self->memory),
        .editor = self->editor,
        .settings = view_world_settings()};
}

void view_world_open(view_world *self, const char *text, const blk_view_settings *settings) {
    *self = (view_world){.memory = {.allocations = 0}};
    const uint64_t bytes = strlen(text);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = app_allocator(&self->memory),
        .text = (const uint8_t *)text,
        .text_bytes = bytes,
        .text_bytes_max = bytes > TEXT_USUAL ? bytes : TEXT_USUAL};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .cursors_max = WORLD_CURSORS_MAX,
        .allocator = app_allocator(&self->memory),
        .document = self->document,
        .settings = {.size = sizeof(blk_editor_settings)}};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    blk_view_options options = view_world_options(self);
    if (settings != NULL) options.settings = *settings;
    TEST_CHECK(blk_view_create(&options, &self->view) == BLK_OK);
    TEST_CHECK(self->memory.alive == 3);
}

void view_world_close(view_world *self) {
    blk_view_destroy(self->view);
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

blk_frame view_world_frame(view_world *self) {
    blk_frame frame = {.size = sizeof(frame)};
    TEST_CHECK(blk_view_frame(self->view, &frame) == BLK_OK);
    TEST_CHECK(frame.left_out == 0);
    return frame;
}

blk_view_info view_world_info(view_world *self) {
    blk_view_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_view_info_get(self->view, &info) == BLK_OK);
    return info;
}

void view_world_row_is(const blk_frame *frame, uint32_t row, const char *expected) {
    TEST_CHECK(row < frame->rows_count);
    const blk_frame_row *own = &frame->rows[row];
    TEST_CHECK(own->bytes == strlen(expected));
    TEST_CHECK(own->text + own->bytes <= frame->text_bytes);
    TEST_CHECK(memcmp(&frame->text[own->text], expected, own->bytes) == 0);
}

blk_result view_world_run(view_world *self, uint32_t kind, const char *text) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .text = (const uint8_t *)text,
        .text_bytes = text == NULL ? 0 : strlen(text)};
    return blk_editor_do(self->editor, &command, NULL);
}

void view_world_cursor(view_world *self, uint64_t place) {
    const blk_selection one = {.anchor = place, .cursor = place};
    TEST_CHECK(blk_editor_select(self->editor, &one, 1, NULL) == BLK_OK);
}

const char *view_world_lines(uint32_t count) {
    static char text[(LINES_MAX * 4U) + 1U];
    TEST_CHECK(count > 0 && count <= LINES_MAX);
    for (uint32_t line = 0; line < count; line += 1) {
        char *to = &text[(size_t)line * 4U];
        to[0] = (char)('0' + (line / 100U));
        to[1] = (char)('0' + (line / 10U % 10U));
        to[2] = (char)('0' + (line % 10U));
        to[3] = '\n';
    }
    text[(count * 4U) - 1U] = 0;
    return text;
}
