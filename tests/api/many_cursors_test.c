// What a person does with thousands of cursors and the usual limits of the document and the editor.
#define BLK_UNSTABLE
#include "blinky.h"

#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LINES_MAX 10000U
#define LINE_BYTES 6U // Four spaces, a letter and the line break.

typedef struct world {
    app_memory memory;
    blk_languages *languages;
    blk_document *document;
    blk_editor *editor;
    uint32_t cursors;
} world;

static const uint8_t line_text[LINE_BYTES] = {' ', ' ', ' ', ' ', 'a', '\n'};
static uint8_t text[LINES_MAX * LINE_BYTES];
static uint8_t made[1U << 20U];
static blk_selection selections[LINES_MAX];

// A cursor at the end of each line, which is `    a`. Zero is the usual room for anchors.
static void world_open(world *self, uint32_t cursors, uint32_t anchors_max) {
    TEST_CHECK(cursors <= LINES_MAX);
    *self = (world){.cursors = cursors};
    for (uint32_t line = 0; line < cursors; line += 1) {
        (void)memcpy(&text[(size_t)line * LINE_BYTES], line_text, LINE_BYTES);
        const uint64_t at = (UINT64_C(1) * line * LINE_BYTES) + LINE_BYTES - 1U;
        selections[line] = (blk_selection){.anchor = at, .cursor = at};
    }
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = text,
        .text_bytes = (uint64_t)cursors * LINE_BYTES,
        .text_bytes_max = 1U << 26U,
        .anchors_max = anchors_max};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options options = {.size = sizeof(options),
        .allocator = allocator,
        .document = self->document,
        .settings = {.size = sizeof(blk_editor_settings)}};
    TEST_CHECK(blk_editor_create(&options, &self->editor) == BLK_OK);
    const blk_grammar *grammars[] = {blk_grammar_typescript()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &self->languages) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, self->languages, 0) == BLK_OK);
    TEST_CHECK(blk_editor_select(self->editor, selections, cursors, NULL) == BLK_OK);
}

static void world_close(world *self) {
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    blk_languages_destroy(self->languages);
    TEST_CHECK(self->memory.alive == 0);
}

static blk_result run(world *self, uint32_t kind, const char *typed) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = typed == NULL ? 0 : BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)typed,
        .text_bytes = typed == NULL ? 0 : strlen(typed)};
    return blk_editor_do(self->editor, &command, NULL);
}

// Whether the text is the same line again and again.
static void lines_are(const world *self, const char *line, uint32_t count) {
    const size_t bytes = strlen(line);
    uint64_t size = 0;
    TEST_CHECK(
        blk_text_read(blk_document_text(self->document), 0, made, sizeof(made), &size) == BLK_OK);
    TEST_CHECK(size == bytes * count);
    for (uint32_t index = 0; index < count; index += 1) {
        TEST_CHECK(memcmp(&made[index * bytes], line, bytes) == 0);
    }
}

// Each Enter cleans the blanks of the one before, if there is room for so many edits.
static void enter_works_each_time(void) {
    world self;
    world_open(&self, 8500, 0);
    for (uint32_t key = 0; key < 4; key += 1) {
        TEST_CHECK(run(&self, BLK_DO_TYPE, "\n") == BLK_OK);
        TEST_CHECK(blk_editor_selections(self.editor, NULL, 0) == self.cursors);
    }
    TEST_CHECK(blk_text_end(blk_document_text(self.document)).line == UINT64_C(5) * self.cursors);
    world_close(&self);
}

static void a_pair_closes_at_every_cursor(void) {
    static const uint32_t cursors[] = {1000, 1025, LINES_MAX};
    for (uint32_t index = 0; index < sizeof(cursors) / sizeof(cursors[0]); index += 1) {
        world self;
        world_open(&self, cursors[index], 0);
        TEST_CHECK(run(&self, BLK_DO_TYPE, "(") == BLK_OK);
        lines_are(&self, "    a()\n", self.cursors);
        TEST_CHECK(run(&self, BLK_DO_TYPE, ")") == BLK_OK);
        lines_are(&self, "    a()\n", self.cursors);
        world_close(&self);
    }
}

// Without room to remember what it closed, it does not close it. So nobody gets `())`.
static void without_room_a_pair_does_not_close(void) {
    world self;
    world_open(&self, 1, 2);
    TEST_CHECK(run(&self, BLK_DO_TYPE, "(") == BLK_OK);
    lines_are(&self, "    a(\n", 1);
    TEST_CHECK(run(&self, BLK_DO_TYPE, ")") == BLK_OK);
    lines_are(&self, "    a()\n", 1);
    world_close(&self);
}

static void a_snippet_goes_to_every_cursor(void) {
    static const char source[] = "for ${1:i} in $2 {$0}";
    world self;
    world_open(&self, 1000, 0);
    const blk_snippet snippet = {.size = sizeof(snippet),
        .text = {.text = (const uint8_t *)source, .text_bytes = sizeof(source) - 1U}};
    TEST_CHECK(blk_editor_snippet(self.editor, &snippet, NULL) == BLK_OK);
    lines_are(&self, "    afor i in  {}\n", self.cursors);
    TEST_CHECK(run(&self, BLK_DO_SNIPPET_NEXT, NULL) == BLK_OK);
    TEST_CHECK(run(&self, BLK_DO_TYPE, "x") == BLK_OK);
    lines_are(&self, "    afor i in x {}\n", self.cursors);
    world_close(&self);
}

// The selections of the first two letters after the blanks are the same letters after the command.
static void selections_check(const world *self, uint32_t line_bytes, uint32_t from) {
    TEST_CHECK(blk_editor_selections(self->editor, selections, LINES_MAX) == self->cursors);
    for (uint32_t index = 0; index < self->cursors; index += 1) {
        const uint64_t start = (uint64_t)index * line_bytes;
        TEST_CHECK(selections[index].anchor == start + from);
        TEST_CHECK(selections[index].cursor == start + from + 1U);
    }
}

static void the_commands_of_lines_keep_the_selections(void) {
    static const uint32_t rooms[] = {0, 4000};
    for (uint32_t index = 0; index < 2; index += 1) {
        world self;
        world_open(&self, 1000, rooms[index]);
        for (uint32_t at = 0; at < self.cursors; at += 1) selections[at].anchor -= 1U;
        TEST_CHECK(blk_editor_select(self.editor, selections, self.cursors, NULL) == BLK_OK);
        TEST_CHECK(run(&self, BLK_DO_LINE_COMMENT, NULL) == BLK_OK);
        lines_are(&self, "    // a\n", self.cursors);
        selections_check(&self, 9, 7);
        world_close(&self);
    }
}

// The app knows it: nothing changes, and before the selections were lost without a word.
static void without_room_for_the_selections_nothing_changes(void) {
    world self;
    world_open(&self, 1000, 1999);
    for (uint32_t at = 0; at < self.cursors; at += 1) selections[at].anchor -= 1U;
    TEST_CHECK(blk_editor_select(self.editor, selections, self.cursors, NULL) == BLK_OK);
    TEST_CHECK(run(&self, BLK_DO_LINE_COMMENT, NULL) == BLK_LIMIT_REACHED);
    lines_are(&self, "    a\n", self.cursors);
    selections_check(&self, LINE_BYTES, 4);
    TEST_CHECK(run(&self, BLK_DO_TYPE, "b") == BLK_OK);
    lines_are(&self, "    b\n", self.cursors);
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(enter_works_each_time),
        TEST_CASE(a_pair_closes_at_every_cursor),
        TEST_CASE(without_room_a_pair_does_not_close),
        TEST_CASE(a_snippet_goes_to_every_cursor),
        TEST_CASE(the_commands_of_lines_keep_the_selections),
        TEST_CASE(without_room_for_the_selections_nothing_changes),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
