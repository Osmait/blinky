// The tests of Monaco about the cursor, as `oracle/cursor.mjs` recorded them and
// `oracle/cursor-steps.mjs` wrote their steps. After each step the text and the selections are
// compared. A test with a step that is not here yet is counted apart, with the reason.
#include "base/arena.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "blinky.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/moves.h"
#include "edit/occurrences.h"
#include "edit/reveals.h"
#include "edit/snippet.h"
#include "edit/snippet_insert.h"
#include "edit/snippet_session.h"
#include "edit/snippet_variables.h"
#include "edit/snippets.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "json.h"
#include "parity/grammar_record.h"
#include "parity/replay_view.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "rules/names.h"
#include "test.h"
#include "text/app.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/end_of_line.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"
#include "view/hints.h"
#include "view/line_rows.h"
#include "view/projection.h"
#include "view/wrapping.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RECORD_BYTES_MAX (1U << 20U)
#define NODES_MAX (1U << 17U)
#define TEXT_BYTES_MAX (1U << 16U)
#define SORT_LINES_MAX 1024U
#define MODELS_MAX 8U
#define EDITORS_MAX 8U
#define CURSORS_MAX 10000U
#define EDITS_MAX 64U
#define MARKERS_MAX 4096U
#define TOKENS_MAX 4096U
#define TOKEN_LINES_MAX 1024U
#define INSERTED_MAX 16U
#define READ_MAX 64U
#define REASONS_MAX 128U
#define AREAS_MAX 8U

typedef struct model {
    char name[8];
    bk_document *document;
    app_memory memory;
    char expected[TEXT_BYTES_MAX];
    uint32_t expected_bytes;
    bool is_new; // Its text comes in the next step.
    uint32_t tab_size;
    uint32_t indent_size;
    bool is_inserting_spaces;
    bool is_trimming;
    uint32_t language; // Of the languages of the test.
    // The tokens of a tokenizer of the test, as Monaco had them before the step that plays, and
    // what that step asked about letters inserted (D15). Lines that the step read, which it may
    // have coloured itself, take the place of the ones kept.
    bool has_tokens;
    bool is_complete;     // As the last `tokens` says.
    bool is_complete_now; // As the step that comes next asked.
    bool has_complete_now;
    uint32_t tokens_lines; // The lines of the last `tokens`.
    uint32_t read_lines[READ_MAX];
    uint32_t read_nodes[READ_MAX];
    uint32_t read_count;
    bk_token tokens[TOKENS_MAX];
    uint32_t line_first[TOKEN_LINES_MAX + 1U];
    uint32_t lines_count;
    bk_tokens_inserted inserted[INSERTED_MAX];
    uint32_t inserted_count;
} model;

typedef struct editor_slot {
    char name[8];
    model *model;
    bk_editor editor;
    void *memory;
    uint64_t memory_bytes;
    char separators[128]; // `wordSeparators`, for as long as the editor is open.
    uint32_t highlights;  // How many times a command asked find to show its options.
    bool is_find_loading; // Find was made, and the app gives it what it saved.
    replay_view view;     // Every editor has one, so all the tests go by its rows.
    uint32_t cursors;     // The last list of the test with its cursors, or JSON_NONE.
    bool is_selected;     // The last step put its selections.
    bk_reveal shown;      // What the last step left on the screen, until a step says what it is.
} editor_slot;

typedef struct reason {
    char text[64];
    uint32_t tests;
} reason;

typedef struct play {
    json record;
    bk_languages *languages; // The ones the test registers, or NULL.
    app_memory languages_memory;
    const char *title;
    uint32_t step; // From zero.
    bool has_failed;
    uint32_t failed_step;                // The first one.
    const struct difference *difference; // Of this test, or NULL.
    bool is_recorded;                    // Of the file whose differences have a name each.
    bk_do_kind did;                      // The last command, and whether it had many cursors.
    bool had_many;
    bool had_shared;     // Two of them had a part of the same line.
    bool is_on_purpose;  // The first one that failed is one that `is_declared` knows.
    bool is_unsupported; // A command needs what a later phase brings.
    bool is_by_rows;     // Its rows are not just its lines, or it says what the screen has.
    bool is_far;         // The step that comes next has a line that Monaco would not colour.
    bk_result last;      // What the last command answered.
    model models[MODELS_MAX];
    editor_slot editors[EDITORS_MAX];
} play;

static char record_text[RECORD_BYTES_MAX];
static json_node nodes[NODES_MAX];
static play self;
static reason reasons[REASONS_MAX];
static uint32_t reasons_count;
static bk_selection selections[CURSORS_MAX];
static blk_grammar grammars[GRAMMAR_RECORDS];
static char grammar_names[GRAMMAR_RECORDS][64];
static uint32_t grammars_count;

// ------------------------------------------------------------------------------------ Reading JSON

// Goes over the items of an array without starting from its first one each time.
typedef struct items {
    uint32_t node;
    uint32_t left;
} items;

static items items_of(const json *record, uint32_t array) {
    TEST_CHECK(record->nodes[array].kind == JSON_ARRAY);
    return (items){.node = array + 1U, .left = record->nodes[array].count};
}

static uint32_t items_next(const json *record, items *each) {
    if (each->left == 0) return JSON_NONE;
    const uint32_t node = each->node;
    each->node = record->nodes[node].next;
    each->left -= 1;
    return node;
}

static uint32_t at(const json *record, uint32_t array, uint32_t index) {
    const uint32_t item = json_item(record, array, index);
    TEST_CHECK(item != JSON_NONE);
    return item;
}

static int64_t number(const json *record, uint32_t node) {
    int64_t value = 0;
    TEST_CHECK(json_integer(record, node, &value));
    return value;
}

static bool is_null(const json *record, uint32_t node) {
    return node == JSON_NONE || record->nodes[node].kind == JSON_NULL;
}

// A recorded test where Blinky does something else on purpose, and the first step where it is seen.
// Each one is in `docs/DIVERGENCES.md`. What comes after that step is not looked at.
typedef struct difference {
    const char *title;
    uint32_t step;
} difference;

static const difference differences[] = {
    // Monaco throws where two selections share a line.
    {"Blinky: lines editor.action.removeDuplicateLines 1", 11},
    {"Blinky: lines editor.action.removeDuplicateLines 2", 11},
    {"Blinky: lines editor.action.removeDuplicateLines 10", 11},
    {"Blinky: lines editor.action.reverseLines 2", 17},
    // Each cursor goes to where its own text was.
    {"Blinky: more mix mix 47", 110},
    // An empty selection before some selected text of its line does not cut the line.
    {"Blinky: small options 12", 17},
    {"Blinky: small options 18", 17},
    {"Blinky: small options 30", 11},
    {"Blinky: small options 33", 28},
    // Each line of several selections has one mark, and is copied once.
    {"Blinky: comments comments 7", 28},
    {"Blinky: comments comments 22", 12},
    {"Blinky: comments comments 46", 12},
    {"Blinky: comments comments 56", 12},
    {"Blinky: comments comments 63", 12},
    {"Blinky: comments comments 72", 12},
    {"Blinky: lines editor.action.copyLinesDownAction 5", 17},
    {"Blinky: lines editor.action.copyLinesDownAction 7", 17},
    {"Blinky: lines editor.action.copyLinesUpAction 3", 17},
    // Monaco throws, or writes the indentation of a line once for each selection.
    {"Blinky: reindent reindent 8", 12},
    {"Blinky: reindent reindent 10", 12},
    // Monaco takes away the second cursor of a line that has blanks.
    {"Blinky: lines editor.action.indentLines 2", 16},
    {"Blinky: mix mix 47", 137},
    // Monaco takes away a selection that shares a line with others.
    {"Blinky: comments comments 19", 12},
    {"Blinky: comments comments 21", 12},
    {"Blinky: comments comments 41", 28},
    {"Blinky: comments comments 61", 12},
    {"Blinky: lines editor.action.copyLinesUpAction 11", 11},
    // Monaco gives what one cursor has to do to another one.
    {"Blinky: lines editor.action.transpose 3", 11},
    {"Blinky: lines editor.action.transpose 10", 11},
};

// Only for the recorded file: another one has other tests with the same titles.
static const difference *difference_of(const char *title) {
    for (uint32_t index = 0; index < sizeof(differences) / sizeof(differences[0]); index += 1) {
        if (strcmp(differences[index].title, title) == 0) return &differences[index];
    }
    return NULL;
}

// In tests that nobody has seen, what `docs/DIVERGENCES.md` says of a command is known by it: with
// several cursors these are other ones when they share a line, or write in the text of another. And
// Monaco compares columns to know if an undo has something to show, where the core compares bytes.
static bool is_declared(const char *what) {
    if (self.is_recorded) return false;
    const bool is_back = (self.did == BK_DO_UNDO || self.did == BK_DO_REDO) &&
                         strstr(what, "shown") != NULL;
    for (uint32_t index = 0; is_back && index < MODELS_MAX; index += 1) {
        const model *of = &self.models[index];
        for (uint32_t at = 0; at < of->expected_bytes; at += 1) {
            if ((uint8_t)of->expected[at] >= 0x80U) return true;
        }
    }
    if (!self.had_many) return false;
    // These are done once for each line, and with no line that is of two cursors they are the same.
    const bool is_of_lines = self.did == BK_DO_INDENT || self.did == BK_DO_OUTDENT ||
                             self.did == BK_DO_DUPLICATE;
    if (is_of_lines) return self.had_shared;
    return self.did == BK_DO_CUT || self.did == BK_DO_MOVE_LINES || self.did == BK_DO_JOIN_LINES ||
           self.did == BK_DO_COPY_LINES || self.did == BK_DO_LINE_COMMENT ||
           self.did == BK_DO_REINDENT_SELECTED || self.did == BK_DO_REVERSE_LINES ||
           self.did == BK_DO_DELETE_DUPLICATES || self.did == BK_DO_DELETE_LINES ||
           self.did == BK_DO_DELETE_ALL_LEFT || self.did == BK_DO_DELETE_ALL_RIGHT;
}

static bool is_expected(uint32_t step) {
    return self.difference != NULL && self.difference->step == step;
}

static void fail(const char *what) {
    if (!self.has_failed && !self.is_unsupported) {
        self.failed_step = self.step;
        self.is_on_purpose = is_declared(what);
        if (!is_expected(self.step) && !self.is_on_purpose) {
            printf("%s\n  step %u: %s\n", self.title, self.step, what);
        }
    }
    self.has_failed = true;
}

// The tokens that a command has asked for, when they come one line at a time (G2.5).
typedef struct waiting {
    bool is_on;
    uint32_t waits; // Of every test.
    bool is_shown[TOKEN_LINES_MAX];
    bk_token tokens[TOKENS_MAX];
    uint32_t line_first[TOKEN_LINES_MAX + 1U];
    bk_tokens_inserted inserted[INSERTED_MAX];
    uint32_t inserted_count;
} waiting;

static waiting waits;

// The tokens of `all` that were asked for.
static bk_tokens waiting_tokens(const bk_tokens *all) {
    uint32_t count = 0;
    for (uint32_t line = 0; line < all->lines_count; line += 1) {
        waits.line_first[line] = count;
        if (!waits.is_shown[line]) continue;
        for (uint32_t at = all->line_first[line]; at < all->line_first[line + 1U]; at += 1) {
            waits.tokens[count] = all->tokens[at];
            count += 1;
        }
    }
    waits.line_first[all->lines_count] = count;
    bk_tokens some = *all;
    some.tokens = waits.tokens;
    some.line_first = waits.line_first;
    some.inserted = waits.inserted;
    some.inserted_count = waits.inserted_count;
    return some;
}

// Gives what a command needs. False if the test does not have it.
static bool waiting_show(const bk_tokens *all, const bk_tokens_need *need) {
    if (need->letter != 0) {
        uint32_t kind = 0;
        if (!bk_tokens_inserting(all, all->version, need, &kind)) return false;
        TEST_CHECK(waits.inserted_count < INSERTED_MAX);
        waits.inserted[waits.inserted_count] = (bk_tokens_inserted){
            .line = need->line, .column = need->column, .letter = need->letter, .kind = kind};
        waits.inserted_count += 1;
        return true;
    }
    if (need->line >= all->lines_count) return false;
    if (all->line_first[need->line] == all->line_first[need->line + 1U]) return false;
    TEST_CHECK(!waits.is_shown[need->line]); // It does not ask twice.
    waits.is_shown[need->line] = true;
    return true;
}

// A command with no token ready, which gets each one when it asks for it. Until it has them all it
// changes nothing.
static bk_done waiting_do(bk_editor *editor, const bk_do *command) {
    const bk_tokens all = editor->tokens;
    const bool is_waiting = waits.is_on && all.source == BK_TOKENS_GIVEN &&
                            all.version == editor->document->version && !command->is_without_tokens;
    if (!is_waiting) return bk_editor_do(editor, command);
    for (uint32_t line = 0; line < TOKEN_LINES_MAX; line += 1) waits.is_shown[line] = false;
    waits.inserted_count = 0;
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
        waits.waits += 1;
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

// A command of a step: Monaco had every token that it needed, so it never needs more here. A line
// that Monaco would not colour is one that the app does not colour either: the command goes
// without it.
static void play_do(bk_editor *editor, const bk_do *command) {
    bk_do with = *command;
    with.is_without_tokens = with.is_without_tokens || self.is_far;
    self.did = command->kind;
    self.had_many = editor->cursors.count > 1;
    self.had_shared = lines_are_shared(&editor->cursors);
    const bk_done done = waiting_do(editor, &with);
    if (done.result == BK_NEEDS_TOKENS) {
        const bool is_first = !self.has_failed;
        fail("tokens that Monaco did not need");
        if (is_first && getenv("BLINKY_REPLAY_SHOW") != NULL) {
            printf("    line %u column %u letter %u, command %u\n", done.need.line,
                done.need.column, done.need.letter, (uint32_t)command->kind);
        }
    }
    // What a later phase brings: the test is not played, and what comes after says nothing.
    if (done.result == BK_UNSUPPORTED) self.is_unsupported = true;
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        editor_slot *slot = &self.editors[index];
        if (&slot->editor != editor) continue;
        if (done.is_showing_find_options) slot->highlights += 1;
        slot->shown = done.reveal;
    }
    self.last = done.result;
}

// ---------------------------------------------------------------------------- Models and editors

static model *model_named(const char *name) {
    for (uint32_t index = 0; index < MODELS_MAX; index += 1) {
        if (strcmp(self.models[index].name, name) == 0) return &self.models[index];
    }
    return NULL;
}

static editor_slot *editor_named(const char *name) {
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        if (strcmp(self.editors[index].name, name) == 0) return &self.editors[index];
    }
    return NULL;
}

static void name_read(const json *record, uint32_t node, char *name) {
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

static void block_give(void *block, uint64_t bytes) {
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
    block_give(released, size_bytes);
}

static blk_allocator replay_allocator(app_memory *memory) {
    return (blk_allocator){
        .context = memory, .allocate = replay_allocate, .release = replay_release};
}

static bk_document *document_make(const char *text, uint32_t text_bytes, app_memory *memory) {
    const bk_document_options options = {
        .allocator = replay_allocator(memory),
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

static void model_close(model *closed) {
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        editor_slot *slot = &self.editors[index];
        if (slot->model == closed) replay_view_close(&slot->view);
    }
    if (closed->document != NULL) TEST_CHECK(bk_document_destroy(closed->document) == BK_OK);
    *closed = (model){.name = ""};
}

static void editor_close(editor_slot *closed) {
    replay_view_close(&closed->view);
    if (closed->memory != NULL) {
        bk_memory_allow(closed->memory, closed->memory_bytes);
        block_give(closed->memory, closed->memory_bytes);
    }
    *closed = (editor_slot){.name = ""};
}

static bk_editor_settings settings_of(const model *of) {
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

static void editor_open(editor_slot *slot, model *of, const bk_editor_settings *settings) {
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
    bk_editor_language(&slot->editor, self.languages, of->language);
    slot->model = of;
    static alignas(BK_ARENA_ALIGNMENT_BYTES_MAX) uint8_t views[EDITORS_MAX][REPLAY_VIEW_BYTES];
    replay_view_open(
        &slot->view, of->document, settings->tab_size, views[(size_t)(slot - self.editors)]);
    replay_view_follow(&slot->view, &slot->editor);
}

// ---------------------------------------------------------------------------------------- Places

// Monaco: `TextModel.validatePosition`, from one and in units of UTF-16.
static bk_spot spot_in(bk_document *document, int64_t line, int64_t column) {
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

static bk_spot spot_of(const bk_editor *editor, int64_t line, int64_t column) {
    return spot_in(editor->document, line, column);
}

static bk_spot spot_read(const json *record, const bk_editor *editor, uint32_t node) {
    if (record->nodes[node].kind == JSON_OBJECT) {
        return spot_of(editor, number(record, json_member(record, node, "lineNumber")),
            number(record, json_member(record, node, "column")));
    }
    return spot_of(
        editor, number(record, at(record, node, 0)), number(record, at(record, node, 1)));
}

static void spot_write(const bk_editor *editor, bk_spot spot, int64_t *line, int64_t *column) {
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    *line = (int64_t)spot.line.at + 1;
    *column = (int64_t)bk_moves_units(&moves, spot) + 1;
}

// -------------------------------------------------------------------------------------- Commands

typedef struct command_name {
    const char *name;
    bk_do_kind kind;
    bool is_selecting;
} command_name;

// The commands with no arguments, or with only a position.
static const command_name command_names[] = {
    {"editor.action.setSelectionAnchor", BK_DO_MARK_SET, false},
    {"editor.action.goToSelectionAnchor", BK_DO_MARK_GO, false},
    {"editor.action.selectFromAnchorToCursor", BK_DO_MARK_SELECT, false},
    {"editor.action.cancelSelectionAnchor", BK_DO_MARK_CANCEL, false},
    {"editor.action.insertFinalNewLine", BK_DO_FINAL_BREAK, false},
    {"blinky.unusualBreaks", BK_DO_UNUSUAL_BREAKS, false},
    {"deleteLeft", BK_DO_DELETE_LEFT, false},
    {"deleteRight", BK_DO_DELETE_RIGHT, false},
    {"tab", BK_DO_TAB, false},
    {"outdent", BK_DO_OUTDENT, false},
    {"Undo", BK_DO_UNDO, false},
    {"Redo", BK_DO_REDO, false},
    {"cursorUndo", BK_DO_CURSOR_UNDO, false},
    {"cursorRedo", BK_DO_CURSOR_REDO, false},
    {"_moveTo", BK_DO_MOVE_TO, false},
    {"_moveToSelect", BK_DO_MOVE_TO, true},
    {"_lastCursorMoveToSelect", BK_DO_LAST_MOVE_TO, true},
    {"cursorLeft", BK_DO_LEFT, false},
    {"cursorLeftSelect", BK_DO_LEFT, true},
    {"cursorRight", BK_DO_RIGHT, false},
    {"cursorRightSelect", BK_DO_RIGHT, true},
    {"cursorUp", BK_DO_UP, false},
    {"cursorUpSelect", BK_DO_UP, true},
    {"cursorDown", BK_DO_DOWN, false},
    {"cursorDownSelect", BK_DO_DOWN, true},
    {"cursorHome", BK_DO_HOME, false},
    {"cursorHomeSelect", BK_DO_HOME, true},
    {"cursorEnd", BK_DO_END, false},
    {"cursorEndSelect", BK_DO_END, true},
    {"cursorLineStart", BK_DO_LINE_START, false},
    {"cursorLineStartSelect", BK_DO_LINE_START, true},
    {"cursorLineEnd", BK_DO_LINE_END, false},
    {"cursorLineEndSelect", BK_DO_LINE_END, true},
    {"cursorTop", BK_DO_TOP, false},
    {"cursorTopSelect", BK_DO_TOP, true},
    {"cursorBottom", BK_DO_BOTTOM, false},
    {"cursorBottomSelect", BK_DO_BOTTOM, true},
    {"SelectAll", BK_DO_SELECT_ALL, false},
    {"_lineSelect", BK_DO_LINE_SELECT, false},
    {"_lineSelectDrag", BK_DO_LINE_SELECT, true},
    {"lastCursorLineSelect", BK_DO_LAST_LINE_SELECT, false},
    {"lastCursorLineSelectDrag", BK_DO_LAST_LINE_SELECT, true},
    {"expandLineSelection", BK_DO_EXPAND_LINE, false},
    {"cursorColumnSelectLeft", BK_DO_COLUMN_LEFT, false},
    {"cursorColumnSelectRight", BK_DO_COLUMN_RIGHT, false},
    {"cursorColumnSelectUp", BK_DO_COLUMN_UP, false},
    {"cursorColumnSelectDown", BK_DO_COLUMN_DOWN, false},
    {"cancelSelection", BK_DO_CANCEL, false},
    {"removeSecondaryCursors", BK_DO_ONE_CURSOR, false},
    {"editor.action.insertCursorAbove", BK_DO_ADD_UP, false},
    {"editor.action.insertCursorBelow", BK_DO_ADD_DOWN, false},
    {"createCursor", BK_DO_CREATE_CURSOR, false},
    {"_wordSelect", BK_DO_WORD_SELECT, false},
    {"_wordSelectDrag", BK_DO_WORD_SELECT, true},
    {"lastCursorWordSelect", BK_DO_LAST_WORD_SELECT, false},
};

typedef struct line_command {
    const char *name;
    bk_do_kind kind;
    bool is_down;
} line_command;

// The actions of `linesOperations.ts`, `caretOperations.ts` and `transpose.ts`.
static const line_command line_commands[] = {
    {"editor.action.copyLinesUpAction", BK_DO_COPY_LINES, false},
    {"editor.action.copyLinesDownAction", BK_DO_COPY_LINES, true},
    {"editor.action.duplicateSelection", BK_DO_DUPLICATE, false},
    {"editor.action.moveLinesUpAction", BK_DO_MOVE_LINES, false},
    {"editor.action.moveLinesDownAction", BK_DO_MOVE_LINES, true},
    {"editor.action.sortLinesAscending", BK_DO_SORT_LINES, false},
    {"editor.action.sortLinesDescending", BK_DO_SORT_LINES, true},
    {"editor.action.removeDuplicateLines", BK_DO_DELETE_DUPLICATES, false},
    {"editor.action.reverseLines", BK_DO_REVERSE_LINES, false},
    {"editor.action.deleteLines", BK_DO_DELETE_LINES, false},
    {"editor.action.indentLines", BK_DO_INDENT, false},
    {"editor.action.outdentLines", BK_DO_OUTDENT, false},
    {"editor.action.insertLineBefore", BK_DO_LINE_BEFORE, false},
    {"editor.action.insertLineAfter", BK_DO_LINE_AFTER, false},
    {"deleteAllLeft", BK_DO_DELETE_ALL_LEFT, false},
    {"deleteAllRight", BK_DO_DELETE_ALL_RIGHT, false},
    {"editor.action.joinLines", BK_DO_JOIN_LINES, false},
    {"editor.action.reindentlines", BK_DO_REINDENT, false},
    {"editor.action.reindentselectedlines", BK_DO_REINDENT_SELECTED, false},
    {"editor.action.transpose", BK_DO_TRANSPOSE, false},
    {"editor.action.moveCarretLeftAction", BK_DO_CARET_LEFT, false},
    {"editor.action.moveCarretRightAction", BK_DO_CARET_RIGHT, false},
    {"editor.action.transposeLetters", BK_DO_TRANSPOSE_LETTERS, false},
    {"editor.action.addSelectionToNextFindMatch", BK_DO_ADD_NEXT_MATCH, false},
    {"editor.action.addSelectionToPreviousFindMatch", BK_DO_ADD_PREVIOUS_MATCH, false},
    {"editor.action.moveSelectionToNextFindMatch", BK_DO_MOVE_NEXT_MATCH, false},
    {"editor.action.moveSelectionToPreviousFindMatch", BK_DO_MOVE_PREVIOUS_MATCH, false},
    {"editor.action.selectHighlights", BK_DO_SELECT_MATCHES, false},
    {"editor.action.insertCursorAtEndOfEachLineSelected", BK_DO_ADD_LINE_ENDS, false},
    {"editor.action.addCursorsToBottom", BK_DO_ADD_TO_BOTTOM, false},
    {"editor.action.addCursorsToTop", BK_DO_ADD_TO_TOP, false},
    {"editor.action.focusNextCursor", BK_DO_NEXT_CURSOR, false},
    {"editor.action.focusPreviousCursor", BK_DO_PREVIOUS_CURSOR, false},
    {"lineBreakInsert", BK_DO_LINE_BREAK, false},
};

// The actions of `linesOperations.ts` that write in another case.
static const char *const case_commands[] = {
    [BK_CASE_UPPER] = "editor.action.transformToUppercase",
    [BK_CASE_LOWER] = "editor.action.transformToLowercase",
    [BK_CASE_TITLE] = "editor.action.transformToTitlecase",
    [BK_CASE_SNAKE] = "editor.action.transformToSnakecase",
    [BK_CASE_CAMEL] = "editor.action.transformToCamelcase",
    [BK_CASE_PASCAL] = "editor.action.transformToPascalcase",
    [BK_CASE_KEBAB] = "editor.action.transformToKebabcase",
};

// The actions of `comment.ts`.
static const char *const line_comment_commands[] = {
    [BK_COMMENT_TOGGLE] = "editor.action.commentLine",
    [BK_COMMENT_ADD] = "editor.action.addCommentLine",
    [BK_COMMENT_REMOVE] = "editor.action.removeCommentLine",
};

typedef struct word_command {
    const char *name;
    bk_do_kind kind;
    bk_word_way word;
    bool is_selecting;
    bool is_spacing;
} word_command;

// The commands of `wordOperations.ts` and `wordPartOperations.ts`.
static const word_command word_commands[] = {
    {"cursorWordStartLeft", BK_DO_WORD_LEFT, BK_WORD_START, false, false},
    {"cursorWordEndLeft", BK_DO_WORD_LEFT, BK_WORD_END, false, false},
    {"cursorWordLeft", BK_DO_WORD_LEFT, BK_WORD_START_FAST, false, false},
    {"cursorWordStartLeftSelect", BK_DO_WORD_LEFT, BK_WORD_START, true, false},
    {"cursorWordEndLeftSelect", BK_DO_WORD_LEFT, BK_WORD_END, true, false},
    {"cursorWordLeftSelect", BK_DO_WORD_LEFT, BK_WORD_START_FAST, true, false},
    {"cursorWordAccessibilityLeft", BK_DO_WORD_LEFT, BK_WORD_ACCESSIBLE, false, false},
    {"cursorWordAccessibilityLeftSelect", BK_DO_WORD_LEFT, BK_WORD_ACCESSIBLE, true, false},
    {"cursorWordStartRight", BK_DO_WORD_RIGHT, BK_WORD_START, false, false},
    {"cursorWordEndRight", BK_DO_WORD_RIGHT, BK_WORD_END, false, false},
    {"cursorWordRight", BK_DO_WORD_RIGHT, BK_WORD_END, false, false},
    {"cursorWordStartRightSelect", BK_DO_WORD_RIGHT, BK_WORD_START, true, false},
    {"cursorWordEndRightSelect", BK_DO_WORD_RIGHT, BK_WORD_END, true, false},
    {"cursorWordRightSelect", BK_DO_WORD_RIGHT, BK_WORD_END, true, false},
    {"cursorWordAccessibilityRight", BK_DO_WORD_RIGHT, BK_WORD_ACCESSIBLE, false, false},
    {"cursorWordAccessibilityRightSelect", BK_DO_WORD_RIGHT, BK_WORD_ACCESSIBLE, true, false},
    {"cursorWordPartLeft", BK_DO_WORD_LEFT, BK_WORD_PART, false, false},
    {"cursorWordPartLeftSelect", BK_DO_WORD_LEFT, BK_WORD_PART, true, false},
    {"cursorWordPartRight", BK_DO_WORD_RIGHT, BK_WORD_PART, false, false},
    {"cursorWordPartRightSelect", BK_DO_WORD_RIGHT, BK_WORD_PART, true, false},
    {"deleteWordStartLeft", BK_DO_WORD_DELETE_LEFT, BK_WORD_START, false, false},
    {"deleteWordEndLeft", BK_DO_WORD_DELETE_LEFT, BK_WORD_END, false, false},
    {"deleteWordLeft", BK_DO_WORD_DELETE_LEFT, BK_WORD_START, false, true},
    {"deleteWordStartRight", BK_DO_WORD_DELETE_RIGHT, BK_WORD_START, false, false},
    {"deleteWordEndRight", BK_DO_WORD_DELETE_RIGHT, BK_WORD_END, false, false},
    {"deleteWordRight", BK_DO_WORD_DELETE_RIGHT, BK_WORD_END, false, true},
    {"deleteWordPartLeft", BK_DO_WORD_DELETE_LEFT, BK_WORD_PART, false, true},
    {"deleteWordPartRight", BK_DO_WORD_DELETE_RIGHT, BK_WORD_PART, false, true},
    {"deleteInsideWord", BK_DO_DELETE_WORD, BK_WORD_START, false, false},
};

typedef struct cursor_move {
    const char *to;
    bk_do_kind kind;
} cursor_move;

static const cursor_move cursor_moves[] = {
    {"left", BK_DO_LEFT},
    {"right", BK_DO_RIGHT},
    {"up", BK_DO_UP},
    {"down", BK_DO_DOWN},
    {"prevBlankLine", BK_DO_BLANK_BEFORE},
    {"nextBlankLine", BK_DO_BLANK_AFTER},
    {"wrappedLineStart", BK_DO_ROW_START},
    {"wrappedLineFirstNonWhitespaceCharacter", BK_DO_ROW_FIRST_TEXT},
    {"wrappedLineColumnCenter", BK_DO_ROW_CENTER},
    {"wrappedLineEnd", BK_DO_ROW_END},
    {"wrappedLineLastNonWhitespaceCharacter", BK_DO_ROW_LAST_TEXT},
    {"viewPortTop", BK_DO_SCREEN_TOP},
    {"viewPortCenter", BK_DO_SCREEN_CENTER},
    {"viewPortBottom", BK_DO_SCREEN_BOTTOM},
    {"viewPortIfOutside", BK_DO_SCREEN_INSIDE},
};

static bool flag_of(const json *record, uint32_t object, const char *key) {
    const uint32_t node = object == JSON_NONE ? JSON_NONE : json_member(record, object, key);
    return node != JSON_NONE && record->nodes[node].kind == JSON_TRUE;
}

static bool flag_at(const json *record, uint32_t step, uint32_t index) {
    return record->nodes[at(record, step, index)].kind == JSON_TRUE;
}

// Monaco: `CursorMove.parse`. False if it is not here yet.
static bool cursor_move_read(const json *record, uint32_t args, bk_do *command) {
    char to[48] = "";
    const uint32_t size = json_text(record, json_member(record, args, "to"), to, sizeof(to) - 1U);
    to[size] = '\0';
    const uint32_t by = json_member(record, args, "by");
    const uint32_t value = json_member(record, args, "value");
    command->count = is_null(record, value) ? 1U : (uint32_t)number(record, value);
    if (command->count == 0) command->count = 1;
    command->is_selecting = flag_of(record, args, "select");
    command->by = BK_BY_LINE;
    if (!is_null(record, by) && json_is_text(record, by, "wrappedLine")) command->by = BK_BY_ROW;
    if (!is_null(record, by) && json_is_text(record, by, "foldedLine")) command->by = BK_BY_FOLD;
    for (uint32_t index = 0; index < sizeof(cursor_moves) / sizeof(cursor_moves[0]); index += 1) {
        if (strcmp(cursor_moves[index].to, to) != 0) continue;
        command->kind = cursor_moves[index].kind;
        if (!is_null(record, by) && json_is_text(record, by, "halfLine")) {
            if (command->kind == BK_DO_LEFT) command->kind = BK_DO_LEFT_HALF;
            if (command->kind == BK_DO_RIGHT) command->kind = BK_DO_RIGHT_HALF;
        }
        return true;
    }
    return false;
}

// The command of a step, or false if it is not here yet.
static bk_selection selection_read(const json *record, const bk_editor *editor, uint32_t node) {
    return (bk_selection){
        .anchor = spot_of(
            editor, number(record, at(record, node, 0)), number(record, at(record, node, 1))),
        .place = spot_of(
            editor, number(record, at(record, node, 2)), number(record, at(record, node, 3))),
    };
}

// `trigger` of `AutoIndentOnPaste`, on a range that lives until the next step.
static void pasted_read(
    const json *record, const bk_editor *editor, uint32_t args, bk_do *command) {
    static bk_selection pasted;
    command->kind = BK_DO_INDENT_PASTED;
    if (editor != NULL) pasted = selection_read(record, editor, args);
    command->selections = &pasted;
    command->selections_count = 1;
}

// The commands of `small-own.test.js`, which Monaco has only behind the mouse, a worker or an
// event.
static bool small_read(
    const json *record, uint32_t name, uint32_t args, const bk_editor *editor, bk_do *command) {
    const bool is_nothing = json_is_text(record, name, "blinky.dropNothing");
    if (is_nothing || json_is_text(record, name, "blinky.drop")) {
        command->kind = is_nothing ? BK_DO_DROP_NOTHING : BK_DO_DROP;
        if (editor != NULL) {
            command->spot = spot_read(record, editor, json_member(record, args, "to"));
            if (!is_nothing)
                command->from = spot_read(record, editor, json_member(record, args, "from"));
        }
        command->is_selecting = is_nothing && flag_of(record, args, "isSelecting");
        command->is_copying = !is_nothing && flag_of(record, args, "isCopying");
        return true;
    }
    if (json_is_text(record, name, "blinky.value")) {
        const bool is_next = flag_of(record, args, "isNext");
        command->kind = is_next ? BK_DO_VALUE_NEXT : BK_DO_VALUE_PREVIOUS;
        return true;
    }
    return false;
}

// The commands that have only a name, and perhaps a place.
static bool command_named(
    const json *record, uint32_t name, uint32_t args, const bk_editor *editor, bk_do *command) {
    const bool has_args = !is_null(record, args);
    for (uint32_t index = 0; index < sizeof(command_names) / sizeof(command_names[0]); index += 1) {
        if (!json_is_text(record, name, command_names[index].name)) continue;
        command->kind = command_names[index].kind;
        command->is_selecting = command_names[index].is_selecting;
        const uint32_t position = has_args ? json_member(record, args, "position") : JSON_NONE;
        if (editor != NULL && position != JSON_NONE) {
            command->spot = spot_read(record, editor, position);
        }
        command->is_sticky = flag_of(record, args, "sticky");
        command->is_whole_line = flag_of(record, args, "wholeLine");
        if (command->kind == BK_DO_ADD_UP || command->kind == BK_DO_ADD_DOWN) {
            // `logicalLine` is true unless it says false.
            const uint32_t logical = has_args ? json_member(record, args, "logicalLine")
                                              : JSON_NONE;
            const bool is_line = logical == JSON_NONE || record->nodes[logical].kind == JSON_TRUE;
            command->by = is_line ? BK_BY_LINE : BK_BY_ROW;
        }
        return true;
    }
    return false;
}

static bool command_read(
    const json *record, uint32_t step, const bk_editor *editor, bk_do *command) {
    const uint32_t name = at(record, step, 2);
    const uint32_t args = json_item(record, step, 3);
    const bool has_args = !is_null(record, args);
    *command = (bk_do){.count = 1};
    if (json_is_text(record, name, "cursorMove")) return cursor_move_read(record, args, command);
    if (json_is_text(record, name, "autoIndentOnPaste")) {
        pasted_read(record, editor, args, command);
        return true;
    }
    if (small_read(record, name, args, editor, command)) return true;
    if (json_is_text(record, name, "columnSelect")) {
        command->kind = BK_DO_COLUMN_SELECT;
        if (editor != NULL)
            command->spot = spot_read(record, editor, json_member(record, args, "position"));
        command->visible = (uint32_t)(number(record, json_member(record, args, "mouseColumn")) - 1);
        command->is_continuing = flag_of(record, args, "doColumnSelect");
        return true;
    }
    for (uint32_t index = 0; index < sizeof(word_commands) / sizeof(word_commands[0]); index += 1) {
        const word_command *word = &word_commands[index];
        if (!json_is_text(record, name, word->name)) continue;
        command->kind = word->kind;
        command->word = word->word;
        command->is_selecting = word->is_selecting;
        command->is_spacing = word->is_spacing;
        command->is_word_only = has_args && flag_of(record, args, "onlyWord");
        return true;
    }
    for (uint32_t index = 0; index < sizeof(line_commands) / sizeof(line_commands[0]); index += 1) {
        if (!json_is_text(record, name, line_commands[index].name)) continue;
        command->kind = line_commands[index].kind;
        command->is_down = line_commands[index].is_down;
        return true;
    }
    if (json_is_text(record, name, "editor.action.trimTrailingWhitespace")) {
        command->kind = BK_DO_TRIM_WHITESPACE;
        const uint32_t why = has_args ? json_member(record, args, "reason") : JSON_NONE;
        command->is_auto_save = why != JSON_NONE && json_is_text(record, why, "auto-save");
        return true;
    }
    if (json_is_text(record, name, "editor.action.blockComment")) {
        command->kind = BK_DO_BLOCK_COMMENT;
        return true;
    }
    for (uint32_t way = 0; way < 3U; way += 1) {
        if (!json_is_text(record, name, line_comment_commands[way])) continue;
        command->kind = BK_DO_LINE_COMMENT;
        command->comment_way = (bk_comment_way)way;
        return true;
    }
    for (uint32_t way = 0; way < sizeof(case_commands) / sizeof(case_commands[0]); way += 1) {
        if (!json_is_text(record, name, case_commands[way])) continue;
        command->kind = BK_DO_CASE;
        command->case_way = (bk_case_way)way;
        return true;
    }
    return command_named(record, name, args, editor, command);
}

// ------------------------------------------------------------------------------- What is missing

// Why the last test that was not played was not.
static char reason_last[64];

static void reason_add(const char *kind, const json *record, uint32_t name) {
    char text[64] = "";
    uint32_t size = (uint32_t)snprintf(text, sizeof(text), "%s ", kind);
    if (name != JSON_NONE && record->nodes[name].kind == JSON_STRING) {
        size += json_text(record, name, text + size, (uint32_t)sizeof(text) - size - 1U);
    }
    text[size < sizeof(text) ? size : sizeof(text) - 1U] = '\0';
    (void)memcpy(reason_last, text, sizeof(text));
    for (uint32_t index = 0; index < reasons_count; index += 1) {
        if (strcmp(reasons[index].text, text) != 0) continue;
        reasons[index].tests += 1;
        return;
    }
    TEST_CHECK(reasons_count < REASONS_MAX);
    (void)memcpy(reasons[reasons_count].text, text, sizeof(text));
    reasons[reasons_count].tests = 1;
    reasons_count += 1;
}

static const char *const editor_options[] = {"stickyTabStops", "multiCursorMergeOverlapping",
    "multiCursorLimit", "useTabStops", "autoIndent", "autoClosingBrackets", "autoClosingQuotes",
    "autoClosingComments", "autoClosingOvertype", "autoClosingDelete", "autoSurround",
    "multiCursorPaste", "emptySelectionClipboard", "overtypeOnPaste", "wordSeparators", "comments",
    "readOnly", "autoIndentOnPaste", "autoIndentOnPasteWithinString", "selectedTextMatchMode",
    "hasTextFocus", "trimWhitespaceOnDelete", "wordWrap", "wordWrapColumn", "wrappingIndent"};

static bool editor_options_known(const json *record, uint32_t options) {
    if (is_null(record, options)) return true;
    const json_node *object = &record->nodes[options];
    uint32_t key = options + 1U;
    for (uint32_t index = 0; index < object->count; index += 1) {
        bool is_known = false;
        for (uint32_t known = 0; known < sizeof(editor_options) / sizeof(editor_options[0]);
            known += 1) {
            is_known = is_known || json_is_text(record, key, editor_options[known]);
        }
        if (!is_known) {
            reason_add("editor option", record, key);
            return false;
        }
        key = record->nodes[key + 1U].next; // After the value.
    }
    return true;
}

static const char *const model_options[] = {
    "tabSize", "indentSize", "insertSpaces", "trimAutoWhitespace"};

// `updateOptions` of a model with the options that the step `indentation` carries, or of an
// editor with the ones it knows.
static bool options_known(const json *record, uint32_t step) {
    char name[8];
    name_read(record, at(record, step, 1), name);
    const uint32_t options = at(record, step, 2);
    if (name[0] != 'm') return editor_options_known(record, options);
    const json_node *object = &record->nodes[options];
    uint32_t key = options + 1U;
    for (uint32_t index = 0; index < object->count; index += 1) {
        bool is_known = false;
        for (uint32_t known = 0; known < 4U; known += 1) {
            is_known = is_known || json_is_text(record, key, model_options[known]);
        }
        // A number: `indentSize: "tabSize"` follows the tab, which the step does not say.
        const uint32_t value = key + 1U;
        if (json_is_text(record, key, "indentSize") && record->nodes[value].kind != JSON_NUMBER)
            is_known = false;
        if (!is_known) {
            reason_add("model option", record, key);
            return false;
        }
        key = record->nodes[key + 1U].next; // After the value.
    }
    return true;
}

static const char *const outcomes[] = {"text", "newline_is", "indentation", "language_is",
    "language", "cursors", "model", "dispose", "select", "type", "undo", "redo", "input_mode",
    "paste", "cut", "shift", "composing", "compose", "model_edits", "set", "newline", "edits",
    "threw", "find", "text_focus", "focus", "contribute", "snippet", "session", "hide", "screen",
    "hints", "reveals"};

// `EditorAutoIndentStrategy`, in its order.
static const bk_indent_level level_of[] = {
    BK_LEVEL_NONE, BK_LEVEL_KEEP, BK_LEVEL_BRACKETS, BK_LEVEL_ADVANCED, BK_LEVEL_FULL};

// A command that a test of a contribution made by hand, as the command of an action on its
// selection, or false if it is not here yet. `autoIndent` of `MoveLinesCommand` goes to the
// settings.
static bool made_read(
    const json *record, uint32_t step, bk_editor_settings *settings, bk_do *command) {
    const uint32_t name = at(record, step, 2);
    const uint32_t fields = at(record, step, 3);
    bk_do made = {.count = 1};
    if (json_is_text(record, name, "CopyLinesCommand")) {
        if (flag_of(record, fields, "noop")) return false;
        made.kind = BK_DO_COPY_LINES;
        made.is_down = flag_of(record, fields, "isCopyingDown");
    } else if (json_is_text(record, name, "MoveLinesCommand")) {
        made.kind = BK_DO_MOVE_LINES;
        made.is_down = flag_of(record, fields, "isMovingDown");
        const int64_t level = number(record, json_member(record, fields, "autoIndent"));
        if (settings != NULL) settings->auto_indent = level_of[level];
    } else if (json_is_text(record, name, "SortLinesCommand")) {
        made.kind = BK_DO_SORT_LINES;
        made.is_down = flag_of(record, fields, "descending");
    } else if (json_is_text(record, name, "LineCommentCommand")) {
        // The commands of one selection; `ignoreFirstLine` only comes with more.
        if (flag_of(record, fields, "ignoreFirstLine")) return false;
        made.kind = BK_DO_LINE_COMMENT;
        const int64_t way = number(record, json_member(record, fields, "type"));
        made.comment_way = (bk_comment_way)way;
        if (settings != NULL) {
            settings->indent_size = (uint32_t)number(
                record, json_member(record, fields, "indentSize"));
            settings->is_comment_spaced = flag_of(record, fields, "insertSpace");
            settings->is_comment_skipping_blank = flag_of(record, fields, "ignoreEmptyLines");
        }
    } else if (json_is_text(record, name, "BlockCommentCommand")) {
        made.kind = BK_DO_BLOCK_COMMENT;
        if (settings != NULL) settings->is_comment_spaced = flag_of(record, fields, "insertSpace");
    } else if (json_is_text(record, name, "MoveCaretCommand")) {
        made.kind = flag_of(record, fields, "isMovingLeft") ? BK_DO_CARET_LEFT : BK_DO_CARET_RIGHT;
    } else if (json_is_text(record, name, "IndentationToSpacesCommand") ||
               json_is_text(record, name, "IndentationToTabsCommand")) {
        const bool to_spaces = json_is_text(record, name, "IndentationToSpacesCommand");
        made.kind = to_spaces ? BK_DO_INDENTATION_TO_SPACES : BK_DO_INDENTATION_TO_TABS;
        if (settings != NULL) {
            settings->tab_size = (uint32_t)number(record, json_member(record, fields, "tabSize"));
        }
    } else {
        return false;
    }
    if (command != NULL) *command = made;
    return true;
}

// Whether every step of the test can be played here.
// The steps that say what Monaco has, and do nothing.
static bool step_is_state(const json *record, uint32_t kind) {
    static const char *const states[] = {"text", "tokens", "line_tokens", "complete", "far",
        "inserted", "cursors", "newline_is", "indentation", "language_is", "colours", "find_is",
        "snippet_is", "session_is", "reveals"};
    for (uint32_t index = 0; index < sizeof(states) / sizeof(states[0]); index += 1) {
        if (json_is_text(record, kind, states[index])) return true;
    }
    return false;
}

static bool test_known(const json *record, uint32_t steps) {
    items each = items_of(record, steps);
    for (uint32_t step = items_next(record, &each); step != JSON_NONE;
        step = items_next(record, &each)) {
        const uint32_t kind = at(record, step, 0);
        if (json_is_text(record, kind, "command")) {
            bk_do command;
            if (command_read(record, step, NULL, &command)) continue;
            const uint32_t name = at(record, step, 2);
            if (json_is_text(record, name, "cursorMove")) {
                reason_add("cursorMove to", record, json_member(record, at(record, step, 3), "to"));
                return false;
            }
            reason_add("command", record, name);
            return false;
        }
        if (json_is_text(record, kind, "editor")) {
            if (editor_options_known(record, json_item(record, step, 3))) continue;
            return false;
        }
        if (json_is_text(record, kind, "made")) {
            if (made_read(record, step, NULL, NULL)) continue;
            reason_add("made", record, at(record, step, 2));
            return false;
        }
        if (json_is_text(record, kind, "options")) {
            if (options_known(record, step)) continue;
            return false;
        }
        // A tokenizer of the test: what it gives comes in the steps `tokens` and `inserted`.
        if (step_is_state(record, kind)) continue;
        bool is_known = false;
        for (uint32_t index = 0; index < sizeof(outcomes) / sizeof(outcomes[0]); index += 1) {
            is_known = is_known || json_is_text(record, kind, outcomes[index]);
        }
        if (is_known) continue;
        if (json_is_text(record, kind, "skip")) {
            reason_add("skip", record, at(record, step, 1));
            return false;
        }
        reason_add("step", record, kind);
        return false;
    }
    return true;
}

// ----------------------------------------------------------------------------------------- Steps

// -------------------------------------------------------------------------------------- Languages

static void grammars_load(const char *path) {
    static char line[RECORD_BYTES_MAX];
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    while (fgets(line, sizeof(line), file) != NULL) {
        json record = {.text = line,
            .text_bytes = (uint32_t)strlen(line),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        TEST_CHECK(grammars_count < GRAMMAR_RECORDS);
        grammar_record_read(&record, 0, grammars_count, &grammars[grammars_count]);
        char *name = grammar_names[grammars_count];
        const uint32_t size = json_text(&record, json_member(&record, 0, "name"), name, 63);
        TEST_CHECK(size < 63U);
        name[size] = '\0';
        grammars_count += 1;
    }
    TEST_CHECK(fclose(file) == 0);
}

// The languages that the steps `language` of a test register, in their order.
static void languages_open(const json *record, uint32_t steps) {
    const blk_grammar *registered[GRAMMAR_RECORDS];
    uint32_t count = 0;
    items each = items_of(record, steps);
    for (uint32_t step = items_next(record, &each); step != JSON_NONE;
        step = items_next(record, &each)) {
        if (!json_is_text(record, at(record, step, 0), "language")) continue;
        const int64_t index = number(record, at(record, step, 1));
        TEST_CHECK(index >= 0 && index < (int64_t)grammars_count);
        TEST_CHECK(count < GRAMMAR_RECORDS);
        registered[count] = &grammars[index];
        count += 1;
    }
    self.languages = NULL;
    if (count == 0) return;
    self.languages_memory = (app_memory){.allocations = 0};
    const blk_allocator allocator = replay_allocator(&self.languages_memory);
    TEST_CHECK(bk_languages_create(&allocator, registered, count, &self.languages) == BK_OK);
}

static void languages_close(void) {
    if (self.languages != NULL) bk_languages_destroy(self.languages);
    self.languages = NULL;
}

static uint32_t language_named(const json *record, uint32_t node) {
    static char name[256];
    if (self.languages == NULL || is_null(record, node)) return BK_INDEX_NONE;
    const uint32_t size = json_text(record, node, name, sizeof(name));
    TEST_CHECK(size < sizeof(name));
    return bk_languages_find(
        self.languages, (bk_name){.text = (const uint8_t *)name, .size = size});
}

static void language_is_step(const json *record, uint32_t step) {
    char name[8];
    name_read(record, at(record, step, 1), name);
    const model *of = model_named(name);
    TEST_CHECK(of != NULL);
    if (language_named(record, at(record, step, 2)) != of->language) fail("language");
}

// The text of a model must be what Monaco's events made of it.
static void text_show(const char *name, const uint8_t *text, uint32_t size) {
    (void)fprintf(stderr, "    %s [", name);
    for (uint32_t at = 0; at < size; at += 1) {
        if (text[at] == '\n') {
            (void)fprintf(stderr, "\\n");
        } else if (text[at] == '\t') {
            (void)fprintf(stderr, "\\t");
        } else {
            (void)fputc(text[at], stderr);
        }
    }
    (void)fprintf(stderr, "]\n");
}

static uint8_t seen[TEXT_BYTES_MAX]; // Of the last model that was looked at.
static uint64_t seen_bytes;

// Whether the text is the one that the test said last.
static bool text_is(const model *of) {
    const bk_reader reader = bk_document_reader(of->document);
    seen_bytes = bk_reader_copy(&reader, (bk_byte){0}, seen, TEXT_BYTES_MAX);
    return seen_bytes == of->expected_bytes && memcmp(seen, of->expected, (size_t)seen_bytes) == 0;
}

static void text_check(const model *of) {
    if (!text_is(of)) {
        const bool is_first = !self.has_failed;
        fail("the text");
        // To look at a failure: both texts.
        if (is_first && getenv("BLINKY_REPLAY_SHOW") != NULL) {
            (void)fflush(stdout);
            text_show("want", (const uint8_t *)of->expected, of->expected_bytes);
            text_show("have", seen, (uint32_t)seen_bytes);
        }
    }
}

static void text_step(const json *record, uint32_t step) {
    char name[8];
    name_read(record, at(record, step, 1), name);
    model *of = model_named(name);
    TEST_CHECK(of != NULL);
    const uint32_t start = (uint32_t)number(record, at(record, step, 2));
    const uint32_t removed = (uint32_t)number(record, at(record, step, 3));
    static char added[TEXT_BYTES_MAX];
    const uint32_t added_bytes = json_text(record, at(record, step, 4), added, TEXT_BYTES_MAX);
    TEST_CHECK(start + removed <= of->expected_bytes);
    TEST_CHECK(of->expected_bytes - removed + added_bytes < TEXT_BYTES_MAX);
    (void)memmove(of->expected + start + added_bytes, of->expected + start + removed,
        of->expected_bytes - start - removed);
    (void)memcpy(of->expected + start, added, added_bytes);
    of->expected_bytes = of->expected_bytes - removed + added_bytes;
    if (of->is_new) {
        TEST_CHECK(bk_document_destroy(of->document) == BK_OK);
        of->document = document_make(of->expected, of->expected_bytes, &of->memory);
        return;
    }
    text_check(of);
}

static void indentation_step(const json *record, uint32_t step) {
    char name[8];
    name_read(record, at(record, step, 1), name);
    model *of = model_named(name);
    TEST_CHECK(of != NULL);
    of->tab_size = (uint32_t)number(record, at(record, step, 2));
    of->indent_size = (uint32_t)number(record, at(record, step, 3));
    of->is_inserting_spaces = record->nodes[at(record, step, 4)].kind == JSON_TRUE;
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        editor_slot *slot = &self.editors[index];
        if (slot->model != of) continue;
        slot->editor.settings.tab_size = of->tab_size;
        slot->editor.settings.indent_size = of->indent_size;
        slot->editor.settings.is_inserting_spaces = of->is_inserting_spaces;
    }
}

static bk_indent_level auto_indent_of(const json *record, uint32_t value) {
    static const char *const names[] = {"none", "keep", "brackets", "advanced", "full"};
    for (uint32_t index = 0; index < 5U; index += 1) {
        if (json_is_text(record, value, names[index])) return (bk_indent_level)index;
    }
    TEST_CHECK(false);
    return BK_LEVEL_FULL;
}

// The value of an option, by its names in the order of the values of the setting.
static uint32_t choice_of(
    const json *record, uint32_t value, const char *const *names, uint32_t count) {
    for (uint32_t index = 0; index < count; index += 1) {
        if (json_is_text(record, value, names[index])) return index;
    }
    TEST_CHECK(false);
    return 0;
}

static void closing_options(const json *record, uint32_t options, bk_editor_settings *settings) {
    static const char *const closes[] = {"languageDefined", "always", "beforeWhitespace", "never"};
    static const char *const closed[] = {"auto", "always", "never"};
    static const char *const surrounds[] = {"languageDefined", "quotes", "brackets", "never"};
    static const bk_auto_close close_of[] = {
        BK_CLOSE_BY_LANGUAGE, BK_CLOSE_ALWAYS, BK_CLOSE_BEFORE_WHITESPACE, BK_CLOSE_NEVER};
    static const bk_closed_edit closed_of[] = {BK_CLOSED_AUTO, BK_CLOSED_ALWAYS, BK_CLOSED_NEVER};
    static const bk_auto_surround surround_of[] = {
        BK_SURROUND_BY_LANGUAGE, BK_SURROUND_QUOTES, BK_SURROUND_BRACKETS, BK_SURROUND_NEVER};
    uint32_t value = json_member(record, options, "autoClosingBrackets");
    if (value != JSON_NONE)
        settings->close_brackets = close_of[choice_of(record, value, closes, 4)];
    value = json_member(record, options, "autoClosingQuotes");
    if (value != JSON_NONE) settings->close_quotes = close_of[choice_of(record, value, closes, 4)];
    value = json_member(record, options, "autoClosingComments");
    if (value != JSON_NONE)
        settings->close_comments = close_of[choice_of(record, value, closes, 4)];
    value = json_member(record, options, "autoClosingOvertype");
    if (value != JSON_NONE)
        settings->overtype_closed = closed_of[choice_of(record, value, closed, 3)];
    value = json_member(record, options, "autoClosingDelete");
    if (value != JSON_NONE)
        settings->delete_closed = closed_of[choice_of(record, value, closed, 3)];
    value = json_member(record, options, "autoSurround");
    if (value != JSON_NONE)
        settings->surround = surround_of[choice_of(record, value, surrounds, 4)];
}

// The input mode of Monaco is the same for all editors.
static bool is_overtyping;

static void input_mode_step(const json *record, uint32_t step) {
    is_overtyping = json_is_text(record, at(record, step, 1), "overtype");
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        self.editors[index].editor.settings.is_overtyping = is_overtyping;
    }
}

// The options of `editor` and `updateOptions`: the ones that are not there keep their value.
static void editor_options_read(
    const json *record, uint32_t options, bk_editor_settings *settings, char *separators) {
    if (is_null(record, options)) return;
    const uint32_t words = json_member(record, options, "wordSeparators");
    if (words != JSON_NONE) {
        const uint32_t size = json_text(record, words, separators, 127U);
        TEST_CHECK(size < 127U);
        settings->word_separators = (bk_name){.text = (const uint8_t *)separators, .size = size};
    }
    const uint32_t sticky = json_member(record, options, "stickyTabStops");
    if (sticky != JSON_NONE)
        settings->is_sticky_tab_stops = flag_of(record, options, "stickyTabStops");
    const uint32_t merging = json_member(record, options, "multiCursorMergeOverlapping");
    if (merging != JSON_NONE)
        settings->is_merging_overlaps = flag_of(record, options, "multiCursorMergeOverlapping");
    const uint32_t limit = json_member(record, options, "multiCursorLimit");
    if (limit != JSON_NONE) settings->cursors_limit = (uint32_t)number(record, limit);
    const uint32_t indent = json_member(record, options, "autoIndent");
    if (indent != JSON_NONE) settings->auto_indent = auto_indent_of(record, indent);
    if (json_member(record, options, "autoIndentOnPaste") != JSON_NONE) {
        settings->is_indenting_pastes = flag_of(record, options, "autoIndentOnPaste");
    }
    if (json_member(record, options, "autoIndentOnPasteWithinString") != JSON_NONE) {
        settings->is_indenting_pasted_strings = flag_of(
            record, options, "autoIndentOnPasteWithinString");
    }
    const uint32_t stops = json_member(record, options, "useTabStops");
    if (stops != JSON_NONE) settings->is_using_tab_stops = flag_of(record, options, "useTabStops");
    closing_options(record, options, settings);
    const uint32_t paste = json_member(record, options, "multiCursorPaste");
    if (paste != JSON_NONE) {
        settings->multi_paste = json_is_text(record, paste, "full") ? BK_PASTE_FULL
                                                                    : BK_PASTE_SPREAD;
    }
    if (json_member(record, options, "readOnly") != JSON_NONE)
        settings->is_read_only = flag_of(record, options, "readOnly");
    const uint32_t lines = json_member(record, options, "emptySelectionClipboard");
    if (lines != JSON_NONE)
        settings->is_cutting_lines = flag_of(record, options, "emptySelectionClipboard");
    if (json_member(record, options, "trimWhitespaceOnDelete") != JSON_NONE)
        settings->is_trimming_on_delete = flag_of(record, options, "trimWhitespaceOnDelete");
    const uint32_t comments = json_member(record, options, "comments");
    if (comments != JSON_NONE) {
        if (json_member(record, comments, "insertSpace") != JSON_NONE)
            settings->is_comment_spaced = flag_of(record, comments, "insertSpace");
        if (json_member(record, comments, "ignoreEmptyLines") != JSON_NONE)
            settings->is_comment_skipping_blank = flag_of(record, comments, "ignoreEmptyLines");
    }
    const uint32_t overtype = json_member(record, options, "overtypeOnPaste");
    if (overtype != JSON_NONE)
        settings->is_overtyping_paste = flag_of(record, options, "overtypeOnPaste");
    const uint32_t mode = json_member(record, options, "selectedTextMatchMode");
    if (mode != JSON_NONE) {
        settings->match_mode = json_is_text(record, mode, "caseSensitive")     ? BK_MATCH_CASE
                               : json_is_text(record, mode, "caseInsensitive") ? BK_MATCH_ANY_CASE
                                                                               : BK_MATCH_FIND;
    }
}

static editor_slot *editor_of(const json *record, uint32_t step) {
    char name[8];
    name_read(record, at(record, step, 1), name);
    editor_slot *slot = editor_named(name);
    TEST_CHECK(slot != NULL);
    return slot;
}

// `wordWrap`, which is always `wordWrapColumn` or `off` in the tests.
static void wrap_options(const json *record, uint32_t options, replay_view *view) {
    static const char *const indents[] = {"none", "same", "indent", "deepIndent"};
    if (is_null(record, options)) return;
    const uint32_t wrap = json_member(record, options, "wordWrap");
    if (wrap == JSON_NONE) return;
    const bool is_on = json_is_text(record, wrap, "wordWrapColumn");
    TEST_CHECK(is_on || json_is_text(record, wrap, "off"));
    const uint32_t column = json_member(record, options, "wordWrapColumn");
    TEST_CHECK(!is_on || column != JSON_NONE);
    const uint32_t indent = json_member(record, options, "wrappingIndent");
    bk_wrapping_indent found = BK_WRAPPING_INDENT_SAME;
    for (uint32_t index = 0; index < 4U && indent != JSON_NONE; index += 1) {
        if (json_is_text(record, indent, indents[index])) found = (bk_wrapping_indent)index;
    }
    self.is_by_rows = self.is_by_rows || is_on;
    replay_view_wrap(view, is_on ? (uint32_t)number(record, column) : 0, found);
}

static void hide_step(const json *record, uint32_t step) {
    uint32_t lines[2U * AREAS_MAX];
    uint32_t count = 0;
    items each = items_of(record, at(record, step, 2));
    for (uint32_t area = items_next(record, &each); area != JSON_NONE;
        area = items_next(record, &each)) {
        TEST_CHECK(count < AREAS_MAX);
        lines[(size_t)2 * count] = (uint32_t)number(record, at(record, area, 0));
        lines[((size_t)2 * count) + 1U] = (uint32_t)number(record, at(record, area, 1));
        count += 1;
    }
    replay_view_hide(&editor_of(record, step)->view, lines, count);
    self.is_by_rows = true;
}

// All the text that is added to the rows, with decorations: it takes the place of what was there.
static void hints_step(const json *record, uint32_t step) {
    self.is_by_rows = true;
    static char text[1024];
    editor_slot *slot = editor_of(record, step);
    items each = items_of(record, at(record, step, 2));
    for (uint32_t hint = items_next(record, &each); hint != JSON_NONE;
        hint = items_next(record, &each)) {
        const bk_spot spot = spot_of(&slot->editor, number(record, at(record, hint, 0)),
            number(record, at(record, hint, 1)));
        const uint32_t size = json_text(record, at(record, hint, 3), text, sizeof(text));
        TEST_CHECK(size > 0 && size < sizeof(text));
        const uint32_t stops = (uint32_t)number(record, at(record, hint, 4));
        TEST_CHECK(stops <= BK_HINT_STOPS_NONE);
        const bk_reader reader = bk_document_reader(slot->model->document);
        const uint32_t at_byte = bk_line_start(&reader, spot.line).of[BK_SUM_BYTES] + spot.column;
        const bk_hint_options options = {
            .mark = {.range = {.start = at_byte, .end = at_byte}, .flags = BK_MARK_END_AFTER},
            .is_after = record->nodes[at(record, hint, 2)].kind == JSON_TRUE,
            .stops = (bk_hint_stops)stops,
            .text = (const uint8_t *)text,
            .text_bytes = size};
        bk_mark added;
        TEST_CHECK(bk_projection_hint_add(&slot->view.projection, &options, &added) == BK_OK);
    }
}

// The rows on the screen for the command that comes next.
static void screen_step(const json *record, uint32_t step) {
    replay_view *view = &editor_of(record, step)->view;
    view->screen_first = (uint32_t)number(record, at(record, step, 2)) - 1U;
    view->screen_last = (uint32_t)number(record, at(record, step, 3)) - 1U;
    TEST_CHECK(view->screen_first <= view->screen_last);
    self.is_by_rows = true;
}

static void editor_step(const json *record, uint32_t step) {
    editor_slot *slot = editor_named("");
    TEST_CHECK(slot != NULL);
    name_read(record, at(record, step, 1), slot->name);
    char name[8];
    name_read(record, at(record, step, 2), name);
    model *of = model_named(name);
    TEST_CHECK(of != NULL);
    bk_editor_settings settings = settings_of(of);
    settings.is_overtyping = is_overtyping;
    editor_options_read(record, json_item(record, step, 3), &settings, slot->separators);
    editor_open(slot, of, &settings);
    wrap_options(record, json_item(record, step, 3), &slot->view);
    // `hasTextFocus` is true unless the test says otherwise.
    const uint32_t options = json_item(record, step, 3);
    const bool has_focus = is_null(record, options) ||
                           json_member(record, options, "hasTextFocus") == JSON_NONE ||
                           flag_of(record, options, "hasTextFocus");
    slot->highlights = 0;
    slot->cursors = JSON_NONE;
    bk_editor_text_focus(&slot->editor, has_focus);
    bk_editor_focus(&slot->editor, has_focus);
}

// The edits of a step, in the order of their places, as Monaco takes them in any order. Their texts
// go to `written`.
static uint32_t edits_read(
    const json *record, uint32_t list, bk_document *document, blk_edit *edits, char *written) {
    const bk_reader reader = bk_document_reader(document);
    uint32_t count = 0;
    uint32_t written_bytes = 0;
    items each = items_of(record, list);
    for (uint32_t item = items_next(record, &each); item != JSON_NONE;
        item = items_next(record, &each)) {
        TEST_CHECK(count < EDITS_MAX);
        const bk_spot start = spot_in(
            document, number(record, at(record, item, 0)), number(record, at(record, item, 1)));
        const bk_spot end = spot_in(
            document, number(record, at(record, item, 2)), number(record, at(record, item, 3)));
        const uint32_t text = at(record, item, 4);
        TEST_CHECK(written_bytes + json_text(record, text, NULL, 0) <= TEXT_BYTES_MAX);
        const uint32_t size = json_text(
            record, text, &written[written_bytes], (uint32_t)TEXT_BYTES_MAX - written_bytes);
        blk_edit edit = {.start = bk_spot_byte(&reader, start),
            .end = bk_spot_byte(&reader, end),
            .text = (const uint8_t *)&written[written_bytes],
            .text_bytes = size,
            .flags = record->nodes[at(record, item, 5)].kind == JSON_TRUE ? BLK_EDIT_MOVES_ANCHORS
                                                                          : 0U};
        written_bytes += size;
        uint32_t index = count;
        while (index > 0 && edits[index - 1U].start > edit.start) {
            edits[index] = edits[index - 1U];
            index -= 1;
        }
        edits[index] = edit;
        count += 1;
    }
    return count;
}

// `model.applyEdits`, from outside of every editor: their cursors follow their anchors.
static void model_edits_step(const json *record, uint32_t step) {
    static char written[TEXT_BYTES_MAX];
    static blk_edit edits[EDITS_MAX];
    char name[8];
    name_read(record, at(record, step, 1), name);
    model *of = model_named(name);
    TEST_CHECK(of != NULL);
    const uint32_t count = edits_read(record, at(record, step, 2), of->document, edits, written);
    const bk_edit_batch batch = {.edits = edits, .count = count, .forgets = true};
    bk_answer answer;
    const bk_result result = bk_document_edit(of->document, &batch, &answer);
    TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
}

// `editor.executeEdits`: the edits, and then the selections given, or none to follow the anchors.
static void edits_step(const json *record, uint32_t step) {
    static char written[TEXT_BYTES_MAX];
    static blk_edit edits[EDITS_MAX];
    editor_slot *slot = editor_of(record, step);
    const uint32_t count = edits_read(
        record, at(record, step, 2), slot->editor.document, edits, written);
    bk_do command = {.kind = BK_DO_EDITS, .edits = edits, .edits_count = count};
    const uint32_t list = at(record, step, 3);
    if (record->nodes[list].kind != JSON_NULL) {
        uint32_t given = 0;
        items each = items_of(record, list);
        for (uint32_t item = items_next(record, &each); item != JSON_NONE;
            item = items_next(record, &each)) {
            TEST_CHECK(given < CURSORS_MAX);
            selections[given] = selection_read(record, &slot->editor, item);
            given += 1;
        }
        command.selections = selections;
        command.selections_count = given;
    }
    play_do(&slot->editor, &command);
}

static void select_step(const json *record, uint32_t step) {
    editor_slot *slot = editor_of(record, step);
    const uint32_t list = at(record, step, 2);
    uint32_t count = 0;
    items each = items_of(record, list);
    for (uint32_t item = items_next(record, &each); item != JSON_NONE;
        item = items_next(record, &each)) {
        TEST_CHECK(count < CURSORS_MAX);
        selections[count] = selection_read(record, &slot->editor, item);
        count += 1;
    }
    if (count > 0) (void)bk_editor_select(&slot->editor, selections, count);
    slot->is_selected = true;
}

static void cursors_check(const json *record, editor_slot *slot) {
    const uint32_t list = slot->cursors;
    const uint32_t count = bk_editor_selections(&slot->editor, selections, CURSORS_MAX);
    if (count != record->nodes[list].count) {
        fail("how many cursors");
        return;
    }
    uint32_t index = 0;
    items each = items_of(record, list);
    for (uint32_t item = items_next(record, &each); item != JSON_NONE;
        item = items_next(record, &each)) {
        int64_t got[4];
        spot_write(&slot->editor, selections[index].anchor, &got[0], &got[1]);
        spot_write(&slot->editor, selections[index].place, &got[2], &got[3]);
        for (uint32_t part = 0; part < 4; part += 1) {
            if (got[part] == number(record, at(record, item, part))) continue;
            static char what[128];
            (void)snprintf(what, sizeof(what), "cursor %u is [%lld, %lld, %lld, %lld]", index,
                (long long)got[0], (long long)got[1], (long long)got[2], (long long)got[3]);
            fail(what);
            return;
        }
        index += 1;
    }
}

// What is shown -----------------------------------------------------------------------------------

// The cursor that is above the others, or below.
static bk_selection cursor_most(uint32_t count, bool is_top) {
    bk_selection most = selections[0];
    for (uint32_t index = 1; index < count; index += 1) {
        const int32_t order = bk_spot_compare(selections[index].place, most.place);
        if (is_top ? order < 0 : order > 0) most = selections[index];
    }
    return most;
}

static bool range_is(
    const json *record, uint32_t item, const bk_editor *editor, bk_spot first, bk_spot last) {
    int64_t got[4];
    spot_write(editor, first, &got[0], &got[1]);
    spot_write(editor, last, &got[2], &got[3]);
    for (uint32_t part = 0; part < 4; part += 1) {
        if (got[part] != number(record, at(record, item, part))) return false;
    }
    return true;
}

// `reveals`: without space around it, where, also sideways, whether it is a list of selections, and
// the list.
static bool reveal_is(const json *record, uint32_t step, editor_slot *slot) {
    const bk_reveal *shown = &slot->shown;
    if (shown->what == BK_REVEAL_NOTHING) return false;
    if (flag_at(record, step, 2) != shown->is_minimal) return false;
    if (number(record, at(record, step, 3)) != (shown->is_centered ? 2 : 0)) return false;
    if (flag_at(record, step, 4) == shown->is_vertical) return false;
    const uint32_t count = bk_editor_selections(&slot->editor, selections, CURSORS_MAX);
    const uint32_t list = at(record, step, 6);
    const bool is_main = shown->what == BK_REVEAL_SELECTION;
    const bool is_all = shown->what == BK_REVEAL_CURSORS && count > 1;
    if (flag_at(record, step, 5) != (is_all || is_main)) return false;
    if (record->nodes[list].count != (is_all ? count : 1U)) return false;
    for (uint32_t index = 0; is_all && index < count; index += 1) {
        const bk_selection *one = &selections[index];
        if (!range_is(record, at(record, list, index), &slot->editor, bk_selection_first(one),
                bk_selection_last(one))) {
            return false;
        }
    }
    if (is_all) return true;
    bk_selection one = selections[0];
    if (shown->what == BK_REVEAL_TOP) one = cursor_most(count, true);
    if (shown->what == BK_REVEAL_BOTTOM) one = cursor_most(count, false);
    if (shown->what == BK_REVEAL_RANGE) one = shown->range;
    if (shown->what != BK_REVEAL_RANGE && !is_main) one.anchor = one.place;
    return range_is(record, at(record, list, 0), &slot->editor, bk_selection_first(&one),
        bk_selection_last(&one));
}

static void cursors_step(const json *record, uint32_t step) {
    editor_slot *slot = editor_of(record, step);
    slot->cursors = at(record, step, 2);
    cursors_check(record, slot);
}

// The record only says what changes, so before another step everything is as it said last.
static void same_check(const json *record) {
    for (uint32_t index = 0; index < MODELS_MAX && !self.has_failed; index += 1) {
        model *of = &self.models[index];
        if (of->document != NULL && !of->is_new) text_check(of);
    }
    for (uint32_t index = 0; index < EDITORS_MAX && !self.has_failed; index += 1) {
        editor_slot *slot = &self.editors[index];
        const bool is_on = slot->memory != NULL && slot->model->document != NULL;
        if (!is_on || slot->cursors == JSON_NONE) continue;
        bk_editor_follow(&slot->editor);
        cursors_check(record, slot);
    }
}

static void reveals_step(const json *record, uint32_t step) {
    editor_slot *slot = editor_of(record, step);
    // `restoreState` is a selection and then a call to show it, which are two calls of the app
    // here.
    if (slot->is_selected) slot->shown.what = BK_REVEAL_CURSORS;
    const bool is_right = reveal_is(record, step, slot);
    if (!is_right && !self.has_failed && getenv("BLINKY_REPLAY_SHOW") != NULL) {
        printf("shows %u, minimal %d, centered %d\n", (uint32_t)slot->shown.what,
            slot->shown.is_minimal, slot->shown.is_centered);
    }
    if (!is_right) fail("what is shown");
    slot->shown = (bk_reveal){.what = BK_REVEAL_NOTHING};
}

// Before another step: the last one showed nothing that Monaco did not.
static void reveals_end(void) {
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        editor_slot *slot = &self.editors[index];
        slot->is_selected = false;
        if (slot->shown.what != BK_REVEAL_NOTHING) fail("something is shown");
        slot->shown = (bk_reveal){.what = BK_REVEAL_NOTHING};
    }
}

static void dispose_step(const json *record, uint32_t step) {
    char name[8];
    name_read(record, at(record, step, 1), name);
    model *closed = model_named(name);
    if (closed != NULL) {
        // An edit that Monaco did not make shows only here when no event comes after it.
        text_check(closed);
        model_close(closed);
        return;
    }
    // A model that was disposed already, or an editor that was left without one: nothing to do.
    editor_slot *slot = editor_named(name);
    if (slot != NULL) editor_close(slot);
}

static void model_step(const json *record, uint32_t step) {
    model *opened = model_named("");
    TEST_CHECK(opened != NULL);
    name_read(record, at(record, step, 1), opened->name);
    opened->document = document_make("", 0, &opened->memory);
    opened->expected_bytes = 0;
    opened->is_new = true;
    opened->tab_size = 4;
    opened->indent_size = 4;
    opened->is_inserting_spaces = true;
    opened->language = language_named(record, at(record, step, 3));
    opened->has_tokens = false;
    opened->tokens_lines = JSON_NONE;
    opened->has_complete_now = false;
    opened->read_count = 0;
    opened->inserted_count = 0;
    const uint32_t options = json_item(record, step, 4);
    const uint32_t trimming = is_null(record, options)
                                  ? JSON_NONE
                                  : json_member(record, options, "trimAutoWhitespace");
    opened->is_trimming = trimming == JSON_NONE || record->nodes[trimming].kind == JSON_TRUE;
}

static void type_step(const json *record, uint32_t step) {
    editor_slot *slot = editor_of(record, step);
    static char text[TEXT_BYTES_MAX];
    const uint32_t text_bytes = json_text(record, at(record, step, 2), text, TEXT_BYTES_MAX);
    const bk_do command = {
        .kind = BK_DO_TYPE,
        .text = (const uint8_t *)text,
        .text_bytes = text_bytes,
        .is_keyboard = record->nodes[at(record, step, 3)].kind == JSON_TRUE,
    };
    play_do(&slot->editor, &command);
}

// `paste`: the text, whether it is a whole line, the text of each cursor, and whether it is a
// block.
static void paste_step(const json *record, uint32_t step) {
    static char text[TEXT_BYTES_MAX];
    static char texts_bytes[TEXT_BYTES_MAX];
    static bk_name texts[CURSORS_MAX];
    editor_slot *slot = editor_of(record, step);
    const uint32_t text_bytes = json_text(record, at(record, step, 2), text, TEXT_BYTES_MAX);
    TEST_CHECK(text_bytes < TEXT_BYTES_MAX);
    bk_do command = {
        .kind = BK_DO_PASTE,
        .text = (const uint8_t *)text,
        .text_bytes = text_bytes,
        .is_whole_line_text = record->nodes[at(record, step, 3)].kind == JSON_TRUE,
        .is_block = record->nodes[at(record, step, 5)].kind == JSON_TRUE,
        .is_keyboard = record->nodes[at(record, step, 6)].kind == JSON_TRUE,
    };
    const uint32_t list = at(record, step, 4);
    if (!is_null(record, list)) {
        uint32_t used = 0;
        items each = items_of(record, list);
        for (uint32_t item = items_next(record, &each); item != JSON_NONE;
            item = items_next(record, &each)) {
            TEST_CHECK(command.texts_count < CURSORS_MAX);
            const uint32_t bytes = json_text(
                record, item, &texts_bytes[used], TEXT_BYTES_MAX - used);
            TEST_CHECK(used + bytes < TEXT_BYTES_MAX);
            texts[command.texts_count] = (bk_name){
                .text = (const uint8_t *)&texts_bytes[used], .size = bytes};
            command.texts_count += 1;
            used += bytes;
        }
        command.texts = texts;
    }
    play_do(&slot->editor, &command);
}

// `updateOptions`. Of a model, the step `indentation` after it says what changed, and gives it
// to its editors.
static void options_step(const json *record, uint32_t step) {
    char name[8];
    name_read(record, at(record, step, 1), name);
    if (name[0] == 'm') return;
    editor_slot *slot = editor_of(record, step);
    bk_editor_settings settings = slot->editor.settings;
    editor_options_read(record, at(record, step, 2), &settings, slot->separators);
    bk_editor_settings_set(&slot->editor, &settings);
    wrap_options(record, at(record, step, 2), &slot->view);
}

// `ShiftCommand` that a test made: its own options, on the selection that it was given.
static void shift_step(const json *record, uint32_t step) {
    editor_slot *slot = editor_of(record, step);
    const uint32_t options = at(record, step, 3);
    const bk_editor_settings kept = slot->editor.settings;
    bk_editor_settings *settings = &slot->editor.settings;
    settings->tab_size = (uint32_t)number(record, json_member(record, options, "tabSize"));
    settings->indent_size = (uint32_t)number(record, json_member(record, options, "indentSize"));
    settings->is_inserting_spaces = flag_of(record, options, "insertSpaces");
    settings->is_using_tab_stops = flag_of(record, options, "useTabStops");
    const int64_t level = number(record, json_member(record, options, "autoIndent"));
    TEST_CHECK(level >= 0 && level <= (int64_t)BK_LEVEL_FULL);
    settings->auto_indent = level_of[level];
    const bk_selection selection = selection_read(record, &slot->editor, at(record, step, 4));
    (void)bk_editor_select(&slot->editor, &selection, 1);
    const bool is_less = record->nodes[at(record, step, 2)].kind == JSON_TRUE;
    const bk_do command = {.kind = is_less ? BK_DO_OUTDENT : BK_DO_INDENT};
    play_do(&slot->editor, &command);
    slot->editor.settings = kept;
}

// The command that a test made, on the selection that it was given, as `testCommand` runs it.
static void made_step(const json *record, uint32_t step) {
    editor_slot *slot = editor_of(record, step);
    const bk_editor_settings kept = slot->editor.settings;
    bk_do command;
    TEST_CHECK(made_read(record, step, &slot->editor.settings, &command));
    const uint32_t fields = at(record, step, 3);
    const bk_selection selection = selection_read(
        record, &slot->editor, json_member(record, fields, "selection"));
    // `SortLinesCommand` alone sorts nothing in fewer than two lines, where its action sorts the
    // whole text. With two or more, they are the same: what they write is the same, also when it
    // is the text as it was.
    const bk_spot last = bk_selection_last(&selection);
    const uint32_t end = last.column == 0 && last.line.at > 0 ? last.line.at - 1U : last.line.at;
    const bool is_sorting = bk_selection_first(&selection).line.at < end;
    (void)bk_editor_select(&slot->editor, &selection, 1);
    if (command.kind != BK_DO_SORT_LINES || is_sorting) play_do(&slot->editor, &command);
    slot->editor.settings = kept;
}

// `startComposition`, or `endComposition` and whether the keyboard ended it.
static void composing_step(const json *record, uint32_t step) {
    editor_slot *slot = editor_of(record, step);
    const bool is_start = record->nodes[at(record, step, 2)].kind == JSON_TRUE;
    const bk_do command = {
        .kind = is_start ? BK_DO_COMPOSE_START : BK_DO_COMPOSE_END,
        .is_keyboard = !is_start && record->nodes[at(record, step, 3)].kind == JSON_TRUE,
    };
    play_do(&slot->editor, &command);
}

// `compositionType`: the text, the units before and after that it takes, and where the cursor ends.
static void compose_step(const json *record, uint32_t step) {
    static char text[TEXT_BYTES_MAX];
    editor_slot *slot = editor_of(record, step);
    const uint32_t text_bytes = json_text(record, at(record, step, 2), text, TEXT_BYTES_MAX);
    TEST_CHECK(text_bytes < TEXT_BYTES_MAX);
    const bk_do command = {
        .kind = BK_DO_COMPOSE,
        .text = (const uint8_t *)text,
        .text_bytes = text_bytes,
        .units_before = (uint32_t)number(record, at(record, step, 3)),
        .units_after = (uint32_t)number(record, at(record, step, 4)),
        .units_moved = (int32_t)number(record, at(record, step, 5)),
    };
    play_do(&slot->editor, &command);
}

static void cut_step(const json *record, uint32_t step) {
    editor_slot *slot = editor_of(record, step);
    const bk_do command = {.kind = BK_DO_CUT};
    play_do(&slot->editor, &command);
}

// `model.undo()`: the editors of the model see it at their next call.
// `model.setValue`: a new text, without its undo, its anchors or the closed pairs of its editors,
// whose only cursor goes to the start. In Blinky that is a new document, and new editors with the
// same settings.
static void set_step(const json *record, uint32_t step) {
    static char text[TEXT_BYTES_MAX];
    char name[8];
    name_read(record, at(record, step, 1), name);
    model *of = model_named(name);
    TEST_CHECK(of != NULL);
    const uint32_t size = json_text(record, at(record, step, 2), text, TEXT_BYTES_MAX);
    TEST_CHECK(size <= TEXT_BYTES_MAX);
    bk_document *old = of->document;
    of->document = document_make(text, size, &of->memory);
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        editor_slot *slot = &self.editors[index];
        if (slot->name[0] == '\0' || slot->model != of) continue;
        const bk_editor_settings settings = slot->editor.settings;
        const bool has_focus = slot->editor.has_focus;
        const bool has_text_focus = slot->editor.has_text_focus;
        // Find keeps what it has; the session of occurrences ends, as the selections change.
        static char found[TEXT_BYTES_MAX];
        const bk_find find = slot->editor.find;
        if (find.text_bytes > 0) memcpy(found, find.text, find.text_bytes);
        bk_memory_allow(slot->memory, slot->memory_bytes);
        block_give(slot->memory, slot->memory_bytes);
        editor_open(slot, of, &settings);
        bk_editor_focus(&slot->editor, has_focus);
        bk_editor_text_focus(&slot->editor, has_text_focus);
        const bk_find_change change = {.fields = BK_FIND_ALL,
            .text = {.text = (const uint8_t *)found, .size = find.text_bytes},
            .is_revealed = find.is_revealed,
            .is_regex = find.is_regex,
            .is_whole_word = find.is_whole_word,
            .is_matching_case = find.is_matching_case};
        TEST_CHECK(bk_editor_find(&slot->editor, &change) == BK_OK);
    }
    TEST_CHECK(bk_document_destroy(old) == BK_OK);
}

// `setEOL`, without undo, and `pushEOL`, which joins the group of undo that is open, as it joins
// the element of Monaco.
static void newline_step(const json *record, uint32_t step) {
    char name[8];
    name_read(record, at(record, step, 1), name);
    model *of = model_named(name);
    TEST_CHECK(of != NULL);
    const bool is_pair = record->nodes[at(record, step, 2)].kind == JSON_TRUE;
    if (record->nodes[at(record, step, 3)].kind != JSON_TRUE) {
        end_of_line_set(of->document, is_pair);
        return;
    }
    bk_answer answer;
    const bool continues = bk_document_group_is_open(of->document);
    TEST_CHECK(bk_document_newline_set(of->document, is_pair, continues, &answer) == BK_OK);
}

// How the lines of a text end: a new one is made so, and later it has to be the same.
static void newline_is_step(const json *record, uint32_t step) {
    char name[8];
    name_read(record, at(record, step, 1), name);
    model *of = model_named(name);
    TEST_CHECK(of != NULL);
    const bool is_pair = record->nodes[at(record, step, 2)].kind == JSON_TRUE;
    if (of->is_new) {
        end_of_line_set(of->document, is_pair);
    } else if (of->document->newline_is_pair != is_pair) {
        fail("how lines end");
    }
}

static void model_undo_step(const json *record, uint32_t step, bool is_redo) {
    self.did = is_redo ? BK_DO_REDO : BK_DO_UNDO;
    char name[8];
    name_read(record, at(record, step, 1), name);
    model *of = model_named(name);
    TEST_CHECK(of != NULL);
    bk_answer answer;
    const bk_result result = is_redo ? bk_document_redo(of->document, &answer)
                                     : bk_document_undo(of->document, &answer);
    TEST_CHECK(result == BK_OK || result == BK_NOTHING_TO_DO);
    // The editors of Monaco hear of each change when it happens.
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        editor_slot *slot = &self.editors[index];
        if (slot->memory == NULL || slot->model != of) continue;
        bk_editor_follow(&slot->editor);
        if (slot->editor.is_restored) slot->shown.what = BK_REVEAL_CURSORS;
        slot->editor.is_restored = false;
        // Monaco does nothing when the whole group leaves the text as it is (`DIVERGENCES.md`).
        if (result != BK_OK || !text_is(of)) continue;
        slot->shown.what = BK_REVEAL_NOTHING;
        slot->cursors = JSON_NONE;
    }
}

// The tokens of one line, at `first`. Answers how many.
static uint32_t tokens_line_read(
    const json *record, model *of, uint32_t line, uint32_t list, uint32_t first) {
    uint32_t count = first;
    items tokens = items_of(record, list);
    for (uint32_t token = items_next(record, &tokens); token != JSON_NONE;
        token = items_next(record, &tokens)) {
        TEST_CHECK(count < TOKENS_MAX);
        const int64_t units = number(record, at(record, token, 0));
        const int64_t kind = number(record, at(record, token, 1));
        TEST_CHECK(kind >= 0 && kind <= (int64_t)BK_CODE_REGEX);
        of->tokens[count] = (bk_token){
            .start = spot_in(of->document, (int64_t)line + 1, units + 1).column,
            .language = language_named(record, at(record, token, 2)),
            .kind = (uint32_t)kind,
            .has_brackets = record->nodes[at(record, token, 3)].kind == JSON_TRUE,
        };
        count += 1;
    }
    return count - first;
}

// The arrays of a model, from its last `tokens` and the lines that the step read.
static void tokens_build(const json *record, model *of) {
    uint32_t count = 0;
    uint32_t line = 0;
    items lines = items_of(record, of->tokens_lines);
    for (uint32_t list = items_next(record, &lines); list != JSON_NONE;
        list = items_next(record, &lines)) {
        TEST_CHECK(line < TOKEN_LINES_MAX);
        uint32_t chosen = list;
        for (uint32_t index = 0; index < of->read_count; index += 1) {
            if (of->read_lines[index] == line) chosen = of->read_nodes[index];
        }
        of->line_first[line] = count;
        // A line that is too far to colour has no tokens: they are not ready.
        if (chosen != JSON_NONE) count += tokens_line_read(record, of, line, chosen, count);
        line += 1;
    }
    of->line_first[line] = count;
    of->lines_count = line;
}

// `tokens`: the lines of a model, each as [start, type, language, has brackets], in units of UTF-16
// of the text as it is now. `StandardTokenType` has the numbers of `bk_code_kind`.
static void tokens_step(const json *record, uint32_t step) {
    char name[8];
    name_read(record, at(record, step, 1), name);
    model *of = model_named(name);
    TEST_CHECK(of != NULL);
    of->tokens_lines = at(record, step, 2);
    of->is_complete = record->nodes[at(record, step, 3)].kind == JSON_TRUE;
    of->has_tokens = true;
    tokens_build(record, of);
}

// `complete`: whether the last line was right when the step that comes next asked.
static void complete_step(const json *record, uint32_t step) {
    char name[8];
    name_read(record, at(record, step, 1), name);
    model *of = model_named(name);
    TEST_CHECK(of != NULL && of->has_tokens);
    of->is_complete_now = record->nodes[at(record, step, 2)].kind == JSON_TRUE;
    of->has_complete_now = true;
}

// `line_tokens`: the tokens of a line as the step that comes next read them.
static void line_tokens_step(const json *record, uint32_t step) {
    char name[8];
    name_read(record, at(record, step, 1), name);
    model *of = model_named(name);
    TEST_CHECK(of != NULL && of->has_tokens);
    TEST_CHECK(of->read_count < READ_MAX);
    const int64_t line = number(record, at(record, step, 2));
    TEST_CHECK(line >= 1 && line <= (int64_t)of->lines_count);
    of->read_lines[of->read_count] = (uint32_t)(line - 1);
    of->read_nodes[of->read_count] = at(record, step, 3);
    of->read_count += 1;
    tokens_build(record, of);
}

// `far`: a line that the step that comes next would not colour, as `isCheapToTokenize` said.
static void far_step(const json *record, uint32_t step) {
    char name[8];
    name_read(record, at(record, step, 1), name);
    model *of = model_named(name);
    TEST_CHECK(of != NULL && of->has_tokens);
    TEST_CHECK(of->read_count < READ_MAX);
    const int64_t line = number(record, at(record, step, 2));
    TEST_CHECK(line >= 1 && line <= (int64_t)of->lines_count);
    of->read_lines[of->read_count] = (uint32_t)(line - 1);
    of->read_nodes[of->read_count] = JSON_NONE;
    of->read_count += 1;
    self.is_far = true;
    tokens_build(record, of);
}

// `inserted`: what `getTokenTypeIfInsertingCharacter` answered in the step that comes next.
static void inserted_step(const json *record, uint32_t step) {
    static char letter[8];
    char name[8];
    name_read(record, at(record, step, 1), name);
    model *of = model_named(name);
    TEST_CHECK(of != NULL);
    TEST_CHECK(of->inserted_count < INSERTED_MAX);
    const uint32_t size = json_text(record, at(record, step, 4), letter, sizeof(letter));
    TEST_CHECK(size > 0 && size < sizeof(letter));
    const bk_spot spot = spot_in(
        of->document, number(record, at(record, step, 2)), number(record, at(record, step, 3)));
    const int64_t kind = number(record, at(record, step, 5));
    TEST_CHECK(kind >= 0 && kind <= (int64_t)BK_CODE_REGEX);
    of->inserted[of->inserted_count] = (bk_tokens_inserted){
        .line = spot.line.at,
        .column = spot.column,
        .letter = bk_utf8_point((const uint8_t *)letter),
        .kind = (uint32_t)kind,
    };
    of->inserted_count += 1;
}

// Before a step that acts, the tokens are those of the text as it is: Monaco records them only
// when they change. Each editor reads the ones of its model.
static void tokens_give(void) {
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) {
        editor_slot *slot = &self.editors[index];
        if (slot->name[0] == '\0') continue;
        const model *of = slot->model;
        if (!of->has_tokens) {
            slot->editor.tokens = (bk_tokens){.source = BK_TOKENS_NONE};
            continue;
        }
        slot->editor.tokens = (bk_tokens){
            .source = BK_TOKENS_GIVEN,
            .version = of->document->version,
            .tokens = of->tokens,
            .line_first = of->line_first,
            .lines_count = of->lines_count,
            .inserted = of->inserted,
            .inserted_count = of->inserted_count,
            .is_complete = of->has_complete_now ? of->is_complete_now : of->is_complete,
        };
    }
}

// `change` of the state of find, as the app does it: the fields that the test gives.
static void find_step(const json *record, uint32_t step) {
    static char text[TEXT_BYTES_MAX];
    editor_slot *slot = editor_of(record, step);
    const uint32_t given = at(record, step, 2);
    bk_find_change change = {.fields = 0};
    const uint32_t searched = json_member(record, given, "searchString");
    if (searched != JSON_NONE) {
        const uint32_t size = json_text(record, searched, text, TEXT_BYTES_MAX);
        TEST_CHECK(size <= TEXT_BYTES_MAX);
        change.fields |= BK_FIND_TEXT;
        change.text = (bk_name){.text = (const uint8_t *)text, .size = size};
    }
    static const char *const names[] = {"isRevealed", "isRegex", "wholeWord", "matchCase"};
    static const uint32_t fields[] = {
        BK_FIND_REVEALED, BK_FIND_REGEX, BK_FIND_WHOLE_WORD, BK_FIND_MATCHING_CASE};
    bool *values[] = {
        &change.is_revealed, &change.is_regex, &change.is_whole_word, &change.is_matching_case};
    for (uint32_t index = 0; index < 4U; index += 1) {
        if (json_member(record, given, names[index]) == JSON_NONE) continue;
        change.fields |= fields[index];
        *values[index] = flag_of(record, given, names[index]);
    }
    TEST_CHECK(bk_editor_find(&slot->editor, &change) == BK_OK);
}

// What find has after a step: its text, whether it is revealed, its options as they are and as
// they look, and how many times a command asked it to show them.
static void find_is_step(const json *record, uint32_t step) {
    static char text[TEXT_BYTES_MAX];
    editor_slot *slot = editor_of(record, step);
    const bk_find *find = &slot->editor.find;
    const uint32_t size = json_text(record, at(record, step, 2), text, TEXT_BYTES_MAX);
    // `CommonFindController` loads from its storage what the find of the last test saved: that is
    // the app's, which gives it to the editor.
    if (slot->is_find_loading) {
        slot->is_find_loading = false;
        const bk_find_change change = {.fields = BK_FIND_ALL,
            .text = {.text = (const uint8_t *)text, .size = size},
            .is_revealed = flag_at(record, step, 3),
            .is_regex = flag_at(record, step, 4),
            .is_whole_word = flag_at(record, step, 5),
            .is_matching_case = flag_at(record, step, 6)};
        TEST_CHECK(bk_editor_find(&slot->editor, &change) == BK_OK);
    }
    const bool is_text = size == find->text_bytes && memcmp(text, find->text, size) == 0;
    const bool is_options = flag_at(record, step, 3) == find->is_revealed &&
                            flag_at(record, step, 4) == find->is_regex &&
                            flag_at(record, step, 5) == find->is_whole_word &&
                            flag_at(record, step, 6) == find->is_matching_case &&
                            flag_at(record, step, 7) == bk_find_is_regex(find) &&
                            flag_at(record, step, 8) == bk_find_is_whole_word(find) &&
                            flag_at(record, step, 9) == bk_find_is_matching_case(find);
    if (!is_text) fail("the text of find");
    if (!is_options) fail("the options of find");
    if ((uint32_t)number(record, at(record, step, 10)) != slot->highlights) {
        fail("how many times find showed its options");
    }
}

// `setHasTextFocus` of the test editor, and `setHasFocus` of the view model, which fires the events
// of focus. The tests give them apart.
static void focus_step(const json *record, uint32_t step, bool is_text) {
    editor_slot *slot = editor_of(record, step);
    const bool has_focus = flag_at(record, step, 2);
    if (is_text) {
        bk_editor_text_focus(&slot->editor, has_focus);
    } else {
        bk_editor_focus(&slot->editor, has_focus);
    }
}

// The template or the edits of a snippet, and its options.
static bk_snippet_insert insert_read(
    const json *record, uint32_t step, const bk_editor *editor, bk_snippet_values *values) {
    static char texts[TEXT_BYTES_MAX];
    static bk_snippet_edit edits[EDITS_MAX];
    static char clipboard[TEXT_BYTES_MAX];
    const uint32_t what = at(record, step, 3);
    bk_snippet_insert insert = {
        .units_before = (uint32_t)number(record, at(record, step, 4)),
        .units_after = (uint32_t)number(record, at(record, step, 5)),
        .is_keeping_blanks = !flag_at(record, step, 6),
        .is_joined_to_last = !flag_at(record, step, 7),
        .is_joined_to_next = !flag_at(record, step, 8),
        .values = values,
    };
    const uint32_t copied = at(record, step, 9);
    if (!is_null(record, copied)) {
        const uint32_t size = json_text(record, copied, clipboard, TEXT_BYTES_MAX);
        values->clipboard = (bk_name){.text = (const uint8_t *)clipboard, .size = size};
    }
    if (record->nodes[what].kind == JSON_STRING) {
        const uint32_t size = json_text(record, what, texts, TEXT_BYTES_MAX);
        TEST_CHECK(size < TEXT_BYTES_MAX);
        insert.text = (bk_name){.text = (const uint8_t *)texts, .size = size};
        return insert;
    }
    insert.edits = edits;
    uint32_t used = 0;
    items each = items_of(record, what);
    for (uint32_t item = items_next(record, &each); item != JSON_NONE;
        item = items_next(record, &each)) {
        TEST_CHECK(insert.edits_count < EDITS_MAX);
        const uint32_t size = json_text(
            record, at(record, item, 4), &texts[used], TEXT_BYTES_MAX - used);
        TEST_CHECK(used + size < TEXT_BYTES_MAX);
        bk_snippet_edit *edit = &edits[insert.edits_count];
        *edit = (bk_snippet_edit){.range = selection_read(record, editor, item),
            .text = {.text = (const uint8_t *)&texts[used], .size = size}};
        const uint32_t keeps = at(record, item, 5);
        if (!is_null(record, keeps)) {
            edit->blanks = flag_at(record, item, 5) ? BK_BLANKS_KEPT : BK_BLANKS_ADJUSTED;
        }
        insert.edits_count += 1;
        used += size;
    }
    return insert;
}

// A call of `SnippetController2`.
static void snippet_step(const json *record, uint32_t step) {
    char name[8];
    name_read(record, at(record, step, 1), name);
    editor_slot *slot = editor_named(name);
    const uint32_t what = at(record, step, 2);
    // The tests end their model before their controller.
    if (slot == NULL || slot->model->document == NULL) return;
    if (json_is_text(record, what, "dispose")) {
        bk_snippets_end(&slot->editor);
        return;
    }
    // `cancel(true)` leaves the first selection also without a snippet, which its key does not do.
    if (json_is_text(record, what, "cancel") && flag_at(record, step, 3) &&
        !bk_snippets_state(&slot->editor).is_open) {
        (void)bk_editor_selections(&slot->editor, selections, CURSORS_MAX);
        (void)bk_editor_select(&slot->editor, selections, 1);
        return;
    }
    if (json_is_text(record, what, "cancel") && !flag_at(record, step, 3)) {
        bk_snippets_end(&slot->editor);
        return;
    }
    static const char *const names[] = {"next", "prev", "finish", "cancel"};
    static const bk_do_kind kinds[] = {
        BK_DO_SNIPPET_NEXT, BK_DO_SNIPPET_PREVIOUS, BK_DO_SNIPPET_FINISH, BK_DO_SNIPPET_LEAVE};
    bk_do command = {.kind = BK_DO_SNIPPET};
    bk_snippet_values values = {.has_time = false};
    bk_snippet_insert insert = {.values = &values};
    for (uint32_t index = 0; index < 4U; index += 1) {
        if (json_is_text(record, what, names[index])) command.kind = kinds[index];
    }
    if (command.kind == BK_DO_SNIPPET) {
        insert = insert_read(record, step, &slot->editor, &values);
        command.snippet = &insert;
    }
    play_do(&slot->editor, &command);
}

// A call of a `SnippetSession` without its controller, which would end it. The cursors are followed
// as after a command.
static void session_step(const json *record, uint32_t step) {
    const uint32_t what = at(record, step, 2);
    if (json_is_text(record, what, "dispose")) {
        char name[8];
        name_read(record, at(record, step, 1), name);
        editor_slot *ended = editor_named(name); // The editor may have gone first.
        if (ended != NULL) bk_snippet_session_end(&ended->editor);
        return;
    }
    bk_editor *editor = &editor_of(record, step)->editor;
    bk_editor_follow(editor);
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens, .document = editor->document};
    bk_snippet_values values = {.has_time = false};
    bk_done done = {.result = BK_OK};
    bool is_in = true;
    if (json_is_text(record, what, "insert") || json_is_text(record, what, "merge")) {
        bk_snippet_insert insert = insert_read(record, step, editor, &values);
        insert.is_joined_to_last = true; // The undo stops are of the controller.
        insert.is_joined_to_next = true;
        if (json_is_text(record, what, "insert")) {
            bk_snippet_session_end(editor);
            done = bk_snippet_session_start(editor, &insert, &is_in);
        } else {
            done = bk_snippet_session_merge(editor, &insert, &is_in);
        }
    } else {
        done = bk_snippet_session_move(editor, json_is_text(record, what, "next"));
    }
    if (done.result != BK_OK || !is_in) fail("a session that could not go on");
    self.last = done.result;
    editor_of(record, step)->shown = done.reveal;
    bk_editor_settle(editor);
}

// The choice of the active place: its options and its range, or null.
static void choice_check(const json *record, uint32_t node, const bk_editor *editor,
    uint32_t choice, bk_snippet_range range) {
    static char text[TEXT_BYTES_MAX];
    if (is_null(record, node) != (choice == BK_MARKER_NONE)) {
        fail("whether there is a choice");
        return;
    }
    if (choice == BK_MARKER_NONE) return;
    const bk_snippet_room *room = &editor->snippets.room;
    const uint32_t options = at(record, node, 0);
    bool is_same = room->markers[choice].count == record->nodes[options].count;
    uint32_t cell = room->markers[choice].first;
    items each = items_of(record, options);
    for (uint32_t item = items_next(record, &each); is_same && item != JSON_NONE;
        item = items_next(record, &each)) {
        const uint32_t size = json_text(record, item, text, TEXT_BYTES_MAX);
        const bk_name option = bk_slice_name(room, room->markers[room->cells[cell].marker].text);
        is_same = option.size == size && memcmp(option.text, text, size) == 0;
        cell = room->cells[cell].next;
    }
    if (!is_same) fail("the options of the choice");
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_selection expected = selection_read(record, editor, at(record, node, 1));
    if (bk_spot_byte(&reader, expected.anchor) != range.start ||
        bk_spot_byte(&reader, expected.place) != range.end) {
        fail("the range of the choice");
    }
}

// The context keys of the controller.
static void snippet_is_step(const json *record, uint32_t step) {
    editor_slot *slot = editor_of(record, step);
    bk_editor_follow(&slot->editor);
    const bk_snippet_state state = bk_snippets_state(&slot->editor);
    if (flag_at(record, step, 2) != state.is_open) fail("whether there is a snippet");
    if (flag_at(record, step, 3) != state.has_previous) fail("whether there is a place before");
    if (flag_at(record, step, 4) != state.has_next) fail("whether there is a place after");
    choice_check(record, at(record, step, 5), &slot->editor, state.choice, state.choice_range);
}

// What a session says of itself.
static void session_is_step(const json *record, uint32_t step) {
    editor_slot *slot = editor_of(record, step);
    const bk_snippets *snippets = &slot->editor.snippets;
    if (snippets->ones_count == 0) {
        fail("a session that is not here");
        return;
    }
    const bool has_places = bk_snippet_session_has_places(snippets);
    if (flag_at(record, step, 2) != has_places) fail("whether the snippet has places");
    if (flag_at(record, step, 3) != bk_snippet_session_is_first(snippets)) fail("the first place");
    if (flag_at(record, step, 4) != bk_snippet_session_is_last(snippets)) fail("the last place");
    if (flag_at(record, step, 5) != bk_snippet_session_is_within(&slot->editor)) {
        fail("whether the selections are in the places");
    }
    const uint32_t choice = bk_snippet_session_choice(snippets);
    bk_snippet_range range = {.start = 0, .end = 0};
    if (choice != BK_MARKER_NONE) {
        range = bk_snippet_stop_range(
            slot->editor.document, &snippets->stops[snippets->ones[0].active_from]);
    }
    choice_check(record, at(record, step, 6), &slot->editor, choice, range);
}

static void find_act(const json *record, uint32_t step, uint32_t kind) {
    if (json_is_text(record, kind, "find")) {
        find_step(record, step);
    } else if (json_is_text(record, kind, "find_is")) {
        find_is_step(record, step);
    } else if (json_is_text(record, kind, "text_focus") || json_is_text(record, kind, "focus")) {
        focus_step(record, step, json_is_text(record, kind, "text_focus"));
    } else if (json_is_text(record, kind, "contribute")) {
        editor_slot *slot = editor_of(record, step);
        slot->is_find_loading = json_is_text(
            record, at(record, step, 2), "editor.contrib.findController");
    } else if (json_is_text(record, kind, "snippet")) {
        snippet_step(record, step);
    } else if (json_is_text(record, kind, "session")) {
        session_step(record, step);
    } else if (json_is_text(record, kind, "snippet_is")) {
        snippet_is_step(record, step);
    } else if (json_is_text(record, kind, "session_is")) {
        session_is_step(record, step);
    }
}

static void step_act(const json *record, uint32_t step, uint32_t kind) {
    const bool is_text = json_is_text(record, kind, "text");
    const bool is_newline = json_is_text(record, kind, "newline_is");
    if (!is_text && !is_newline && !json_is_text(record, kind, "indentation")) {
        for (uint32_t index = 0; index < MODELS_MAX; index += 1) self.models[index].is_new = false;
    }
    if (is_text) {
        text_step(record, step);
    } else if (is_newline) {
        newline_is_step(record, step);
    } else if (json_is_text(record, kind, "indentation")) {
        indentation_step(record, step);
    } else if (json_is_text(record, kind, "model")) {
        model_step(record, step);
    } else if (json_is_text(record, kind, "editor")) {
        editor_step(record, step);
    } else if (json_is_text(record, kind, "command")) {
        editor_slot *slot = editor_of(record, step);
        bk_do command;
        TEST_CHECK(command_read(record, step, &slot->editor, &command));
        play_do(&slot->editor, &command);
    } else if (json_is_text(record, kind, "hide")) {
        hide_step(record, step);
    } else if (json_is_text(record, kind, "screen")) {
        screen_step(record, step);
    } else if (json_is_text(record, kind, "hints")) {
        hints_step(record, step);
    } else if (json_is_text(record, kind, "input_mode")) {
        input_mode_step(record, step);
    } else if (json_is_text(record, kind, "type")) {
        type_step(record, step);
    } else if (json_is_text(record, kind, "paste")) {
        paste_step(record, step);
    } else if (json_is_text(record, kind, "cut")) {
        cut_step(record, step);
    } else if (json_is_text(record, kind, "options")) {
        options_step(record, step);
    } else if (json_is_text(record, kind, "shift")) {
        shift_step(record, step);
    } else if (json_is_text(record, kind, "made")) {
        made_step(record, step);
    } else if (json_is_text(record, kind, "threw")) {
        // Monaco threw, as for edits that overlap, and changed nothing; the step after says so.
        if (self.last != BK_INVALID) fail("a command that Monaco refused");
    } else if (json_is_text(record, kind, "composing")) {
        composing_step(record, step);
    } else if (json_is_text(record, kind, "compose")) {
        compose_step(record, step);
    } else if (json_is_text(record, kind, "undo") || json_is_text(record, kind, "redo")) {
        model_undo_step(record, step, json_is_text(record, kind, "redo"));
    } else if (json_is_text(record, kind, "select")) {
        select_step(record, step);
    } else if (json_is_text(record, kind, "model_edits")) {
        model_edits_step(record, step);
    } else if (json_is_text(record, kind, "edits")) {
        edits_step(record, step);
    } else if (json_is_text(record, kind, "set")) {
        set_step(record, step);
    } else if (json_is_text(record, kind, "newline")) {
        newline_step(record, step);
    } else if (json_is_text(record, kind, "cursors")) {
        cursors_step(record, step);
    } else if (json_is_text(record, kind, "dispose")) {
        dispose_step(record, step);
    } else if (json_is_text(record, kind, "language_is")) {
        language_is_step(record, step);
    } else {
        find_act(record, step, kind);
    }
}

// With BLINKY_REPLAY_TRACE: the cursors of each editor after a step, and what it keeps.
static void step_trace(void) {
    for (uint32_t at = 0; at < EDITORS_MAX; at += 1) {
        editor_slot *slot = &self.editors[at];
        if (slot->memory == NULL) continue;
        bk_editor *editor = &slot->editor;
        const uint32_t count = bk_editor_selections(editor, selections, CURSORS_MAX);
        printf("  after %u, %s, snippets %u, closed %u:", self.step, slot->name,
            editor->snippets.ones_count, editor->closed.count);
        for (uint32_t index = 0; index < count; index += 1) {
            int64_t got[4];
            spot_write(editor, selections[index].anchor, &got[0], &got[1]);
            spot_write(editor, selections[index].place, &got[2], &got[3]);
            printf(" [%lld, %lld, %lld, %lld]", (long long)got[0], (long long)got[1],
                (long long)got[2], (long long)got[3]);
        }
        printf("\n");
        (void)fflush(stdout); // What was played stays when a check stops it.
    }
}

static void step_play(const json *record, uint32_t step) {
    const uint32_t kind = at(record, step, 0);
    const bool is_state = step_is_state(record, kind);
    if (!is_state) reveals_end();
    if (!is_state) same_check(record);
    if (!is_state) tokens_give();
    for (uint32_t index = 0; index < EDITORS_MAX && !is_state; index += 1) {
        editor_slot *slot = &self.editors[index];
        if (slot->view.is_open) replay_view_follow(&slot->view, &slot->editor);
    }
    if (json_is_text(record, kind, "tokens")) tokens_step(record, step);
    if (json_is_text(record, kind, "line_tokens")) line_tokens_step(record, step);
    if (json_is_text(record, kind, "complete")) complete_step(record, step);
    if (json_is_text(record, kind, "far")) far_step(record, step);
    if (json_is_text(record, kind, "inserted")) inserted_step(record, step);
    if (json_is_text(record, kind, "reveals")) reveals_step(record, step);
    step_act(record, step, kind);
    if (getenv("BLINKY_REPLAY_TRACE") != NULL) step_trace();
    // The answers and the lines read were for that step.
    if (!is_state) self.is_far = false;
    for (uint32_t index = 0; index < MODELS_MAX && !is_state; index += 1) {
        model *of = &self.models[index];
        of->inserted_count = 0;
        of->has_complete_now = false;
        if (of->read_count == 0) continue;
        of->read_count = 0;
        tokens_build(record, of);
    }
}

// ------------------------------------------------------------------------------------------ Files

// Several programs may play the file, each one a part of it: with BLINKY_REPLAY_PART as `1/4`, the
// tests 1, 5, 9...
typedef struct replay_part {
    uint32_t first;
    uint32_t parts;
} replay_part;

static replay_part part_read(void) {
    const char *written = getenv("BLINKY_REPLAY_PART");
    if (written == NULL) return (replay_part){.first = 0, .parts = 1};
    TEST_CHECK(strlen(written) == 3);
    TEST_CHECK(written[1] == '/');
    const replay_part part = {
        .first = (uint32_t)(written[0] - '0'), .parts = (uint32_t)(written[2] - '0')};
    TEST_CHECK(part.parts > 0 && part.parts < 10);
    TEST_CHECK(part.first < part.parts);
    return part;
}

typedef struct totals {
    uint32_t lines; // Of the file, also the ones of other parts.
    uint32_t tests;
    uint32_t played;
    uint32_t failed;
    uint32_t declared; // Of `is_declared`.
} totals;

// What happened with each test, a line each: its file, its title and `played`, `failed` or why it
// was not played. `oracle/ledger.mjs` reads it from `parity/recorded/cursor-states.tsv`, which
// has to be the same.
#define RECORDED TEST_PARITY_FOLDER "/recorded/cursor.jsonl"
static char states[1U << 20U];
static uint32_t states_bytes;

static void state_add(const json *record, const char *title, const char *state) {
    char file[128];
    const uint32_t size = json_text(record, json_member(record, 0, "file"), file, 127);
    file[size < 127U ? size : 127U] = '\0';
    const int written = snprintf(
        &states[states_bytes], sizeof(states) - states_bytes, "%s\t%s\t%s\n", file, title, state);
    TEST_CHECK(written > 0);
    TEST_CHECK((uint32_t)written < sizeof(states) - states_bytes);
    states_bytes += (uint32_t)written;
}

static void test_play(const json *record, totals *counts, bool is_recorded) {
    static char title[256];
    const uint32_t size = json_text(record, json_member(record, 0, "title"), title, 255);
    title[size < 255 ? size : 255] = '\0';
    const uint32_t steps = json_member(record, 0, "steps");
    counts->tests += 1;
    if (!test_known(record, steps)) {
        state_add(record, title, reason_last);
        return;
    }
    self.title = title;
    self.has_failed = false;
    self.difference = is_recorded ? difference_of(title) : NULL;
    self.is_recorded = is_recorded;
    self.is_on_purpose = false;
    self.did = BK_DO_TYPE;
    self.had_many = false;
    self.had_shared = false;
    self.is_unsupported = false;
    self.is_by_rows = false;
    is_overtyping = false;
    self.step = 0;
    languages_open(record, steps);
    items each = items_of(record, steps);
    for (uint32_t step = items_next(record, &each); step != JSON_NONE;
        step = items_next(record, &each)) {
        step_play(record, step);
        self.step += 1;
    }
    reveals_end();
    same_check(record);
    for (uint32_t index = 0; index < EDITORS_MAX; index += 1) editor_close(&self.editors[index]);
    for (uint32_t index = 0; index < MODELS_MAX; index += 1) model_close(&self.models[index]);
    languages_close();
    if (self.is_unsupported) {
        state_add(record, title, "unsupported: the regular expressions of find (5a)");
        return;
    }
    counts->played += 1;
    if (self.has_failed && self.is_on_purpose) {
        counts->declared += 1;
        return;
    }
    if (self.has_failed && is_expected(self.failed_step)) {
        state_add(record, title, "different: docs/DIVERGENCES.md");
        return;
    }
    if (self.difference != NULL) fail("it was different on purpose, and now it is not");
    if (self.has_failed) counts->failed += 1;
    state_add(record, title,
        self.has_failed   ? "failed"
        : self.is_by_rows ? "played by rows"
                          : "played");
}

// With BLINKY_REPLAY_STATES, the states go to that file. Without it, the ones of the recorded
// tests have to be the ones that were written.
static bool states_check(const char *path, replay_part part, uint32_t lines) {
    const char *written = getenv("BLINKY_REPLAY_STATES");
    if (written != NULL) {
        FILE *file = fopen(written, "w");
        TEST_CHECK(file != NULL);
        TEST_CHECK(fwrite(states, 1, states_bytes, file) == states_bytes);
        TEST_CHECK(fclose(file) == 0);
        return true;
    }
    if (strcmp(path, RECORDED) != 0) return true;
    FILE *file = fopen(TEST_PARITY_FOLDER "/recorded/cursor-states.tsv", "r");
    TEST_CHECK(file != NULL);
    static char kept[1024];
    uint32_t kept_lines = 0;
    uint32_t same_bytes = 0;
    bool is_same = true;
    while (fgets(kept, sizeof(kept), file) != NULL) {
        const uint32_t size = (uint32_t)strlen(kept);
        TEST_CHECK(kept[size - 1U] == '\n');
        const bool is_mine = kept_lines % part.parts == part.first;
        kept_lines += 1;
        if (!is_mine) continue;
        is_same = is_same && size <= states_bytes - same_bytes &&
                  memcmp(kept, &states[same_bytes], size) == 0;
        if (is_same) same_bytes += size;
    }
    TEST_CHECK(fclose(file) == 0);
    if (is_same && same_bytes == states_bytes && kept_lines == lines) return true;
    printf("parity/recorded/cursor-states.tsv is not what was played: write it again with "
           "BLINKY_REPLAY_STATES\n");
    return false;
}

static totals file_play(const char *path, replay_part part) {
    FILE *file = fopen(path, "r");
    TEST_CHECK(file != NULL);
    totals counts = {0};
    while (fgets(record_text, sizeof(record_text), file) != NULL) {
        const bool is_mine = counts.lines % part.parts == part.first;
        counts.lines += 1;
        if (!is_mine) continue;
        json record = {.text = record_text,
            .text_bytes = (uint32_t)strlen(record_text),
            .nodes = nodes,
            .nodes_max = NODES_MAX};
        TEST_CHECK(json_parse(&record));
        self.record = record;
        test_play(&record, &counts, strcmp(path, RECORDED) == 0);
    }
    TEST_CHECK(fclose(file) == 0);
    return counts;
}

static void reasons_print(void) {
    for (uint32_t index = 0; index < reasons_count; index += 1) {
        printf("  %4u  %s\n", reasons[index].tests, reasons[index].text);
    }
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : RECORDED;
    for (uint32_t index = 0; index < MODELS_MAX; index += 1)
        self.models[index] = (model){.name = ""};
    // Another recording comes with its own languages.
    const char *languages = getenv("BLINKY_REPLAY_LANGUAGES");
    grammars_load(
        languages != NULL ? languages : TEST_PARITY_FOLDER "/recorded/cursor-languages.jsonl");
    waits.is_on = getenv("BLINKY_REPLAY_WAITING") != NULL;
    const replay_part part = part_read();
    const totals counts = file_play(path, part);
    for (uint32_t index = 0; index < spare.count; index += 1) {
        bk_memory_allow(spare.blocks[index], spare.bytes[index]);
        free(spare.blocks[index]);
    }
    spare.count = 0;
    printf("%u tests, %u played, %u failed\n", counts.tests, counts.played, counts.failed);
    if (counts.declared > 0) printf("%u as docs/DIVERGENCES.md says\n", counts.declared);
    TEST_CHECK(counts.declared * 10U <= counts.played);
    if (waits.is_on) printf("%u waits for tokens\n", waits.waits);
    TEST_CHECK(!waits.is_on || waits.waits > 0);
    if (argc > 2) reasons_print();
    const bool are_states_kept = states_check(path, part, counts.lines);
    return counts.failed == 0 && are_states_kept ? EXIT_SUCCESS : EXIT_FAILURE;
}
