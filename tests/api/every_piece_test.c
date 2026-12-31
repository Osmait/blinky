// A wrong text in every `blk_piece` that an app gives, one at a time: without its letters, and with
// letters that are not UTF-8. The answer is BLK_INVALID, and nothing changes. The table has every
// piece of `blinky.h`, or the test fails.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/header_names.h"
#include "api/view_world.h"
#include "api/whole_world.h"
#include "test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef blk_result (*piece_give)(whole_world *self, blk_piece piece);

typedef enum piece_kind {
    PIECE_LETTERS, // UTF-8.
    PIECE_BYTES,   // It is only compared, so any bytes are good.
    PIECE_ANSWER,  // The library writes it.
} piece_kind;

typedef struct piece_row {
    const char *owner;
    const char *name;
    const char *good; // What is taken in its place.
    piece_give give;
    piece_kind kind;
} piece_row;

// Calls ------------------------------------------------------------------------------------------

static blk_result texts_do(whole_world *self, blk_piece piece) {
    const blk_editor_command command = {
        .size = sizeof(command), .kind = BLK_DO_PASTE, .texts = &piece, .texts_count = 1};
    return blk_editor_do(self->world.editor, &command, NULL);
}

static blk_result pair_typed(whole_world *self, blk_piece piece) {
    uint32_t does = 0;
    blk_piece close;
    return blk_editor_pair_typed(
        self->world.editor, 0, piece, BLK_HOW_WITHOUT_TOKENS, &does, &close);
}

static blk_result typing_start(whole_world *self, blk_piece piece) {
    const blk_result result = blk_editor_typing_start(self->world.editor, piece);
    if (result == BLK_OK) blk_editor_typing_end(self->world.editor);
    return result;
}

static blk_result snippet_do(whole_world *self, const blk_snippet *snippet) {
    return blk_editor_snippet(self->world.editor, snippet, NULL);
}

static blk_result snippet_edit(whole_world *self, blk_piece piece) {
    const blk_snippet_edit edit = {.text = piece};
    return snippet_do(
        self, &(blk_snippet){.size = sizeof(blk_snippet), .edits = &edit, .edits_count = 1});
}

// The same field in the variables of a proposal, which `blk_completion_accept_one` takes.
#define SNIPPET_FIELD(field)                                                                       \
    static blk_result snippet_##field(whole_world *self, blk_piece piece) {                        \
        return snippet_do(self, &(blk_snippet){.size = sizeof(blk_snippet), .field = piece});      \
    }                                                                                              \
    static blk_result values_##field(whole_world *self, blk_piece piece) {                         \
        const blk_snippet snippet = {.size = sizeof(snippet), .field = piece};                     \
        const blk_completion_accept accept = {.size = sizeof(accept), .values = &snippet};         \
        return blk_completion_accept_one(self->completion, &accept, NULL);                         \
    }
SNIPPET_FIELD(text)
SNIPPET_FIELD(path)
SNIPPET_FIELD(relative_path)
SNIPPET_FIELD(workspace_name)
SNIPPET_FIELD(workspace_folder)
SNIPPET_FIELD(clipboard)
SNIPPET_FIELD(timezone)

#define BREAK_FIELD(field)                                                                         \
    static blk_result view_##field(whole_world *self, blk_piece piece) {                           \
        blk_view_settings settings = view_world_settings();                                        \
        settings.field = piece;                                                                    \
        return blk_view_settings_set(self->world.view, &settings);                                 \
    }                                                                                              \
    static blk_result new_view_##field(whole_world *self, blk_piece piece) {                       \
        blk_view_options options = view_world_options(&self->world);                               \
        self->world.settings.field = piece;                                                        \
        blk_view *view = NULL;                                                                     \
        const blk_result result = blk_view_create(&options, &view);                                \
        if (view != NULL) blk_view_destroy(view);                                                  \
        return result;                                                                             \
    }
BREAK_FIELD(break_before)
BREAK_FIELD(break_after)

static blk_result hint_add(whole_world *self, blk_piece piece) {
    const blk_hint hint = {.size = sizeof(hint), .text = piece};
    blk_mark added;
    return blk_view_hint_add(self->world.view, &hint, &added);
}

static blk_result finding_text(whole_world *self, blk_piece piece) {
    const blk_finding_asked asked = {.size = sizeof(asked), .text = piece};
    return blk_finding_change(self->finding, &asked);
}

static blk_result finding_replacement(whole_world *self, blk_piece piece) {
    const blk_finding_asked asked = {.size = sizeof(asked), .replacement = piece};
    return blk_finding_change(self->finding, &asked);
}

static blk_result accept_edit(whole_world *self, blk_piece piece) {
    const blk_unit_edit edit = {.text = piece};
    const blk_completion_accept accept = {.size = sizeof(accept), .edits = &edit, .edits_count = 1};
    return blk_completion_accept_one(self->completion, &accept, NULL);
}

static blk_result late_edit(whole_world *self, blk_piece piece) {
    const blk_unit_edit edit = {.text = piece};
    return blk_completion_late_edits(self->completion, &edit, 1, NULL);
}

static blk_result pick_key(whole_world *self, blk_piece piece) {
    return blk_picks_restore(self->picks, &(blk_pick){.key = piece});
}

static blk_result pick_insert(whole_world *self, blk_piece piece) {
    return blk_picks_restore(self->picks, &(blk_pick){.insert = piece});
}

static blk_result sources_set(whole_world *self, blk_piece piece) {
    return blk_completion_sources_set(self->completion, &piece, 1);
}

#define PROPOSAL_FIELD(field)                                                                      \
    static blk_result proposal_##field(whole_world *self, blk_piece piece) {                       \
        TEST_CHECK(blk_completion_ask(self->completion, 0) == BLK_OK);                             \
        blk_completion_state state = {.size = sizeof(state)};                                      \
        TEST_CHECK(blk_completion_state_get(self->completion, &state) == BLK_OK);                  \
        const blk_proposal proposal = {.field = piece};                                            \
        const blk_completion_list list = {.proposals = &proposal, .count = 1};                     \
        const blk_completion_answer answer = {                                                     \
            .size = sizeof(answer), .request = state.request, .lists = &list, .lists_count = 1};   \
        return blk_completion_answer_give(self->completion, &answer);                              \
    }
PROPOSAL_FIELD(label)
PROPOSAL_FIELD(filter)
PROPOSAL_FIELD(sort)
PROPOSAL_FIELD(insert)

static blk_result will_type_text(whole_world *self, blk_piece piece) {
    uint32_t accepts = 0;
    return blk_completion_will_type(self->completion, piece, (blk_piece){.text = NULL}, &accepts);
}

static blk_result will_type_commits(whole_world *self, blk_piece piece) {
    const blk_piece letter = {.text = (const uint8_t *)"(", .text_bytes = 1};
    uint32_t accepts = 0;
    return blk_completion_will_type(self->completion, letter, piece, &accepts);
}

static blk_result labels_fit(whole_world *self, blk_piece piece) {
    TEST_CHECK(self->world.view != NULL);
    blk_hint_label label = {.text = piece};
    return blk_hint_labels_fit(&label, 1, 0);
}

static blk_result labels_keep(whole_world *self, blk_piece piece) {
    TEST_CHECK(self->world.view != NULL);
    blk_hint_label label = {.text = piece};
    return blk_hint_labels_keep(&label, 1, NULL, 0);
}

static blk_result formatting_letters(whole_world *self, blk_piece piece) {
    return blk_formatting_letters_set(self->formatting, piece);
}

static blk_result signatures_letters(whole_world *self, blk_piece piece) {
    return blk_signatures_letters_set(self->signatures, piece, (blk_piece){.text = NULL});
}

static blk_result signatures_again(whole_world *self, blk_piece piece) {
    return blk_signatures_letters_set(self->signatures, (blk_piece){.text = NULL}, piece);
}

static blk_result suggestions_set(whole_world *self, blk_piece piece) {
    const blk_suggestion one = {.text = piece};
    return blk_suggestions_set(self->suggestions, &one, 1, 0);
}

static blk_result next_edit_set(whole_world *self, blk_piece piece) {
    const blk_suggestion one = {.text = piece};
    return blk_next_edit_set(self->next_edit, &one);
}

static blk_result next_edit_offer(whole_world *self, blk_piece piece) {
    const blk_offer offer = {.size = sizeof(offer), .edit = {.text = piece}};
    return blk_next_edit_offer(self->next_edit, &offer);
}

static blk_result next_edit_rename(whole_world *self, blk_piece piece) {
    const blk_suggestion one = {.text = piece};
    blk_rename_guess guess = {.size = sizeof(guess)};
    return blk_next_edit_rename(self->next_edit, &one, &guess);
}

static blk_result references_sort(whole_world *self, blk_piece piece) {
    TEST_CHECK(self->world.editor != NULL);
    blk_reference one = {.file = piece};
    uint32_t left = 0;
    return blk_references_sort(&one, 1, &left);
}

static blk_result references_next(whole_world *self, blk_piece piece) {
    TEST_CHECK(self->world.editor != NULL);
    const blk_reference one = {.file = piece};
    uint32_t next = 0;
    return blk_references_next(&one, 1, 0, 1, &next);
}

static blk_result references_nearest(whole_world *self, blk_piece piece) {
    TEST_CHECK(self->world.editor != NULL);
    const blk_reference one = {.file = {.text = NULL}};
    const blk_reference place = {.file = piece};
    uint32_t nearest = 0;
    return blk_references_nearest(&one, 1, &place, &nearest);
}

static blk_result actions_choose(
    whole_world *self, blk_piece kind, const blk_actions_filter *filter) {
    TEST_CHECK(self->world.editor != NULL);
    blk_action action = {.kind = kind};
    blk_actions_info info;
    return blk_actions_choose(&action, 1, filter, &info);
}

static blk_result action_kind(whole_world *self, blk_piece piece) {
    return actions_choose(self, piece, &(blk_actions_filter){.size = sizeof(blk_actions_filter)});
}

static blk_result filter_include(whole_world *self, blk_piece piece) {
    return actions_choose(self, (blk_piece){.text = NULL},
        &(blk_actions_filter){.size = sizeof(blk_actions_filter), .include = piece});
}

static blk_result filter_excludes(whole_world *self, blk_piece piece) {
    return actions_choose(self, (blk_piece){.text = NULL},
        &(blk_actions_filter){
            .size = sizeof(blk_actions_filter), .excludes = &piece, .excludes_count = 1});
}

static blk_result may_give(whole_world *self, blk_piece piece) {
    TEST_CHECK(self->world.editor != NULL);
    const blk_actions_filter filter = {.size = sizeof(filter)};
    uint32_t may = 0;
    return blk_actions_may_give(&filter, &piece, &may);
}

static blk_result headings_pattern(whole_world *self, blk_piece piece) {
    const blk_headings_options options = {.size = sizeof(options),
        .flags = BLK_HEADINGS_MARKS,
        .allocator = whole_world_allocator(self),
        .pattern = piece};
    blk_headings *headings = NULL;
    const blk_result result = blk_headings_create(&options, &headings);
    if (headings != NULL) blk_headings_destroy(headings);
    return result;
}

static blk_edit edit_of(blk_piece piece) {
    return (blk_edit){.text = piece.text, .text_bytes = piece.text_bytes};
}

static blk_result document_edit(whole_world *self, blk_piece piece) {
    const blk_edit edit = edit_of(piece);
    const blk_command command = {.size = sizeof(command), .edits = &edit, .count = 1};
    return blk_document_edit(self->world.document, &command, NULL);
}

static blk_result editor_edit(whole_world *self, blk_piece piece) {
    const blk_edit edit = edit_of(piece);
    return blk_editor_edit(self->world.editor, &edit, 1, NULL);
}

static blk_result formatting_answer(whole_world *self, blk_piece piece) {
    TEST_CHECK(blk_formatting_ask(self->formatting, NULL) == BLK_OK);
    blk_formatting_state state = {.size = sizeof(state)};
    TEST_CHECK(blk_formatting_state_get(self->formatting, &state) == BLK_OK);
    const blk_edit edit = edit_of(piece);
    return blk_formatting_answer(self->formatting, state.request, &edit, 1, NULL);
}

static blk_result suggestions_behind(whole_world *self, blk_piece piece) {
    const blk_edit edit = edit_of(piece);
    return blk_suggestions_behind(self->suggestions, &edit, BLK_SUGGESTIONS_PREFIX, 0);
}

static blk_result suggestions_others(whole_world *self, blk_piece piece) {
    const blk_edit edit = edit_of(piece);
    return blk_suggestions_accept(self->suggestions, 0, &edit, 1, NULL);
}

static blk_result pattern_set(whole_world *self, blk_piece piece) {
    const blk_allocator allocator = whole_world_allocator(self);
    blk_pattern *pattern = NULL;
    TEST_CHECK(blk_pattern_create(&allocator, &pattern) == BLK_OK);
    const blk_result result = blk_pattern_set(pattern, piece.text, piece.text_bytes, 0);
    blk_pattern_destroy(pattern);
    return result;
}

static blk_result pattern_after(whole_world *self, blk_piece piece) {
    const blk_allocator allocator = whole_world_allocator(self);
    blk_pattern *pattern = NULL;
    TEST_CHECK(blk_pattern_create(&allocator, &pattern) == BLK_OK);
    TEST_CHECK(blk_pattern_set(pattern, (const uint8_t *)"a", 1, 0) == BLK_OK);
    const blk_pattern_before before = {.text = piece, .start = 0};
    blk_range groups[BLK_PATTERN_GROUPS_MAX];
    uint32_t groups_count = 0;
    const blk_result result = blk_pattern_find_after(
        pattern, blk_document_text(self->world.document), &before, 0, groups, &groups_count);
    blk_pattern_destroy(pattern);
    return result;
}

static blk_result references_list(whole_world *self, blk_piece piece) {
    TEST_CHECK(self->world.editor != NULL);
    const blk_reference one = {.file = piece};
    const blk_reference place = {.file = {.text = NULL}};
    uint32_t nearest = 0;
    return blk_references_nearest(&one, 1, &place, &nearest);
}

// Rows -------------------------------------------------------------------------------------------

static const piece_row rows[] = {
    {"blk_editor_command", "texts", "a", texts_do, PIECE_LETTERS},
    {"blk_editor_pair_typed", "letter", "(", pair_typed, PIECE_LETTERS},
    {"blk_editor_pair_typed", "close", NULL, NULL, PIECE_ANSWER},
    {"blk_editor_typing_start", "text", "a", typing_start, PIECE_LETTERS},
    {"blk_snippet_edit", "text", "a", snippet_edit, PIECE_LETTERS},
    {"blk_snippet", "text", "a", snippet_text, PIECE_LETTERS},
    {"blk_snippet", "text", "a", values_text, PIECE_LETTERS},
    {"blk_snippet", "path", "a", snippet_path, PIECE_LETTERS},
    {"blk_snippet", "path", "a", values_path, PIECE_LETTERS},
    {"blk_snippet", "relative_path", "a", snippet_relative_path, PIECE_LETTERS},
    {"blk_snippet", "relative_path", "a", values_relative_path, PIECE_LETTERS},
    {"blk_snippet", "workspace_name", "a", snippet_workspace_name, PIECE_LETTERS},
    {"blk_snippet", "workspace_name", "a", values_workspace_name, PIECE_LETTERS},
    {"blk_snippet", "workspace_folder", "a", snippet_workspace_folder, PIECE_LETTERS},
    {"blk_snippet", "workspace_folder", "a", values_workspace_folder, PIECE_LETTERS},
    {"blk_snippet", "clipboard", "a", snippet_clipboard, PIECE_LETTERS},
    {"blk_snippet", "clipboard", "a", values_clipboard, PIECE_LETTERS},
    {"blk_snippet", "timezone", "a", snippet_timezone, PIECE_LETTERS},
    {"blk_snippet", "timezone", "a", values_timezone, PIECE_LETTERS},
    {"blk_editor_snippet_option", "option", NULL, NULL, PIECE_ANSWER},
    {"blk_view_settings", "break_before", "a", view_break_before, PIECE_LETTERS},
    {"blk_view_settings", "break_before", "a", new_view_break_before, PIECE_LETTERS},
    {"blk_view_settings", "break_after", "a", view_break_after, PIECE_LETTERS},
    {"blk_view_settings", "break_after", "a", new_view_break_after, PIECE_LETTERS},
    {"blk_hint", "text", "a", hint_add, PIECE_LETTERS},
    {"blk_finding_asked", "text", "a", finding_text, PIECE_LETTERS},
    {"blk_finding_asked", "replacement", "a", finding_replacement, PIECE_LETTERS},
    {"blk_unit_edit", "text", "a", accept_edit, PIECE_LETTERS},
    {"blk_unit_edit", "text", "a", late_edit, PIECE_LETTERS},
    {"blk_pick", "key", "a", pick_key, PIECE_LETTERS},
    {"blk_pick", "insert", "a", pick_insert, PIECE_LETTERS},
    {"blk_completion_sources_set", "letters", "a", sources_set, PIECE_LETTERS},
    {"blk_proposal", "label", "a", proposal_label, PIECE_LETTERS},
    {"blk_proposal", "filter", "a", proposal_filter, PIECE_LETTERS},
    {"blk_proposal", "sort", "a", proposal_sort, PIECE_LETTERS},
    {"blk_proposal", "insert", "a", proposal_insert, PIECE_LETTERS},
    {"blk_completion_item", "label", NULL, NULL, PIECE_ANSWER},
    {"blk_completion_will_type", "text", "a", will_type_text, PIECE_LETTERS},
    {"blk_completion_will_type", "commits", "a", will_type_commits, PIECE_LETTERS},
    {"blk_hint_label", "text", "a", labels_fit, PIECE_LETTERS},
    {"blk_hint_label", "text", "a", labels_keep, PIECE_LETTERS},
    {"blk_formatting_letters_set", "letters", "a", formatting_letters, PIECE_LETTERS},
    {"blk_signatures_letters_set", "letters", "a", signatures_letters, PIECE_LETTERS},
    {"blk_signatures_letters_set", "again", "a", signatures_again, PIECE_LETTERS},
    {"blk_suggestion", "text", "a", suggestions_set, PIECE_LETTERS},
    {"blk_suggestion", "text", "a", next_edit_set, PIECE_LETTERS},
    {"blk_suggestion", "text", "a", next_edit_offer, PIECE_LETTERS},
    {"blk_suggestion", "text", "a", next_edit_rename, PIECE_LETTERS},
    {"blk_ghost_part", "text", NULL, NULL, PIECE_ANSWER},
    {"blk_rename_guess", "name_old", NULL, NULL, PIECE_ANSWER},
    {"blk_rename_guess", "name_new", NULL, NULL, PIECE_ANSWER},
    {"blk_reference", "file", "a", references_sort, PIECE_BYTES},
    {"blk_reference", "file", "a", references_next, PIECE_BYTES},
    {"blk_reference", "file", "a", references_nearest, PIECE_BYTES},
    {"blk_action", "kind", "a", action_kind, PIECE_BYTES},
    {"blk_actions_filter", "include", "a", filter_include, PIECE_BYTES},
    {"blk_actions_filter", "excludes", "a", filter_excludes, PIECE_BYTES},
    {"blk_actions_may_give", "kind", "a", may_give, PIECE_BYTES},
    {"blk_headings_options", "pattern", "(?<label>a)", headings_pattern, PIECE_LETTERS},
    {"blk_pattern_before", "text", "a", pattern_after, PIECE_LETTERS},
};
#define ROWS_COUNT (sizeof(rows) / sizeof(rows[0]))

// Texts that are a pointer and a length, and a list that is looked at apart. The header does not
// say which ones there are, so nothing sees that one is missing here.
static const piece_row texts[] = {
    {"blk_document_edit", "text", "a", document_edit, PIECE_LETTERS},
    {"blk_editor_edit", "text", "a", editor_edit, PIECE_LETTERS},
    {"blk_formatting_answer", "text", "a", formatting_answer, PIECE_LETTERS},
    {"blk_suggestions_behind", "text", "a", suggestions_behind, PIECE_LETTERS},
    {"blk_suggestions_accept", "text", "a", suggestions_others, PIECE_LETTERS},
    {"blk_pattern_set", "source", "a", pattern_set, PIECE_LETTERS},
    {"blk_references_nearest", "references", "a", references_list, PIECE_BYTES},
};

// Tests ------------------------------------------------------------------------------------------

static bool row_is_of(const piece_row *row, const header_name *one) {
    return strcmp(row->owner, one->owner) == 0 && strcmp(row->name, one->name) == 0;
}

static void every_piece_of_the_header_is_in_the_table(void) {
    static header_names names;
    header_names_read(&names, "blinky.h");
    uint32_t used = 0;
    for (uint32_t index = 0; index < names.count; index += 1) {
        const header_name *one = &names.all[index];
        if (strcmp(one->type, "blk_piece") != 0) continue;
        uint32_t count = 0;
        for (uint32_t at = 0; at < ROWS_COUNT; at += 1) {
            if (!row_is_of(&rows[at], one)) continue;
            TEST_CHECK(!one->is_answer || rows[at].kind == PIECE_ANSWER);
            count += 1;
        }
        if (count == 0) test_fail(one->name, one->owner, 0);
        used += count;
    }
    TEST_CHECK(used == ROWS_COUNT); // None is of something that the header no longer has.
}

static uint64_t version(const whole_world *self) {
    blk_document_info info = {.size = sizeof(info)};
    TEST_CHECK(blk_document_info_get(self->world.document, &info) == BLK_OK);
    return info.version;
}

static void row_check(const piece_row *row) {
    static whole_world self;
    whole_world_open(&self);
    whole_world_propose(&self);
    const uint64_t before = version(&self);
    static const uint8_t broken[] = {'a', 0xFF, 0xFE, 'b'};
    const blk_piece without = {.text = NULL, .text_bytes = 4};
    if (row->give(&self, without) != BLK_INVALID) test_fail("without letters", row->name, 0);
    const blk_result result = row->give(&self, (blk_piece){.text = broken, .text_bytes = 4});
    const bool is_refused = result == BLK_INVALID;
    if (is_refused != (row->kind == PIECE_LETTERS)) test_fail("not UTF-8", row->name, 0);
    TEST_CHECK(version(&self) == before);
    // It was refused for its letters, and for nothing else. An editor with a view takes no other.
    const blk_piece good = {.text = (const uint8_t *)row->good, .text_bytes = strlen(row->good)};
    const blk_result taken = row->give(&self, good);
    const bool is_taken = taken == BLK_OK || taken == BLK_NOTHING_TO_DO || taken == BLK_BUSY;
    if (!is_taken) test_fail(row->good, row->name, 0);
    whole_world_close(&self);
}

static void a_wrong_text_is_refused_everywhere(void) {
    for (uint32_t index = 0; index < ROWS_COUNT; index += 1) {
        if (rows[index].kind != PIECE_ANSWER) row_check(&rows[index]);
    }
    for (uint32_t index = 0; index < sizeof(texts) / sizeof(texts[0]); index += 1) {
        row_check(&texts[index]);
    }
}

int main(void) {
    static const test_case cases[] = {
        TEST_CASE(every_piece_of_the_header_is_in_the_table),
        TEST_CASE(a_wrong_text_is_refused_everywhere),
    };
    return test_run(cases, sizeof(cases) / sizeof(cases[0]));
}
