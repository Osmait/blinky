#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_MAX 512U
#define LINES_MAX 8U
#define CURSORS_MAX 4U
#define ROUNDS 3000U
#define TAB_SIZE_MAX 5U

typedef struct world {
    app_memory memory;
    bk_document *document;
    void *place;
    uint64_t bytes;
    bk_editor editor;
} world;

static void world_open(
    world *self, const char *text, uint32_t edits_max, uint32_t text_bytes_max, uint32_t tab_size) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, TEXT_MAX);
    const bk_editor_options options = {.document = self->document,
        .cursors_max = CURSORS_MAX,
        .edits_max = edits_max,
        .text_bytes_max = text_bytes_max,
        .undo_groups_max = 8,
        .undo_selections_max = 16,
        .line_bytes_max = 64,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 4,
        .compose_bytes_max = 256,
        .settings = {.tab_size = tab_size,
            .indent_size = 4,
            .cursors_limit = CURSORS_MAX,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_merging_overlaps = true}};
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    self->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
}

static void world_close(world *self) {
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

// The model, as `getIndentationEditOperations` with the replaces of JavaScript: in the blanks at
// the start of each line, each tab becomes `tab_size` spaces, or each run of `tab_size` spaces from
// the left becomes a tab.
static void model_line(const char *line, uint32_t tab_size, bool to_spaces, char *out) {
    uint32_t indentation = 0;
    while (line[indentation] == ' ' || line[indentation] == '\t') indentation += 1;
    uint32_t written = 0;
    for (uint32_t at = 0; at < indentation;) {
        bool is_run = !to_spaces && at + tab_size <= indentation;
        for (uint32_t index = 0; is_run && index < tab_size; index += 1) {
            is_run = line[at + index] == ' ';
        }
        if (to_spaces && line[at] == '\t') {
            for (uint32_t index = 0; index < tab_size; index += 1) out[written + index] = ' ';
            written += tab_size;
            at += 1;
        } else if (is_run) {
            out[written] = '\t';
            written += 1;
            at += tab_size;
        } else {
            out[written] = line[at];
            written += 1;
            at += 1;
        }
    }
    const size_t rest = strlen(&line[indentation]);
    (void)memcpy(&out[written], &line[indentation], rest + 1U);
}

static void model_text(const char *text, uint32_t tab_size, bool to_spaces, char *out) {
    static char line[TEXT_MAX];
    static char changed[TEXT_MAX * TAB_SIZE_MAX];
    size_t written = 0;
    const char *at = text;
    for (;;) {
        const char *end = strchr(at, '\n');
        const size_t size = end == NULL ? strlen(at) : (size_t)(end - at);
        (void)memcpy(line, at, size);
        line[size] = '\0';
        model_line(line, tab_size, to_spaces, changed);
        const size_t length = strlen(changed);
        (void)memcpy(&out[written], changed, length);
        written += length;
        if (end == NULL) break;
        out[written] = '\n';
        written += 1;
        at = end + 1;
    }
    out[written] = '\0';
}

// Lines of blanks, letters and blanks after the letters, with each tab size, both ways.
static void the_text_is_the_model(void) {
    static const char *const pieces[] = {" ", "  ", "\t", " \t", "a", "\xC3\xA9", "\xC2\xA0"};
    test_random random = {.state = 11};
    for (uint32_t round = 0; round < ROUNDS; round += 1) {
        static char text[TEXT_MAX];
        text[0] = '\0';
        const uint32_t lines = 1U + test_random_next(&random) % LINES_MAX;
        size_t size = 0;
        for (uint32_t line = 0; line < lines; line += 1) {
            if (line > 0) text[size++] = '\n';
            for (uint32_t count = test_random_next(&random) % 6U; count > 0; count -= 1) {
                const char *piece = pieces[test_random_next(&random) % 7U];
                (void)memcpy(&text[size], piece, strlen(piece));
                size += strlen(piece);
            }
        }
        text[size] = '\0';
        const uint32_t tab_size = 1U + test_random_next(&random) % (TAB_SIZE_MAX - 1U);
        const bool to_spaces = test_random_next(&random) % 2U == 0;
        world self;
        world_open(&self, text, LINES_MAX, TEXT_MAX * TAB_SIZE_MAX, tab_size);
        const bk_spot place = {.line = {lines - 1U}, .column = 0};
        const bk_selection selections[2] = {{.anchor = place, .place = place},
            {.anchor = {.line = {0}, .column = 0}, .place = {.line = {0}, .column = 0}}};
        (void)bk_editor_select(&self.editor, selections, lines > 1U ? 2U : 1U);
        const bk_do command = {
            .kind = to_spaces ? BK_DO_INDENTATION_TO_SPACES : BK_DO_INDENTATION_TO_TABS};
        const bk_result result = bk_editor_do(&self.editor, &command).result;
        TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
        static char wanted[TEXT_MAX * TAB_SIZE_MAX];
        model_text(text, tab_size, to_spaces, wanted);
        const bk_reader reader = bk_document_reader(self.document);
        app_text_check(&reader, wanted);
        TEST_CHECK((result == BK_OK) == (strcmp(text, wanted) != 0));
        // The second cursor has no command, and keeps its selection, as in Monaco.
        bk_selection after[CURSORS_MAX];
        const uint32_t kept = bk_editor_selections(&self.editor, after, CURSORS_MAX);
        const bk_spot start = {.line = {0}, .column = 0};
        TEST_CHECK(lines == 1U || (kept == 2U && bk_spot_is_same(after[1].place, start)));
        world_close(&self);
    }
}

// More lines to change than edits of one command, or than room for text: nothing changes.
static void too_many_lines_are_a_limit(void) {
    world self;
    world_open(&self, "\ta\n\tb\n\tc", 2, 64, 4);
    const bk_do command = {.kind = BK_DO_INDENTATION_TO_SPACES};
    TEST_CHECK(bk_editor_do(&self.editor, &command).result == BK_LIMIT_REACHED);
    const bk_reader reader = bk_document_reader(self.document);
    app_text_check(&reader, "\ta\n\tb\n\tc");
    world_close(&self);
    world_open(&self, "\t\t\ta", 8, 8, 4);
    TEST_CHECK(bk_editor_do(&self.editor, &command).result == BK_LIMIT_REACHED);
    const bk_reader same = bk_document_reader(self.document);
    app_text_check(&same, "\t\t\ta");
    world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(the_text_is_the_model),
        TEST_CASE(too_many_lines_are_a_limit),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
