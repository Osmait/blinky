// The colours of the lines of a document, as an app uses them. What the keys do with them is in
// `editor_test.c`, and what a frame does, in `view_frame_test.c`.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/brackets_world.h"
#include "api/view_world.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static blk_document_colours_options colours_options(brackets_world *self, blk_document *document) {
    return (blk_document_colours_options){.size = sizeof(blk_document_colours_options),
        .allocator = app_allocator(&self->world.memory),
        .languages = self->languages,
        .document = document};
}

static void lines_get_their_colours(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "const a = 1;\nb\nc");
    const blk_frame frame = view_world_frame(&self.world);
    const uint8_t *name = NULL;
    uint64_t bytes = 0;
    const uint32_t token = frame.pieces[frame.rows[0].pieces].token;
    TEST_CHECK(blk_document_colours_type(self.colours, token, &name, &bytes) == BLK_OK);
    TEST_CHECK(bytes == 10 && memcmp(name, "keyword.ts", 10) == 0);
    TEST_CHECK(blk_document_colours_type(self.colours, UINT32_MAX, &name, &bytes) == BLK_INVALID);
    TEST_CHECK(blk_document_colours_language_set(self.colours, 1) == BLK_INVALID);
    // From the start again, some lines in each call.
    TEST_CHECK(blk_document_colours_language_set(self.colours, 0) == BLK_OK);
    TEST_CHECK(blk_document_colours_run(self.colours, 1) == 0);
    TEST_CHECK(blk_document_colours_run(self.colours, 2) == 1);
    brackets_world_close(&self);
}

static void of_another_document(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "a");
    static view_world other;
    view_world_open(&other, "b", NULL);
    blk_document_colours_options options = colours_options(&self, other.document);
    blk_document_colours *colours = NULL;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self.world.editor, colours) == BLK_INVALID);
    blk_document_colours_destroy(colours);
    options.language = 1;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_INVALID);
    options.language = BLK_LANGUAGE_UNKNOWN;
    self.world.memory.fails_at = self.world.memory.allocations + 1U;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OUT_OF_MEMORY);
    self.world.memory.fails_at = 0;
    options.size = 1;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_INVALID);
    view_world_close(&other);
    brackets_world_close(&self);
}

static void colours_leave_first(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "()");
    TEST_CHECK(blk_editor_colours_set(self.world.editor, NULL) == BLK_OK);
    blk_document_colours_destroy(self.colours);
}

static void the_brackets_go_before_their_colours(void) {
    TEST_CHECK_ASSERTS(colours_leave_first, "made->brackets == NULL");
}

// Colours that have no language are drawn too, and taking it away takes its colours (#45).
static void without_a_language(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "const a = 1;");
    blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[0].pieces_count > 1);
    const uint64_t stamp = frame.rows[0].stamp;
    TEST_CHECK(blk_document_colours_language_set(self.colours, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[0].stamp != stamp);
    TEST_CHECK(frame.rows[0].pieces_count == 1);
    brackets_world_close(&self);
    static view_world other;
    view_world_open(&other, "var a", NULL);
    const blk_allocator allocator = app_allocator(&other.memory);
    blk_languages *languages = NULL;
    const blk_grammar *grammar = blk_grammar_javascript();
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &languages) == BLK_OK);
    const blk_document_colours_options options = {.size = sizeof(options),
        .allocator = allocator,
        .languages = languages,
        .document = other.document,
        .language = BLK_LANGUAGE_UNKNOWN};
    blk_document_colours *colours = NULL;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(other.editor, colours) == BLK_OK);
    frame = view_world_frame(&other);
    view_world_row_is(&frame, 0, "var a");
    TEST_CHECK(blk_editor_colours_set(other.editor, NULL) == BLK_OK);
    blk_document_colours_destroy(colours);
    blk_languages_destroy(languages);
    view_world_close(&other);
}

// Any number in a limit is taken or refused, and it never ends the program (#70).
static void any_limit_is_good_or_not(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "a");
    blk_document_colours_options options = colours_options(&self, self.world.document);
    blk_document_colours *colours = NULL;
    options.lines_max = 1;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_INVALID);
    options.lines_max = 2;
    options.command_lines = 1;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OK);
    blk_document_colours_destroy(colours);
    options.lines_max = UINT32_MAX;
    options.command_lines = UINT32_MAX;
    self.world.memory.fails_at = self.world.memory.allocations + 1U;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OUT_OF_MEMORY);
    self.world.memory.fails_at = 0;
    brackets_world_close(&self);
}

static blk_document_colours_info info_of(blk_document_colours *colours) {
    blk_document_colours_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_colours_info_get(colours, &info) == BLK_OK);
    return info;
}

// The lines after the last one with room are plain, and an app can know it.
static void lines_without_room(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "a\nb\nc\nvar d");
    blk_document_colours_info info = info_of(self.colours);
    TEST_CHECK(info.lines_known == 4 && info.lines_max > 4 && info.is_full == 0);
    // An edit of the app, which nobody told to them.
    const blk_edit edit = {.start = 2, .end = 2, .text = (const uint8_t *)"x\n", .text_bytes = 2};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(self.world.document, &command, NULL) == BLK_OK);
    TEST_CHECK(info_of(self.colours).lines_known == 1);
    info.size = 1;
    TEST_CHECK(blk_document_colours_info_get(self.colours, &info) == BLK_INVALID);
    blk_document_colours_options options = colours_options(&self, self.world.document);
    options.lines_max = 4;
    blk_document_colours *few = NULL;
    TEST_CHECK(blk_document_colours_create(&options, &few) == BLK_OK);
    TEST_CHECK(info_of(few).lines_known == 0);
    TEST_CHECK(blk_document_colours_run(few, 100) == 1);
    info = info_of(few);
    TEST_CHECK(info.lines_known == 3 && info.lines_max == 3 && info.is_full == 1);
    blk_document_colours_destroy(few);
    options.lines_max = 6;
    TEST_CHECK(blk_document_colours_create(&options, &few) == BLK_OK);
    TEST_CHECK(blk_document_colours_run(few, 100) == 1);
    info = info_of(few);
    TEST_CHECK(info.lines_known == 5 && info.lines_max == 5 && info.is_full == 0);
    blk_document_colours_destroy(few);
    brackets_world_close(&self);
}

// A view paints again a line that had no room, once there is some.
static void a_view_paints_what_gets_room(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    brackets_world_open(&self, "a\nb\nc\nvar d");
    blk_document_colours_options options = colours_options(&self, self.world.document);
    options.lines_max = 3;
    blk_document_colours *few = NULL;
    TEST_CHECK(blk_document_colours_create(&options, &few) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self.world.editor, few) == BLK_OK);
    TEST_CHECK(blk_document_colours_run(few, 100) == 1);
    blk_frame frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[3].pieces_count == 1);
    const uint64_t stamp = frame.rows[3].stamp;
    frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[3].stamp == stamp);
    TEST_CHECK(blk_document_reserve(self.world.document, 1) == BLK_OK);
    frame = view_world_frame(&self.world);
    TEST_CHECK(frame.rows[3].stamp != stamp);
    TEST_CHECK(frame.rows[3].pieces_count > 1);
    TEST_CHECK(info_of(few).is_full == 0);
    TEST_CHECK(blk_editor_colours_set(self.world.editor, NULL) == BLK_OK);
    blk_document_colours_destroy(few);
    brackets_world_close(&self);
}

#define RAW_LINES 3000U // With as many names as half of them, and there is room for 2,048.
#define RAW_BYTES 16U

// Each line opens a string that ends with a name of its own, which is a state that nobody had.
static void raw_strings_write(blk_document *document, char mark, uint32_t *bytes) {
    static char text[RAW_LINES * RAW_BYTES + 1U];
    uint32_t size = 0;
    for (uint32_t line = 0; line < RAW_LINES; line += 1) {
        const int more = snprintf(&text[size], RAW_BYTES + 1U,
            line % 2U == 0 ? "R\"%c%05u(\n" : ")%c%05u\";\n", mark, line / 2U);
        TEST_CHECK(more > 0 && more <= (int)RAW_BYTES);
        size += (uint32_t)more;
    }
    const blk_edit edit = {
        .start = 0, .end = *bytes, .text = (const uint8_t *)text, .text_bytes = size};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
    *bytes = size;
}

#define TYPES_MAX 10000U // More than the ones that there may be.

// How many numbers are of a type, and the last one. Each number has an answer.
static uint32_t types_count(const blk_document_colours *colours, uint32_t *last) {
    uint32_t count = 0;
    for (uint32_t type = 0; type < TYPES_MAX; type += 1) {
        const uint8_t *name = NULL;
        uint64_t bytes = 0;
        const blk_result found = blk_document_colours_type(colours, type, &name, &bytes);
        TEST_CHECK(found == BLK_OK || found == BLK_INVALID);
        if (found != BLK_OK) continue;
        count += 1;
        *last = type;
    }
    return count;
}

// When the names have no more room, the ones that no line has go away, and their numbers are of
// nobody (#327).
static void a_type_that_went_away(void) {
    static view_world self;
    view_world_open(&self, "", NULL);
    const blk_allocator allocator = app_allocator(&self.memory);
    const blk_grammar *const grammar = blk_grammar_cpp();
    blk_languages *languages = NULL;
    TEST_CHECK(blk_languages_create(&allocator, &grammar, 1, &languages) == BLK_OK);
    const blk_document_colours_options options = {.size = sizeof(options),
        .allocator = allocator,
        .languages = languages,
        .document = self.document};
    blk_document_colours *colours = NULL;
    TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OK);
    uint32_t bytes = 0;
    uint32_t counts[3] = {0};
    uint32_t lasts[3] = {0};
    for (uint32_t round = 0; round < 3; round += 1) {
        raw_strings_write(self.document, (char)('a' + round), &bytes);
        uint32_t calls = 0;
        while (blk_document_colours_run(colours, 1000) == 0) calls += 1;
        TEST_CHECK(calls > 0);
        counts[round] = types_count(colours, &lasts[round]);
    }
    // There are as many as before, and higher numbers, so some of the others are of nobody.
    TEST_CHECK(lasts[1] > lasts[0]);
    TEST_CHECK(counts[1] <= counts[0]);
    blk_document_colours_destroy(colours);
    blk_languages_destroy(languages);
    view_world_close(&self);
}

static void edit_at(blk_document *document, uint64_t place, const char *text) {
    const blk_edit edit = {
        .start = place, .end = place, .text = (const uint8_t *)text, .text_bytes = strlen(text)};
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    TEST_CHECK(blk_document_edit(document, &command, NULL) == BLK_OK);
}

// An app or Vim may edit several times before anybody asks for a colour. Only the lines that
// changed are read again, and nothing on the screen loses its colours meanwhile.
static void some_edits_without_a_frame(void) {
    static brackets_world self;
    self = (brackets_world){.brackets = NULL};
    static char text[4096];
    text[0] = '\0';
    for (uint32_t line = 0; line < 200; line += 1) {
        test_text_add(text, sizeof(text), "const a = 1;\n");
    }
    brackets_world_open(&self, text);
    TEST_CHECK(blk_document_colours_run(self.colours, 1000) == 1);
    blk_document *document = self.world.document;
    edit_at(document, UINT64_C(13) * 100U, "b\nc\n");
    edit_at(document, 0, "d\n");
    edit_at(document, UINT64_C(13) * 150U, "e");
    TEST_CHECK(blk_document_undo(document, NULL) == BLK_OK);
    blk_document_colours_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_colours_info_get(self.colours, &info) == BLK_OK);
    TEST_CHECK(info.lines_known <= 1);
    // The line of each edit, the ones that it added, and the one after them.
    TEST_CHECK(blk_document_colours_run(self.colours, 10) == 1);
    brackets_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(lines_get_their_colours),
        TEST_CASE(of_another_document),
        TEST_CASE(the_brackets_go_before_their_colours),
        TEST_CASE(without_a_language),
        TEST_CASE(any_limit_is_good_or_not),
        TEST_CASE(lines_without_room),
        TEST_CASE(a_view_paints_what_gets_room),
        TEST_CASE(a_type_that_went_away),
        TEST_CASE(some_edits_without_a_frame),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
