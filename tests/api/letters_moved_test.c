// What goes on in steps over a document, while the app only asks whether something fits. The
// document may move its letters then, and its version is the same (#509).
#define BLK_UNSTABLE
#include "blinky.h"

#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LINES 500U
#define LINE_BYTES ((size_t)16) // `abc00000 foo de` and its break.
#define FOO_AT 9U
#define TEXT_MAX 70000U
#define PASTE_BYTES 45000U
#define EDITS 100U // Between two jobs, so that there is always something to recover.
#define EDIT_LINES 16U
#define ASKS 6U

typedef struct moved {
    app_memory memory;
    blk_document *document;
    blk_editor *editor;
    blk_finding *finding;
    blk_echoes *echoes;
    test_random random;
    uint32_t moves; // Times that the letters were in another place after asking.
} moved;

static uint32_t draw(moved *self, uint32_t below) {
    TEST_CHECK(below > 0);
    return test_random_next(&self->random) % below;
}

static void line_write(char *to, uint32_t number) {
    TEST_CHECK(snprintf(to, LINE_BYTES + 1U, "abc%05u foo de\n", number % 100000U) == LINE_BYTES);
}

static void moved_open(moved *self) {
    static char text[(LINES * LINE_BYTES) + 1U];
    *self = (moved){.random = {.state = 509}};
    for (uint32_t line = 0; line < LINES; line += 1) line_write(&text[line * LINE_BYTES], line);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = app_allocator(&self->memory),
        .text = (const uint8_t *)text,
        .text_bytes = LINES * LINE_BYTES,
        .text_bytes_max = TEXT_MAX,
        .undo_steps_max = 32};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options editor = {.size = sizeof(editor),
        .allocator = app_allocator(&self->memory),
        .document = self->document};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    // Less than the matches, so that the next one is looked for and is not in the list.
    const blk_finding_options finding = {.size = sizeof(finding),
        .allocator = app_allocator(&self->memory),
        .matches_max = LINES - 10U};
    TEST_CHECK(blk_finding_create(&finding, &self->finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(self->finding, self->editor) == BLK_OK);
    const blk_echoes_options echoes = {
        .size = sizeof(echoes), .allocator = app_allocator(&self->memory), .matches_max = LINES};
    TEST_CHECK(blk_echoes_create(&echoes, &self->echoes) == BLK_OK);
    TEST_CHECK(blk_echoes_open(self->echoes, self->editor) == BLK_OK);
}

static void moved_close(moved *self) {
    blk_echoes_destroy(self->echoes);
    blk_finding_destroy(self->finding);
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
}

// Somebody writes for some time: other numbers, and never a `foo` more or less.
static void moved_write(moved *self) {
    for (uint32_t index = 0; index < EDITS; index += 1) {
        char lines[(EDIT_LINES * LINE_BYTES) + 1U];
        for (uint32_t line = 0; line < EDIT_LINES; line += 1) {
            line_write(&lines[line * LINE_BYTES], draw(self, 100000));
        }
        const uint64_t start = draw(self, LINES - EDIT_LINES) * LINE_BYTES;
        const blk_edit edit = {.start = start,
            .end = start + (EDIT_LINES * LINE_BYTES),
            .text = (const uint8_t *)lines,
            .text_bytes = EDIT_LINES * LINE_BYTES};
        const blk_command command = {
            .size = sizeof(command), .flags = BLK_COMMAND_FORGETS, .edits = &edit, .count = 1};
        TEST_CHECK(blk_document_edit(self->document, &command, NULL) == BLK_OK);
    }
}

static const uint8_t *moved_letters(moved *self, uint32_t line) {
    const uint8_t *letters = NULL;
    uint64_t bytes = 0;
    const blk_text *text = blk_document_text(self->document);
    TEST_CHECK(blk_text_chunk(text, line * LINE_BYTES, &letters, &bytes) == BLK_OK);
    TEST_CHECK(bytes > 0);
    return letters;
}

static uint64_t moved_version(const moved *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->document, &info) == BLK_OK);
    return info.version;
}

// Whether what a person may paste next fits.
static void moved_ask(moved *self) {
    static uint8_t paste[PASTE_BYTES];
    (void)memset(paste, 'z', sizeof(paste));
    const blk_edit edit = {.text = paste, .text_bytes = sizeof(paste)};
    const blk_command command = {
        .size = sizeof(command), .flags = BLK_COMMAND_FORGETS, .edits = &edit, .count = 1};
    const uint64_t version = moved_version(self);
    static const uint8_t *before[LINES];
    for (uint32_t line = 0; line < LINES; line += 1) before[line] = moved_letters(self, line);
    TEST_CHECK(blk_document_edit_room(self->document, &command, 0, 0, NULL) == BLK_OK);
    TEST_CHECK(moved_version(self) == version);
    uint32_t others = 0;
    for (uint32_t line = 0; line < LINES; line += 1) {
        others += moved_letters(self, line) != before[line] ? 1U : 0U;
    }
    if (others > 0) self->moves += 1;
}

typedef struct moved_job {
    uint32_t flags; // Of the box.
    const char *text;
    uint32_t command; // `BLK_FINDING_SEARCH` is to look for the text, and nothing else.
    bool is_echoes;
} moved_job;

// Without replacing all: it reads a snapshot, and the document answers that it is busy.
static const moved_job jobs[] = {
    {.is_echoes = true},
    {0, "foo", BLK_FINDING_SEARCH, false},
    {BLK_FINDING_MATCHING_CASE | BLK_FINDING_WHOLE_WORD, "foo", BLK_FINDING_SEARCH, false},
    {BLK_FINDING_REGEX, "fo+", BLK_FINDING_SEARCH, false},
    {BLK_FINDING_REGEX | BLK_FINDING_WHOLE_WORD, "[f]o{2}", BLK_FINDING_SEARCH, false},
    {0, "foo", BLK_FINDING_NEXT, false},
    {BLK_FINDING_REGEX, "fo+", BLK_FINDING_NEXT, false},
    {0, "foo", BLK_FINDING_PREVIOUS, false},
    {BLK_FINDING_REGEX, "fo+", BLK_FINDING_PREVIOUS, false},
    {BLK_FINDING_REGEX, "fo+", BLK_FINDING_REPLACE, false},
    {0, "foo", BLK_FINDING_SELECT_ALL, false},
    {BLK_FINDING_REGEX, "fo+", BLK_FINDING_SELECT_ALL, false},
};

static uint32_t job_step(moved *self, const moved_job *job, uint32_t work) {
    return job->is_echoes ? blk_echoes_step(self->echoes, work)
                          : blk_finding_step(self->finding, work);
}

static void job_wait(moved *self, const moved_job *job) {
    for (uint32_t calls = 0; job_step(self, job, 4096) == 0;) {
        calls += 1;
        TEST_CHECK(calls < 100000);
    }
}

// Where the cursor is before going to a match: after the first one, or before the last one.
static void job_select(moved *self, const moved_job *job) {
    const bool is_back = job->command == BLK_FINDING_PREVIOUS;
    const uint64_t line = is_back ? (LINES - 1U) * LINE_BYTES : 0;
    const blk_selection first = {.anchor = line + FOO_AT, .cursor = line + FOO_AT + 3U};
    TEST_CHECK(blk_editor_select(self->editor, &first, 1, NULL) == BLK_OK);
}

static void job_start(moved *self, const moved_job *job) {
    job_select(self, job);
    if (job->is_echoes) {
        blk_echoes_clear(self->echoes);
        TEST_CHECK(blk_echoes_of_selection(self->echoes, 0, 0) == BLK_OK);
        return;
    }
    const blk_finding_asked nothing = {.size = sizeof(nothing)};
    TEST_CHECK(blk_finding_change(self->finding, &nothing) == BLK_OK);
    const blk_finding_asked asked = {.size = sizeof(asked),
        .flags = job->flags | BLK_FINDING_LOOPING,
        .text = {.text = (const uint8_t *)job->text, .text_bytes = strlen(job->text)},
        .replacement = {.text = (const uint8_t *)"bar", .text_bytes = 3}};
    TEST_CHECK(blk_finding_change(self->finding, &asked) == BLK_OK);
    if (job->command == BLK_FINDING_SEARCH) return;
    job_wait(self, job);
    TEST_CHECK(blk_finding_do(self->finding, job->command, 0) == BLK_OK);
}

static void selection_is(const moved *self, uint32_t line) {
    blk_selection now = {.anchor = 0};
    TEST_CHECK(blk_editor_selections(self->editor, &now, 1) == 1);
    TEST_CHECK(now.anchor == (line * LINE_BYTES) + FOO_AT);
    TEST_CHECK(now.cursor == now.anchor + 3U);
}

static void lines_have(moved *self, const char *word, uint32_t count) {
    static uint8_t text[(LINES * LINE_BYTES) + 1U];
    uint64_t size = 0;
    const blk_text *now = blk_document_text(self->document);
    TEST_CHECK(blk_text_read(now, 0, text, sizeof(text), &size) == BLK_OK);
    TEST_CHECK(size == LINES * LINE_BYTES);
    uint32_t found = 0;
    for (uint32_t line = 0; line < LINES; line += 1) {
        found += memcmp(&text[(line * LINE_BYTES) + FOO_AT], word, 3) == 0 ? 1U : 0U;
    }
    TEST_CHECK(found == count);
}

static void job_check(moved *self, const moved_job *job) {
    static blk_echo echoes[LINES + 1U];
    if (job->is_echoes) {
        const uint32_t count = blk_echoes_find(
            self->echoes, 0, LINES * LINE_BYTES, echoes, LINES + 1U);
        TEST_CHECK(count == LINES - 1U); // The selection is not one of them.
        for (uint32_t index = 0; index < count; index += 1) {
            const uint64_t start = echoes[index].range.start;
            TEST_CHECK(start == ((index + 1U) * LINE_BYTES) + FOO_AT);
            TEST_CHECK(echoes[index].range.end == start + 3U);
        }
        return;
    }
    blk_finding_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_finding_get(self->finding, &state) == BLK_OK);
    TEST_CHECK(state.result == BLK_OK);
    TEST_CHECK(state.lines_left == 0);
    if (job->command == BLK_FINDING_NEXT) selection_is(self, 1);
    if (job->command == BLK_FINDING_PREVIOUS) selection_is(self, LINES - 2U);
    if (job->command == BLK_FINDING_SELECT_ALL) {
        TEST_CHECK(blk_editor_selections(self->editor, NULL, 0) == LINES);
    }
    if (job->command == BLK_FINDING_REPLACE) {
        lines_have(self, "bar", 1);
        TEST_CHECK(blk_document_undo(self->document, NULL) == BLK_OK);
    }
    lines_have(self, "foo", LINES);
    if (job->command == BLK_FINDING_REPLACE) return;
    TEST_CHECK(state.count == LINES - 10U);
    for (uint32_t index = 0; index < state.count; index += 1) {
        blk_range match = {.start = 0};
        TEST_CHECK(blk_finding_match(self->finding, index, &match) == BLK_OK);
        TEST_CHECK(match.start == (index * LINE_BYTES) + FOO_AT);
        TEST_CHECK(match.end == match.start + 3U);
    }
}

// Each job stops after some short steps, and there the app asks. What it finds is the same.
static void asking_moves_the_letters(void) {
    static moved self;
    moved_open(&self);
    for (uint32_t index = 0; index < sizeof(jobs) / sizeof(jobs[0]); index += 1) {
        const moved_job *job = &jobs[index];
        const uint32_t before = self.moves;
        // Going to a match ends at once.
        const bool is_near = job->command == BLK_FINDING_NEXT ||
                             job->command == BLK_FINDING_PREVIOUS;
        bool has_asked = false;
        for (uint32_t asks = 0; asks < ASKS; asks += 1) {
            moved_write(&self);
            job_start(&self, job);
            uint32_t is_over = 0;
            const uint32_t steps = asks * asks;
            const uint32_t work = is_near ? 1U : 20U;
            for (uint32_t step = 0; step < steps && is_over == 0; step += 1) {
                is_over = job_step(&self, job, work);
            }
            if (is_over == 0) {
                moved_ask(&self);
                has_asked = true;
                job_wait(&self, job);
            }
            job_check(&self, job);
        }
        TEST_CHECK(has_asked);
        TEST_CHECK(self.moves > before);
    }
    moved_close(&self);
}

int main(void) {
    static const test_case cases[] = {TEST_CASE(asking_moves_the_letters)};
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
