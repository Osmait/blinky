// A whole app over the public API, driven by one seed: documents, editors with their views, the
// keys of Vim, a language server and a clipboard that answer later. After each call, `check.c`
// looks at what is always so. `docs/budgets/simulator.md` says how to add an action.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"
#include "blinky_vim.h"

#include "text/app.h"

#include <stdbool.h>
#include <stdint.h>

#define SIM_DOCUMENTS_MAX 2U
#define SIM_EDITORS_MAX 3U
#define SIM_CURSORS_MAX 12U
#define SIM_TEXT_MAX (1U << 18U) // A command that makes a longer text is the last one of a run.
#define SIM_CONTENTS_MAX 4096U
#define SIM_EVENTS_MAX 64U
#define SIM_SNAPSHOTS_MAX 4U
#define SIM_ANCHORS_MAX 8U
#define SIM_MARKS_MAX 8U
#define SIM_TOKENS_MAX 32U
#define SIM_ROWS_MAX 40U
#define SIM_LANGUAGES 6U
#define SIM_LANGUAGE_RUBY 5U // The one with rules of indentation.
#define SIM_ACTIONS_MAX 128U
#define SIM_TEXTS_BYTES (1U << 16U) // Of the long texts of a step.
#define SIM_GIVEN_MAX 32U

/// An action and the numbers that it takes, which are all in `choices`: with zero, it takes the
/// first one of everything. So a step does the same whatever goes before it.
typedef struct sim_step {
    uint32_t action; // Of `sim_actions`.
    uint64_t choices;
} sim_step;

/// What the app knows of the text of a document, from what `blk_document_changes` told.
typedef struct sim_model {
    uint8_t *text;  // SIM_TEXT_MAX bytes.
    uint8_t *first; // The text that it was opened with.
    uint32_t text_bytes;
    uint32_t first_bytes;
    uint64_t version;
    uint32_t content;
    uint32_t content_last; // The highest one that there was: each edit takes a new one.
    uint32_t contents_count;
    bool is_too_long; // Nothing else is looked at.
    struct {
        uint32_t content;
        uint32_t text_bytes;
        uint64_t hash;
    } contents[SIM_CONTENTS_MAX]; // The last ones that there were.
} sim_model;

typedef struct sim_document {
    blk_document *document; // NULL if the place is free.
    blk_document_colours *colours;
    blk_document_brackets *brackets;
    blk_document_indents *indents;
    blk_decorations *decorations;
    blk_given *given;
    blk_given_token tokens[SIM_TOKENS_MAX]; // What it has, for the text of `tokens_version`.
    uint32_t tokens_count;
    uint64_t tokens_version;
    blk_anchor anchors[SIM_ANCHORS_MAX];
    blk_mark marks[SIM_MARKS_MAX];
    uint32_t anchors_count;
    uint32_t anchors_max;
    uint32_t language;
    uint32_t number;      // Another one for each document that is opened.
    uint32_t server;      // Its number in the client of the server, or zero.
    uint32_t server_held; // The request that its changes wait for, or zero.
    uint32_t app_tag;     // Of the last step of undo that the app opened, or zero.
    uint32_t app_content; // The text that the app left with it.
    bool may_forget;      // It has little room for undo, so the first text may be lost.
    bool is_untold;       // The server has to be told of a change.
    sim_model model;
} sim_document;

typedef struct sim_row {
    uint64_t stamp;
    uint64_t hash;
} sim_row;

typedef struct sim_editor {
    blk_editor *editor; // NULL if the place is free.
    sim_document *of;
    blk_view *view; // This one and all of the next ones may be NULL.
    blk_folds *folds;
    blk_sticky *sticky;
    blk_completion *completion;
    blk_signatures *signatures;
    blk_formatting *formatting;
    blk_suggestions *suggestions;
    blk_next_edit *next_edit;
    blk_view_settings settings;
    blk_mark items[SIM_MARKS_MAX]; // Hints, zones and rows of the view.
    uint32_t number;               // Another one for each editor that is opened.
    uint32_t window;               // Of Vim, or zero.
    bool is_open;                  // A sequence waits.
    bool has_hints;
    bool is_composing;         // An input method started, and did not end.
    bool has_composed;         // It may have written something since then.
    uint32_t completion_asked; // The requests that somebody is thinking about.
    uint32_t signatures_asked;
    uint32_t formatting_asked;
    uint64_t opened_hash;                  // Of the text before the sequence that is open.
    blk_selection opened[SIM_CURSORS_MAX]; // And what was selected.
    uint32_t opened_count;
    uint32_t accepted_before;  // The text before the proposal that was accepted, and after it.
    uint32_t accepted_content; // Of the text after the last proposal.
    bool is_late;              // The other edits of that one come later, and it had none.
    uint32_t selections_count; // What there was at the last look.
    blk_selection selections[SIM_CURSORS_MAX];
    uint32_t rows_count; // The last frame.
    sim_row rows[SIM_ROWS_MAX];
} sim_editor;

typedef struct sim_snapshot {
    blk_snapshot *snapshot;
    sim_document *of;
    uint32_t number; // Another one for each snapshot.
    uint32_t text_bytes;
    uint64_t hash;
    uint64_t saved_bytes;
    blk_save save; // How far it is written.
} sim_snapshot;

typedef struct sim sim;

/// Something that happens later. `who` is the number of an editor or of a document.
typedef struct sim_event {
    void (*run)(sim *self, const struct sim_event *event);
    uint32_t due;
    uint32_t order;
    uint32_t who;
    uint32_t request;
    uint64_t choices;
} sim_event;

/// The selections of an editor, with what may make them fewer when they are taken again.
typedef struct sim_cursors {
    blk_selection of[SIM_CURSORS_MAX];
    uint32_t count; // Zero if they are more, or if something moved them.
    uint32_t limit;
    uint32_t flags;
} sim_cursors;

struct sim_server;

struct sim {
    app_memory memory;
    blk_allocator allocator;
    uint64_t choices;      // The ones that are left of this step.
    uint64_t choices_left; // The most that they may be.
    uint64_t choices_first;
    uint64_t refills;
    uint32_t clock;
    uint32_t numbers;  // The last one of a document, an editor or an event.
    uint32_t tag_last; // Of an edit of the app. Each one has another.
    bool is_said;      // Each call is printed.
    bool has_ended;    // A text is too long to go on.
    sim_document documents[SIM_DOCUMENTS_MAX];
    sim_editor editors[SIM_EDITORS_MAX];
    sim_snapshot snapshots[SIM_SNAPSHOTS_MAX];
    sim_event events[SIM_EVENTS_MAX];
    uint32_t events_count;
    blk_finding *finding;
    blk_echoes *echoes[2];
    sim_editor *finding_at; // Where each one is open, or NULL.
    sim_editor *echoes_at[2];
    bool is_replacing; // All of them, since the text had `replaced_from`.
    uint32_t replaced_from;
    sim_cursors replaced_cursors; // Of the editor of the box, when it started.
    uint64_t replaced_seen;       // The hash of the ones after its last step.
    blk_picks *picks;
    blk_growing *growing;
    blk_vim *vim;
    struct sim_server *server;
    uint64_t time;              // For Vim.
    uint64_t vim_missing_bytes; // Of its last request.
    uint32_t vim_letters_at;    // The editor whose Insert mode has had only letters.
    uint32_t vim_asks;          // The editor of the last request that a command waits for.
    uint32_t vim_waits;         // The one whose keys wait for the rest of a mapping.
    uint64_t vim_waits_until;   // As `blk_vim_wait_until` said after the last call.
    uint32_t vim_request;
    uint32_t vim_request_kind;
    uint8_t clipboard[256];
    uint32_t clipboard_bytes;
    uint32_t clipboard_kind; // BLK_VIM_...
    bool is_looked_at;       // The selections of the last look are the ones before this call.
    // What the setup chose.
    uint32_t tell_every; // The server is told of the changes after so many steps.
    uint32_t look_every; // Everything is read after so many calls, and the text after each one.
    uint32_t room;       // Whether the app gives room: SIM_ROOM_...
    uint32_t text_bytes_max;
    uint32_t undo_steps_max;
    uint32_t looks;    // Calls since it was read.
    bool is_unpainted; // Something else comes before the next frame of any view.
    // The texts that this step made, which stay as they are until it ends.
    char texts[SIM_TEXTS_BYTES];
    uint32_t texts_bytes;
    uint32_t given_count;
    struct {
        blk_piece text;
        uint64_t hash;
    } given[SIM_GIVEN_MAX];
};

#define SIM_ROOM_ALWAYS 0U
#define SIM_ROOM_SOMETIMES 1U
#define SIM_ROOM_NEVER 2U

typedef struct sim_action {
    const char *name;
    uint32_t weight;
    void (*run)(sim *self);
} sim_action;

extern const sim_action sim_actions[];
extern const uint32_t sim_actions_count;

// Choosing ----------------------------------------------------------------------------------------

/// A number less than `count`, from the choices of the step. When they end there are new ones, and
/// with a step of zero it is always zero.
uint32_t sim_choose(sim *self, uint32_t count);
/// From here on they are of this number, which could have been any one up to `choices_max`.
void sim_choices_set(sim *self, uint64_t choices, uint64_t choices_max);
/// New ones that come from the first ones of the step. What does it has the same ones after it,
/// whatever it chose before.
void sim_choices_refill(sim *self);
/// The first number that has not been used for anything else.
uint32_t sim_number(sim *self);
/// A place between two letters, any of them.
uint64_t sim_place(sim *self, const sim_document *of);
blk_range sim_range(sim *self, const sim_document *of);
/// Something that a person or a server writes. Always UTF-8, and it stays until the step ends.
blk_piece sim_words(sim *self);
/// One of up to 120 lines, which is as much as a small document has room for.
blk_piece sim_words_long(sim *self);
/// The ones of this step are as they were made.
void sim_words_check(const sim *self);
/// A short one, of one line.
blk_piece sim_word(sim *self);
/// One that is open. There is always a document, and maybe no editor: then it is NULL.
sim_document *sim_any_document(sim *self);
sim_editor *sim_any_editor(sim *self);
sim_editor *sim_editor_of(sim *self, uint32_t number);
sim_document *sim_document_of(sim *self, uint32_t number);
blk_piece sim_piece(const char *text);

// Later -------------------------------------------------------------------------------------------

/// It happens in some steps from now, or never.
void sim_later(
    sim *self, void (*run)(sim *self, const sim_event *event), uint32_t who, uint32_t request);
void sim_events_run(sim *self);

// The world ---------------------------------------------------------------------------------------

/// Made once for all the runs, as nobody changes them.
const blk_languages *sim_languages(void);

void sim_open(sim *self, uint64_t setup);
void sim_close(sim *self);
void sim_document_open(sim *self, sim_document *of);
/// With everything that is over it.
void sim_document_close(sim *self, sim_document *of);
void sim_editor_open(sim *self, sim_editor *editor, sim_document *of);
void sim_editor_close(sim *self, sim_editor *editor);
/// The proposals, the arguments or the format go away, or come back if they are not there. In the
/// middle of anything, as when an app changes its settings.
void sim_helper_change(sim *self, sim_editor *editor);
void sim_view_open(sim *self, sim_editor *editor);
void sim_view_close(sim *self, sim_editor *editor);
blk_view_settings sim_view_settings(sim *self);
/// The ones that it has, in a window with so few columns that most lines wrap.
blk_view_settings sim_view_narrow(sim *self, const sim_editor *editor);
blk_editor_settings sim_editor_settings(sim *self);
/// The tokens of a server or of another parser. What they paint is compared with the frames until
/// the text changes.
void sim_given_set(sim *self, sim_document *of, const blk_given_answer *answer);
/// The app has more room, or it says that it has not.
bool sim_gives_room(sim *self);
/// Asks for room, and says whether there is now.
bool sim_reserve(sim *self, sim_document *of, uint64_t bytes);

// What is always so -------------------------------------------------------------------------------

#define SIM_BIT(result) (1U << (uint32_t)(-(result)))
#define SIM_LIMITS (SIM_BIT(BLK_LIMIT_REACHED) | SIM_BIT(BLK_SNAPSHOT_HOLDS_MEMORY))
/// What a command of an editor may answer.
#define SIM_COMMAND                                                                                \
    (SIM_LIMITS | SIM_BIT(BLK_NOTHING_TO_DO) | SIM_BIT(BLK_BUSY) | SIM_BIT(BLK_NEEDS_TOKENS) |     \
        SIM_BIT(BLK_NEEDS_WIDTHS))
/// The call may change something although it says that it was refused, as the header says.
#define SIM_CHANGES (1U << 31U)

/// After each call that may change something: `allowed` has the bit of each result that the header
/// lets it answer, besides BLK_OK. Then it looks at everything.
void sim_did(sim *self, const char *name, blk_result result, uint32_t allowed);
/// The same for a call without a result.
void sim_done(sim *self, const char *name);
void sim_look(sim *self);
/// Of an editor that has a view. Its widths are given if some are missing.
void sim_frame_look(sim *self, sim_editor *editor);
void sim_widths_give(sim *self, sim_editor *editor);

/// Whether an edit gave this number after the other one. After the last one of 32 bits comes zero.
bool sim_content_is_after(uint32_t content, uint32_t other);
void sim_model_open(sim_model *self, const blk_document *document, blk_piece text);
void sim_model_follow(sim_model *self, blk_document *document);
uint64_t sim_hash(const uint8_t *bytes, uint64_t bytes_count);
/// Ends the run if it is not a place of the text, between two letters.
void sim_place_check(const sim_document *of, uint64_t place);
void sim_range_check(const sim_document *of, uint64_t start, uint64_t end);
/// A sequence is open in some editor of the document, or all is being replaced in it.
bool sim_is_busy(const sim *self, const sim_document *of);

/// Prints a line of what happens, if somebody wants to see it.
__attribute__((format(printf, 2, 3))) void sim_say(const sim *self, const char *format, ...);
void sim_say_piece(const sim *self, const char *name, blk_piece piece);

// The server --------------------------------------------------------------------------------------

struct sim_server *sim_server_open(sim *self);
void sim_server_close(sim *self);
/// A document was opened, changed or is about to be closed.
void sim_server_document_open(sim *self, sim_document *of);
void sim_server_document_close(sim *self, sim_document *of);
/// The core asks for something in some editor: the server, or the app itself, thinks about it. And
/// the server is told of what changed.
void sim_requests_follow(sim *self);

// What several actions do -------------------------------------------------------------------------

/// The app answers itself which proposals there are.
void sim_proposals_give(sim *self, sim_editor *editor, uint32_t request);
/// Runs a command of an editor as an app does, with what it needs in the middle: room, widths and
/// colours, now or later.
blk_result sim_command(sim *self, sim_editor *editor, const blk_editor_command *asked);
/// Of an editor whose sequence is open.
void sim_sequence_cancel(sim *self, sim_editor *editor);
void sim_language_set(sim *self, sim_document *of, uint32_t language);
/// An edit of the app, with room if it needs it and there is.
blk_result sim_edit(
    sim *self, sim_document *of, const blk_edit *edits, uint32_t count, uint32_t flags);
/// Everything that goes on by itself does, until nothing is left.
void sim_background_end(sim *self);

void sim_vim_escape(sim *self, sim_editor *editor);
/// Something with a result that may do anything that a key does.
void sim_vim_did(
    sim *self, sim_editor *editor, const char *name, blk_result result, uint32_t allowed);
/// What Vim says of each window is of the text.
void sim_vim_look(sim *self);

/// Each file with actions has them here, and the table is in `actions.c`.
void sim_do_edit(sim *self);
void sim_do_promise(sim *self);
void sim_do_fits(sim *self);
void sim_do_step(sim *self);
void sim_do_undo(sim *self);
void sim_do_newline(sim *self);
void sim_do_snapshot(sim *self);
void sim_do_room(sim *self);
void sim_do_open(sim *self);
void sim_do_close(sim *self);
void sim_do_window(sim *self);
void sim_do_view(sim *self);
void sim_do_language(sim *self);
void sim_do_anchor(sim *self);
void sim_do_mark(sim *self);
void sim_do_given(sim *self);
void sim_do_wait(sim *self);
void sim_do_background(sim *self);
/// Somebody else has the file now, or not any more.
void sim_read_only_change(sim *self, sim_editor *editor);
bool sim_is_read_only(const sim_editor *editor);
void sim_do_type(sim *self);
void sim_do_type_apart(sim *self);
void sim_do_helpers(sim *self);
void sim_do_command(sim *self);
/// The commands that a person does more often.
extern const uint8_t sim_often[];
extern const uint32_t sim_often_count;
/// One of the ways that a command has, from any number.
uint32_t sim_way(uint32_t kind, uint32_t number);
void sim_do_history(sim *self);
/// Some selections in that editor, wherever they are.
void sim_select(sim *self, sim_editor *editor);
void sim_do_select(sim *self);
void sim_do_edits(sim *self);
void sim_do_snippet(sim *self);
void sim_do_link(sim *self);
void sim_do_paste(sim *self);
void sim_do_compose(sim *self);
void sim_do_compose_letter(sim *self);
void sim_do_type_pair(sim *self);
void sim_do_sequence(sim *self);
void sim_do_setting(sim *self);
void sim_do_occurrences(sim *self);
void sim_do_options(sim *self);
void sim_do_vim_keys(sim *self);
void sim_do_vim_half(sim *self);
void sim_do_vim_phrase(sim *self);
void sim_do_vim_shown(sim *self);
void sim_do_vim_click_insert(sim *self);
void sim_do_vim_insert(sim *self);
void sim_do_vim_proposal(sim *self);
void sim_do_vim_question(sim *self);
void sim_do_vim_line(sim *self);
void sim_do_vim_app(sim *self);
void sim_do_vim_set(sim *self);
void sim_do_vim_click(sim *self);
void sim_do_vim_reader(sim *self);
void sim_do_vim_time(sim *self);
void sim_do_scroll(sim *self);
void sim_do_resize(sim *self);
void sim_do_click(sim *self);
void sim_do_hide(sim *self);
void sim_do_item(sim *self);
void sim_do_widths(sim *self);
void sim_do_screen(sim *self);
void sim_do_fold(sim *self);
void sim_do_fold_app(sim *self);
void sim_do_find(sim *self);
void sim_do_find_go(sim *self);
void sim_do_replace_all(sim *self);
void sim_do_echoes(sim *self);
void sim_do_complete(sim *self);
void sim_do_accept(sim *self);
void sim_do_signatures(sim *self);
void sim_do_format(sim *self);
void sim_do_suggest(sim *self);
/// An edit that the person of an editor asked for, if it shows them.
void sim_next_edit_come(sim *self, sim_editor *editor);
void sim_do_next_edit(sim *self);
void sim_do_ask(sim *self);
void sim_do_server(sim *self);
