#include "api/whole_world.h"

#define BLK_UNSTABLE
#include "blinky.h"

#include "api/view_world.h"
#include "blinky_grammars.h"
#include "test.h"
#include "text/app.h"

#include <stddef.h>
#include <stdint.h>

#define SIZED(type) {.size = sizeof(type), .allocator = whole_world_allocator(self)}

blk_allocator whole_world_allocator(whole_world *self) {
    return app_allocator(&self->world.memory);
}

const blk_text *whole_world_text(const whole_world *self) {
    return blk_document_text(self->world.document);
}

static void document_open(whole_world *self) {
    const blk_allocator allocator = whole_world_allocator(self);
    const blk_grammar *const grammars[] = {blk_grammar_json()};
    TEST_CHECK(blk_languages_create(&allocator, grammars, 1, &self->languages) == BLK_OK);
    TEST_CHECK(blk_lexer_create(&allocator, self->languages, &self->lexer) == BLK_OK);
    blk_document *document = self->world.document;
    blk_document_colours_options colours = SIZED(blk_document_colours_options);
    colours.document = document;
    colours.languages = self->languages;
    TEST_CHECK(blk_document_colours_create(&colours, &self->colours) == BLK_OK);
    blk_document_brackets_options brackets = SIZED(blk_document_brackets_options);
    brackets.document = document;
    TEST_CHECK(blk_document_brackets_create(&brackets, &self->brackets) == BLK_OK);
    blk_document_indents_options indents = SIZED(blk_document_indents_options);
    indents.document = document;
    TEST_CHECK(blk_document_indents_create(&indents, &self->indents) == BLK_OK);
    TEST_CHECK(blk_given_create(&allocator, document, 4, 0, &self->given) == BLK_OK);
    TEST_CHECK(blk_decorations_create(&allocator, document, 4, &self->decorations) == BLK_OK);
    const blk_decoration_options one = {.size = sizeof(one), .end = 3};
    TEST_CHECK(blk_decorations_add(self->decorations, &one, &self->decoration) == BLK_OK);
}

static void editor_open(whole_world *self) {
    blk_editor *editor = self->world.editor;
    blk_finding_options finding = SIZED(blk_finding_options);
    TEST_CHECK(blk_finding_create(&finding, &self->finding) == BLK_OK);
    TEST_CHECK(blk_finding_open(self->finding, editor) == BLK_OK);
    TEST_CHECK(blk_editor_indents_set(editor, self->indents) == BLK_OK);
    blk_folds_options folds = SIZED(blk_folds_options);
    folds.editor = editor;
    TEST_CHECK(blk_folds_create(&folds, &self->folds) == BLK_OK);
    blk_picks_options picks = SIZED(blk_picks_options);
    TEST_CHECK(blk_picks_create(&picks, &self->picks) == BLK_OK);
    blk_completion_options completion = SIZED(blk_completion_options);
    completion.items_max = 10;
    completion.editor = editor;
    completion.picks = self->picks;
    TEST_CHECK(blk_completion_create(&completion, &self->completion) == BLK_OK);
    const blk_piece letters = {.text = (const uint8_t *)".", .text_bytes = 1};
    TEST_CHECK(blk_completion_sources_set(self->completion, &letters, 1) == BLK_OK);
    blk_formatting_options formatting = SIZED(blk_formatting_options);
    formatting.editor = editor;
    TEST_CHECK(blk_formatting_create(&formatting, &self->formatting) == BLK_OK);
    blk_signatures_options signatures = SIZED(blk_signatures_options);
    signatures.editor = editor;
    TEST_CHECK(blk_signatures_create(&signatures, &self->signatures) == BLK_OK);
    blk_suggestions_options suggestions = SIZED(blk_suggestions_options);
    suggestions.editor = editor;
    TEST_CHECK(blk_suggestions_create(&suggestions, &self->suggestions) == BLK_OK);
    blk_next_edit_options next_edit = SIZED(blk_next_edit_options);
    next_edit.editor = editor;
    TEST_CHECK(blk_next_edit_create(&next_edit, &self->next_edit) == BLK_OK);
}

void whole_world_open(whole_world *self) {
    view_world_open(&self->world, "one (two)\n", NULL);
    document_open(self);
    editor_open(self);
    blk_diff_options diff = SIZED(blk_diff_options);
    diff.lines_max = 100;
    diff.text_bytes_max = 1000;
    TEST_CHECK(blk_diff_create(&diff, &self->diff) == BLK_OK);
    blk_smaller_options smaller = SIZED(blk_smaller_options);
    smaller.letters_max = 100;
    smaller.edits_max = 10;
    smaller.text_bytes_max = 1000;
    TEST_CHECK(blk_smaller_create(&smaller, &self->smaller) == BLK_OK);
    blk_sticky_options sticky = SIZED(blk_sticky_options);
    sticky.view = self->world.view;
    TEST_CHECK(blk_sticky_create(&sticky, &self->sticky) == BLK_OK);
    blk_editor_focus_set(self->world.editor, 1);
}

void whole_world_close(whole_world *self) {
    blk_sticky_destroy(self->sticky);
    blk_smaller_destroy(self->smaller);
    blk_diff_destroy(self->diff);
    blk_next_edit_destroy(self->next_edit);
    blk_suggestions_destroy(self->suggestions);
    blk_signatures_destroy(self->signatures);
    blk_formatting_destroy(self->formatting);
    blk_completion_destroy(self->completion);
    blk_picks_destroy(self->picks);
    blk_folds_destroy(self->folds);
    TEST_CHECK(blk_editor_indents_set(self->world.editor, NULL) == BLK_OK);
    blk_finding_destroy(self->finding);
    blk_decorations_destroy(self->decorations);
    blk_given_destroy(self->given);
    blk_document_indents_destroy(self->indents);
    blk_document_brackets_destroy(self->brackets);
    blk_document_colours_destroy(self->colours);
    blk_lexer_destroy(self->lexer);
    blk_languages_destroy(self->languages);
    view_world_close(&self->world);
}

void whole_world_propose(whole_world *self) {
    view_world_cursor(&self->world, 3);
    const blk_editor_command type = {.size = sizeof(type),
        .kind = BLK_DO_TYPE,
        .flags = BLK_HOW_KEYBOARD,
        .text = (const uint8_t *)".",
        .text_bytes = 1};
    TEST_CHECK(blk_editor_do(self->world.editor, &type, NULL) == BLK_OK);
    blk_completion_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_completion_state_get(self->completion, &state) == BLK_OK);
    const blk_piece abc = {.text = (const uint8_t *)"abc", .text_bytes = 3};
    const blk_proposal proposal = {.label = abc, .insert = abc};
    const blk_completion_list list = {.proposals = &proposal, .count = 1};
    const blk_completion_answer answer = {
        .size = sizeof(answer), .request = state.request, .lists = &list, .lists_count = 1};
    TEST_CHECK(blk_completion_answer_give(self->completion, &answer) == BLK_OK);
}
