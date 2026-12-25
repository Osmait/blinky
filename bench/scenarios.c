// What `oracle/speed/page.js` does with Monaco, done with Blinky through its public API: E6 of
// PLAN.md. The README there says what each step has.
//
// Usage: scenarios KIND SIZE STATE WRAP PERCENT
//
// KIND is one of `corpus.h`. SIZE is as `10m`, or `52000l` for so many lines of it. STATE is `new`,
// or `edited` after the 50,000 edits of `session.h`. WRAP is `on` or `off`. PERCENT is how many of
// the samples of Monaco are taken: 100 for a figure.
//
// The time of a step goes from the command to a frame with all its colours, its brackets and its
// guides. What the app does when it has nothing else to do is apart, in `outside`.
#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_grammars.h"

#include "api/convert.h"
#include "base/result.h"
#include "base/units.h"
#include "corpus.h"
#include "data.h"
#include "report.h"
#include "session.h"
#include "test.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/reader.h"
#include "text/room.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MIB (1U << 20U)
#define ROWS 60U
#define ROW_PIXELS 20U
#define COLUMNS 120U
#define COLUMN_PIXELS 8U
#define GUIDES_MAX 8192U
#define SCROLLS 500U
#define BURST_KEYS 180U
#define BURSTS 5U
#define PLACED 300U
#define DECORATED 40U
#define RULER_PIXELS 1000U
#define PAIRS_LINE_BYTES 20000U
#define RULER_MARKS_MAX 4096U
// What the app gives when it has nothing to do, each time.
#define LATER_LINES 2000U

typedef struct app {
    corpus text;
    blk_allocator allocator;
    blk_languages *languages;
    blk_document *document;
    blk_editor *editor;
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_document_indents *indents;
    blk_folds *folds;
    blk_view *view;
    blk_decorations *decorations;
    blk_sticky *sticky; // Only in the last scenario, and so are the tokens of others.
    blk_given *given[BLK_GIVEN_LAYERS];
    data_place places[DATA_PLACES];
    data_mark marks[DATA_MARKS * 2U];
    uint32_t places_used;
    uint32_t language;
    bool is_wrapping;
    report_about about;
    uint64_t outside; // Nanoseconds of what was left for later.
    uint32_t steps;
    uint32_t percent;
    uint32_t guides_seen;
    uint32_t ruler_seen;
    uint32_t sticky_seen;
    uint32_t given_count;
} app;

// Memory of the app ------------------------------------------------------------------------------

static uint64_t reserved_bytes;

static void *app_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    void *memory = NULL;
    const size_t alignment = alignment_bytes < 64 ? 64 : (size_t)alignment_bytes;
    TEST_CHECK(posix_memalign(&memory, alignment, (size_t)size_bytes) == 0);
    reserved_bytes += size_bytes;
    return memory;
}

static void app_release(
    void *context, void *memory, uint64_t size_bytes, uint64_t alignment_bytes) {
    (void)context;
    (void)alignment_bytes;
    TEST_CHECK(reserved_bytes >= size_bytes);
    reserved_bytes -= size_bytes;
    free(memory);
}

// The app ----------------------------------------------------------------------------------------

static void edits_make(app *self) {
    test_random random = {.state = 7};
    bk_document *document = bk_api_document(self->document);
    session day = {.text = &self->text, .document = document, .random = &random};
    for (uint32_t turn = 0; turn < SESSION_EDITS; turn += 1) {
        const blk_edit edit = session_edit(&day, turn);
        const bk_edit_batch batch = {
            .edits = &edit, .count = 1, .continues = session_continues(turn), .forgets = true};
        bk_answer answer;
        TEST_CHECK(bk_document_edit(document, &batch, &answer) == BK_OK);
        session_follow(&day);
    }
}

static void document_open(app *self) {
    const blk_document_options options = {
        .size = sizeof(options),
        .allocator = self->allocator,
        .text = self->text.text,
        .text_bytes = self->text.size_bytes,
        .text_bytes_max = (uint64_t)self->text.size_bytes + (32ULL * MIB),
        .undo_steps_max = 60000,
    };
    TEST_CHECK(blk_document_create(&options, &self->document) == BLK_OK);
}

static void readers_open(app *self) {
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .allocator = self->allocator,
        .document = self->document,
        .languages = self->languages,
        .language = self->language};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->editor, self->colours) == BLK_OK);
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .allocator = self->allocator,
        .document = self->document,
        .colours = self->colours};
    TEST_CHECK(blk_document_brackets_create(&brackets, &self->brackets) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(self->editor, self->brackets) == BLK_OK);
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .allocator = self->allocator,
        .document = self->document,
        .languages = self->languages,
        .language = self->language};
    TEST_CHECK(blk_document_indents_create(&indents, &self->indents) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(self->editor, self->indents) == BLK_OK);
    const blk_folds_options folds = {
        .size = sizeof(folds), .allocator = self->allocator, .editor = self->editor};
    TEST_CHECK(blk_folds_create(&folds, &self->folds) == BLK_OK);
}

static void view_open(app *self) {
    blk_view_options options = {
        .size = sizeof(options), .allocator = self->allocator, .editor = self->editor};
    options.settings.size = sizeof(options.settings);
    TEST_CHECK(blk_view_settings_usual(&options.settings) == BLK_OK);
    options.settings.width = COLUMNS * COLUMN_PIXELS;
    options.settings.height = ROWS * ROW_PIXELS;
    options.settings.row_height = ROW_PIXELS;
    options.settings.units = 1;
    options.settings.narrow = COLUMN_PIXELS;
    options.settings.wide = 2U * COLUMN_PIXELS;
    options.settings.control = COLUMN_PIXELS;
    options.settings.wrap = self->is_wrapping ? BLK_WRAP_ON : BLK_WRAP_OFF;
    TEST_CHECK(blk_view_create(&options, &self->view) == BLK_OK);
    const blk_bracket_looks looks = {.size = sizeof(looks),
        .shows = BLK_BRACKETS_SHOW_ALWAYS,
        .match = {.look = 1, .paint = BLK_PAINT_BACK},
        .look_first = 2,
        .looks_count = 6,
        .look_unexpected = 8};
    TEST_CHECK(blk_view_brackets_set(self->view, &looks) == BLK_OK);
    TEST_CHECK(blk_view_decorations_set(self->view, self->decorations) == BLK_OK);
}

static void editor_open(app *self) {
    const blk_editor_options options = {.size = sizeof(options),
        .allocator = self->allocator,
        .document = self->document,
        .settings = {.size = sizeof(blk_editor_settings)}};
    TEST_CHECK(blk_editor_create(&options, &self->editor) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, self->languages, self->language) == BLK_OK);
    blk_editor_focus_set(self->editor, 1);
    readers_open(self);
    TEST_CHECK(blk_decorations_create(
                   &self->allocator, self->document, DATA_MARKS, &self->decorations) == BLK_OK);
    view_open(self);
}

static void app_close(app *self) {
    blk_view_destroy(self->view);
    blk_decorations_destroy(self->decorations);
    blk_folds_destroy(self->folds);
    blk_editor_destroy(self->editor);
    blk_document_indents_destroy(self->indents);
    blk_document_brackets_destroy(self->brackets);
    blk_document_colours_destroy(self->colours);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
}

// A step -----------------------------------------------------------------------------------------

// Everything that an app paints. A frame may be late, and then the next ones go on.
static blk_frame frame_make(app *self) {
    static blk_guide lines[GUIDES_MAX];
    blk_frame frame = {.size = sizeof(frame), .is_late = 1};
    while (frame.is_late != 0) {
        frame = (blk_frame){.size = sizeof(frame)};
        TEST_CHECK(blk_view_frame(self->view, &frame) == BLK_OK);
    }
    TEST_CHECK(frame.rows_count > 0);
    blk_guides guides = {.size = sizeof(guides),
        .flags = BLK_GUIDES_INDENTS | BLK_GUIDES_PAIRS | BLK_GUIDES_LIGHT_INDENT |
                 BLK_GUIDES_LIGHT_PAIR,
        .row_first = frame.rows[0].row,
        .rows_count = frame.rows_count,
        .guides = lines,
        .guides_max = GUIDES_MAX};
    TEST_CHECK(blk_view_guides(self->view, &guides) == BLK_OK);
    self->guides_seen += guides.guides_count;
    if (self->sticky != NULL) {
        uint32_t end_lines[BLK_STICKY_MAX];
        blk_frame above = {.size = sizeof(above)};
        TEST_CHECK(blk_sticky_frame(self->sticky, &above, end_lines) == BLK_OK);
        self->sticky_seen += above.rows_count;
    }
    return frame;
}

static bool colours_later(app *self) {
    const bool is_over = blk_document_colours_run(self->colours, LATER_LINES) == 1;
    return blk_document_brackets_run(self->brackets, LATER_LINES) == 1 && is_over;
}

static bool folds_later(app *self) {
    if (blk_document_indents_run(self->indents, LATER_LINES) != 1) return false;
    uint32_t state = BLK_FOLDS_MORE;
    TEST_CHECK(blk_folds_step(self->folds, &state) == BLK_OK);
    return state == BLK_FOLDS_DONE;
}

// What an app does when nobody types: until there is nothing left.
static void later_run(app *self) {
    while (!colours_later(self)) {
    }
    while (!folds_later(self)) {
    }
    while (blk_view_step(self->view) != 1) {
    }
}

static void step_end(app *self, uint64_t start) {
    (void)frame_make(self);
    const uint64_t end = report_now();
    report_add(end - start);
    later_run(self);
    self->outside += report_now() - end;
    self->steps += 1;
}

static void steps_report(app *self, const char *name) {
    report_times(&self->about, name);
    char outside[64];
    TEST_CHECK(snprintf(outside, sizeof(outside), "%s, later, us", name) > 0);
    report_value(&self->about, outside, (double)self->outside / 1e3 / self->steps);
    self->outside = 0;
    self->steps = 0;
}

static uint32_t samples_of(const app *self, uint32_t count) {
    const uint32_t part = count * self->percent / 100U;
    return part > 0 ? part : 1U;
}

// The cursor goes there, with its row in the middle of the screen. Nothing of it is measured.
static void place_go(app *self, uint32_t byte) {
    const blk_selection place = {.anchor = byte, .cursor = byte};
    TEST_CHECK(blk_editor_select(self->editor, &place, 1, NULL) == BLK_OK);
    TEST_CHECK(blk_view_reveal(self->view, byte, byte, BLK_REVEAL_CENTER, 0) == BLK_OK);
    (void)frame_make(self);
    later_run(self);
}

static data_place place_next(app *self) {
    self->places_used += 1;
    return self->places[(self->places_used - 1U) % DATA_PLACES];
}

static void letter_type(app *self, const char *letter) {
    const blk_editor_command type = {.size = sizeof(type),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)letter,
        .text_bytes = 1};
    TEST_CHECK(blk_editor_do(self->editor, &type, NULL) == BLK_OK);
}

// The scenarios ----------------------------------------------------------------------------------

static void typing_run(app *self, const char *name, uint32_t bursts) {
    static const char word[] = "value = other(1);\n";
    for (uint32_t burst = 0; burst < bursts; burst += 1) {
        place_go(self, place_next(self).byte);
        for (uint32_t index = 0; index < BURST_KEYS; index += 1) {
            const uint64_t start = report_now();
            letter_type(self, &word[index % (sizeof(word) - 1U)]);
            step_end(self, start);
        }
    }
    steps_report(self, name);
}

static void placed_run(app *self) {
    const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
    for (uint32_t index = 0; index < samples_of(self, PLACED); index += 1) {
        place_go(self, place_next(self).byte);
        const uint64_t start = report_now();
        letter_type(self, "a");
        step_end(self, start);
        TEST_CHECK(blk_editor_do(self->editor, &undo, NULL) == BLK_OK);
        (void)frame_make(self);
        later_run(self);
    }
    steps_report(self, "key in another place");
}

static uint64_t scroll_room(const app *self, uint64_t *top) {
    blk_view_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_view_info_get(self->view, &info) == BLK_OK);
    if (top != NULL) *top = info.scroll_top;
    const uint64_t screen = (uint64_t)ROWS * ROW_PIXELS;
    return info.height > screen ? info.height - screen : 0;
}

static void scroll_run(app *self, const char *name, uint32_t rows) {
    const uint64_t pixels = (uint64_t)rows * ROW_PIXELS;
    if (scroll_room(self, NULL) < pixels) return;
    for (uint32_t index = 0; index < samples_of(self, SCROLLS); index += 1) {
        uint64_t top = 0;
        if (index % 100U == 0) place_go(self, place_next(self).byte);
        if (scroll_room(self, &top) < top + pixels) {
            TEST_CHECK(blk_view_scroll_set(self->view, 0, 0) == BLK_OK);
            (void)frame_make(self);
            top = 0;
        }
        const uint64_t start = report_now();
        TEST_CHECK(blk_view_scroll_set(self->view, top + pixels, 0) == BLK_OK);
        step_end(self, start);
    }
    steps_report(self, name);
}

static void jump_run(app *self) {
    if (scroll_room(self, NULL) < ROW_PIXELS) return;
    for (uint32_t index = 0; index < samples_of(self, SCROLLS); index += 1) {
        const uint64_t rows = scroll_room(self, NULL) / ROW_PIXELS;
        const uint64_t top = rows * place_next(self).share / DATA_SHARE * ROW_PIXELS;
        const uint64_t start = report_now();
        TEST_CHECK(blk_view_scroll_set(self->view, top, 0) == BLK_OK);
        step_end(self, start);
    }
    steps_report(self, "scroll anywhere");
}

static void marks_put(app *self, uint32_t list) {
    blk_decorations_clear(self->decorations, 0);
    for (uint32_t index = 0; index < DATA_MARKS; index += 1) {
        const data_mark *mark = &self->marks[(list * DATA_MARKS) + index];
        const blk_decoration_options options = {.size = sizeof(options),
            .start = mark->start,
            .end = mark->end,
            .decoration = {.look = 1, .paint = index % 2U == 0 ? BLK_PAINT_TEXT : BLK_PAINT_BACK}};
        blk_mark added;
        TEST_CHECK(blk_decorations_add(self->decorations, &options, &added) == BLK_OK);
    }
}

static void decorations_run(app *self) {
    static const char *const names[] = {
        "10,000 decorations, put", "10,000 decorations, others", "10,000 decorations, taken out"};
    place_go(self, self->marks[0].start);
    for (uint32_t part = 0; part < 3; part += 1) {
        for (uint32_t index = 0; index < samples_of(self, DECORATED); index += 1) {
            blk_decorations_clear(self->decorations, 0);
            if (part > 0) marks_put(self, 0);
            (void)frame_make(self);
            const uint64_t start = report_now();
            if (part < 2) marks_put(self, part);
            if (part == 2) blk_decorations_clear(self->decorations, 0);
            step_end(self, start);
        }
        steps_report(self, names[part]);
    }
    marks_put(self, 0);
}

// The ruler next to the scroll bar, after each new line, with the marks of three owners.
static void ruler_run(app *self) {
    static blk_ruler_mark marks[RULER_MARKS_MAX];
    const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
    blk_decorations_clear(self->decorations, 0);
    for (uint32_t index = 0; index < DATA_MARKS; index += 1) {
        const blk_decoration_options options = {.size = sizeof(options),
            .start = self->marks[index].start,
            .end = self->marks[index].end,
            .decoration = {.look = 1U + (index % 3U), .paint = BLK_PAINT_RULER}};
        blk_mark added;
        TEST_CHECK(blk_decorations_add(self->decorations, &options, &added) == BLK_OK);
    }
    for (uint32_t index = 0; index < samples_of(self, DECORATED); index += 1) {
        place_go(self, place_next(self).byte);
        letter_type(self, "\n");
        (void)frame_make(self);
        const uint64_t start = report_now();
        self->ruler_seen += blk_view_ruler(self->view, RULER_PIXELS, 2, marks, RULER_MARKS_MAX);
        report_add(report_now() - start);
        self->steps += 1;
        TEST_CHECK(blk_editor_do(self->editor, &undo, NULL) == BLK_OK);
    }
    steps_report(self, "ruler with 10,000 decorations, after a new line");
    marks_put(self, 0);
}

static uint32_t openings(const app *self) {
    if (self->text.size_bytes >= 100U * MIB) return 3;
    return self->text.size_bytes >= 10U * MIB ? 10 : 25;
}

// The first frame with its colours, and then everything else.
static void open_run(app *self) {
    uint64_t settled = 0;
    const uint32_t count = openings(self);
    for (uint32_t index = 0; index < count; index += 1) {
        const uint64_t start = report_now();
        document_open(self);
        editor_open(self);
        (void)frame_make(self);
        report_add(report_now() - start);
        later_run(self);
        settled += report_now() - start;
        app_close(self);
    }
    report_times(&self->about, "open");
    report_value(&self->about, "open with everything, ms", (double)settled / 1e6 / count);
}

static void memory_report(const app *self, const char *name, uint64_t before) {
    const uint64_t now = report_resident_bytes();
    const double text = self->text.size_bytes;
    char full[80];
    TEST_CHECK(snprintf(full, sizeof(full), "memory in use%s, MiB", name) > 0);
    report_value(&self->about, full, (double)(now - before) / MIB);
    TEST_CHECK(snprintf(full, sizeof(full), "memory in use%s, of the text", name) > 0);
    report_value(&self->about, full, (double)(now - before) / text);
    TEST_CHECK(snprintf(full, sizeof(full), "memory reserved%s, MiB", name) > 0);
    report_value(&self->about, full, (double)reserved_bytes / MIB);
}

static void saw_report(app *self) {
    blk_view_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_view_info_get(self->view, &info) == BLK_OK);
    blk_folds_info folds = {.size = sizeof(folds)};
    TEST_CHECK(blk_folds_info_get(self->folds, &folds) == BLK_OK);
    report_value(&self->about, "rows", info.rows_count);
    report_value(&self->about, "folds", folds.count);
    report_value(&self->about, "guides", self->guides_seen);
    report_value(&self->about, "marks of the ruler", self->ruler_seen);
    report_value(&self->about, "text, bytes", self->text.size_bytes);
}

static bool is_word(uint8_t letter) {
    return letter == '_' || (letter >= '0' && letter <= '9') || (letter >= 'A' && letter <= 'Z') ||
           (letter >= 'a' && letter <= 'z');
}

// What a server or a parser would say of the text as it is now: a token for each word. The answer
// comes from another thread, and putting it is not a part of a key.
static void given_put(app *self) {
    const bk_document *document = bk_api_document(self->document);
    const bk_reader reader = bk_document_reader(document);
    const uint32_t end = bk_reader_end(&reader).of[BK_SUM_BYTES];
    const uint32_t room = (end / 2U) + 1U;
    blk_given_token *tokens = malloc(room * sizeof(blk_given_token));
    TEST_CHECK(tokens != NULL);
    uint32_t count = 0;
    bool is_inside = false;
    for (uint32_t byte = 0; byte < end;) {
        const bk_chunk chunk = bk_reader_chunk_after(&reader, (bk_byte){byte});
        for (uint32_t index = 0; index < chunk.size_bytes; index += 1) {
            const bool is_in = is_word(chunk.text[index]);
            if (is_in && !is_inside) {
                tokens[count] = (blk_given_token){.start = byte + index, .value = count % 20U};
                count += 1;
            }
            if (is_in) tokens[count - 1U].end = byte + index + 1U;
            is_inside = is_in;
        }
        byte += chunk.size_bytes;
    }
    const blk_given_answer answer = {.size = sizeof(answer),
        .count = count,
        .version = document->version,
        .end = end,
        .tokens = tokens};
    for (uint32_t layer = 0; layer < BLK_GIVEN_LAYERS; layer += 1) {
        uint32_t left_out = 0;
        TEST_CHECK(blk_given_create(&self->allocator, self->document, count + 1024U, 0,
                       &self->given[layer]) == BLK_OK);
        TEST_CHECK(blk_given_set(self->given[layer], &answer, &left_out) == BLK_OK);
        TEST_CHECK(left_out == 0);
        TEST_CHECK(blk_view_given_set(self->view, layer, self->given[layer]) == BLK_OK);
    }
    self->given_count = count;
    free(tokens);
}

// G4.2: with the lines of the scopes above, and the tokens of a server over the ones of a parser.
static void everything_run(app *self, uint32_t bursts) {
    blk_decorations_clear(self->decorations, 0);
    const blk_sticky_options options = {
        .size = sizeof(options), .allocator = self->allocator, .view = self->view};
    TEST_CHECK(blk_sticky_create(&options, &self->sticky) == BLK_OK);
    given_put(self);
    typing_run(self, "typing with everything", bursts);
    report_value(&self->about, "rows of the scopes above", self->sticky_seen);
    report_value(&self->about, "tokens of others, in a layer", self->given_count);
    blk_sticky_destroy(self->sticky);
    self->sticky = NULL;
    for (uint32_t layer = 0; layer < BLK_GIVEN_LAYERS; layer += 1) {
        TEST_CHECK(blk_view_given_set(self->view, layer, NULL) == BLK_OK);
        blk_given_destroy(self->given[layer]);
    }
}

// The guides of a minified line with thousands of pairs, also the ones that go across.
static void line_guides_run(app *self) {
    static const char part[] = "f(a[1],{b:2});";
    static uint8_t text[PAIRS_LINE_BYTES];
    static blk_guide lines[GUIDES_MAX];
    for (uint32_t at = 0; at < PAIRS_LINE_BYTES; at += 1) {
        text[at] = (uint8_t)part[at % (sizeof(part) - 1U)];
    }
    app line = {.allocator = self->allocator,
        .languages = self->languages,
        .language = self->language,
        .text = {.text = text, .size_bytes = PAIRS_LINE_BYTES}};
    document_open(&line);
    editor_open(&line);
    (void)frame_make(&line);
    later_run(&line);
    for (uint32_t index = 0; index < samples_of(self, DECORATED); index += 1) {
        blk_guides guides = {.size = sizeof(guides),
            .flags = BLK_GUIDES_PAIRS | BLK_GUIDES_ACROSS,
            .rows_count = 1,
            .guides = lines,
            .guides_max = GUIDES_MAX};
        const uint64_t start = report_now();
        TEST_CHECK(blk_view_guides(line.view, &guides) == BLK_OK);
        report_add(report_now() - start);
        TEST_CHECK(guides.guides_count > 0);
        self->steps += 1;
    }
    app_close(&line);
    steps_report(self, "guides across a line of 20 KB");
}

static void app_run(app *self) {
    if (strcmp(self->about.state, "new") == 0) open_run(self);
    const uint64_t before = report_resident_bytes();
    document_open(self);
    if (strcmp(self->about.state, "new") != 0) edits_make(self);
    data_places(bk_api_document(self->document), self->places);
    data_marks(bk_api_document(self->document), self->marks);
    editor_open(self);
    (void)frame_make(self);
    later_run(self);
    memory_report(self, "", before);
    const uint32_t bursts = samples_of(self, BURSTS);
    typing_run(self, "typing, the first time", 1);
    typing_run(self, "typing", bursts);
    placed_run(self);
    scroll_run(self, "scroll of 3 rows", 3);
    scroll_run(self, "scroll of a page", ROWS);
    jump_run(self);
    // The places of the marks are the ones of the text without the letters that were typed.
    data_marks(bk_api_document(self->document), self->marks);
    decorations_run(self);
    ruler_run(self);
    memory_report(self, " with 10,000 decorations", before);
    typing_run(self, "typing with 10,000 decorations", bursts);
    scroll_run(self, "scroll of 3 rows with 10,000 decorations", 3);
    saw_report(self);
    everything_run(self, bursts);
    line_guides_run(self);
    app_close(self);
}

int main(int argc, char **argv) {
    TEST_CHECK(argc == 6);
    static app self;
    char *unit = NULL;
    const uint32_t number = (uint32_t)strtoul(argv[2], &unit, 10);
    const bool is_lines = strcmp(unit, "l") == 0;
    TEST_CHECK(is_lines || strcmp(unit, "m") == 0);
    TEST_CHECK(number > 0);
    // As `sizeOf` of `oracle/speed/settings.mjs`.
    self.text = corpus_create(argv[1], is_lines ? number * 128U : number * MIB);
    data_lines_cut(&self.text, is_lines ? number : 0);
    self.is_wrapping = strcmp(argv[4], "on") == 0;
    self.percent = (uint32_t)strtoul(argv[5], NULL, 10);
    char kind[64];
    TEST_CHECK(snprintf(kind, sizeof(kind), "%s %s wrap %s", argv[1], argv[2], argv[4]) > 0);
    self.about = (report_about){
        .kind = kind, .size_mib = self.text.size_bytes / MIB, .state = argv[3]};
    self.allocator = (blk_allocator){.allocate = app_allocate, .release = app_release};
    const blk_grammar *grammars[] = {blk_grammar_cpp()};
    TEST_CHECK(blk_languages_create(&self.allocator, grammars, 1, &self.languages) == BLK_OK);
    app_run(&self);
    blk_languages_destroy(self.languages);
    TEST_CHECK(reserved_bytes == 0);
    corpus_destroy(&self.text);
    return 0;
}
