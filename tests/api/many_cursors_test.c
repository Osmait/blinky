// What a person does with thousands of cursors and the usual limits of the document and the editor.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/objects.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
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

// `_simplePaste` stops at the first selection of the list of the app, wherever it is in the text.
static void a_whole_line_goes_before_the_cursors_of_the_list_until_a_selection(void) {
    static const char wanted[] = "    a\nXX\n    a\nXX\n   a\nXX\n    a\n    XX\na\n";
    world self;
    world_open(&self, 5, 0);
    // In the fourth line and in the second one, a letter of the third one, and then in the last
    // one.
    const blk_selection given[] = {{.anchor = 20, .cursor = 20}, {.anchor = 8, .cursor = 8},
        {.anchor = 12, .cursor = 13}, {.anchor = 28, .cursor = 28}};
    TEST_CHECK(blk_editor_select(self.editor, given, 4, NULL) == BLK_OK);
    const blk_editor_command command = {.size = sizeof(command),
        .kind = BLK_DO_PASTE,
        .flags = BLK_HOW_WHOLE_LINE_TEXT,
        .text = (const uint8_t *)"XX\n",
        .text_bytes = 3};
    TEST_CHECK(blk_editor_do(self.editor, &command, NULL) == BLK_OK);
    uint8_t now[sizeof(wanted)];
    uint64_t bytes = 0;
    TEST_CHECK(
        blk_text_read(blk_document_text(self.document), 0, now, sizeof(now), &bytes) == BLK_OK);
    TEST_CHECK(bytes == sizeof(wanted) - 1U);
    TEST_CHECK(memcmp(now, wanted, (size_t)bytes) == 0);
    world_close(&self);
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

// Without room to follow all of them when the app edits, the main one is followed, wherever it is.
static void without_room_the_main_cursor_is_followed(void) {
    for (uint32_t main_line = 0; main_line < 40; main_line += 13) {
        world self;
        world_open(&self, 40, 16);
        for (uint32_t index = 0; index < 40; index += 1) {
            const uint64_t at = (uint64_t)((index + main_line) % 40U) * LINE_BYTES;
            selections[index] = (blk_selection){.anchor = at, .cursor = at};
        }
        TEST_CHECK(blk_editor_select(self.editor, selections, 40, NULL) == BLK_OK);
        const blk_edit edit = {.text = (const uint8_t *)"four", .text_bytes = 4};
        const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(self.document, &command, NULL) == BLK_OK);
        blk_selection main_one;
        TEST_CHECK(blk_editor_selections(self.editor, &main_one, 1) > 1);
        TEST_CHECK(main_one.cursor == (main_line * LINE_BYTES) + 4U);
        world_close(&self);
    }
}

#define SHUFFLED 60U
#define LEFT_MAX (4U * SHUFFLED)
#define SHUFFLED_LINE "if (a) { b\tcd(\"e\") }  \n\n\n\n"

// What an app sees of an editor with the cursors in some order.
typedef struct seen {
    uint64_t text_bytes;
    blk_selection selections[LEFT_MAX];
    blk_result result;
    uint32_t count;
    uint8_t text[1U << 14U];
} seen;

static void seen_get(const world *self, seen *now) {
    TEST_CHECK(blk_text_read(blk_document_text(self->document), 0, now->text, sizeof(now->text),
                   &now->text_bytes) == BLK_OK);
    now->count = blk_editor_selections(self->editor, now->selections, LEFT_MAX);
    TEST_CHECK(now->count > 0 && now->count <= LEFT_MAX);
}

static int order_of(const void *a, const void *b) {
    const blk_selection *first = a;
    const blk_selection *second = b;
    if (first->anchor != second->anchor) return first->anchor < second->anchor ? -1 : 1;
    if (first->cursor == second->cursor) return 0;
    return first->cursor < second->cursor ? -1 : 1;
}

// Cursor `index` of `b` is `places[index]` of `a`, if each one left as many. Or else, only all of
// them together are the same.
static void seen_is_same(seen *a, seen *b, const uint32_t *places, bool is_by_place) {
    TEST_CHECK(a->result == b->result);
    TEST_CHECK(a->count == b->count);
    TEST_CHECK(a->text_bytes == b->text_bytes);
    TEST_CHECK(memcmp(a->text, b->text, (size_t)a->text_bytes) == 0);
    const uint32_t each = a->count / SHUFFLED;
    if (is_by_place && a->count % SHUFFLED == 0) {
        static blk_selection moved[LEFT_MAX];
        for (uint32_t index = 0; index < a->count; index += 1) {
            moved[index] = a->selections[(places[index / each] * each) + (index % each)];
        }
        memcpy(a->selections, moved, a->count * sizeof(blk_selection));
    } else {
        qsort(a->selections, a->count, sizeof(blk_selection), order_of);
        qsort(b->selections, b->count, sizeof(blk_selection), order_of);
    }
    for (uint32_t index = 0; index < a->count; index += 1) {
        TEST_CHECK(a->selections[index].anchor == b->selections[index].anchor);
        TEST_CHECK(a->selections[index].cursor == b->selections[index].cursor);
    }
}

static void shuffled_run(const blk_editor_command *command, const uint32_t *places,
    uint32_t selected, seen *after, seen *undone) {
    world self;
    const size_t line_bytes = strlen(SHUFFLED_LINE);
    for (size_t at = 0; at < SHUFFLED * line_bytes; at += 1) {
        text[at] = (uint8_t)SHUFFLED_LINE[at % line_bytes];
    }
    self = (world){.cursors = SHUFFLED};
    const blk_allocator allocator = app_allocator(&self.memory);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = text,
        .text_bytes = SHUFFLED * line_bytes,
        .text_bytes_max = 1U << 16U};
    TEST_CHECK(blk_document_create(&document, &self.document) == BLK_OK);
    const blk_editor_options options = {.size = sizeof(options),
        .allocator = allocator,
        .document = self.document,
        .cursors_max = LEFT_MAX};
    TEST_CHECK(blk_editor_create(&options, &self.editor) == BLK_OK);
    const blk_grammar *grammars[] = {blk_grammar_typescript()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &self.languages) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self.editor, self.languages, 0) == BLK_OK);
    blk_editor_focus_set(self.editor, 1); // So that undo gives the selections back.
    for (uint32_t index = 0; index < SHUFFLED; index += 1) {
        // Another column in each one, and every third one selects backwards.
        const uint64_t at = (places[index] * line_bytes) + (places[index] % 20U);
        const bool is_back = places[index] % 3U == 0;
        selections[index] = (blk_selection){
            .anchor = is_back ? at + selected : at, .cursor = is_back ? at : at + selected};
    }
    TEST_CHECK(blk_editor_select(self.editor, selections, SHUFFLED, NULL) == BLK_OK);
    after->result = blk_editor_do(self.editor, command, NULL);
    seen_get(&self, after);
    undone->result = run(&self, BLK_DO_UNDO, NULL);
    seen_get(&self, undone);
    world_close(&self);
}

// The commands that answer with the cursors in an order of their own, nearly always the one of the
// text, as they do in Monaco. In the last two the main one is the one after it, or before.
static bool has_own_order(uint32_t kind) {
    static const uint32_t kinds[] = {BLK_DO_CUT, BLK_DO_COPY_LINES, BLK_DO_DELETE_LINES,
        BLK_DO_DELETE_ALL_LEFT, BLK_DO_DELETE_ALL_RIGHT, BLK_DO_JOIN_LINES, BLK_DO_LINE_COMMENT,
        BLK_DO_SELECT_MATCHES, BLK_DO_ADD_TO_BOTTOM, BLK_DO_ADD_TO_TOP, BLK_DO_NEXT_CURSOR,
        BLK_DO_PREVIOUS_CURSOR};
    for (uint32_t index = 0; index < sizeof(kinds) / sizeof(kinds[0]); index += 1) {
        if (kinds[index] == kind) return true;
    }
    return false;
}

// Which cursor was given before changes nothing of what each one does, as none of them is where
// another one is.
static void the_order_of_the_cursors_changes_nothing(void) {
    static uint32_t sorted[SHUFFLED];
    static uint32_t dealt[SHUFFLED];
    static seen seens[4];
    test_random random = {.state = 3};
    for (uint32_t index = 0; index < SHUFFLED; index += 1) {
        sorted[index] = index;
        // The first one and the last one stay, as some commands are only for one of them.
        const bool is_end = index == 0 || index + 1U == SHUFFLED;
        const uint32_t other = is_end ? index : 1U + (test_random_next(&random) % index);
        dealt[index] = dealt[other];
        dealt[other] = index;
    }
    static const char *const typed[] = {"a", "\n", "(", "\"", "}", "two words"};
    uint32_t done = 0;
    uint32_t kept = 0;
    for (uint32_t turn = 0; turn < 4U * (BK_API_DO_LAST + 1U); turn += 1) {
        // In Monaco the first cursors do what the ones after the start of a line have to.
        if (turn / 4U == BLK_DO_TRANSPOSE_LETTERS) continue;
        const char *letters = typed[turn % 6U];
        const blk_editor_command command = {.size = sizeof(command),
            .kind = turn / 4U,
            .flags = BLK_HOW_WITHOUT_TOKENS | (turn % 2U == 0 ? 0 : BLK_HOW_KEYBOARD),
            .text = (const uint8_t *)letters,
            .text_bytes = strlen(letters)};
        shuffled_run(&command, sorted, turn % 4U < 2U ? 0 : 5, &seens[0], &seens[1]);
        shuffled_run(&command, dealt, turn % 4U < 2U ? 0 : 5, &seens[2], &seens[3]);
        const bool is_other = has_own_order(command.kind);
        seen_is_same(&seens[0], &seens[2], dealt, !is_other);
        // Undo gives each one back where it was, and without an edit there is nothing to undo.
        const bool is_undone = seens[1].result == BLK_OK;
        seen_is_same(&seens[1], &seens[3], dealt, is_undone || !is_other);
        if (seens[0].result == BLK_OK) done += 1;
        if (seens[0].result == BLK_OK && seens[0].count % SHUFFLED == 0) kept += 1;
    }
    // Nearly all of them did something, and kept their cursors.
    TEST_CHECK(done > 2U * BK_API_DO_LAST);
    TEST_CHECK(kept > BK_API_DO_LAST);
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
        TEST_CASE(a_whole_line_goes_before_the_cursors_of_the_list_until_a_selection),
        TEST_CASE(the_commands_of_lines_keep_the_selections),
        TEST_CASE(without_room_for_the_selections_nothing_changes),
        TEST_CASE(a_word_at_every_cursor_is_undone_whole),
        TEST_CASE(the_lines_between_the_cursors_keep_their_colours),
        TEST_CASE(without_room_the_main_cursor_is_followed),
        TEST_CASE(the_order_of_the_cursors_changes_nothing),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
