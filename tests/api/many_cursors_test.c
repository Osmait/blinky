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
#define LINE_TEXT "    a\n"
#define LINE_BYTES 6U
#define LINE_BYTES_MAX 16U

#define ROOM_BYTES (UINT64_C(1) << 26U)

typedef struct world {
    app_memory memory;
    blk_languages *languages;
    blk_document *document;
    blk_editor *editor;
    uint32_t cursors;
} world;

static uint8_t text[LINES_MAX * LINE_BYTES_MAX];
static uint8_t made[1U << 20U];
static blk_selection selections[LINES_MAX];

// A cursor at the end of each line, and all of them are equal. Zero is the usual room for anchors.
static void world_open_with(world *self, uint32_t cursors, const char *line_text,
    uint32_t anchors_max, uint64_t text_bytes_max) {
    const size_t line_bytes = strlen(line_text);
    TEST_CHECK(cursors <= LINES_MAX);
    TEST_CHECK(line_bytes <= LINE_BYTES_MAX);
    *self = (world){.cursors = cursors};
    for (uint32_t line = 0; line < cursors; line += 1) {
        const size_t start = line * line_bytes;
        for (size_t byte = 0; byte < line_bytes; byte += 1) {
            text[start + byte] = (uint8_t)line_text[byte];
        }
        const uint64_t at = (line * line_bytes) + line_bytes - 1U;
        selections[line] = (blk_selection){.anchor = at, .cursor = at};
    }
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = text,
        .text_bytes = cursors * line_bytes,
        .text_bytes_max = text_bytes_max,
        .anchors_max = anchors_max};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options options = {
        .size = sizeof(options), .allocator = allocator, .document = self->document};
    TEST_CHECK(blk_editor_create(&options, &self->editor) == BLK_OK);
    const blk_grammar *grammars[] = {blk_grammar_typescript()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &self->languages) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, self->languages, 0) == BLK_OK);
    TEST_CHECK(blk_editor_select(self->editor, selections, cursors, NULL) == BLK_OK);
}

static void world_open(world *self, uint32_t cursors, uint32_t anchors_max) {
    world_open_with(self, cursors, LINE_TEXT, anchors_max, ROOM_BYTES);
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

// Each cursor matches the rules with all that there is before it in its line. When that would be
// read too many times nobody asks them, and every new line gets the indentation of the line.
static void enter_in_one_long_line_treats_every_cursor_the_same(void) {
    static const char piece[] = "{aaaaaaaaaaaaaa\n";
    static const struct {
        uint32_t cursors;
        const char *after;
    } cases[] = {{100, "\n    aaaaaaaaaaaaaa{"}, {3000, "\naaaaaaaaaaaaaa{"}};
    const uint32_t bytes = (uint32_t)strlen(piece) - 1U;
    for (uint32_t index = 0; index < sizeof(cases) / sizeof(cases[0]); index += 1) {
        const uint32_t count = cases[index].cursors;
        world self;
        world_open_with(&self, 3000, piece, 0, ROOM_BYTES);
        // All of them in one line.
        for (uint32_t at = 0; at < 3000U * bytes; at += 1) text[at] = (uint8_t)piece[at % bytes];
        const blk_edit all = {.start = 0,
            .end = 3000U * (uint64_t)(bytes + 1U),
            .text = text,
            .text_bytes = 3000U * (uint64_t)bytes};
        const blk_command command = {.size = sizeof(command), .edits = &all, .count = 1};
        TEST_CHECK(blk_document_edit(self.document, &command, NULL) == BLK_OK);
        for (uint32_t at = 0; at < count; at += 1) {
            selections[at].anchor = ((uint64_t)at * bytes) + 1U;
            selections[at].cursor = selections[at].anchor;
        }
        TEST_CHECK(blk_editor_select(self.editor, selections, count, NULL) == BLK_OK);
        TEST_CHECK(run(&self, BLK_DO_TYPE, "\n") == BLK_OK);
        uint64_t size = 0;
        TEST_CHECK(blk_text_read(blk_document_text(self.document), 0, made, sizeof(made), &size) ==
                   BLK_OK);
        const size_t each = strlen(cases[index].after);
        for (uint32_t at = 0; at + 1U < count; at += 1) {
            TEST_CHECK(memcmp(&made[1U + (at * each)], cases[index].after, each) == 0);
        }
        world_close(&self);
    }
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

// Selecting columns up gives the last line first.
static void a_pair_closes_whatever_the_order_of_the_cursors(void) {
    const uint32_t count = LINES_MAX / 2U; // Two pairs for each one have room.
    world self;
    world_open(&self, count, 0);
    for (uint32_t low = 0; low < count / 2U; low += 1) {
        const blk_selection kept = selections[low];
        selections[low] = selections[count - 1U - low];
        selections[count - 1U - low] = kept;
    }
    TEST_CHECK(blk_editor_select(self.editor, selections, count, NULL) == BLK_OK);
    TEST_CHECK(run(&self, BLK_DO_TYPE, "(") == BLK_OK);
    lines_are(&self, "    a()\n", count);
    TEST_CHECK(run(&self, BLK_DO_TYPE, "(") == BLK_OK);
    lines_are(&self, "    a(())\n", count);
    TEST_CHECK(run(&self, BLK_DO_TYPE, ")") == BLK_OK);
    lines_are(&self, "    a(())\n", count);
    TEST_CHECK(run(&self, BLK_DO_TYPE, ")") == BLK_OK);
    lines_are(&self, "    a(())\n", count);
    TEST_CHECK(run(&self, BLK_DO_TYPE, ")") == BLK_OK);
    lines_are(&self, "    a(()))\n", count);
    world_close(&self);
}

static blk_result put_snippet(world *self, const char *body) {
    const blk_snippet snippet = {.size = sizeof(snippet),
        .text = {.text = (const uint8_t *)body, .text_bytes = strlen(body)}};
    return blk_editor_snippet(self->editor, &snippet, NULL);
}

// The places of a snippet need anchors, and what it closes needs more. Whatever there is, it goes
// in whole or nothing changes, also inside of another one.
static void a_snippet_goes_in_with_any_room_for_anchors(void) {
    const uint32_t cursors = 12;
    uint32_t refused = 0;
    uint32_t refused_inside = 0;
    uint32_t whole = 0;
    for (uint32_t anchors = 2U * cursors; anchors <= 20U * cursors; anchors += 1) {
        world self;
        world_open(&self, cursors, anchors);
        const blk_result first = put_snippet(&self, "log(${1:x})");
        TEST_CHECK(first == BLK_OK || first == BLK_LIMIT_REACHED);
        if (first != BLK_OK) {
            refused += 1;
            lines_are(&self, "    a\n", cursors);
            world_close(&self);
            continue;
        }
        lines_are(&self, "    alog(x)\n", cursors);
        const blk_result second = put_snippet(&self, "f(${1:y})");
        TEST_CHECK(second == BLK_OK || second == BLK_LIMIT_REACHED);
        lines_are(&self, second == BLK_OK ? "    alog(f(y))\n" : "    alog(x)\n", cursors);
        if (second == BLK_OK) {
            whole += 1;
        } else {
            refused_inside += 1;
        }
        world_close(&self);
    }
    TEST_CHECK(refused > 0);
    TEST_CHECK(refused_inside > 0);
    TEST_CHECK(whole > 0);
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

// A key as an app does it: if the document has no room, it reserves and does it again.
static void key_press(const world *self, uint32_t kind, const uint8_t *letter) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = BLK_HOW_KEYBOARD,
        .text = letter,
        .text_bytes = letter == NULL ? 0 : 1U};
    blk_editor_answer answer = {.size = sizeof(answer)};
    blk_result result = blk_editor_do(self->editor, &command, &answer);
    TEST_CHECK(answer.undo_forgotten == 0);
    if (result != BLK_OK) {
        TEST_CHECK(result == BLK_LIMIT_REACHED);
        TEST_CHECK(answer.missing_bytes > 0);
        TEST_CHECK(blk_document_reserve(self->document, answer.missing_bytes) == BLK_OK);
        result = blk_editor_do(self->editor, &command, &answer);
    }
    TEST_CHECK(result == BLK_OK);
    TEST_CHECK(answer.undo_forgotten == 0);
}

// A word with thousands of cursors is one step of undo, and no key of it may forget the first ones:
// undo would leave a text that nobody wrote.
static void a_word_at_every_cursor_is_undone_whole(void) {
    static const uint32_t cursors[] = {500, 1000, 2000, LINES_MAX};
    static const char *const lines[] = {"    a\n", "    afunction\n"};
    static const uint8_t word[] = "function";
    for (uint32_t index = 0; index < 2U * sizeof(cursors) / sizeof(cursors[0]); index += 1) {
        const uint32_t count = cursors[index / 2U];
        const uint32_t before = index % 2U; // It types the word, or it deletes it.
        // A letter that is deleted may be one more of the steps that a document has, 65,536.
        if (before == 1 && count == LINES_MAX) continue;
        world self;
        world_open_with(&self, count, lines[before], 0, count * strlen(lines[before]) * 2U);
        for (uint32_t key = 0; key < sizeof(word) - 1U; key += 1) {
            key_press(&self, before == 0 ? BLK_DO_TYPE : BLK_DO_DELETE_LEFT,
                before == 0 ? &word[key] : NULL);
        }
        lines_are(&self, lines[1U - before], count);
        TEST_CHECK(run(&self, BLK_DO_UNDO, NULL) == BLK_OK);
        lines_are(&self, lines[before], count);
        TEST_CHECK(run(&self, BLK_DO_UNDO, NULL) == BLK_NOTHING_TO_DO);
        world_close(&self);
    }
}

// The lines between the cursors keep their colours, also with more cursors than the edits that a
// document has nodes for.
static void the_lines_between_the_cursors_keep_their_colours(void) {
    static const uint32_t cursors[] = {1000, 1001, LINES_MAX / 4U};
    for (uint32_t index = 0; index < sizeof(cursors) / sizeof(cursors[0]); index += 1) {
        world self;
        world_open(&self, LINES_MAX, 0);
        const blk_document_colours_options options = {.size = sizeof(options),
            .allocator = app_allocator(&self.memory),
            .languages = self.languages,
            .document = self.document};
        blk_document_colours *colours = NULL;
        TEST_CHECK(blk_document_colours_create(&options, &colours) == BLK_OK);
        TEST_CHECK(blk_editor_colours_set(self.editor, colours) == BLK_OK);
        TEST_CHECK(blk_document_colours_run(colours, UINT32_MAX) == 1);
        self.cursors = cursors[index];
        for (uint32_t at = 0; at < self.cursors; at += 1) {
            selections[at] = selections[(size_t)at * 4U];
        }
        TEST_CHECK(blk_editor_select(self.editor, selections, self.cursors, NULL) == BLK_OK);
        TEST_CHECK(run(&self, BLK_DO_TYPE, "x") == BLK_OK);
        // The line of each cursor.
        TEST_CHECK(blk_document_colours_run(colours, self.cursors - 1U) == 0);
        TEST_CHECK(blk_document_colours_run(colours, 1) == 1);
        TEST_CHECK(blk_editor_colours_set(self.editor, NULL) == BLK_OK);
        blk_document_colours_destroy(colours);
        world_close(&self);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(enter_works_each_time),
        TEST_CASE(enter_in_one_long_line_treats_every_cursor_the_same),
        TEST_CASE(a_pair_closes_at_every_cursor),
        TEST_CASE(a_pair_closes_whatever_the_order_of_the_cursors),
        TEST_CASE(a_snippet_goes_in_with_any_room_for_anchors),
        TEST_CASE(without_room_a_pair_does_not_close),
        TEST_CASE(a_snippet_goes_to_every_cursor),
        TEST_CASE(the_commands_of_lines_keep_the_selections),
        TEST_CASE(without_room_for_the_selections_nothing_changes),
        TEST_CASE(a_word_at_every_cursor_is_undone_whole),
        TEST_CASE(the_lines_between_the_cursors_keep_their_colours),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
