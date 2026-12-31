#include "vim_world.h"

#include "blinky.h"
#include "blinky_vim.h"

#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define COLUMN_WIDTH 8U
#define ROW_HEIGHT 16U
#define ASKED_MAX 1000U

blk_piece vim_piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

blk_view_settings vim_world_settings(uint32_t columns, uint32_t rows) {
    blk_view_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_view_settings_usual(&settings) == BLK_OK);
    settings.width = (columns * COLUMN_WIDTH) + 2U;
    settings.height = rows * ROW_HEIGHT;
    settings.row_height = ROW_HEIGHT;
    settings.units = 1;
    settings.narrow = COLUMN_WIDTH;
    settings.wide = 2U * COLUMN_WIDTH;
    settings.control = 2U * COLUMN_WIDTH;
    settings.wrap = BLK_WRAP_ON;
    settings.bar_width = 0;
    settings.bar_height = 0;
    settings.rows_around = 0;
    settings.break_before = vim_piece(
        ""); // As `'nolinebreak'`: a line is cut where it does not fit.
    settings.break_after = vim_piece("");
    return settings;
}

static void world_view(vim_world *self, vim_world_size size) {
    blk_view_settings settings = vim_world_settings(size.columns, size.rows);
    settings.direction = size.direction;
    const blk_view_options options = {.size = sizeof(options),
        .spans_max = 2048,
        .zones_max = 1,
        .tall_max = 1,
        .hints_max = 4,
        .hint_bytes_max = 512,
        .letters_max = 1024,
        .rows_max = 64,
        .text_bytes_max = 65536,
        .row_bytes_max = 1000,
        .pieces_max = 1024,
        .tokens_max = 256,
        .decorations_max = 16,
        .selections_max = 64,
        .bidi_bytes_max = size.bidi_bytes,
        .allocator = app_allocator(&self->memory),
        .editor = self->editor,
        .settings = &settings};
    TEST_CHECK(blk_view_create(&options, &self->view) == BLK_OK);
}

static void world_language(vim_world *self, const blk_grammar *grammar) {
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &self->languages) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, self->languages, 0) == BLK_OK);
}

static void world_editor(vim_world *self, blk_editor **editor) {
    const blk_editor_settings settings = {.size = sizeof(settings), .tab_size = 8};
    const blk_editor_options options = {.size = sizeof(options),
        .cursors_max = 1000,
        .allocator = app_allocator(&self->memory),
        .document = self->document,
        // The editor has nothing to do here but its cursors, and the corpus opens one for each
        // case.
        .edits_max = 1000,
        .text_bytes_max = 4096,
        .undo_groups_max = 16,
        .undo_selections_max = 2000,
        .line_bytes_max = 4096,
        .closed_max = 1000,
        .compose_bytes_max = 4096,
        .sort_lines_max = 64,
        .cursor_undo_selections_max = 2000,
        .find_bytes_max = 1024,
        .snippet_markers_max = 1024,
        .snippet_bytes_max = 16384,
        .snippet_edits_max = 16,
        .linked_ranges_max = 16,
        .settings = &settings};
    TEST_CHECK(blk_editor_create(&options, editor) == BLK_OK);
}

/// Each bit puts one limit at the least value that `blk_vim_create` takes. The tests know
/// some by a name, as VIM_WORLD_LEAST_KEYS.
static void world_least(blk_vim_options *options, uint32_t least) {
    const struct {
        uint32_t *limit;
        uint32_t value;
    } all[] = {{&options->keys_max, 1}, {&options->repeat_keys_max, 1}, {&options->mappings_max, 1},
        {&options->mapping_keys_max, 1}, {&options->insert_bytes_max, 16},
        {&options->block_rows_max, 1}, {&options->events_max, 1}, {&options->event_bytes_max, 1024},
        {&options->history_bytes_max, 2048}, {&options->text_bytes_max, 1},
        {&options->work_bytes_max, 1U << 16U}, {&options->actions_max, 1},
        {&options->commands_max, 1}};
    for (uint32_t index = 0; index < sizeof(all) / sizeof(all[0]); index += 1) {
        if ((least >> index & 1U) != 0) *all[index].limit = all[index].value;
    }
}

void vim_world_open(vim_world *self, blk_piece text, uint64_t cursor, vim_world_size size) {
    *self = (vim_world){.time = 1000, .has_one_key = (size.least & VIM_WORLD_LEAST_KEYS) != 0};
    const blk_document_options document = {.size = sizeof(document),
        .allocator = app_allocator(&self->memory),
        .text = text.text,
        .text_bytes = text.text_bytes,
        .text_bytes_max = size.document_bytes > 0 ? size.document_bytes : WORLD_DOCUMENT_BYTES,
        .undo_steps_max = size.undo_steps > 0 ? size.undo_steps : VIM_WORLD_UNDO_STEPS,
        .anchors_max = 8192};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    world_editor(self, &self->editor);
    const blk_selection at = {.anchor = cursor, .cursor = cursor};
    TEST_CHECK(blk_editor_select(self->editor, &at, 1, NULL) == BLK_OK);
    if (size.grammar != NULL) world_language(self, size.grammar);
    if (size.rows > 0) world_view(self, size);
    blk_vim_options options = {.size = sizeof(options),
        .work_bytes_max = size.work_bytes > 0 ? size.work_bytes : 1U << 19U,
        .text_bytes_max = 1U << 18U,
        .keys_max = 4096,
        .repeat_keys_max = size.repeat_keys > 0 ? size.repeat_keys : 4096U,
        .mappings_max = 64,
        .mapping_keys_max = 1024,
        .insert_bytes_max = 1U << 14U,
        .block_rows_max = 1000,
        .windows_max = 2,
        .events_max = 64,
        .event_bytes_max = 1U << 14U,
        .actions_max = 32,
        .commands_max = 16,
        .history_bytes_max = 1U << 14U,
        .flags = size.flags,
        .allocator = app_allocator(&self->memory)};
    world_least(&options, size.least);
    TEST_CHECK(blk_vim_create(&options, &self->vim) == BLK_OK);
    TEST_CHECK(blk_vim_window_open(
                   self->vim, self->document, self->editor, self->view, &self->window) == BLK_OK);
#ifdef VIM_WORLD_WAITS // With the module of `waiting.c`: each command waits for room once.
    self->gives_room = true;
#endif
}

void vim_world_close(vim_world *self) {
    blk_vim_destroy(self->vim);
    if (self->view != NULL) blk_view_destroy(self->view);
    blk_editor_destroy(self->editor);
    if (self->other != NULL) blk_editor_destroy(self->other);
    if (self->languages != NULL) blk_languages_destroy(self->languages);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    TEST_CHECK(self->memory.alive == 0);
}

void vim_world_split(vim_world *self) {
    TEST_CHECK(self->other == NULL);
    world_editor(self, &self->other);
    TEST_CHECK(blk_vim_window_open(
                   self->vim, self->document, self->other, NULL, &self->other_window) == BLK_OK);
}

void vim_world_go(vim_world *self) {
    TEST_CHECK(self->other != NULL);
    blk_editor *editor = self->editor;
    const uint32_t window = self->window;
    self->editor = self->other;
    self->window = self->other_window;
    self->other = editor;
    self->other_window = window;
}

void vim_world_edit(vim_world *self, uint64_t start, uint64_t end, const char *text) {
    const blk_piece piece = vim_piece(text);
    const blk_edit edit = {
        .start = start, .end = end, .text = piece.text, .text_bytes = piece.text_bytes};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self->document, &command, NULL) == BLK_OK);
}

void vim_world_select(vim_world *self, uint64_t anchor, uint64_t cursor) {
    const blk_selection at = {.anchor = anchor, .cursor = cursor};
    TEST_CHECK(blk_editor_select(self->editor, &at, 1, NULL) == BLK_OK);
}

void vim_world_click(vim_world *self, uint64_t place) {
    vim_world_select(self, place, place);
    TEST_CHECK(blk_vim_window_follow(self->vim, self->window, 1) == BLK_OK);
}

blk_result vim_world_give_room(vim_world *self, blk_result result) {
    blk_result last = result;
    blk_vim_event event = {.size = sizeof(event)};
    blk_document_info info = {.size = sizeof(info)};
    uint64_t version = 0;
    uint32_t asked = 0; // Since the text changed.
    while (self->gives_room && blk_vim_event_next(self->vim, &event) == BLK_OK) {
        const bool is_said = event.kind == BLK_VIM_EVENT_MESSAGE ||
                             event.kind == BLK_VIM_EVENT_BELL;
        if (is_said) self->said += 1;
        // This app has no command, and what comes after one goes on where it is.
        if (event.request == BLK_VIM_REQUEST_COMMAND && (event.flags & BLK_VIM_EVENT_WAITS) != 0) {
            const blk_vim_reply done = {.size = sizeof(done)};
            last = blk_vim_answer(self->vim, event.request_number, &done, self->time);
        }
        if (event.kind != BLK_VIM_EVENT_REQUEST || event.request != BLK_VIM_REQUEST_ROOM) continue;
        TEST_CHECK((event.flags & BLK_VIM_EVENT_WAITS) != 0);
        TEST_CHECK(event.missing_bytes > 0);
        // What has its room is done, and does not ask for it for ever.
        TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
        asked = info.version == version ? asked + 1U : 0U;
        version = info.version;
        TEST_CHECK(asked < ASKED_MAX);
        TEST_CHECK(vim_world_state(self).missing_bytes == event.missing_bytes);
        TEST_CHECK((vim_world_state(self).flags & BLK_VIM_STATE_WAITING) != 0);
        if (event.missing_bytes != WORLD_BYTES_NOT_MISSING) {
            TEST_CHECK(blk_document_reserve(self->document, event.missing_bytes) == BLK_OK);
        }
        const blk_vim_reply reply = {.size = sizeof(reply)};
        last = blk_vim_answer(self->vim, event.request_number, &reply, self->time);
        self->rooms_given += 1;
    }
    return last;
}

blk_result vim_world_keys(vim_world *self, const char *keys) {
    self->time += 10;
    return vim_world_give_room(
        self, blk_vim_keys(self->vim, self->window, vim_piece(keys), BLK_VIM_KEYS_MAP, self->time));
}

blk_result vim_world_command(vim_world *self, const char *line) {
    self->time += 10;
    return vim_world_give_room(
        self, blk_vim_command(self->vim, self->window, vim_piece(line), self->time));
}

blk_vim_state vim_world_state(vim_world *self) {
    blk_vim_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_vim_state_get(self->vim, self->window, &state) == BLK_OK);
    return state;
}

uint32_t vim_world_text(vim_world *self, char *bytes, uint32_t bytes_max) {
    const blk_text *text = blk_document_text(self->document);
    const uint64_t size = blk_text_end(text).byte;
    uint64_t copied = 0;
    TEST_CHECK(size < bytes_max);
    TEST_CHECK(blk_text_read(text, 0, (uint8_t *)bytes, size, &copied) == BLK_OK);
    TEST_CHECK(copied == size);
    bytes[size] = 0;
    return (uint32_t)size;
}

void vim_world_check(vim_world *self, const char *text, uint64_t cursor) {
    static char now[WORLD_DOCUMENT_BYTES + 1U];
    (void)vim_world_text(self, now, sizeof(now));
    const blk_vim_state state = vim_world_state(self);
    if (strcmp(now, text) != 0) (void)fprintf(stderr, "[%s] is not [%s]\n", now, text);
    if (state.cursor != cursor) (void)fprintf(stderr, "at %u\n", (uint32_t)state.cursor);
    TEST_CHECK(strcmp(now, text) == 0);
    TEST_CHECK(state.cursor == cursor);
}

#define ROW_BYTES 4096U

void vim_world_rows(const vim_row *rows, uint32_t count) {
    uint32_t wrong = 0;
    TEST_CHECK(count > 0);
    for (uint32_t index = 0; index < count; index += 1) {
        const vim_row *row = &rows[index];
        char after[ROW_BYTES];
        vim_world world;
        vim_world_open(
            &world, vim_piece(row->text), 0, (vim_world_size){.columns = 80, .rows = 22});
        world.gives_room = true; // And it answers the commands that are not here.
        (void)vim_world_keys(&world, row->keys);
        (void)vim_world_text(&world, after, sizeof(after));
        const blk_vim_state state = vim_world_state(&world);
        if (strcmp(after, row->after) != 0 || state.cursor != row->cursor) {
            wrong += 1;
            (void)fprintf(stderr, "[%s] %s\n  gives [%s] at %u, and not [%s] at %u\n", row->text,
                row->keys, after, (uint32_t)state.cursor, row->after, (uint32_t)row->cursor);
        }
        vim_world_close(&world);
    }
    TEST_CHECK(wrong == 0);
}
