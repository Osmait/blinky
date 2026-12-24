#include "language/bracket_world.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "blinky.h"
#include "blinky_grammars.h"
#include "edit/brackets.h"
#include "edit/colours.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/tokens.h"
#include "language/bracket_find.h"
#include "language/bracket_match.h"
#include "language/bracket_pairs.h"
#include "rules/grammar.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

static void world_make(bracket_world *self, bk_arena *arena, uint32_t brackets_max) {
    const bk_colours_limits limits = {
        .lines_max = 100000, .tokens_max = 512, .command_lines = 1000};
    const bk_editor_options options = {.document = self->document,
        .cursors_max = WORLD_CURSORS_MAX,
        .edits_max = 256,
        .text_bytes_max = 256,
        .undo_groups_max = 16,
        .undo_selections_max = 512,
        .line_bytes_max = 4096,
        .pattern_ways_max = 1024,
        .pattern_marks_words = 256,
        .closed_max = 8,
        .compose_bytes_max = 256,
        .settings = {.tab_size = 4,
            .indent_size = 4,
            .cursors_limit = WORLD_CURSORS_MAX,
            .page_size = 2,
            .is_merging_overlaps = true}};
    self->editor = bk_editor_create(arena, &options);
    self->colours = bk_colours_create(arena, self->languages, &limits);
    self->pairs = bk_bracket_pairs_create(arena, self->languages, brackets_max);
    self->match = (bk_bracket_match){
        .selections = bk_arena_take(
            arena, sizeof(bk_selection) * WORLD_CURSORS_MAX, alignof(bk_selection)),
        .count_max = WORLD_CURSORS_MAX};
}

void bracket_world_open(bracket_world *self, const char *text, uint32_t brackets_max) {
    self->memory = (app_memory){.allocations = 0};
    const blk_grammar *grammars[] = {blk_grammar_typescript()};
    const blk_allocator allocator = app_allocator(&self->memory);
    TEST_CHECK(bk_languages_create(&allocator, grammars, 1, &self->languages) == BK_OK);
    self->document = app_document(&self->memory, text, WORLD_TEXT_MAX);
    bk_arena arena = bk_arena_measure();
    world_make(self, &arena, brackets_max);
    self->place_bytes = arena.used_bytes;
    self->place = aligned_alloc(64, (size_t)((self->place_bytes + 63U) / 64U * 64U));
    TEST_CHECK(self->place != NULL);
    arena = bk_arena_open(self->place, self->place_bytes);
    world_make(self, &arena, brackets_max);
    bk_arena_seal(&arena);
    bk_colours_open(&self->colours, self->document, 0);
    bk_editor_language(&self->editor, self->languages, 0);
    self->editor.tokens = (bk_tokens){
        .source = BK_TOKENS_COLOURS, .colours = &self->colours, .is_complete = true};
    const bk_bracket_text_of of = {
        .document = self->document, .language = 0, .tokens = &self->editor.tokens, .tab_size = 4};
    TEST_CHECK(bk_bracket_pairs_open(&self->pairs, &of) == BK_OK);
    bk_brackets_index_set(&self->editor.brackets, &self->pairs.index);
}

void bracket_world_close(bracket_world *self) {
    bk_bracket_pairs_close(&self->pairs);
    bk_editor_leave(&self->editor);
    bk_memory_allow(self->place, self->place_bytes);
    free(self->place);
    TEST_CHECK(bk_document_destroy(self->document) == BK_OK);
    bk_languages_destroy(self->languages);
    TEST_CHECK(self->memory.alive == 0);
}

bool bracket_world_run(bracket_world *self) {
    uint32_t lines = UINT32_MAX;
    if (self->pairs.tokens->source == BK_TOKENS_COLOURS) {
        TEST_CHECK(bk_colours_run(&self->colours, &lines));
    }
    lines = UINT32_MAX;
    return bk_bracket_pairs_run(&self->pairs, &lines);
}

uint32_t bracket_world_count(bracket_world *self) {
    static bk_bracket_mark marks[100000];
    bk_bracket_found_marks found = {.marks = marks, .max = 100000};
    const bk_reader reader = bk_document_reader(self->document);
    const bk_bracket_range all = {.start = 0, .end = bk_reader_end(&reader).of[BK_SUM_BYTES]};
    bk_bracket_find_marks(&self->pairs, all, false, &found);
    TEST_CHECK(!found.has_more);
    return found.count;
}
