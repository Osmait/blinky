// What the files that play the tests of Monaco about the cursor share. `cursor_replay.c` says what
// they do.
#pragma once

#include "base/result.h"
#include "blinky.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/reveals.h"
#include "edit/tokens.h"
#include "json.h"
#include "parity/grammar_record.h"
#include "parity/replay_view.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "text/app.h"
#include "text/document.h"
#include "text/marks.h"
#include "view/projection.h"
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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
    uint32_t failed_step; // The first one.
    bool is_recorded;     // Of the file whose differences are in `tests/known/cursor.txt`.
    bk_do_kind did;       // The last command, and whether it had many cursors.
    bool had_many;
    bool had_shared;     // Two of them had a part of the same line.
    bool has_put_back;   // Undo took a snippet out of another one, which Monaco forgets.
    bool is_on_purpose;  // The first one that failed is one that `is_declared` knows.
    bool is_unsupported; // A command needs what a later phase brings.
    bool is_by_rows;     // Its rows are not just its lines, or it says what the screen has.
    bool is_far;         // The step that comes next has a line that Monaco would not colour.
    bk_result last;      // What the last command answered.
    model models[MODELS_MAX];
    editor_slot editors[EDITORS_MAX];
} play;

// Goes over the items of an array without starting from its first one each time.
typedef struct items {
    uint32_t node;
    uint32_t left;
} items;

// The tokens that a command has asked for, when they come one line at a time (G2.5).
typedef struct waiting {
    bool is_on;
    uint32_t asked; // Of every test.
    bool is_shown[TOKEN_LINES_MAX];
    bk_token tokens[TOKENS_MAX];
    uint32_t line_first[TOKEN_LINES_MAX + 1U];
    bk_tokens_inserted inserted[INSERTED_MAX];
    uint32_t inserted_count;
} waiting;

// The models and the editors of a test of Monaco that is played, and how a record is read.
extern char play_record_text[RECORD_BYTES_MAX];
extern json_node play_nodes[NODES_MAX];
extern play playing;
extern reason play_reasons[REASONS_MAX];
extern uint32_t play_reasons_count;
extern bk_selection play_selections[CURSORS_MAX];
extern blk_grammar play_grammars[GRAMMAR_RECORDS];
extern char play_grammar_names[GRAMMAR_RECORDS][64];
extern uint32_t play_grammars_count;
items play_items_of(const json *record, uint32_t array);
uint32_t play_items_next(const json *record, items *each);
uint32_t play_at(const json *record, uint32_t array, uint32_t index);
int64_t play_number(const json *record, uint32_t node);
bool play_is_null(const json *record, uint32_t node);
void play_fail(const char *what);
extern waiting play_waits;
// A command of a step: Monaco had every token that it needed, so it never needs more here. A line
// that Monaco would not colour is one that the app does not colour either: the command goes
// without it.
void play_do(bk_editor *editor, const bk_do *command);
// After an undo, with the snippets that were inside of another one before it.
void play_put_back_look(const bk_editor *editor, uint32_t inside);
model *play_model_named(const char *name);
editor_slot *play_editor_named(const char *name);
void play_name_read(const json *record, uint32_t node, char *name);
void play_block_give(void *block, uint64_t bytes);
// The ones that nobody took again go back to the system.
void play_blocks_free(void);
blk_allocator play_replay_allocator(app_memory *memory);
bk_document *play_document_make(const char *text, uint32_t text_bytes, app_memory *memory);
void play_model_close(model *closed);
void play_editor_close(editor_slot *closed);
bk_editor_settings play_settings_of(const model *of);
void play_editor_open(editor_slot *slot, model *of, const bk_editor_settings *settings);
// Monaco: `TextModel.validatePosition`, from one and in units of UTF-16.
bk_spot play_spot_in(bk_document *document, int64_t line, int64_t column);
bk_spot play_spot_of(const bk_editor *editor, int64_t line, int64_t column);
bk_spot play_spot_read(const json *record, const bk_editor *editor, uint32_t node);
void play_spot_write(const bk_editor *editor, bk_spot spot, int64_t *line, int64_t *column);

// The names of the commands of Monaco, and which steps are known here.
bool play_flag_of(const json *record, uint32_t object, const char *key);
bool play_flag_at(const json *record, uint32_t step, uint32_t index);
// The command of a step, or false if it is not here yet.
bk_selection play_selection_read(const json *record, const bk_editor *editor, uint32_t node);
bool play_command_read(const json *record, uint32_t step, const bk_editor *editor, bk_do *command);
// Why the last test that was not played was not.
extern char play_reason_last[64];
// `EditorAutoIndentStrategy`, in its order.
extern const bk_indent_level play_level_of[];
// A command that a test of a contribution made by hand, as the command of an action on its
// selection, or false if it is not here yet. `autoIndent` of `MoveLinesCommand` goes to the
// settings.
bool play_made_read(
    const json *record, uint32_t step, bk_editor_settings *settings, bk_do *command);
// The steps that say what Monaco has, and do nothing.
bool play_step_is_state(const json *record, uint32_t kind);
// Whether every step of the test can be played here.
bool play_test_known(const json *record, uint32_t steps);

// The steps about models: their text, how its lines end, their languages and their tokens.
void play_grammars_load(const char *path);
// The languages that the steps `language` of a test register, in their order.
void play_languages_open(const json *record, uint32_t steps);
void play_languages_close(void);
void play_language_is_step(const json *record, uint32_t step);
void play_text_check(const model *of);
void play_text_step(const json *record, uint32_t step);
void play_indentation_step(const json *record, uint32_t step);
void play_model_step(const json *record, uint32_t step);
// `model.undo()`: the editors of the model see it at their next call.
// `model.setValue`: a new text, without its undo, its anchors or the closed pairs of its editors,
// whose only cursor goes to the start. In Blinky that is a new document, and new editors with the
// same settings.
void play_set_step(const json *record, uint32_t step);
// `setEOL`, without undo, and `pushEOL`, which joins the group of undo that is open, as it joins
// the element of Monaco.
void play_newline_step(const json *record, uint32_t step);
// How the lines of a text end: a new one is made so, and later it has to be the same.
void play_newline_is_step(const json *record, uint32_t step);
void play_model_undo_step(const json *record, uint32_t step, bool is_redo);
// The arrays of a model, from its last `tokens` and the lines that the step read.
void play_tokens_build(const json *record, model *of);
// `tokens`: the lines of a model, each as [start, type, language, has brackets], in units of UTF-16
// of the text as it is now. `StandardTokenType` has the numbers of `bk_code_kind`.
void play_tokens_step(const json *record, uint32_t step);
// `complete`: whether the last line was right when the step that comes next asked.
void play_complete_step(const json *record, uint32_t step);
// `line_tokens`: the tokens of a line as the step that comes next read them.
void play_line_tokens_step(const json *record, uint32_t step);
// `far`: a line that the step that comes next would not colour, as `isCheapToTokenize` said.
void play_far_step(const json *record, uint32_t step);
// `inserted`: what `getTokenTypeIfInsertingCharacter` answered in the step that comes next.
void play_inserted_step(const json *record, uint32_t step);
// Before a step that acts, the tokens are those of the text as it is: Monaco records them only
// when they change. Each editor reads the ones of its model.
void play_tokens_give(void);

// The steps about editors: their options, what they show, and where their cursors have to be.
// The input mode of Monaco is the same for all editors.
extern bool play_is_overtyping;
void play_input_mode_step(const json *record, uint32_t step);
editor_slot *play_editor_of(const json *record, uint32_t step);
void play_hide_step(const json *record, uint32_t step);
// All the text that is added to the rows, with decorations: it takes the place of what was there.
void play_hints_step(const json *record, uint32_t step);
// The rows on the screen for the command that comes next.
void play_screen_step(const json *record, uint32_t step);
void play_editor_step(const json *record, uint32_t step);
void play_cursors_step(const json *record, uint32_t step);
// The record only says what changes, so before another step everything is as it said last.
void play_same_check(const json *record);
void play_reveals_step(const json *record, uint32_t step);
// Before another step: the last one showed nothing that Monaco did not.
void play_reveals_end(void);
void play_dispose_step(const json *record, uint32_t step);
// `updateOptions`. Of a model, the step `indentation` after it says what changed, and gives it
// to its editors.
void play_options_step(const json *record, uint32_t step);

// The steps that write: edits, what is typed or pasted, and commands that a test made.
// `model.applyEdits`, from outside of every editor: their cursors follow their anchors.
void play_model_edits_step(const json *record, uint32_t step);
// `editor.executeEdits`: the edits, and then the selections given, or none to follow the anchors.
void play_edits_step(const json *record, uint32_t step);
void play_select_step(const json *record, uint32_t step);
void play_type_step(const json *record, uint32_t step);
// `paste`: the text, whether it is a whole line, the text of each cursor, and whether it is a
// block.
void play_paste_step(const json *record, uint32_t step);
// `ShiftCommand` that a test made: its own options, on the selection that it was given.
void play_shift_step(const json *record, uint32_t step);
// The command that a test made, on the selection that it was given, as `testCommand` runs it.
void play_made_step(const json *record, uint32_t step);
// `startComposition`, or `endComposition` and whether the keyboard ended it.
void play_composing_step(const json *record, uint32_t step);
// `compositionType`: the text, the units before and after that it takes, and where the cursor ends.
void play_compose_step(const json *record, uint32_t step);
void play_cut_step(const json *record, uint32_t step);

// The steps about find and snippets.
void play_find_act(const json *record, uint32_t step, uint32_t kind);
