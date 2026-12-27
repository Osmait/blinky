#include "api/command_next_model.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define EVERY UINT32_MAX
#define CURSORS_MAX 8U
#define COPY_MAX 131072U
#define ROOMY_BYTES (1U << 18U)
#define STEPS_MAX 24U
#define LETTER_FIRST 33U
#define LETTERS_COUNT 94U // Of ASCII, without the space, which has its own width.
#define COLUMN 8U
#define ROW 16U

typedef struct next_app {
    app_memory memory;
    blk_languages *languages;
    blk_document *document;
    blk_editor *editor;
    blk_document_colours *colours;
    blk_view *view;
} next_app;

typedef struct next_script {
    const uint8_t *data;
    uint32_t left;
    uint32_t seen;
    next_app poor;
    next_app rich;
} next_script;

static uint32_t script_take(next_script *self) {
    if (self->left == 0) return 0;
    const uint32_t byte = *self->data;
    self->data += 1;
    self->left -= 1;
    return byte;
}

static void view_open(next_app *self) {
    blk_view_settings settings = {.size = sizeof(settings)};
    TEST_CHECK(blk_view_settings_usual(&settings) == BLK_OK);
    settings.flags |= BLK_VIEW_MEASURES_LETTERS;
    settings.wrap = BLK_WRAP_ON;
    settings.width = 20U * COLUMN;
    settings.height = 5U * ROW;
    settings.row_height = ROW;
    settings.units = 1;
    settings.narrow = COLUMN;
    settings.wide = 2U * COLUMN;
    settings.control = COLUMN;
    const blk_view_options options = {.size = sizeof(options),
        .spans_max = 2048,
        .zones_max = 16,
        .tall_max = 16,
        .hints_max = 16,
        .hint_bytes_max = 4096,
        .letters_max = 1024,
        .rows_max = 32,
        .text_bytes_max = 16384,
        .row_bytes_max = 1000,
        .pieces_max = 1024,
        .tokens_max = 256,
        .decorations_max = 256,
        .selections_max = 64,
        .allocator = app_allocator(&self->memory),
        .editor = self->editor,
        .settings = &settings};
    TEST_CHECK(blk_view_create(&options, &self->view) == BLK_OK);
}

static void app_open(next_app *self, uint32_t text_bytes_max, uint32_t command_lines) {
    self->memory = (app_memory){.allocations = 0};
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_grammar *const grammars[] = {blk_grammar_typescript()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &self->languages) == BLK_OK);
    static const char text[] = "/* one\n two */ if (a) {\n    b(\"c\");\n}\n";
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = sizeof(text) - 1U,
        .text_bytes_max = text_bytes_max,
        .undo_steps_max = 4096,
        .edits_max = 64,
        .anchors_max = 1024};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    // Two things are not the same with each letter apart, neither in Monaco, and they are not about
    // the loop. Before it closes a bracket, it looks for the other half only if every line has its
    // colours, and does not wait for them. And it forgets which pairs it closed when a command
    // ends.
    const blk_editor_settings settings = {.size = sizeof(settings),
        .close_brackets = BLK_CLOSE_ALWAYS,
        .overtype_closed = BLK_CLOSED_NEVER,
        .delete_closed = BLK_CLOSED_NEVER};
    const blk_editor_options editor = {.size = sizeof(editor),
        .settings = &settings,
        .cursors_max = CURSORS_MAX,
        .allocator = allocator,
        .document = self->document,
        .edits_max = 1024,
        .text_bytes_max = 65536,
        .undo_groups_max = 64,
        .undo_selections_max = 256,
        .line_bytes_max = 4096,
        .sort_lines_max = 64,
        .cursor_undo_selections_max = 64,
        .snippet_markers_max = 64,
        .snippet_bytes_max = 1024};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .lines_max = 4096,
        .command_lines = command_lines,
        .allocator = allocator,
        .languages = self->languages,
        .document = self->document};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, self->languages, 0) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->editor, self->colours) == BLK_OK);
    view_open(self);
}

static void app_close(next_app *self) {
    blk_view_destroy(self->view);
    TEST_CHECK(blk_editor_colours_set(self->editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_document_colours_destroy(self->colours);
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    blk_languages_destroy(self->languages);
    TEST_CHECK(self->memory.alive == 0);
}

static uint32_t width_of(uint8_t letter) {
    return letter == 'i' ? COLUMN / 2U : COLUMN;
}

static void widths_missing_give(next_app *self) {
    blk_letter_width letters[8];
    const uint32_t missing = blk_view_widths_missing(self->view, letters, 8);
    TEST_CHECK(missing > 0);
    const uint32_t count = missing < 8 ? missing : 8;
    for (uint32_t at = 0; at < count; at += 1) letters[at].width = width_of(letters[at].text[0]);
    TEST_CHECK(blk_view_widths_set(self->view, letters, count) == BLK_OK);
}

static void widths_all_give(next_app *self) {
    static blk_letter_width letters[LETTERS_COUNT];
    for (uint32_t at = 0; at < LETTERS_COUNT; at += 1) {
        const uint8_t letter = (uint8_t)(LETTER_FIRST + at);
        letters[at] = (blk_letter_width){
            .text = {letter}, .text_bytes = 1, .width = width_of(letter)};
    }
    TEST_CHECK(blk_view_widths_set(self->view, letters, LETTERS_COUNT) == BLK_OK);
}

// The whole app: what it has to do, and nothing about how a command goes on.
static blk_result poor_run(next_script *self, blk_editor_command command) {
    next_app *app = &self->poor;
    // It has the lines of the document coloured one by one.
    const uint64_t lines = blk_text_end(blk_document_text(app->document)).line + 1U;
    const uint64_t turns_max = 64U + (8U * command.text_bytes) + (2U * lines);
    for (uint64_t turn = 0;; turn += 1) {
        TEST_CHECK(turn < turns_max);
        blk_editor_answer answer = {.size = sizeof(answer)};
        const blk_result result = blk_editor_do(app->editor, &command, &answer);
        const uint32_t next = blk_editor_command_next(&command, result, &answer);
        self->seen |= 1U << next;
        if (next == BLK_NEXT_END) return result;
        if (next == BLK_NEXT_WIDTHS) widths_missing_give(app);
        // Only what it asks for: from the first line that is not known to the one that is needed.
        if (next == BLK_NEXT_COLOURS) (void)blk_document_colours_run(app->colours, 1);
        if (next == BLK_NEXT_ROOM) {
            TEST_CHECK(blk_document_reserve(app->document, answer.missing_bytes) == BLK_OK);
        }
    }
}

static blk_result rich_do(next_app *app, blk_editor_command command) {
    TEST_CHECK(blk_document_colours_run(app->colours, EVERY) == 1);
    blk_editor_answer answer = {.size = sizeof(answer)};
    blk_result result = blk_editor_do(app->editor, &command, &answer);
    while (result == BLK_NEEDS_TOKENS) {
        // The text is another one since the command started.
        TEST_CHECK(answer.is_open == 1);
        TEST_CHECK(blk_document_colours_run(app->colours, EVERY) == 1);
        const blk_editor_command go = {.size = sizeof(go), .kind = BLK_DO_SEQUENCE_CONTINUE};
        result = blk_editor_do(app->editor, &go, &answer);
    }
    return result;
}

static blk_result rich_run(next_app *app, const blk_editor_command *command) {
    if (command->kind != BLK_DO_TYPE || (command->flags & BLK_HOW_KEYBOARD) == 0) {
        return rich_do(app, *command);
    }
    blk_result result = BLK_OK;
    for (uint64_t at = 0; at < command->text_bytes; at += 1) {
        blk_editor_command letter = *command;
        letter.text = &command->text[at];
        letter.text_bytes = 1;
        result = rich_do(app, letter);
        TEST_CHECK(result == BLK_OK || result == BLK_NOTHING_TO_DO);
    }
    return result;
}

static void apps_compare(const next_app *a, const next_app *b) {
    static uint8_t texts[2][COPY_MAX];
    uint64_t sizes[2] = {0};
    TEST_CHECK(
        blk_text_read(blk_document_text(a->document), 0, texts[0], COPY_MAX, &sizes[0]) == BLK_OK);
    TEST_CHECK(
        blk_text_read(blk_document_text(b->document), 0, texts[1], COPY_MAX, &sizes[1]) == BLK_OK);
    TEST_CHECK(sizes[0] < COPY_MAX);
    TEST_CHECK(sizes[0] == sizes[1]);
    TEST_CHECK(memcmp(texts[0], texts[1], (size_t)sizes[0]) == 0);
    blk_selection selections[2][CURSORS_MAX] = {{{0}}};
    const uint32_t count = blk_editor_selections(a->editor, selections[0], CURSORS_MAX);
    TEST_CHECK(count == blk_editor_selections(b->editor, selections[1], CURSORS_MAX));
    for (uint32_t at = 0; at < count; at += 1) {
        TEST_CHECK(selections[0][at].anchor == selections[1][at].anchor);
        TEST_CHECK(selections[0][at].cursor == selections[1][at].cursor);
    }
}

static void script_step(next_script *self) {
    static const char *const texts[] = {"\"", "{\n", "if (a) {\nb('c')\n}\n", "(i, m)", "`${x}`",
        "/* \n */", "  x\n  if (y) {\n z\n }\n", "}", "iiiiiiii mmmmmmmm iiiiiiii mmmmmmmm "};
    static const uint32_t kinds[] = {BLK_DO_TYPE, BLK_DO_TYPE, BLK_DO_TYPE, BLK_DO_PASTE,
        BLK_DO_PASTE, BLK_DO_UP, BLK_DO_DOWN, BLK_DO_LEFT, BLK_DO_ROW_END, BLK_DO_TOP,
        BLK_DO_BOTTOM, BLK_DO_ADD_UP, BLK_DO_ADD_DOWN, BLK_DO_ONE_CURSOR, BLK_DO_DELETE_LEFT,
        BLK_DO_TAB, BLK_DO_LINE_COMMENT, BLK_DO_COPY_LINES, BLK_DO_LINE_AFTER, BLK_DO_REINDENT};
    blk_editor_command command = {.size = sizeof(command),
        .kind = kinds[script_take(self) % (sizeof(kinds) / sizeof(kinds[0]))]};
    const uint32_t how = script_take(self);
    if (command.kind == BLK_DO_TYPE || command.kind == BLK_DO_PASTE) {
        const char *text = texts[how % (sizeof(texts) / sizeof(texts[0]))];
        command.text = (const uint8_t *)text;
        command.text_bytes = strlen(text);
        if ((how & 128U) == 0) command.flags = BLK_HOW_KEYBOARD;
    }
    // Another font, and all of them are missing again.
    if ((how & 64U) != 0) blk_view_widths_clear(self->poor.view);
    const blk_result expected = rich_run(&self->rich, &command);
    TEST_CHECK(poor_run(self, command) == expected);
    apps_compare(&self->poor, &self->rich);
}

uint32_t command_next_model_run(const uint8_t *data, uint32_t size_bytes) {
    static next_script self;
    self = (next_script){.data = data, .left = size_bytes};
    app_open(&self.poor, 48U + script_take(&self), 1);
    app_open(&self.rich, ROOMY_BYTES, 0);
    widths_all_give(&self.rich);
    for (uint32_t step = 0; step < STEPS_MAX && self.left > 0; step += 1) script_step(&self);
    app_close(&self.rich);
    app_close(&self.poor);
    return self.seen;
}
