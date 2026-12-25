#include "api/parts_model.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "base/units.h"
#include "blinky_grammars.h"
#include "edit/colours.h"
#include "edit/tokens.h"
#include "language/indents.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define EVERY UINT32_MAX
#define ROOMY_LINES 8192U // More than what the bytes can write.
#define ROOMY_BYTES (1U << 18U)
#define RESERVES_MAX 31U

void parts_open(parts_app *self, const char *text, uint64_t text_bytes, parts_limits limits) {
    *self = (parts_app){.document = NULL};
    const blk_allocator allocator = app_allocator(&self->memory);
    const blk_grammar *const grammars[] = {blk_grammar_typescript()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &self->languages) == BLK_OK);
    const blk_document_options document = {.size = sizeof(document),
        .allocator = allocator,
        .text = (const uint8_t *)text,
        .text_bytes = text_bytes,
        .text_bytes_max = limits.text_bytes_max};
    TEST_CHECK(blk_document_create(&document, &self->document) == BLK_OK);
    const blk_editor_options editor = {
        .size = sizeof(editor), .allocator = allocator, .document = self->document};
    TEST_CHECK(blk_editor_create(&editor, &self->editor) == BLK_OK);
    const blk_document_colours_options colours = {.size = sizeof(colours),
        .lines_max = limits.lines_max,
        .allocator = allocator,
        .languages = self->languages,
        .document = self->document};
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    const blk_document_brackets_options brackets = {.size = sizeof(brackets),
        .brackets_max = limits.brackets_max,
        .allocator = allocator,
        .colours = self->colours,
        .document = self->document};
    TEST_CHECK(blk_document_brackets_create(&brackets, &self->brackets) == BLK_OK);
    const blk_document_indents_options indents = {.size = sizeof(indents),
        .lines_max = limits.lines_max,
        .allocator = allocator,
        .languages = self->languages,
        .document = self->document};
    TEST_CHECK(blk_document_indents_create(&indents, &self->indents) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, self->languages, 0) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->editor, self->colours) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(self->editor, self->brackets) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(self->editor, self->indents) == BLK_OK);
    const blk_folds_options folds = {
        .size = sizeof(folds), .allocator = allocator, .editor = self->editor};
    TEST_CHECK(blk_folds_create(&folds, &self->folds) == BLK_OK);
}

void parts_close(parts_app *self) {
    blk_folds_destroy(self->folds);
    TEST_CHECK(blk_editor_indents_set(self->editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_brackets_set(self->editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_colours_set(self->editor, NULL) == BLK_OK);
    TEST_CHECK(blk_editor_language_set(self->editor, NULL, BLK_LANGUAGE_UNKNOWN) == BLK_OK);
    blk_document_indents_destroy(self->indents);
    blk_document_brackets_destroy(self->brackets);
    blk_document_colours_destroy(self->colours);
    blk_editor_destroy(self->editor);
    TEST_CHECK(blk_document_destroy(self->document) == BLK_OK);
    blk_languages_destroy(self->languages);
    TEST_CHECK(self->memory.alive == 0);
}

void parts_run(parts_app *self) {
    TEST_CHECK(blk_document_colours_run(self->colours, EVERY) == 1);
    TEST_CHECK(blk_document_brackets_run(self->brackets, EVERY) == 1);
    TEST_CHECK(blk_document_indents_run(self->indents, EVERY) == 1);
    uint32_t state = BLK_FOLDS_MORE;
    while (state == BLK_FOLDS_MORE) TEST_CHECK(blk_folds_step(self->folds, &state) == BLK_OK);
}

static uint32_t lines_of(const parts_app *self) {
    return (uint32_t)blk_text_end(blk_document_text(self->document)).line + 1U;
}

bool parts_are_full(parts_app *self) {
    blk_document_colours_info colours = {.size = sizeof(colours)};
    TEST_CHECK(blk_document_colours_info_get(self->colours, &colours) == BLK_OK);
    blk_document_brackets_info brackets = {.size = sizeof(brackets)};
    TEST_CHECK(blk_document_brackets_info_get(self->brackets, &brackets) == BLK_OK);
    blk_document_indents_info indents = {.size = sizeof(indents)};
    TEST_CHECK(blk_document_indents_info_get(self->indents, &indents) == BLK_OK);
    // Nobody says that it is done with lines left, and nothing about them.
    const uint32_t lines = lines_of(self);
    TEST_CHECK((colours.lines_known < lines) == (colours.is_full == 1));
    TEST_CHECK((brackets.lines_known < lines) == (brackets.is_full == 1));
    TEST_CHECK((indents.lines_known < lines) == (indents.is_full == 1));
    return colours.is_full + brackets.is_full + indents.is_full > 0;
}

static void check_tokens(parts_app *self, parts_app *model, uint32_t line) {
    const bk_token *first = NULL;
    const bk_token *wanted = NULL;
    uint32_t count = 0;
    uint32_t wanted_count = 0;
    uint32_t left = EVERY;
    bk_colours *colours = &bk_api_colours(self->colours)->colours;
    TEST_CHECK(bk_colours_line(colours, line, &left, &first, &count));
    colours = &bk_api_colours(model->colours)->colours;
    TEST_CHECK(bk_colours_line(colours, line, &left, &wanted, &wanted_count));
    TEST_CHECK(count == wanted_count);
    TEST_CHECK(memcmp(first, wanted, sizeof(*first) * count) == 0);
}

static void check_heads(parts_app *self, parts_app *model, uint32_t line) {
    bk_indents *indents = bk_api_indents(self->indents);
    const bk_reader reader = bk_document_reader(bk_api_document(self->document));
    const bk_head head = bk_indents_at(indents, &reader, (bk_line){line});
    const bk_reader other = bk_document_reader(bk_api_document(model->document));
    const bk_head wanted = bk_indents_at(bk_api_indents(model->indents), &other, (bk_line){line});
    TEST_CHECK(head.kind == wanted.kind && head.depth == wanted.depth);
    indents = bk_api_indents(self->indents);
    TEST_CHECK(line < indents->known);
}

static void check_brackets(parts_app *self, parts_app *model) {
    uint64_t place = 0;
    for (;;) {
        blk_range found = {.start = 0};
        blk_range wanted = {.start = 0};
        const blk_result result = blk_document_brackets_next(self->brackets, place, 0, &found);
        const blk_result known = blk_document_brackets_next(model->brackets, place, 0, &wanted);
        TEST_CHECK(result == known);
        if (result != BLK_OK) break;
        TEST_CHECK(found.start == wanted.start && found.end == wanted.end);
        blk_bracket_pair pair = {.end = 0};
        blk_bracket_pair other = {.end = 0};
        const blk_result paired = blk_document_brackets_pair(
            self->brackets, BLK_BRACKET_BESIDE, found.start, &pair);
        TEST_CHECK(paired == blk_document_brackets_pair(
                                 model->brackets, BLK_BRACKET_BESIDE, found.start, &other));
        TEST_CHECK(pair.open.start == other.open.start && pair.end == other.end);
        TEST_CHECK(pair.level == other.level && pair.is_closed == other.is_closed);
        TEST_CHECK(found.end > place);
        place = found.end;
    }
}

static void check_folds(parts_app *self, parts_app *model) {
    for (uint32_t at = 0;; at += 1) {
        blk_fold fold = {.start_line = 0};
        blk_fold wanted = {.start_line = 0};
        const blk_result result = blk_folds_get(self->folds, at, &fold);
        TEST_CHECK(result == blk_folds_get(model->folds, at, &wanted));
        if (result != BLK_OK) break;
        TEST_CHECK(fold.start_line == wanted.start_line && fold.end_line == wanted.end_line);
        TEST_CHECK(fold.kind == wanted.kind);
    }
}

void parts_check_same(parts_app *self, parts_app *model) {
    const uint32_t lines = lines_of(self);
    TEST_CHECK(lines == lines_of(model));
    for (uint32_t line = 0; line < lines; line += 1) {
        check_tokens(self, model, line);
        check_heads(self, model, line);
    }
    check_brackets(self, model);
    check_folds(self, model);
}

// What the bytes say -----------------------------------------------------------------------------

typedef struct parts_script {
    const uint8_t *data;
    uint32_t left;
    uint32_t reserves;
    parts_app tight;
    parts_app roomy;
} parts_script;

static uint32_t script_take(parts_script *self) {
    if (self->left == 0) return 0;
    self->left -= 1;
    self->data += 1;
    return self->data[-1];
}

static const char *const words[] = {"\n", "\n\n\n\n", "{\n", "}\n", "  (", ")", "\t", "/*", "*/",
    "`", "a = 1;\n", "\xE4\xBD\xA0", "if (a) {\n    b([]);\n}\n", "{{{{((((", "))))}}}}",
    "// #region\n", "// #endregion\n", "x\n\n    y\nz\n"};

static bool script_edit(parts_script *self, blk_edit edit) {
    const blk_command command = {
        .size = sizeof(command), .flags = BLK_COMMAND_FORGETS, .edits = &edit, .count = 1};
    const blk_result result = blk_document_edit(self->tight.document, &command, NULL);
    TEST_CHECK(result == BLK_OK || result == BLK_INVALID);
    TEST_CHECK(blk_document_edit(self->roomy.document, &command, NULL) == result);
    return result == BLK_OK;
}

// Reserves, also with an allocator that gives nothing at some call. Then nothing changes.
static bool script_reserve(parts_script *self, uint64_t bytes, uint32_t fails) {
    if (self->reserves == RESERVES_MAX) return false;
    parts_app *app = &self->tight;
    const uint32_t alive = app->memory.alive;
    app->memory.fails_at = fails == 0 ? 0 : app->memory.allocations + fails;
    const blk_result result = blk_document_reserve(app->document, bytes);
    app->memory.fails_at = 0;
    TEST_CHECK(result == BLK_OK || (fails > 0 && result == BLK_OUT_OF_MEMORY));
    if (result != BLK_OK) {
        TEST_CHECK(app->memory.alive == alive);
        return false;
    }
    self->reserves += 1;
    return true;
}

static void script_step(parts_script *self) {
    const uint32_t what = script_take(self);
    const uint64_t end = blk_text_end(blk_document_text(self->tight.document)).byte;
    const uint64_t place = ((script_take(self) << 8U) | script_take(self)) % (end + 1U);
    parts_app *app = &self->tight;
    if (what < 128) {
        const char *word = words[what % (sizeof(words) / sizeof(words[0]))];
        (void)script_edit(self, (blk_edit){.start = place,
                                    .end = place,
                                    .text = (const uint8_t *)word,
                                    .text_bytes = strlen(word)});
    } else if (what < 160) {
        const uint64_t more = place + (what % 32U);
        (void)script_edit(self, (blk_edit){.start = place, .end = more < end ? more : end});
    } else if (what < 180) {
        (void)blk_document_colours_run(app->colours, what % 8U);
        (void)blk_document_brackets_run(app->brackets, what % 4U);
    } else if (what < 200) {
        uint32_t state = 0;
        (void)blk_folds_step(app->folds, &state);
    } else if (what < 225) {
        (void)script_reserve(self, 1U + (what % 40U), what % 6U);
    } else {
        const blk_editor_command undo = {.size = sizeof(undo), .kind = BLK_DO_UNDO};
        TEST_CHECK(blk_editor_do(app->editor, &undo, NULL) ==
                   blk_editor_do(self->roomy.editor, &undo, NULL));
    }
}

static void script_compare(parts_script *self) {
    parts_run(&self->tight);
    parts_run(&self->roomy);
    TEST_CHECK(!parts_are_full(&self->roomy));
    if (!parts_are_full(&self->tight)) parts_check_same(&self->tight, &self->roomy);
}

void parts_model_run(const uint8_t *data, uint32_t size_bytes) {
    static parts_script self;
    self = (parts_script){.data = data, .left = size_bytes};
    const parts_limits tight = {.text_bytes_max = ROOMY_BYTES,
        .lines_max = 2U + (script_take(&self) % 16U),
        .brackets_max = 1U + (script_take(&self) % 8U)};
    const parts_limits roomy = {
        .text_bytes_max = ROOMY_BYTES, .lines_max = ROOMY_LINES, .brackets_max = ROOMY_LINES};
    parts_open(&self.tight, "", 0, tight);
    parts_open(&self.roomy, "", 0, roomy);
    for (uint32_t step = 0; self.left > 0; step += 1) {
        script_step(&self);
        if (step % 16U == 0) script_compare(&self);
    }
    script_compare(&self);
    // Whoever is full gets out of it by reserving, and nothing else.
    while (parts_are_full(&self.tight) && script_reserve(&self, 8, 0)) parts_run(&self.tight);
    if (!parts_are_full(&self.tight)) script_compare(&self);
    parts_close(&self.roomy);
    parts_close(&self.tight);
}
