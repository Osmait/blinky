// The edits that a source suggests anywhere, as an app sees them: only with `blinky.h`. Also what
// `inlineEdits.test.ts` of Monaco has.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define TEXT_MAX 16384U

typedef struct next_edit_world {
    view_world world;
    blk_next_edit *next_edit;
} next_edit_world;

static const char point_text[] = "\n"
                                 "class Point {\n"
                                 "\tconstructor(public x: number, public y: number) {}\n"
                                 "\n"
                                 "\tgetLength2D(): number {\n"
                                 "\t\treturn Math.sqrt(this.x * this.x + this.y * this.y);\n"
                                 "\t}\n"
                                 "\n"
                                 "\tgetJson(): string {\n"
                                 "\t\treturn U;\n"
                                 "\t}\n"
                                 "}\n";
static const char length_old[] = "getLength2D(): number {\n"
                                 "\t\treturn Math.sqrt(this.x * this.x + this.y * this.y);\n"
                                 "\t}";
static const char length_new[] =
    "getLength3D(): number {\n"
    "\t\treturn Math.sqrt(this.x * this.x + this.y * this.y + this.z * this.z);\n"
    "\t}";

static blk_piece piece(const char *text) {
    return (blk_piece){.text = (const uint8_t *)text, .text_bytes = strlen(text)};
}

static uint64_t place_of(const char *text, const char *part) {
    const char *found = strstr(text, part);
    TEST_CHECK(found != NULL);
    return (uint64_t)(found - text);
}

static void next_edit_open(next_edit_world *self, const char *text) {
    view_world_open(&self->world, text, NULL);
    const blk_next_edit_options options = {.size = sizeof(options),
        .allocator = app_allocator(&self->world.memory),
        .editor = self->world.editor};
    TEST_CHECK(blk_next_edit_create(&options, &self->next_edit) == BLK_OK);
}

static void next_edit_close(next_edit_world *self) {
    blk_next_edit_destroy(self->next_edit);
    view_world_close(&self->world);
}

static blk_result suggest(
    const next_edit_world *self, const char *text, const char *old, const char *with) {
    const uint64_t start = place_of(text, old);
    const blk_suggestion edit = {
        .start = start, .end = start + strlen(old), .text = piece(with), .id = 1};
    return blk_next_edit_set(self->next_edit, &edit);
}

static blk_next_edit_state state_of(const next_edit_world *self) {
    blk_next_edit_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_next_edit_state_get(self->next_edit, &state) == BLK_OK);
    return state;
}

static void run(const next_edit_world *self, uint32_t kind, const char *text) {
    const blk_editor_command command = {.size = sizeof(command),
        .kind = kind,
        .flags = kind == BLK_DO_TYPE ? BLK_HOW_KEYBOARD : 0,
        .count = 1,
        .text = (const uint8_t *)text,
        .text_bytes = strlen(text)};
    TEST_CHECK(blk_editor_do(self->world.editor, &command, NULL) == BLK_OK);
}

static void text_read(const next_edit_world *self, char *text) {
    uint64_t size = 0;
    const blk_text *shown = blk_document_text(self->world.document);
    TEST_CHECK(blk_text_read(shown, 0, (uint8_t *)text, TEXT_MAX - 1U, &size) == BLK_OK);
    text[size] = 0;
}

static void text_is(const next_edit_world *self, const char *expected) {
    static char text[TEXT_MAX];
    text_read(self, text);
    TEST_CHECK(strcmp(text, expected) == 0);
}

// One piece, with the text that it takes out.
static void piece_is(
    const next_edit_world *self, uint32_t index, const char *out, const char *with) {
    static char text[TEXT_MAX];
    const blk_next_edit_state state = state_of(self);
    TEST_CHECK(index < state.pieces_count);
    const blk_edit *edit = &state.pieces[index];
    text_read(self, text);
    TEST_CHECK(edit->end - edit->start == strlen(out));
    TEST_CHECK(strncmp(&text[edit->start], out, strlen(out)) == 0);
    TEST_CHECK(edit->text_bytes == strlen(with));
    TEST_CHECK(edit->text_bytes == 0 || memcmp(edit->text, with, (size_t)edit->text_bytes) == 0);
}

static void accepting(void) {
    static next_edit_world self;
    next_edit_open(&self, point_text);
    TEST_CHECK(state_of(&self).pieces_count == 0);
    TEST_CHECK(blk_next_edit_accept(self.next_edit, NULL) == BLK_NOTHING_TO_DO);
    TEST_CHECK(suggest(&self, point_text, length_old, length_new) == BLK_OK);
    TEST_CHECK(state_of(&self).pieces_count == 2);
    TEST_CHECK(state_of(&self).is_near == 0);
    piece_is(&self, 0, "Length2", "Length3");
    piece_is(&self, 1, "", " + this.z * this.z");
    view_world_cursor(&self.world, place_of(point_text, "\n\tgetLength2D"));
    TEST_CHECK(state_of(&self).is_near == 1);
    TEST_CHECK(blk_next_edit_accept(self.next_edit, NULL) == BLK_OK);
    TEST_CHECK(state_of(&self).pieces_count == 0);
    static char after[TEXT_MAX];
    text_read(&self, after);
    TEST_CHECK(strstr(after, length_new) != NULL);
    // The cursor is after what the last piece wrote.
    run(&self, BLK_DO_TYPE, "!");
    text_read(&self, after);
    TEST_CHECK(strstr(after, "this.z!);") != NULL);
    run(&self, BLK_DO_UNDO, "");
    run(&self, BLK_DO_UNDO, "");
    text_is(&self, point_text);
    next_edit_close(&self);
}

static void typing_it(void) {
    static next_edit_world self;
    next_edit_open(&self, point_text);
    TEST_CHECK(suggest(&self, point_text, length_old, length_new) == BLK_OK);
    view_world_cursor(&self.world, place_of(point_text, "this.y);") + 6U);
    run(&self, BLK_DO_TYPE, " + t");
    TEST_CHECK(state_of(&self).pieces_count == 2);
    TEST_CHECK(state_of(&self).is_typed == 1);
    piece_is(&self, 0, "Length2", "Length3");
    piece_is(&self, 1, "", "his.z * this.z");
    run(&self, BLK_DO_TYPE, "his.z * this.z");
    TEST_CHECK(state_of(&self).pieces_count == 1);
    piece_is(&self, 0, "Length2", "Length3");
    next_edit_close(&self);
}

static void typing_before_what_goes_out(void) {
    static next_edit_world self;
    next_edit_open(&self, point_text);
    TEST_CHECK(suggest(&self, point_text, "U", "{x: this.x, y: this.y}") == BLK_OK);
    piece_is(&self, 0, "U", "{x: this.x, y: this.y}");
    view_world_cursor(&self.world, place_of(point_text, "U;"));
    run(&self, BLK_DO_TYPE, "{");
    piece_is(&self, 0, "U", "x: this.x, y: this.y}");
    next_edit_close(&self);
}

static void something_else(void) {
    static next_edit_world self;
    next_edit_open(&self, point_text);
    TEST_CHECK(suggest(&self, point_text, length_old, length_new) == BLK_OK);
    view_world_cursor(&self.world, 0);
    run(&self, BLK_DO_TYPE, "/* */");
    TEST_CHECK(state_of(&self).is_typed == 0);
    piece_is(&self, 0, "Length2", "Length3");
    piece_is(&self, 1, "", " + this.z * this.z");
    // Nobody wants it any more.
    for (uint32_t times = 0; times < 20U; times += 1) run(&self, BLK_DO_TYPE, "a");
    TEST_CHECK(state_of(&self).pieces_count == 0);
    TEST_CHECK(suggest(&self, point_text, "\nclass", "\nabstract class") == BLK_OK);
    TEST_CHECK(blk_next_edit_set(self.next_edit, NULL) == BLK_OK);
    TEST_CHECK(state_of(&self).pieces_count == 0);
    next_edit_close(&self);
}

// Lines that go in are said as lines after the one before.
static void whole_lines(void) {
    static const char text[] = "one\nthree\n";
    static next_edit_world self;
    next_edit_open(&self, text);
    TEST_CHECK(suggest(&self, text, "one\nthree\n", "one\ntwo\nthree\n") == BLK_OK);
    TEST_CHECK(state_of(&self).pieces_count == 1);
    piece_is(&self, 0, "", "\ntwo");
    TEST_CHECK(state_of(&self).pieces[0].start == 3);
    TEST_CHECK(blk_next_edit_accept(self.next_edit, NULL) == BLK_OK);
    text_is(&self, "one\ntwo\nthree\n");
    run(&self, BLK_DO_TYPE, "!");
    text_is(&self, "one\ntwo!\nthree\n");
    next_edit_close(&self);
}

// Every line is another one. Comparing them letter by letter would take too long, so it is one
// piece.
static void many_lines(void) {
    static char out[TEXT_MAX];
    static char with[TEXT_MAX];
    static next_edit_world self;
    uint32_t out_bytes = 0;
    uint32_t with_bytes = 0;
    for (uint32_t line = 0; line < 200U; line += 1) {
        out_bytes += (uint32_t)snprintf(
            &out[out_bytes], sizeof(out) - out_bytes, "    self.total_%u += item.price;\n", line);
        with_bytes += (uint32_t)snprintf(&with[with_bytes], sizeof(with) - with_bytes,
            "    this.sum[%u] = this.sum[%u] + price_of(item);\n", line, line);
        TEST_CHECK(out_bytes < sizeof(out) && with_bytes < sizeof(with));
    }
    next_edit_open(&self, out);
    TEST_CHECK(suggest(&self, out, out, with) == BLK_OK);
    TEST_CHECK(state_of(&self).pieces_count == 1);
    TEST_CHECK(blk_next_edit_accept(self.next_edit, NULL) == BLK_OK);
    text_is(&self, with);
    next_edit_close(&self);
}

static void what_is_refused(void) {
    static next_edit_world self;
    next_edit_open(&self, "one");
    const blk_suggestion outside = {.start = 1, .end = 9, .text = piece("x")};
    TEST_CHECK(blk_next_edit_set(self.next_edit, &outside) == BLK_INVALID);
    const blk_suggestion wrong = {.start = 0, .end = 1, .text = piece("\xFF")};
    TEST_CHECK(blk_next_edit_set(self.next_edit, &wrong) == BLK_INVALID);
    TEST_CHECK(suggest(&self, "one", "one", "one") == BLK_NOTHING_TO_DO);
    static char large[70000];
    memset(large, 'a', sizeof(large) - 1U);
    TEST_CHECK(suggest(&self, "one", "one", large) == BLK_LIMIT_REACHED);
    TEST_CHECK(state_of(&self).pieces_count == 0);
    next_edit_close(&self);
}

static bool piece_equals(blk_piece one, const char *text) {
    return one.text_bytes == strlen(text) && memcmp(one.text, text, (size_t)one.text_bytes) == 0;
}

static void a_rename(void) {
    static const char text[] = "const w = 1;\nlet x = w;\n";
    static next_edit_world self;
    next_edit_open(&self, text);
    const blk_suggestion edit = {
        .start = 6, .end = 23, .text = piece("width = 1;\nlet x = width + 1")};
    blk_rename_guess guess = {.size = sizeof(guess)};
    const blk_result result = blk_next_edit_rename(self.next_edit, &edit, &guess);
    // Without colours all of a line is one token, and no name is one.
    TEST_CHECK(result == BLK_NOTHING_TO_DO);
    const blk_suggestion alone = {.start = 0, .end = 0, .text = piece("a")};
    TEST_CHECK(blk_next_edit_rename(self.next_edit, &alone, &guess) == BLK_NOTHING_TO_DO);
    next_edit_close(&self);
    next_edit_open(&self, "w");
    const blk_suggestion name = {.start = 1, .end = 1, .text = piece("idth")};
    TEST_CHECK(blk_next_edit_rename(self.next_edit, &name, &guess) == BLK_OK);
    TEST_CHECK(guess.place == 0 && guess.names_count == 1 && guess.others_count == 0);
    TEST_CHECK(piece_equals(guess.name_old, "w"));
    TEST_CHECK(piece_equals(guess.name_new, "width"));
    TEST_CHECK(guess.names[0].start == 0 && guess.names[0].end == 1);
    next_edit_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(accepting),
        TEST_CASE(typing_it),
        TEST_CASE(typing_before_what_goes_out),
        TEST_CASE(something_else),
        TEST_CASE(whole_lines),
        TEST_CASE(many_lines),
        TEST_CASE(what_is_refused),
        TEST_CASE(a_rename),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
