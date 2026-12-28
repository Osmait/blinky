// The models and the editors of a test of Monaco that is played, and how a record is read.
#include "parity/cursor_play.h"

#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "blinky.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/moves.h"
#include "edit/reveals.h"
#include "edit/tokens.h"
#include "json.h"
#include "known.h"
#include "parity/grammar_record.h"
#include "parity/replay_view.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "test.h"
#include "text/app.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "view/projection.h"
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char play_record_text[RECORD_BYTES_MAX];

json_node play_nodes[NODES_MAX];

play playing;

reason play_reasons[REASONS_MAX];

uint32_t play_reasons_count;

bk_selection play_selections[CURSORS_MAX];

blk_grammar play_grammars[GRAMMAR_RECORDS];

char play_grammar_names[GRAMMAR_RECORDS][64];

uint32_t play_grammars_count;

items play_items_of(const json *record, uint32_t array) {
    TEST_CHECK(record->nodes[array].kind == JSON_ARRAY);
    return (items){.node = array + 1U, .left = record->nodes[array].count};
}

uint32_t play_items_next(const json *record, items *each) {
    if (each->left == 0) return JSON_NONE;
    const uint32_t node = each->node;
    each->node = record->nodes[node].next;
    each->left -= 1;
    return node;
}

uint32_t play_at(const json *record, uint32_t array, uint32_t index) {
    const uint32_t item = json_item(record, array, index);
    TEST_CHECK(item != JSON_NONE);
    return item;
}

int64_t play_number(const json *record, uint32_t node) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, node, &value));
    return value;
}

bool play_is_null(const json *record, uint32_t node) {
    return node == JSON_NONE || record->nodes[node].kind == JSON_NULL;
}

// In tests that nobody has seen, what `docs/DIVERGENCES.md` says of a command is known by it: with
// several cursors these are other ones when they share a line, or write in the text of another. And
// Monaco compares columns to know if an undo has something to show, where the core compares bytes.
static bool is_declared(const char *what) {
    if (playing.is_recorded) return false;
    if (playing.has_put_back) return true;
    const bool is_back = (playing.did == BK_DO_UNDO || playing.did == BK_DO_REDO) &&
                         strstr(what, "shown") != NULL;
    for (uint32_t index = 0; is_back && index < MODELS_MAX; index += 1) {
        const model *of = &playing.models[index];
        for (uint32_t play_at = 0; play_at < of->expected_bytes; play_at += 1) {
            if ((uint8_t)of->expected[play_at] >= 0x80U) return true;
        }
    }
    if (!playing.had_many) return false;
    // These are done once for each line, and with no line that is of two cursors they are the same.
    // Tab indents the lines of a selection as Indent.
    const bool is_of_lines = playing.did == BK_DO_INDENT || playing.did == BK_DO_OUTDENT ||
                             playing.did == BK_DO_DUPLICATE || playing.did == BK_DO_TAB;
    if (is_of_lines) return playing.had_shared;
    return playing.did == BK_DO_CUT || playing.did == BK_DO_MOVE_LINES ||
           playing.did == BK_DO_JOIN_LINES || playing.did == BK_DO_COPY_LINES ||
           playing.did == BK_DO_LINE_COMMENT || playing.did == BK_DO_REINDENT_SELECTED ||
           playing.did == BK_DO_REVERSE_LINES || playing.did == BK_DO_DELETE_DUPLICATES ||
           playing.did == BK_DO_DELETE_LINES || playing.did == BK_DO_TRANSPOSE ||
           playing.did == BK_DO_TRANSPOSE_LETTERS || playing.did == BK_DO_DELETE_ALL_LEFT ||
           playing.did == BK_DO_DELETE_ALL_RIGHT;
}

void play_fail(const char *what) {
    if (!playing.has_failed && !playing.is_unsupported) {
        playing.failed_step = playing.step;
        playing.is_on_purpose = is_declared(what);
        if (known_why(playing.title) == NULL && !playing.is_on_purpose) {
            printf("%s\n  step %u: %s\n", playing.title, playing.step, what);
        }
    }
    playing.has_failed = true;
}

waiting play_waits;

// The tokens of `all` that were asked for.
static bk_tokens waiting_tokens(const bk_tokens *all) {
    uint32_t count = 0;
    for (uint32_t line = 0; line < all->lines_count; line += 1) {
        play_waits.line_first[line] = count;
        if (!play_waits.is_shown[line]) continue;
        for (uint32_t play_at = all->line_first[line]; play_at < all->line_first[line + 1U];
            play_at += 1) {
            play_waits.tokens[count] = all->tokens[play_at];
            count += 1;
        }
    }
    play_waits.line_first[all->lines_count] = count;
    bk_tokens some = *all;
    some.tokens = play_waits.tokens;
    some.line_first = play_waits.line_first;
    some.inserted = play_waits.inserted;
    some.inserted_count = play_waits.inserted_count;
    return some;
}

// Gives what a command needs. False if the test does not have it.
static bool waiting_show(const bk_tokens *all, const bk_tokens_need *need) {
    if (need->letter != 0) {
        uint32_t kind = 0;
        if (!bk_tokens_inserting(all, all->version, need, &kind)) return false;
        TEST_CHECK(play_waits.inserted_count < INSERTED_MAX);
        play_waits.inserted[play_waits.inserted_count] = (bk_tokens_inserted){
            .line = need->line, .column = need->column, .letter = need->letter, .kind = kind};
        play_waits.inserted_count += 1;
        return true;
    }
    if (need->line >= all->lines_count) return false;
    if (all->line_first[need->line] == all->line_first[need->line + 1U]) return false;
    TEST_CHECK(!play_waits.is_shown[need->line]); // It does not ask twice.
    play_waits.is_shown[need->line] = true;
    return true;
}

// A command with no token ready, which gets each one when it asks for it. Until it has them all it
// changes nothing.
static bk_done waiting_do(bk_editor *editor, const bk_do *command) {
    const bk_tokens all = editor->tokens;
    const bool is_waiting = play_waits.is_on && all.source == BK_TOKENS_GIVEN &&
                            all.version == editor->document->version && !command->is_without_tokens;
    if (!is_waiting) return bk_editor_do(editor, command);
    for (uint32_t line = 0; line < TOKEN_LINES_MAX; line += 1) play_waits.is_shown[line] = false;
    play_waits.inserted_count = 0;
    while (true) {
        editor->tokens = waiting_tokens(&all);
        const uint64_t version = editor->document->version;
        const bool was_open = bk_document_group_is_open(editor->document);
        const bk_done done = bk_editor_do(editor, command);
        editor->tokens = all;
        if (done.result != BK_NEEDS_TOKENS) return done;
        TEST_CHECK(editor->document->version == version);
        TEST_CHECK(bk_document_group_is_open(editor->document) == was_open);
        if (!waiting_show(&all, &done.need)) return done;
        play_waits.asked += 1;
    }
}

static bool lines_are_shared(const bk_cursors *cursors) {
    for (uint32_t one = 0; one < cursors->count; one += 1) {
        const bk_selection first = bk_cursor_selection(&cursors->cursors[one]);
        for (uint32_t two = one + 1; two < cursors->count; two += 1) {
            const bk_selection second = bk_cursor_selection(&cursors->cursors[two]);
            if (bk_selection_last(&first).line.at < bk_selection_first(&second).line.at) continue;
            if (bk_selection_last(&second).line.at < bk_selection_first(&first).line.at) continue;
            return true;
        }
    }
    return false;
}

void play_put_back_look(const bk_editor *editor, uint32_t inside) {
    if (editor->snippets.inside_count < inside) playing.has_put_back = true;
}

void play_do(bk_editor *editor, const bk_do *command) {
    bk_do with = *command;
    with.is_without_tokens = with.is_without_tokens || playing.is_far;
    playing.did = command->kind;
    playing.had_many = editor->cursors.count > 1;
    playing.had_shared = lines_are_shared(&editor->cursors);
    const uint32_t inside = editor->snippets.inside_count;
    const bk_done done = waiting_do(editor, &with);
    if (command->kind == BK_DO_UNDO) play_put_back_look(editor, inside);
    if (done.result == BK_NEEDS_TOKENS) {
        const bool is_first = !playing.has_failed;
        play_fail("tokens that Monaco did not need");
        if (is_first && getenv("BLINKY_REPLAY_SHOW") != NULL) {
            printf("    line %u column %u letter %u, command %u\n", done.need.line,
                done.need.column, done.need.letter, (uint32_t)command->kind);
        }
    }
    // What a later phase brings: the test is not played, and what comes after says nothing.
    if (done.result == BK_UNSUPPORTED) playing.is_unsupported = true;
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        editor_slot *slot = &playing.editors[index];
        if (&slot->editor != editor) continue;
        if (done.is_showing_find_options) slot->highlights += 1;
        slot->shown = done.reveal;
    }
    playing.last = done.result;
}

model *play_model_named(const char *name) {
    for (uint32_t index = 0; index < MODELS_MAX; index += 1) {
        if (strcmp(playing.models[index].name, name) == 0) return &playing.models[index];
    }
    return NULL;
}

editor_slot *play_editor_named(const char *name) {
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        if (strcmp(playing.editors[index].name, name) == 0) return &playing.editors[index];
    }
    return NULL;
}

void play_name_read(const json *record, uint32_t node, char *name) {
    const uint32_t size = json_text(record, node, name, 7);
    TEST_CHECK(size < 8);
    name[size] = '\0';
}

// Blocks that went back, for the next ones of the same size: each test makes documents and editors
// of megabytes with the same limits, and a block that goes back to the system and comes again
// takes most of the time under the sanitizers.
#define SPARE_MAX 16U

static struct {
    void *blocks[SPARE_MAX];
    uint64_t bytes[SPARE_MAX];
    uint32_t count;
} spare;

// A block of `bytes` that nobody has written yet, as far as MemorySanitizer knows.
static void *block_take(uint64_t bytes) {
    for (uint32_t index = spare.count; index > 0; index -= 1) {
        if (spare.bytes[index - 1U] != bytes) continue;
        void *block = spare.blocks[index - 1U];
        spare.count -= 1;
        spare.blocks[index - 1U] = spare.blocks[spare.count];
        spare.bytes[index - 1U] = spare.bytes[spare.count];
        bk_memory_allow(block, bytes);
        bk_memory_undefined(block, bytes);
        return block;
    }
    return aligned_alloc(64, (size_t)((bytes + 63U) / 64U * 64U));
}

void play_block_give(void *block, uint64_t bytes) {
    if (spare.count == SPARE_MAX) {
        free(block);
        return;
    }
    // Until it comes again, touching it is an error, as in the quarantine of AddressSanitizer.
    bk_memory_forbid(block, bytes);
    spare.blocks[spare.count] = block;
    spare.bytes[spare.count] = bytes;
    spare.count += 1;
}

void play_blocks_free(void) {
    for (uint32_t index = 0; index < spare.count; index += 1) {
        bk_memory_allow(spare.blocks[index], spare.bytes[index]);
        free(spare.blocks[index]);
    }
    spare.count = 0;
}

static void *replay_allocate(void *context, uint64_t size_bytes, uint64_t alignment_bytes) {
    app_memory *memory = context;
    memory->allocations += 1;
    memory->alive += 1;
    TEST_CHECK(alignment_bytes == BK_ARENA_ALIGNMENT_BYTES_MAX);
    return block_take(size_bytes);
}

static void replay_release(
    void *context, void *released, uint64_t size_bytes, uint64_t alignment_bytes) {
    app_memory *memory = context;
    TEST_CHECK(memory->alive > 0);
    TEST_CHECK(alignment_bytes == BK_ARENA_ALIGNMENT_BYTES_MAX);
    memory->alive -= 1;
    play_block_give(released, size_bytes);
}

blk_allocator play_replay_allocator(app_memory *memory) {
    return (blk_allocator){
        .context = memory, .allocate = replay_allocate, .release = replay_release};
}

bk_document *play_document_make(const char *text, uint32_t text_bytes, app_memory *memory) {
    const bk_document_options options = {
        .allocator = play_replay_allocator(memory),
        .limits = {.text_bytes_max = 1U << 20U,
            .undo_records_max = 1000,
            .edits_max = 1U << 14U,
            .anchors_max = (2U * CURSORS_MAX) + (2U * MARKERS_MAX)},
        .text = (const uint8_t *)text,
        .text_bytes = text_bytes,
    };
    bk_document *document = NULL;
    TEST_CHECK(bk_document_create(&options, &document) == BK_OK);
    return document;
}

void play_model_close(model *closed) {
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        editor_slot *slot = &playing.editors[index];
        if (slot->model == closed) replay_view_close(&slot->view);
    }
    if (closed->document != NULL) TEST_CHECK(bk_document_destroy(closed->document) == BK_OK);
    *closed = (model){.name = ""};
}

void play_editor_close(editor_slot *closed) {
    replay_view_close(&closed->view);
    if (closed->memory != NULL) {
        bk_memory_allow(closed->memory, closed->memory_bytes);
        play_block_give(closed->memory, closed->memory_bytes);
    }
    *closed = (editor_slot){.name = ""};
}

bk_editor_settings play_settings_of(const model *of) {
    return (bk_editor_settings){
        .tab_size = of->tab_size,
        .indent_size = of->indent_size,
        .cursors_limit = 10000,
        .page_size = 10,
        .is_inserting_spaces = of->is_inserting_spaces,
        .is_sticky_tab_stops = false,
        .is_merging_overlaps = true,
        .is_indenting_pasted_strings = true,
        .is_using_tab_stops = true,
        .is_trimming = of->is_trimming,
        .auto_indent = BK_LEVEL_FULL,
        .is_overtyping_paste = true,
        .is_cutting_lines = true,
        .is_comment_spaced = true,
        .is_comment_skipping_blank = true,
    };
}

void play_editor_open(editor_slot *slot, model *of, const bk_editor_settings *settings) {
    const bk_lexer_limits limits = bk_lexer_limits_usual();
    const bk_editor_options options = {
        .document = of->document,
        .cursors_max = CURSORS_MAX,
        .edits_max = 2U * CURSORS_MAX,
        .text_bytes_max = TEXT_BYTES_MAX,
        .undo_groups_max = 1024,
        .undo_selections_max = 4U * CURSORS_MAX,
        .line_bytes_max = TEXT_BYTES_MAX,
        .pattern_ways_max = limits.ways_max,
        .pattern_marks_words = limits.marks_words,
        .closed_max = CURSORS_MAX,
        .compose_bytes_max = TEXT_BYTES_MAX,
        .sort_lines_max = SORT_LINES_MAX,
        .cursor_undo_selections_max = 4U * CURSORS_MAX,
        .find_bytes_max = TEXT_BYTES_MAX,
        .snippets = {.markers_max = MARKERS_MAX, .text_bytes_max = TEXT_BYTES_MAX},
        .settings = *settings,
    };
    bk_arena arena = bk_arena_measure();
    (void)bk_editor_create(&arena, &options);
    slot->memory_bytes = arena.used_bytes;
    slot->memory = block_take(slot->memory_bytes);
    TEST_CHECK(slot->memory != NULL);
    arena = bk_arena_open(slot->memory, slot->memory_bytes);
    slot->editor = bk_editor_create(&arena, &options);
    bk_arena_seal(&arena);
    bk_editor_focus(&slot->editor, true); // The editors of the tests of Monaco have it.
    bk_editor_language(&slot->editor, playing.languages, of->language);
    slot->model = of;
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t views[EDITORS_MAX][REPLAY_VIEW_BYTES];
    replay_view_open(
        &slot->view, of->document, settings->tab_size, views[(size_t)(slot - playing.editors)]);
    replay_view_follow(&slot->view, &slot->editor);
}

bk_spot play_spot_in(bk_document *document, int64_t line, int64_t column) {
    const bk_reader reader = bk_document_reader(document);
    const bk_moves moves = {.reader = &reader, .tab_size = 4};
    const uint32_t count = bk_line_count(&reader);
    if (line < 1) return (bk_spot){.line = {0}, .column = 0};
    if (line > (int64_t)count) {
        const bk_line last = {count - 1U};
        return (bk_spot){.line = last, .column = bk_moves_line_bytes(&moves, last)};
    }
    const bk_line at_line = {(uint32_t)line - 1U};
    const uint32_t units = column < 1 ? 0 : (uint32_t)(column - 1);
    return (bk_spot){.line = at_line, .column = bk_moves_column_of_units(&moves, at_line, units)};
}

bk_spot play_spot_of(const bk_editor *editor, int64_t line, int64_t column) {
    return play_spot_in(editor->document, line, column);
}

bk_spot play_spot_read(const json *record, const bk_editor *editor, uint32_t node) {
    if (record->nodes[node].kind == JSON_OBJECT) {
        return play_spot_of(editor, play_number(record, json_member(record, node, "lineNumber")),
            play_number(record, json_member(record, node, "column")));
    }
    return play_spot_of(editor, play_number(record, play_at(record, node, 0)),
        play_number(record, play_at(record, node, 1)));
}

void play_spot_write(const bk_editor *editor, bk_spot spot, int64_t *line, int64_t *column) {
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    *line = (int64_t)spot.line.at + 1;
    *column = (int64_t)bk_moves_units(&moves, spot) + 1;
}
