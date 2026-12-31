#include "api/frame_before_model.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "odd.h"
#include "test.h"
#include "text/app.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define APPS 2U // The first one makes no frame before a question.
#define TEXT_MAX 512U
#define LONG_TEXT_MAX (TEXT_MAX * LONG_TIMES)
#define LONG_TIMES 1024U
#define STEPS_MAX 64U
#define CHUNK 256U
#define MARKS 4U
#define WIDEST 4000U
#define WIDTHS_MAX 32U

static const char *const words[] = {"a", "aaa", "\n", "\n\n", "  b", "\n  ", "\n    ", "\taa",
    "one two three four", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", "\naaaa\naaaa\naaaa\n", "{", "}\n"};

typedef struct reading {
    const uint8_t *data;
    uint32_t left;
} reading;

static uint32_t take(reading *self) {
    if (self->left == 0) return 0;
    self->left -= 1;
    self->data += 1;
    return self->data[-1];
}

static before_choice take_choice(reading *self) {
    before_choice choice = {.of = {0}};
    for (uint32_t index = 0; index < BEFORE_NUMBERS; index += 1) choice.of[index] = take(self);
    return choice;
}

void before_say(before_answer *self, uint64_t value) {
    if (self->count == BEFORE_VALUES_MAX) return;
    self->values[self->count] = value;
    self->count += 1;
}

void before_did(before_answer *self, blk_result result) {
    before_say(self, (uint64_t)(-(int64_t)result));
}

blk_piece before_word(uint32_t number) {
    const char *word = odd_word(words, sizeof(words) / sizeof(words[0]), number);
    return (blk_piece){.text = (const uint8_t *)word, .text_bytes = strlen(word)};
}

uint64_t before_place(const before_app *self, uint32_t number) {
    const blk_text *text = blk_document_text(self->world.document);
    uint64_t place = (blk_text_end(text).byte * number) / UINT8_MAX;
    blk_place found;
    while (blk_text_place(text, place, &found) != BLK_OK) place -= 1;
    return place;
}

// How both apps are made.
typedef struct before_start {
    const char *text;
    blk_view_settings settings;
    bool has_order; // Text from right to left.
} before_start;

// Two apps ----------------------------------------------------------------------------------------

// Some of them have a mark in the ruler, wherever the text is long enough.
static void marks_open(before_app *self) {
    const blk_allocator allocator = app_allocator(&self->world.memory);
    TEST_CHECK(
        blk_decorations_create(&allocator, self->world.document, MARKS, &self->marks) == BLK_OK);
    TEST_CHECK(blk_view_decorations_set(self->world.view, self->marks) == BLK_OK);
    for (uint32_t index = 0; index < MARKS; index += 1) {
        const uint64_t place = before_place(self, (index * UINT8_MAX) / (MARKS - 1U));
        const blk_decoration_options one = {.size = sizeof(one),
            .start = place,
            .end = place,
            .decoration = {.paint = BLK_PAINT_RULER}};
        blk_mark mark;
        TEST_CHECK(blk_decorations_add(self->marks, &one, &mark) == BLK_OK);
    }
}

static void app_open(before_app *self, const before_start *start) {
    *self = (before_app){.added = 0};
    view_world_open(&self->world, start->text, NULL);
    // Another view, as that one has no text from right to left.
    blk_view_destroy(self->world.view);
    blk_view_options view = view_world_options(&self->world);
    self->world.settings = start->settings;
    view.bidi_bytes_max = start->has_order ? view.row_bytes_max : 0;
    TEST_CHECK(blk_view_create(&view, &self->world.view) == BLK_OK);
    const blk_allocator allocator = app_allocator(&self->world.memory);
    blk_document *document = self->world.document;
    blk_editor *editor = self->world.editor;
    const blk_document_indents_options indents = {
        .size = sizeof(indents), .allocator = allocator, .document = document};
    TEST_CHECK(blk_document_indents_create(&indents, &self->indents) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(editor, self->indents) == BLK_OK);
    const blk_folds_options folds = {
        .size = sizeof(folds), .limit = 64, .allocator = allocator, .editor = editor};
    TEST_CHECK(blk_folds_create(&folds, &self->folds) == BLK_OK);
    const blk_finding_options finding = {
        .size = sizeof(finding), .allocator = allocator, .matches_max = 64, .shown_max = 64};
    TEST_CHECK(blk_finding_create(&finding, &self->finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(self->finding, editor) == BLK_OK);
    blk_echoes_options echoes = {.size = sizeof(echoes), .matches_max = 64, .allocator = allocator};
    echoes.looks[BLK_ECHO_TEXT] = (blk_decoration){.paint = BLK_PAINT_RULER};
    TEST_CHECK(blk_echoes_create(&echoes, &self->echoes) == BLK_OK);
    TEST_CHECK(blk_echoes_open(self->echoes, editor) == BLK_OK);
    TEST_CHECK(blk_view_echoes_set(self->world.view, 0, self->echoes) == BLK_OK);
    const blk_next_edit_options next_edit = {
        .size = sizeof(next_edit), .allocator = allocator, .editor = editor, .boxes_max = 64};
    TEST_CHECK(blk_next_edit_create(&next_edit, &self->next_edit) == BLK_OK);
    marks_open(self);
    const blk_sticky_options sticky = {
        .size = sizeof(sticky), .allocator = allocator, .view = self->world.view};
    TEST_CHECK(blk_sticky_create(&sticky, &self->sticky) == BLK_OK);
}

static void app_close(before_app *self) {
    blk_sticky_destroy(self->sticky);
    TEST_CHECK(blk_view_decorations_set(self->world.view, NULL) == BLK_OK);
    blk_decorations_destroy(self->marks);
    blk_next_edit_destroy(self->next_edit);
    TEST_CHECK(blk_view_echoes_set(self->world.view, 0, NULL) == BLK_OK);
    blk_echoes_destroy(self->echoes);
    blk_finding_destroy(self->finding);
    blk_folds_destroy(self->folds);
    TEST_CHECK(blk_editor_indents_set(self->world.editor, NULL) == BLK_OK);
    blk_document_indents_destroy(self->indents);
    view_world_close(&self->world);
}

static bool is_said(void) {
    return getenv("BLINKY_FRAME_BEFORE") != NULL;
}

// How wide the widest row is only says who painted it, so both apps say the same.
static void both_widen(before_app *apps) {
    for (uint32_t index = 0; index < APPS; index += 1) {
        blk_view_widest_add(apps[index].world.view, WIDEST);
    }
}

bool before_widths_give(before_app *self) {
    blk_letter_width letters[WIDTHS_MAX];
    const uint32_t missing = blk_view_widths_missing(self->world.view, letters, WIDTHS_MAX);
    const uint32_t count = missing < WIDTHS_MAX ? missing : WIDTHS_MAX;
    if (count == 0) return false;
    for (uint32_t index = 0; index < count; index += 1) {
        letters[index].width = 4U + (letters[index].text[letters[index].text_bytes - 1U] % 12U);
    }
    TEST_CHECK(blk_view_widths_set(self->world.view, letters, count) == BLK_OK);
    return true;
}

static blk_frame frame_make(before_app *self) {
    blk_frame frame = {.size = sizeof(frame)};
    blk_result result = blk_view_frame(self->world.view, &frame);
    while (result == BLK_NEEDS_WIDTHS) {
        TEST_CHECK(before_widths_give(self));
        result = blk_view_frame(self->world.view, &frame);
    }
    TEST_CHECK(result == BLK_OK);
    return frame;
}

static void screen_go(before_app *self, uint64_t top, uint64_t left) {
    blk_result result = blk_view_scroll_set(self->world.view, top, left);
    while (result == BLK_NEEDS_WIDTHS) {
        TEST_CHECK(before_widths_give(self));
        result = blk_view_scroll_set(self->world.view, top, left);
    }
    TEST_CHECK(result == BLK_OK);
}

// The number of a row and heights are a guess while the lines above the screen were not measured,
// so they go from the start of the screen, unless all of them are.
static void frame_say(before_app *self, bool is_measured, before_answer *answer) {
    const blk_frame frame = frame_make(self);
    const uint64_t top = is_measured ? 0 : frame.scroll_top;
    const uint32_t first = is_measured || frame.rows_count == 0 ? 0 : frame.rows[0].row;
    before_say(answer, frame.scroll_top - top);
    before_say(answer, frame.scroll_left);
    before_say(answer, frame.rows_count);
    for (uint32_t index = 0; index < frame.rows_count; index += 1) {
        const blk_frame_row *row = &frame.rows[index];
        before_say(answer, row->row - first);
        before_say(answer, row->line);
        before_say(answer, row->row_in_line);
        before_say(answer, row->top - top);
        before_say(answer, row->height);
        before_say(answer, row->width);
        before_say(answer, row->bytes);
        before_say(answer, row->flags);
        before_say(answer, row->decorations_count);
    }
    for (uint32_t index = 0; index < frame.zones_count; index += 1) {
        before_say(answer, frame.zones[index].top - top);
        before_say(answer, frame.zones[index].height);
    }
    for (uint32_t index = 0; index < frame.cursors_count; index += 1) {
        before_say(answer, frame.cursors[index].row);
        before_say(answer, frame.cursors[index].at);
    }
    for (uint32_t index = 0; index < frame.selections_count; index += 1) {
        before_say(answer, frame.selections[index].row);
        before_say(answer, frame.selections[index].range.start);
        before_say(answer, frame.selections[index].range.end);
    }
}

static void text_say(before_app *self, before_answer *answer) {
    blk_selection some[WORLD_CURSORS_MAX];
    const uint32_t count = blk_editor_selections(self->world.editor, some, WORLD_CURSORS_MAX);
    before_say(answer, count);
    for (uint32_t index = 0; index < count; index += 1) {
        before_say(answer, some[index].anchor);
        before_say(answer, some[index].cursor);
    }
    const blk_text *text = blk_document_text(self->world.document);
    const uint64_t end = blk_text_end(text).byte;
    uint64_t mixed = end;
    for (uint64_t at = 0; at < end;) {
        uint8_t some_bytes[CHUNK];
        uint64_t got = 0;
        TEST_CHECK(blk_text_read(text, at, some_bytes, sizeof(some_bytes), &got) == BLK_OK);
        for (uint64_t index = 0; index < got; index += 1) mixed = (mixed * 31U) + some_bytes[index];
        at += got;
    }
    before_say(answer, mixed);
}

static bool answers_are_same(const before_answer *answers, const char *name, const char *what) {
    const before_answer *without = &answers[0];
    const before_answer *with = &answers[1];
    uint32_t at = 0;
    while (at < without->count && at < with->count && without->values[at] == with->values[at]) {
        at += 1;
    }
    if (at == without->count && at == with->count) return true;
    (void)fprintf(stderr,
        "%s, %s: the number %" PRIu32 " is %" PRIu64 " without a frame before it, and %" PRIu64
        " with one\n",
        name, what, at, at < without->count ? without->values[at] : 0,
        at < with->count ? with->values[at] : 0);
    return false;
}

static before_answer answers[APPS];

static void answers_check(const char *name, const char *what) {
    if (!answers_are_same(answers, name, what)) {
        test_fail("the answer is the same with a frame before it", __FILE__, __LINE__);
    }
    answers[0].count = 0;
    answers[1].count = 0;
}

static void call_say(const before_call *call, const before_choice *choice) {
    if (!is_said()) return;
    (void)fprintf(stderr, "%s", call->name);
    for (uint32_t index = 0; index < BEFORE_NUMBERS; index += 1) {
        (void)fprintf(stderr, " %" PRIu32, choice->of[index]);
    }
    (void)fprintf(stderr, "\n");
}

static void both_run(before_app *apps, const before_call *call, const before_choice *choice) {
    call_say(call, choice);
    for (uint32_t index = 0; index < APPS; index += 1) {
        call->run(&apps[index], choice, &answers[index]);
        while (answers[index].values[0] == (uint64_t)(-(int64_t)BLK_NEEDS_WIDTHS)) {
            TEST_CHECK(before_widths_give(&apps[index]));
            answers[index].count = 0;
            call->run(&apps[index], choice, &answers[index]);
        }
        // What a command was going to show waits for them, and only the last one of those counts.
        blk_view_info info = {.size = sizeof(info)};
        while (before_widths_give(&apps[index])) {
            (void)blk_view_info_get(apps[index].world.view, &info);
        }
    }
    if (answers[0].count > 0 && answers[0].values[0] == BLK_OK) {
        before_calls_good[call - before_calls] += 1;
    }
    answers_check(call->name, "what it answers");
}

static void both_measure(before_app *apps) {
    for (uint32_t index = 0; index < APPS; index += 1) {
        // It does nothing while a width is missing, and the frame asks for it.
        while (blk_view_step(apps[index].world.view) == 0) (void)frame_make(&apps[index]);
    }
}

static void both_paint(before_app *apps, bool is_measured, const char *name) {
    both_widen(apps);
    for (uint32_t index = 0; index < APPS; index += 1) {
        frame_say(&apps[index], is_measured, &answers[index]);
    }
    answers_check(name, is_measured ? "the frame when all is measured" : "the frame after it");
}

// The screen goes from where it is, with zero, to the end. Never past it: what was asked is kept
// then, and which row stays at the top depends on how many frames there were.
static void both_scroll(before_app *apps, uint32_t number) {
    if (is_said()) (void)fprintf(stderr, "scroll to %" PRIu32 "\n", number);
    for (uint32_t index = 0; index < APPS; index += 1) {
        (void)frame_make(&apps[index]);
        blk_view_widest_add(apps[index].world.view, WIDEST);
        const blk_view_info info = view_world_info(&apps[index].world);
        const uint64_t end = info.height - apps[index].world.settings.height;
        const uint64_t top = number == 0 ? info.scroll_top : (end * number) / UINT8_MAX;
        screen_go(&apps[index], top, info.scroll_left);
        // What is on the screen is measured now, and the view may remember that it is.
        blk_view_info seen = {.size = sizeof(seen)};
        while (blk_view_info_get(apps[index].world.view, &seen) == BLK_NEEDS_WIDTHS) {
            TEST_CHECK(before_widths_give(&apps[index]));
        }
    }
}

// Something changes, and an app asks.
static void step_run(before_app *apps, reading *from) {
    const bool is_last = from->left < 2U * BEFORE_STEP_BYTES;
    const uint32_t screen = take(from);
    const before_call *change = &before_calls[take(from) % before_calls_count];
    const before_choice changed = take_choice(from);
    const before_call *call = &before_calls[take(from) % before_calls_count];
    const before_choice asked = take_choice(from);
    both_scroll(apps, screen);
    both_run(apps, change, &changed);
    both_widen(apps);
    // Before the last one, each app paints or not as the other one.
    if (is_last || screen % 2U == 0) (void)frame_make(&apps[1]);
    if (!is_last && screen % 2U == 0) (void)frame_make(&apps[0]);
    both_widen(apps);
    both_run(apps, call, &asked);
    for (uint32_t index = 0; index < APPS; index += 1) text_say(&apps[index], &answers[index]);
    answers_check(call->name, "the text after it");
    for (uint32_t index = 0; index < APPS && call->is_quiet; index += 1) {
        screen_go(&apps[index], 0, 0);
    }
    if (is_last || screen % 4U < 2U) both_paint(apps, false, call->name);
    if (!is_last && screen % 8U < 4U) return;
    both_measure(apps);
    both_paint(apps, true, call->name);
}

// Words one after another. Each one without a line break is so many times, and then lines are too
// long to be measured whole.
static void text_make(reading *from, uint32_t times, char *text) {
    const uint32_t pieces = take(from) % (BEFORE_PIECES + 1U);
    const uint32_t bytes_max = TEXT_MAX * times;
    uint32_t size = 0;
    for (uint32_t index = 0; index < BEFORE_PIECES; index += 1) {
        const blk_piece piece = before_word(take(from));
        const uint32_t bytes = (uint32_t)piece.text_bytes;
        const bool is_once = memchr(piece.text, '\n', bytes) != NULL;
        for (uint32_t time = 0; index < pieces && time < (is_once ? 1U : times); time += 1) {
            if (size + bytes >= bytes_max) break;
            (void)memcpy(&text[size], piece.text, bytes);
            size += bytes;
        }
    }
    text[size] = '\0';
}

void frame_before_run(const uint8_t *data, uint32_t bytes) {
    static before_app apps[APPS];
    reading from = {.data = data, .left = bytes};
    const uint32_t kind = take(&from);
    static char text[LONG_TEXT_MAX];
    text_make(&from, kind % 32U == 31U ? LONG_TIMES : 1U, text);
    before_start start = {
        .text = text, .settings = view_world_settings(), .has_order = kind % 2U == 1U};
    blk_view_settings *settings = &start.settings;
    settings->flags = kind % 4U >= 2U ? BLK_VIEW_MEASURES_LETTERS : 0;
    settings->wrap = BLK_WRAP_ON;
    settings->width = (1U + (take(&from) % 16U)) * (uint32_t)WORLD_COLUMN;
    if (is_said()) (void)fprintf(stderr, "a text of %zu bytes: %.512s\n", strlen(text), text);
    answers[0].count = 0;
    answers[1].count = 0;
    for (uint32_t index = 0; index < APPS; index += 1) app_open(&apps[index], &start);
    // Or most of its lines are a guess, as in a text that was just opened.
    const bool is_measured = kind % 8U < 4U;
    if (is_measured) both_measure(apps);
    both_paint(apps, is_measured, "the start");
    for (uint32_t step = 0; step < STEPS_MAX && from.left >= BEFORE_STEP_BYTES; step += 1) {
        step_run(apps, &from);
    }
    for (uint32_t index = 0; index < APPS; index += 1) app_close(&apps[index]);
}
