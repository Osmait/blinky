// The struct of a newer app, longer than the one of this library, in every place that takes a
// struct with a `size`: the answer is BLK_UNSUPPORTED, and BLK_INVALID for one that is smaller than
// there ever was. Nothing is read nor written after its `size`. The table has every place of
// `blinky.h`, or the test fails.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/header_names.h"
#include "api/view_world.h"
#include "api/whole_world.h"
#include "test.h"
#include "text/app.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define NEWER_BYTES 64U // More than what the library of `cmake/grown.cmake` has.
#define ANY 0xA5

// Calls ------------------------------------------------------------------------------------------

// Where the calls leave what nobody looks at.
static struct {
    uint8_t bytes[16];
    uint64_t size;
    blk_search search;
    blk_given_token token;
    blk_mark mark;
    uint32_t count;
    uint32_t other;
} scratch;

static const uint8_t letter[] = "b";
static const blk_edit letter_one = {.text = letter, .text_bytes = 1};
static const blk_command edit_one = {.size = sizeof(edit_one), .edits = &letter_one, .count = 1};
static const blk_editor_command type_one = {
    .size = sizeof(type_one), .kind = BLK_DO_TYPE, .text = letter, .text_bytes = 1};
static const blk_snippet snippet_one = {
    .size = sizeof(snippet_one), .text = {.text = letter, .text_bytes = 1}};

// A call that does not say why it does nothing.
static blk_result without_reason(bool is_refused, const void *given) {
    uint32_t size = 0;
    TEST_CHECK(given != NULL);
    (void)memcpy(&size, given, sizeof(size));
    if (!is_refused) return BLK_OK;
    return size == sizeof(size) ? BLK_INVALID : BLK_UNSUPPORTED;
}

static blk_result languages_create(whole_world *self, const blk_grammar *given) {
    const blk_allocator allocator = whole_world_allocator(self);
    blk_languages *made = NULL;
    return blk_languages_create(&allocator, &given, 1, &made);
}

static blk_result editor_create(whole_world *self, const blk_editor_settings *given) {
    const blk_editor_options options = {.size = sizeof(options),
        .allocator = whole_world_allocator(self),
        .document = self->world.document,
        .settings = given};
    blk_editor *made = NULL;
    return blk_editor_create(&options, &made);
}

static blk_result view_create(whole_world *self, const blk_view_settings *given) {
    blk_view_options options = view_world_options(&self->world);
    options.settings = given;
    blk_view *made = NULL;
    return blk_view_create(&options, &made);
}

static blk_result completion_create(whole_world *self, const blk_completion_settings *given) {
    const blk_completion_options options = {.size = sizeof(options),
        .allocator = whole_world_allocator(self),
        .editor = self->world.editor,
        .picks = self->picks,
        .settings = given};
    blk_completion *made = NULL;
    return blk_completion_create(&options, &made);
}

// One of them is given, and the other one is good: the command would have to be run again.
static blk_result command_next(blk_editor_command *command, const blk_editor_answer *answer) {
    blk_editor_command own = type_one;
    const blk_editor_answer said = {.size = sizeof(said)};
    const uint32_t next = blk_editor_command_next(
        command != NULL ? command : &own, BLK_NEEDS_TOKENS, answer != NULL ? answer : &said);
    return without_reason(
        next == BLK_NEXT_END, command != NULL ? (const void *)command : (const void *)answer);
}

static blk_result lookalike_usual(const blk_lookalike_options *given) {
    return without_reason(blk_lookalike_usual_in(given, 0x430U) == 0, given);
}

static blk_result scan_next(
    whole_world *self, blk_scan *scan, const blk_lookalike_options *options) {
    const blk_text *text = whole_world_text(self);
    blk_scan own = {.size = sizeof(own)};
    TEST_CHECK(blk_scan_open(text, BLK_SCAN_LOOKALIKES, 0, &own) == BLK_OK);
    const blk_lookalike_options usual = {.size = sizeof(usual), .kinds = BLK_LOOKALIKE_AMBIGUOUS};
    blk_scan_found found;
    return blk_scan_next(text, scan != NULL ? scan : &own, options != NULL ? options : &usual,
        blk_text_end(text).byte, &scratch.size, &found);
}

// PLACE(struct or function, field or parameter, type, call with `given`) for each of them.
#define EVERY_PLACE(PLACE)                                                                         \
    PLACE(blk_document_create, options, blk_document_options,                                      \
        (blk_document_create(given, &(blk_document *){NULL})))                                     \
    PLACE(blk_document_info_get, info, blk_document_info,                                          \
        (blk_document_info_get(self->world.document, given)))                                      \
    PLACE(blk_document_edit, command, blk_command,                                                 \
        (blk_document_edit(self->world.document, given, NULL)))                                    \
    PLACE(blk_document_edit, answer, blk_answer,                                                   \
        (blk_document_edit(self->world.document, &edit_one, given)))                               \
    PLACE(blk_document_newline_set, answer, blk_answer,                                            \
        (blk_document_newline_set(self->world.document, BLK_NEWLINE_CRLF, 0, given)))              \
    PLACE(blk_document_undo, answer, blk_answer, (blk_document_undo(self->world.document, given))) \
    PLACE(blk_document_redo, answer, blk_answer, (blk_document_redo(self->world.document, given))) \
    PLACE(blk_text_save, save, blk_save,                                                           \
        (blk_text_save(whole_world_text(self), given, scratch.bytes, 16, &scratch.size)))          \
    PLACE(blk_search_open, options, blk_search_options,                                            \
        (blk_search_open(whole_world_text(self), given, &scratch.search)))                         \
    PLACE(blk_languages_create, grammars, blk_grammar, (languages_create(self, given)))            \
    PLACE(blk_lexer_line, colours, blk_line_colours, (blk_lexer_line(self->lexer, given)))         \
    PLACE(blk_document_edit_room, command, blk_command,                                            \
        (blk_document_edit_room(self->world.document, given, 0, 0, NULL)))                         \
    PLACE(blk_document_edit_room, answer, blk_answer,                                              \
        (blk_document_edit_room(self->world.document, &edit_one, 0, 0, given)))                    \
    PLACE(blk_document_undo_room, answer, blk_answer,                                              \
        (blk_document_undo_room(self->world.document, 0, given)))                                  \
    PLACE(blk_document_author_set, author, blk_author,                                             \
        (blk_document_author_set(self->world.document, given)))                                    \
    PLACE(blk_editor_options, settings, blk_editor_settings, (editor_create(self, given)))         \
    PLACE(blk_editor_create, options, blk_editor_options,                                          \
        (blk_editor_create(given, &(blk_editor *){NULL})))                                         \
    PLACE(blk_editor_settings_set, settings, blk_editor_settings,                                  \
        (blk_editor_settings_set(self->world.editor, given)))                                      \
    PLACE(blk_editor_settings_get, settings, blk_editor_settings,                                  \
        (blk_editor_settings_get(self->world.editor, given)))                                      \
    PLACE(blk_editor_find_set, find, blk_find, (blk_editor_find_set(self->world.editor, given)))   \
    PLACE(blk_editor_find_get, find, blk_find, (blk_editor_find_get(self->world.editor, given)))   \
    PLACE(blk_editor_select, answer, blk_editor_answer,                                            \
        (blk_editor_select(self->world.editor, &(blk_selection){.cursor = 1}, 1, given)))          \
    PLACE(blk_editor_do, command, blk_editor_command,                                              \
        (blk_editor_do(self->world.editor, given, NULL)))                                          \
    PLACE(blk_editor_do, answer, blk_editor_answer,                                                \
        (blk_editor_do(self->world.editor, &type_one, given)))                                     \
    PLACE(blk_editor_command_next, command, blk_editor_command, (command_next(given, NULL)))       \
    PLACE(blk_editor_command_next, answer, blk_editor_answer, (command_next(NULL, given)))         \
    PLACE(blk_editor_edit, answer, blk_editor_answer,                                              \
        (blk_editor_edit(self->world.editor, &letter_one, 1, given)))                              \
    PLACE(blk_editor_snippet, snippet, blk_snippet,                                                \
        (blk_editor_snippet(self->world.editor, given, NULL)))                                     \
    PLACE(blk_editor_snippet, answer, blk_editor_answer,                                           \
        (blk_editor_snippet(self->world.editor, &snippet_one, given)))                             \
    PLACE(blk_editor_snippet_state, state, blk_snippet_state,                                      \
        (blk_editor_snippet_state(self->world.editor, given)))                                     \
    PLACE(blk_document_colours_create, options, blk_document_colours_options,                      \
        (blk_document_colours_create(given, &(blk_document_colours *){NULL})))                     \
    PLACE(blk_document_colours_info_get, info, blk_document_colours_info,                          \
        (blk_document_colours_info_get(self->colours, given)))                                     \
    PLACE(blk_document_brackets_create, options, blk_document_brackets_options,                    \
        (blk_document_brackets_create(given, &(blk_document_brackets *){NULL})))                   \
    PLACE(blk_document_brackets_info_get, info, blk_document_brackets_info,                        \
        (blk_document_brackets_info_get(self->brackets, given)))                                   \
    PLACE(blk_editor_tokens_set, tokens, blk_code_tokens,                                          \
        (blk_editor_tokens_set(self->world.editor, given)))                                        \
    PLACE(blk_editor_tokens_need, need, blk_code_need,                                             \
        (blk_editor_tokens_need(self->world.editor, given)))                                       \
    PLACE(blk_document_brackets_tokens_set, tokens, blk_code_tokens,                               \
        (blk_document_brackets_tokens_set(self->brackets, given, 0, 1)))                           \
    PLACE(blk_given_set, answer, blk_given_answer,                                                 \
        (blk_given_set(self->given, given, &scratch.count)))                                       \
    PLACE(blk_server_tokens_read, said, blk_server_tokens,                                         \
        (blk_server_tokens_read(                                                                   \
            whole_world_text(self), given, &scratch.token, &scratch.count, &scratch.other)))       \
    PLACE(blk_server_tokens_change, change, blk_server_change,                                     \
        (blk_server_tokens_change(given, &scratch.other, 1, &scratch.count)))                      \
    PLACE(blk_decorations_add, options, blk_decoration_options,                                    \
        (blk_decorations_add(self->decorations, given, &scratch.mark)))                            \
    PLACE(blk_decorations_change, options, blk_decoration_options,                                 \
        (blk_decorations_change(self->decorations, self->decoration, given)))                      \
    PLACE(blk_decorations_get, options, blk_decoration_options,                                    \
        (blk_decorations_get(self->decorations, self->decoration, given)))                         \
    PLACE(blk_view_settings_usual, settings, blk_view_settings, (blk_view_settings_usual(given)))  \
    PLACE(blk_view_options, settings, blk_view_settings, (view_create(self, given)))               \
    PLACE(                                                                                         \
        blk_view_create, options, blk_view_options, (blk_view_create(given, &(blk_view *){NULL}))) \
    PLACE(blk_view_settings_set, settings, blk_view_settings,                                      \
        (blk_view_settings_set(self->world.view, given)))                                          \
    PLACE(blk_view_settings_get, settings, blk_view_settings,                                      \
        (blk_view_settings_get(self->world.view, given)))                                          \
    PLACE(blk_view_brackets_set, looks, blk_bracket_looks,                                         \
        (blk_view_brackets_set(self->world.view, given)))                                          \
    PLACE(blk_view_brackets_get, looks, blk_bracket_looks,                                         \
        (blk_view_brackets_get(self->world.view, given)))                                          \
    PLACE(blk_view_info_get, info, blk_view_info, (blk_view_info_get(self->world.view, given)))    \
    PLACE(blk_view_guides, guides, blk_guides, (blk_view_guides(self->world.view, given)))         \
    PLACE(blk_view_hint_add, hint, blk_hint,                                                       \
        (blk_view_hint_add(self->world.view, given, &scratch.mark)))                               \
    PLACE(blk_view_zone_add, zone, blk_zone,                                                       \
        (blk_view_zone_add(self->world.view, given, &scratch.mark)))                               \
    PLACE(blk_view_hit_get, hit, blk_view_hit, (blk_view_hit_get(self->world.view, 0, 0, given)))  \
    PLACE(blk_view_box_get, box, blk_view_box, (blk_view_box_get(self->world.view, 0, 0, given)))  \
    PLACE(blk_view_reader_page, page, blk_reader_page,                                             \
        (blk_view_reader_page(self->world.view, 3, given)))                                        \
    PLACE(blk_view_frame, frame, blk_frame, (blk_view_frame(self->world.view, given)))             \
    PLACE(blk_finding_create, options, blk_finding_options,                                        \
        (blk_finding_create(given, &(blk_finding *){NULL})))                                       \
    PLACE(                                                                                         \
        blk_finding_change, asked, blk_finding_asked, (blk_finding_change(self->finding, given)))  \
    PLACE(blk_finding_get, state, blk_finding_state, (blk_finding_get(self->finding, given)))      \
    PLACE(blk_document_indents_create, options, blk_document_indents_options,                      \
        (blk_document_indents_create(given, &(blk_document_indents *){NULL})))                     \
    PLACE(blk_document_indents_info_get, info, blk_document_indents_info,                          \
        (blk_document_indents_info_get(self->indents, given)))                                     \
    PLACE(blk_folds_create, options, blk_folds_options,                                            \
        (blk_folds_create(given, &(blk_folds *){NULL})))                                           \
    PLACE(blk_folds_do, command, blk_folds_command, (blk_folds_do(self->folds, given)))            \
    PLACE(blk_folds_press_do, press, blk_folds_press, (blk_folds_press_do(self->folds, given)))    \
    PLACE(blk_folds_info_get, info, blk_folds_info, (blk_folds_info_get(self->folds, given)))      \
    PLACE(blk_picks_create, options, blk_picks_options,                                            \
        (blk_picks_create(given, &(blk_picks *){NULL})))                                           \
    PLACE(blk_completion_settings_usual, settings, blk_completion_settings,                        \
        (blk_completion_settings_usual(given)))                                                    \
    PLACE(blk_completion_options, settings, blk_completion_settings,                               \
        (completion_create(self, given)))                                                          \
    PLACE(blk_completion_create, options, blk_completion_options,                                  \
        (blk_completion_create(given, &(blk_completion *){NULL})))                                 \
    PLACE(blk_completion_settings_set, settings, blk_completion_settings,                          \
        (blk_completion_settings_set(self->completion, given)))                                    \
    PLACE(blk_completion_settings_get, settings, blk_completion_settings,                          \
        (blk_completion_settings_get(self->completion, given)))                                    \
    PLACE(blk_completion_state_get, state, blk_completion_state,                                   \
        (blk_completion_state_get(self->completion, given)))                                       \
    PLACE(blk_completion_answer_give, answer, blk_completion_answer,                               \
        (blk_completion_answer_give(self->completion, given)))                                     \
    PLACE(blk_completion_accept, values, blk_snippet,                                              \
        (blk_completion_accept_one(self->completion,                                               \
            &(blk_completion_accept){.size = sizeof(blk_completion_accept), .values = given},      \
            NULL)))                                                                                \
    PLACE(blk_completion_accept_one, accept, blk_completion_accept,                                \
        (blk_completion_accept_one(self->completion, given, NULL)))                                \
    PLACE(blk_completion_accept_one, accepted, blk_completion_accepted,                            \
        (blk_completion_accept_one(self->completion,                                               \
            &(blk_completion_accept){.size = sizeof(blk_completion_accept)}, given)))              \
    PLACE(blk_completion_late_edits, accepted, blk_completion_accepted,                            \
        (blk_completion_late_edits(self->completion, NULL, 0, given)))                             \
    PLACE(blk_editor_hint_place, found, blk_hint_place,                                            \
        (blk_editor_hint_place(self->world.editor, 1, given)))                                     \
    PLACE(blk_formatting_create, options, blk_formatting_options,                                  \
        (blk_formatting_create(given, &(blk_formatting *){NULL})))                                 \
    PLACE(blk_formatting_state_get, state, blk_formatting_state,                                   \
        (blk_formatting_state_get(self->formatting, given)))                                       \
    PLACE(blk_formatting_answer, answer, blk_editor_answer,                                        \
        (blk_formatting_answer(self->formatting, 1, NULL, 0, given)))                              \
    PLACE(blk_signatures_create, options, blk_signatures_options,                                  \
        (blk_signatures_create(given, &(blk_signatures *){NULL})))                                 \
    PLACE(blk_signatures_state_get, state, blk_signatures_state,                                   \
        (blk_signatures_state_get(self->signatures, given)))                                       \
    PLACE(blk_suggestions_create, options, blk_suggestions_options,                                \
        (blk_suggestions_create(given, &(blk_suggestions *){NULL})))                               \
    PLACE(blk_suggestions_state_get, state, blk_suggestions_state,                                 \
        (blk_suggestions_state_get(self->suggestions, 0, given)))                                  \
    PLACE(blk_suggestions_accept, answer, blk_editor_answer,                                       \
        (blk_suggestions_accept(self->suggestions, 0, NULL, 0, given)))                            \
    PLACE(blk_next_edit_create, options, blk_next_edit_options,                                    \
        (blk_next_edit_create(given, &(blk_next_edit *){NULL})))                                   \
    PLACE(blk_next_edit_state_get, state, blk_next_edit_state,                                     \
        (blk_next_edit_state_get(self->next_edit, given)))                                         \
    PLACE(blk_next_edit_accept, answer, blk_editor_answer,                                         \
        (blk_next_edit_accept(self->next_edit, given)))                                            \
    PLACE(blk_next_edit_offer, offer, blk_offer, (blk_next_edit_offer(self->next_edit, given)))    \
    PLACE(blk_next_edit_show, shown, blk_next_edit_shown,                                          \
        (blk_next_edit_show(self->next_edit, 0, given)))                                           \
    PLACE(blk_next_edit_end_get, end, blk_next_edit_end,                                           \
        (blk_next_edit_end_get(self->next_edit, given)))                                           \
    PLACE(blk_next_edit_rename, guess, blk_rename_guess,                                           \
        (blk_next_edit_rename(self->next_edit, &(blk_suggestion){.end = 3}, given)))               \
    PLACE(blk_echoes_create, options, blk_echoes_options,                                          \
        (blk_echoes_create(given, &(blk_echoes *){NULL})))                                         \
    PLACE(                                                                                         \
        blk_diff_create, options, blk_diff_options, (blk_diff_create(given, &(blk_diff *){NULL}))) \
    PLACE(blk_diff_open, question, blk_diff_question, (blk_diff_open(self->diff, given)))          \
    PLACE(blk_diff_info_get, info, blk_diff_info, (blk_diff_info_get(self->diff, given)))          \
    PLACE(blk_smaller_create, options, blk_smaller_options,                                        \
        (blk_smaller_create(given, &(blk_smaller *){NULL})))                                       \
    PLACE(blk_smaller_run, question, blk_smaller_question,                                         \
        (blk_smaller_run(self->smaller, self->world.document, given,                               \
            &(blk_smaller_answer){.size = sizeof(blk_smaller_answer)})))                           \
    PLACE(blk_smaller_run, answer, blk_smaller_answer,                                             \
        (blk_smaller_run(self->smaller, self->world.document,                                      \
            &(blk_smaller_question){                                                               \
                .size = sizeof(blk_smaller_question), .edits = &letter_one, .count = 1},           \
            given)))                                                                               \
    PLACE(blk_actions_choose, filter, blk_actions_filter,                                          \
        (blk_actions_choose(NULL, 0, given, &(blk_actions_info){.count = 0})))                     \
    PLACE(blk_actions_may_give, filter, blk_actions_filter,                                        \
        (blk_actions_may_give(given, &(blk_piece){.text = NULL}, &scratch.count)))                 \
    PLACE(blk_headings_create, options, blk_headings_options,                                      \
        (blk_headings_create(given, &(blk_headings *){NULL})))                                     \
    PLACE(blk_lookalike_usual_in, options, blk_lookalike_options, (lookalike_usual(given)))        \
    PLACE(blk_scan_open, scan, blk_scan,                                                           \
        (blk_scan_open(whole_world_text(self), BLK_SCAN_LOOKALIKES, 0, given)))                    \
    PLACE(blk_scan_next, scan, blk_scan, (scan_next(self, given, NULL)))                           \
    PLACE(blk_scan_next, options, blk_lookalike_options, (scan_next(self, NULL, given)))           \
    PLACE(blk_sticky_create, options, blk_sticky_options,                                          \
        (blk_sticky_create(given, &(blk_sticky *){NULL})))                                         \
    PLACE(blk_sticky_frame, frame, blk_frame,                                                      \
        (blk_sticky_frame(self->sticky, given, &scratch.count)))

#define PLACE_CALL(owner, name, type, call)                                                        \
    static blk_result owner##_##name(whole_world *self, void *given) {                             \
        TEST_CHECK(self != NULL);                                                                  \
        return call;                                                                               \
    }
EVERY_PLACE(PLACE_CALL)

typedef struct struct_row {
    const char *owner;
    const char *name;
    const char *type;
    uint32_t now_bytes;
    blk_result (*give)(whole_world *self, void *made);
} struct_row;

#define PLACE_ROW(owner, name, type, call) {#owner, #name, #type, sizeof(type), owner##_##name},
static const struct_row rows[] = {EVERY_PLACE(PLACE_ROW)};
#define ROWS_COUNT (sizeof(rows) / sizeof(rows[0]))

// Tests ------------------------------------------------------------------------------------------

static void every_place_of_the_header_is_in_the_table(void) {
    static header_names names;
    header_names_read(&names, "blinky.h");
    uint32_t count = 0;
    for (uint32_t index = 0; index < names.count; index += 1) {
        const header_name *one = &names.all[index];
        if (strcmp(one->type, "blk_piece") == 0) continue;
        bool is_there = false;
        for (uint32_t at = 0; at < ROWS_COUNT && !is_there; at += 1) {
            is_there = strcmp(rows[at].owner, one->owner) == 0 &&
                       strcmp(rows[at].name, one->name) == 0 &&
                       strcmp(rows[at].type, one->type) == 0;
        }
        if (!is_there) test_fail(one->name, one->owner, 0);
        count += 1;
    }
    TEST_CHECK(count == ROWS_COUNT); // None is of something that the header no longer has.
}

// In a block of its own, so ASan sees any byte after its end.
static void row_check(
    whole_world *self, const struct_row *row, uint32_t bytes, blk_result expected) {
    uint8_t *made = malloc(bytes);
    TEST_CHECK(made != NULL);
    (void)memset(made, ANY, bytes);
    (void)memcpy(made, &bytes, sizeof(bytes));
    const uint64_t memory = self->world.memory.alive;
    if (row->give(self, made) != expected) test_fail(row->name, row->owner, bytes);
    TEST_CHECK(self->world.memory.alive == memory);
    TEST_CHECK(memcmp(made, &bytes, sizeof(bytes)) == 0);
    for (uint32_t at = sizeof(bytes); at < bytes; at += 1) TEST_CHECK(made[at] == ANY);
    free(made);
}

static void a_struct_of_another_version_is_refused_everywhere(void) {
    static whole_world self;
    whole_world_open(&self);
    whole_world_propose(&self);
    blk_document_info before = {.size = sizeof(before)};
    TEST_CHECK(blk_document_info_get(self.world.document, &before) == BLK_OK);
    for (uint32_t index = 0; index < ROWS_COUNT; index += 1) {
        row_check(&self, &rows[index], rows[index].now_bytes + NEWER_BYTES, BLK_UNSUPPORTED);
        row_check(&self, &rows[index], sizeof(uint32_t), BLK_INVALID);
    }
    blk_document_info after = {.size = sizeof(after)};
    TEST_CHECK(blk_document_info_get(self.world.document, &after) == BLK_OK);
    TEST_CHECK(after.version == before.version);
    whole_world_close(&self);
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_place_of_the_header_is_in_the_table),
        TEST_CASE(a_struct_of_another_version_is_refused_everywhere),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
