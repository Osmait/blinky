#include "features/completion_world.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/snippet_variables.h"
#include "edit/tokens.h"
#include "features/completion.h"
#include "features/completion_accept.h"
#include "features/completion_list.h"
#include "features/completion_model.h"
#include "features/completion_picks.h"
#include "features/completion_session.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const bk_completion_limits completion_world_limits = {.items_max = 256,
    .text_bytes_max = 1U << 14U,
    .near_max = 256,
    .insert_bytes_max = 1024,
    .edits_max = 8,
    .typed_bytes_max = 256,
    .letters_max = 16};

// Everything that is in the memory of the arena.
static void world_create(
    completion_world *self, bk_arena *arena, const bk_completion_limits *limits, bool is_real) {
    const bk_editor_options options = {.document = self->document,
        .cursors_max = 8,
        .edits_max = 64,
        .text_bytes_max = 8192,
        .undo_groups_max = 64,
        .undo_selections_max = 512,
        .line_bytes_max = 1024,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 1024,
        .closed_max = 4,
        .compose_bytes_max = 4096,
        .snippets = {.markers_max = 512, .text_bytes_max = 16384},
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = 8,
            .page_size = 2,
            .is_inserting_spaces = true,
            .is_trimming = true,
            .is_merging_overlaps = true,
            .is_using_tab_stops = true,
            .auto_indent = BK_LEVEL_FULL}};
    self->editor = bk_editor_create(arena, &options);
    self->picks = bk_completion_picks_create(arena, 300, 1U << 14U);
    if (!is_real) {
        completion_world measured = {.document = self->document, .editor = self->editor};
        const bk_result result = bk_completion_create(
            &measured.completion, arena, limits, &self->editor, &self->picks);
        TEST_CHECK(result == BK_OK);
        return;
    }
    const bk_result created = bk_completion_create(
        &self->completion, arena, limits, &self->editor, &self->picks);
    TEST_CHECK(created == BK_OK);
}

void completion_world_open(
    completion_world *self, const char *text, const bk_completion_limits *limits) {
    self->memory = (app_memory){.allocations = 0};
    self->document = app_document(&self->memory, text, COMPLETION_WORLD_TEXT);
    bk_arena arena = bk_arena_measure();
    world_create(self, &arena, limits, false);
    self->bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->bytes);
    world_create(self, &arena, limits, true);
    bk_arena_seal(&arena);
    bk_editor_focus(&self->editor, true);
    completion_world_tokens(self);
}

void completion_world_close(completion_world *self) {
    bk_completion_close(&self->completion);
    bk_editor_leave(&self->editor);
    bk_memory_allow(self->place, self->bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
}

static uint32_t world_line_tokens(completion_world *self, uint32_t line, uint32_t count) {
    static uint8_t text[COMPLETION_WORLD_TEXT];
    const bk_reader reader = bk_document_reader(self->document);
    const bk_line_bytes bytes = bk_reader_line(&reader, (bk_line){line});
    const uint32_t size = bytes.end - bytes.start;
    TEST_CHECK(size <= sizeof(text));
    (void)bk_reader_copy(&reader, (bk_byte){bytes.start}, text, size);
    bk_code_kind kind = BK_CODE_PLAIN;
    self->tokens[count] = (bk_token){.language = BK_INDEX_NONE, .has_brackets = true};
    uint32_t made = count + 1U;
    for (uint32_t at = 0; at < size && kind != BK_CODE_COMMENT; at += 1) {
        const bool is_comment = text[at] == '#' && kind == BK_CODE_PLAIN;
        if (!is_comment && text[at] != '"') continue;
        const bool is_end = kind == BK_CODE_STRING;
        kind = is_comment ? BK_CODE_COMMENT : BK_CODE_STRING;
        if (is_end) kind = BK_CODE_PLAIN;
        TEST_CHECK(made < COMPLETION_WORLD_TOKENS - 1U);
        const uint32_t start = is_end ? at + 1U : at;
        if (self->tokens[made - 1U].start == start) made -= 1U;
        self->tokens[made] = (bk_token){.start = start,
            .language = BK_INDEX_NONE,
            .kind = (uint32_t)kind,
            .has_brackets = true};
        made += 1U;
    }
    return made;
}

void completion_world_tokens(completion_world *self) {
    const bk_reader reader = bk_document_reader(self->document);
    const uint32_t lines = bk_line_count(&reader);
    TEST_CHECK(lines <= COMPLETION_WORLD_LINES);
    uint32_t count = 0;
    for (uint32_t line = 0; line < lines; line += 1) {
        self->line_first[line] = count;
        count = world_line_tokens(self, line, count);
    }
    self->line_first[lines] = count;
    self->editor.tokens = (bk_tokens){.source = BK_TOKENS_GIVEN,
        .version = self->document->version,
        .tokens = self->tokens,
        .line_first = self->line_first,
        .lines_count = lines,
        .is_complete = true};
}

void completion_world_select(completion_world *self, uint32_t line, uint32_t column) {
    const bk_spot spot = {.line = {line}, .column = column};
    const bk_selection selection = {.anchor = spot, .place = spot};
    (void)bk_editor_select(&self->editor, &selection, 1);
    bk_completion_did(&self->completion, BK_COMPLETION_EVENT_OTHER);
}

void completion_world_do(completion_world *self, bk_do command, bk_completion_event event) {
    command.is_without_tokens = true;
    (void)bk_editor_do(&self->editor, &command);
    completion_world_tokens(self);
    bk_completion_did(&self->completion, event);
}

void completion_world_type(completion_world *self, const char *text) {
    for (uint32_t at = 0; text[at] != '\0'; at += 1) {
        const uint8_t *letter = (const uint8_t *)&text[at];
        const bk_name name = {.text = letter, .size = 1};
        const bool must_accept = bk_completion_will_type(
            &self->completion, name, (bk_name){.text = NULL});
        TEST_CHECK(!must_accept);
        completion_world_do(self,
            (bk_do){.kind = BK_DO_TYPE, .text = letter, .text_bytes = 1, .is_keyboard = true},
            BK_COMPLETION_EVENT_TYPED);
    }
}

bk_name completion_world_name(const char *text) {
    return (bk_name){.text = (const uint8_t *)text, .size = (uint32_t)strlen(text)};
}

void completion_world_sources(completion_world *self, uint32_t count, const char *const *letters) {
    bk_name names[4];
    TEST_CHECK(count <= 4);
    for (uint32_t source = 0; source < count; source += 1) {
        names[source] = completion_world_name(letters[source]);
    }
    TEST_CHECK(bk_completion_sources_set(&self->completion, names, count) == BK_OK);
}

bool completion_world_tick(completion_world *self) {
    bk_tokens_need need;
    const bk_result result = bk_completion_tick(&self->completion, &need);
    TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
    return result == BK_OK;
}

void completion_world_start(completion_world *self) {
    TEST_CHECK(self->completion.request.is_waiting);
    TEST_CHECK(bk_completion_open(&self->completion, self->completion.request.number));
}

void completion_world_give(
    completion_world *self, uint32_t source, bool is_incomplete, const char *labels) {
    bk_completion *completion = &self->completion;
    TEST_CHECK((completion->request.sources >> source & 1U) == 1);
    uint32_t at = 0;
    for (uint32_t id = 0; labels[at] != '\0'; id += 1) {
        const uint32_t size = (uint32_t)strcspn(&labels[at], " ");
        const bk_name label = {.text = (const uint8_t *)&labels[at], .size = size};
        const bk_completion_proposal proposal = {.label = label, .insert = label, .id = id};
        const uint32_t missing = bk_completion_add_some(
            completion, source, is_incomplete, &proposal, 1);
        TEST_CHECK(missing == 0);
        at += size;
        if (labels[at] == ' ') at += 1;
    }
}

void completion_world_propose(completion_world *self, const bk_completion_proposal *proposal) {
    TEST_CHECK(bk_completion_add_some(&self->completion, 0, false, proposal, 1) == 0);
}

void completion_world_show(completion_world *self) {
    bk_completion_show(&self->completion, NULL, 0);
}

void completion_world_answer(completion_world *self, const char *labels) {
    completion_world_start(self);
    completion_world_give(self, 0, false, labels);
    completion_world_show(self);
}

bk_completion_accepted completion_world_accept(completion_world *self) {
    bk_snippet_values values = {.random = {1, 2}};
    const bk_completion_accept accept = {
        .at = self->completion.selected, .has_others = true, .values = &values};
    const bk_completion_accepted accepted = bk_completion_accept_one(&self->completion, &accept);
    completion_world_tokens(self);
    return accepted;
}

void completion_world_text(const completion_world *self, const char *wanted) {
    const bk_reader reader = bk_document_reader(self->document);
    app_text_check(&reader, wanted);
}

void completion_world_seen(const completion_world *self, const char *wanted) {
    char seen[1024] = "";
    uint32_t used = 0;
    const bk_completion *completion = &self->completion;
    const uint32_t count = completion->seen < BK_COMPLETION_OPEN ? 0
                                                                 : completion->model.shown_count;
    for (uint32_t at = 0; at < count; at += 1) {
        const bk_name label = bk_completion_item_label(
            &completion->list, bk_completion_model_item(&completion->model, at));
        TEST_CHECK(label.size < 64 && used < sizeof(seen) - 80U);
        used += (uint32_t)snprintf(&seen[used], sizeof(seen) - used, "%s%s%.*s", at == 0 ? "" : " ",
            at == completion->selected ? "*" : "", (int)label.size, (const char *)label.text);
    }
    if (strcmp(seen, wanted) != 0) (void)printf("seen: %s\nwanted: %s\n", seen, wanted);
    TEST_CHECK(strcmp(seen, wanted) == 0);
}
