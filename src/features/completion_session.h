// When the proposals are asked, seen, filtered and closed: `SuggestModel` of Monaco, with what its
// controller and its widget decide about which one is selected. One for each editor.
//
// The core asks nobody: `request` says what it wants, and the app answers when it can. There is no
// clock either: with `is_quick` the app calls `bk_completion_tick` after the delay that it likes.
#pragma once

#include "base/arena.h"
#include "base/result.h"
#include "blinky.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "features/completion_list.h"
#include "features/completion_model.h"
#include "features/completion_near.h"
#include "features/completion_picks.h"
#include "features/completion_place.h"
#include "features/completion_typed.h"
#include "rules/names.h"
#include "text/anchors.h"
#include "text/change.h"
#include "text/edit.h"

#include <stdbool.h>
#include <stdint.h>

/// The source of the options of a snippet, which the core has. While there are some to choose,
/// nobody else is asked, as in Monaco. The ones of the app go before it.
#define BK_COMPLETION_SOURCE_CHOICES (BK_COMPLETION_SOURCES_MAX - 1U)

/// `quickSuggestions`, for each kind of code.
typedef enum bk_completion_quick {
    BK_COMPLETION_QUICK_OFF,
    BK_COMPLETION_QUICK_ON,
    BK_COMPLETION_QUICK_INLINE, // As ghost text, which is of the app: here they are off.
    // `offWhenInlineCompletions`. The app knows if there will be ghost text (`has_ghost`).
    BK_COMPLETION_QUICK_WITHOUT_GHOST,
} bk_completion_quick;

/// `suggest.selectionMode`: whether one is selected when the list opened on its own.
typedef enum bk_completion_focus {
    BK_COMPLETION_FOCUS_ALWAYS,
    BK_COMPLETION_FOCUS_NEVER,
    BK_COMPLETION_FOCUS_LETTER, // `whenTriggerCharacter`.
    BK_COMPLETION_FOCUS_QUICK,  // `whenQuickSuggestion`.
} bk_completion_focus;

/// `acceptSuggestionOnEnter`.
typedef enum bk_completion_enter {
    BK_COMPLETION_ENTER_OFF,
    BK_COMPLETION_ENTER_ON,
    BK_COMPLETION_ENTER_SMART, // Only if the text would change.
} bk_completion_enter;

/// The options of Monaco that are not only of the widget.
typedef struct bk_completion_settings {
    bk_completion_quick quick_plain; // `quickSuggestions.other`, and regular expressions.
    bk_completion_quick quick_comments;
    bk_completion_quick quick_strings;
    bk_completion_snippets snippets; // `snippetSuggestions`.
    bk_completion_focus focus;
    bk_completion_enter enter;
    uint32_t hidden_kinds;     // A bit for each kind: `suggest.showMethods` and the others.
    bool has_deprecated;       // `suggest.showDeprecated`.
    bool has_letters;          // `suggestOnTriggerCharacters`.
    bool has_commits;          // `acceptSuggestionOnCommitCharacter`.
    bool is_replacing;         // `suggest.insertMode` is `replace`.
    bool is_graceful;          // `suggest.filterGraceful`.
    bool is_weak_allowed;      // The opposite of `suggest.matchOnWordStartOnly`.
    bool is_reopening;         // `suggest.reopenOnDelete`.
    bool is_quiet_in_snippets; // `suggest.snippetsPreventQuickSuggestions`.
    bool has_locality;         // `suggest.localityBonus`.
} bk_completion_settings;

/// The ones of Monaco by default.
bk_completion_settings bk_completion_settings_usual(void);

/// `CompletionTriggerKind`, with its numbers.
typedef enum bk_completion_cause {
    BK_COMPLETION_CAUSE_INVOKED,
    BK_COMPLETION_CAUSE_LETTER,
    BK_COMPLETION_CAUSE_INCOMPLETE,
} bk_completion_cause;

/// What the app is asked. Another one, or none, takes its place at any time.
typedef struct bk_completion_request {
    uint32_t number; // It only goes up. The answer says it.
    bool is_waiting; // Nobody answered yet.
    bk_completion_cause cause;
    uint32_t letter;  // With BK_COMPLETION_CAUSE_LETTER: a code point.
    uint64_t sources; // The ones that are asked: a bit for each one.
    bk_spot spot;     // Where.
} bk_completion_request;

/// `State` of `SuggestModel`.
typedef enum bk_completion_mode {
    BK_COMPLETION_IDLE,
    BK_COMPLETION_MANUAL,
    BK_COMPLETION_AUTO,
} bk_completion_mode;

/// What a person sees. While new proposals are asked, the ones before may still be there.
typedef enum bk_completion_seen {
    BK_COMPLETION_HIDDEN,
    BK_COMPLETION_EMPTY, // "No suggestions."
    BK_COMPLETION_OPEN,
    // What is written no longer matches, but they were asked by hand: they stay as they were.
    BK_COMPLETION_FROZEN,
} bk_completion_seen;

/// What the app has to do after the last call. The next one takes it away, done or not.
typedef enum bk_completion_task {
    BK_COMPLETION_TASK_NONE,
    BK_COMPLETION_TASK_ACCEPT,    // The one of `best_at`, with `is_best`.
    BK_COMPLETION_TASK_FALL_BACK, // The usual thing of the key of `bk_completion_best`.
} bk_completion_task;

/// What happened to the editor, as Monaco reads it from the `source` and the `reason` of the event
/// of the cursors.
typedef enum bk_completion_event {
    BK_COMPLETION_EVENT_TYPED,         // A text from the keyboard, or a line break.
    BK_COMPLETION_EVENT_CUT,           // From the keyboard too.
    BK_COMPLETION_EVENT_DELETED_LEFT,  // `deleteLeft`.
    BK_COMPLETION_EVENT_MOVED,         // The cursors, with keys.
    BK_COMPLETION_EVENT_COMPOSE_START, // Until it ends, nothing is filtered.
    BK_COMPLETION_EVENT_COMPOSE_END,
    BK_COMPLETION_EVENT_OTHER,  // Anything else: undo, the mouse, another editor.
    BK_COMPLETION_EVENT_EDITED, // Another command that edits at the cursors: `deleteRight`, paste.
    BK_COMPLETION_EVENT_COMMIT, // Of the core: a letter accepted one, and it is typed next.
} bk_completion_event;

/// A letter that opens the proposals of some sources: `triggerCharacters`.
typedef struct bk_completion_letter {
    uint32_t point;
    uint64_t sources;
} bk_completion_letter;

/// `LineSuffix`: what there was after the cursor when the proposals were asked. What this person
/// types since then is between both anchors, with the ends of the pairs that the editor closed.
typedef struct bk_completion_suffix {
    bk_anchor asked; // Where the cursor was.
    bk_anchor after; // Where that text starts. What another person writes there is after it.
    bk_line line;
    // How many units of what comes after are as they were: up to the first change of another
    // person.
    uint32_t units_kept;
    // And how many units before `asked` are so. A proposal that starts before them would take out
    // letters of another person.
    uint32_t units_before;
    bool is_on;
    bool is_end;         // It was the end of the line, and it is the one of now.
    bool has_anchors;    // Not if there was no room for them.
    bool has_others;     // Another person changed something between both.
    bool has_among;      // They wrote it before the cursor, so any proposal would take it out.
    bool may_have_moved; // They changed something before that, and nobody has looked at it yet.
} bk_completion_suffix;

/// Where both anchors are, for they do not come back with a text that undo takes out.
typedef struct bk_completion_suffix_place {
    bk_byte asked;
    bk_byte after;
} bk_completion_suffix_place;

/// The other edits of the last one that was accepted, which may come later.
typedef struct bk_completion_late {
    uint32_t item;
    bk_step step;  // The one that wrote it.
    uint32_t line; // The first start of a change since then, in lines and units.
    uint32_t column;
    bool is_on;
    bool has_stop; // Something that is typed is another undo.
    bool has_typed;
    bool has_place;
    bool has_undo; // It wrote something, so a person may take it back.
} bk_completion_late;

/// `SuggestAlternatives`: another one instead of the one that was accepted.
typedef struct bk_completion_others {
    uint32_t at;
    uint64_t content; // Of the document, before the first one.
    uint64_t bytes;   // The size of its text then.
    bk_step step;     // The one that wrote the last one.
    uint64_t after;   // And after the last one, with its edits that came late.
    // What there was after the cursor then: an anchor inside of a text that goes and comes back is
    // at one end of it.
    bk_completion_suffix suffix;
    bk_completion_suffix_place suffix_place;
    bool is_on;
    bool is_other_mode;
} bk_completion_others;

/// `triggerSuggestAndAcceptBest`.
typedef struct bk_completion_best {
    bk_spot spot;
    bool is_on;
} bk_completion_best;

typedef struct bk_completion {
    bk_editor *editor;
    bk_completion_picks *picks; // Of the app.
    bk_completion_settings settings;
    bk_completion_list list;
    bk_completion_model model;
    bk_completion_near near;
    bk_completion_typed typed;
    bk_completion_letter *letters;
    uint8_t *line;     // Of BK_COMPLETION_LINE_BYTES_MAX: before the cursor.
    uint8_t *old_line; // The same, when something matched for the last time.
    uint8_t *insert;   // Twice `insert_bytes_max`.
    blk_edit *edits;   // The other edits of one proposal, in places of the text.
    uint32_t letters_count;
    uint32_t letters_max;
    uint32_t insert_bytes_max;
    uint32_t edits_max;
    uint64_t sources; // The ones that the app has.
    // Of the app, which changes them: whether there is ghost text that wants no proposals, and the
    // name of the language of the text, for the picks.
    bool has_ghost;
    bk_name language_name;

    bk_completion_request request;
    bk_completion_task task;
    uint32_t best_at;
    bk_completion_mode mode;
    bk_completion_seen seen;
    uint32_t selected; // Of the ones that are seen, or BK_INDEX_NONE.
    bool is_quick;     // It waits for `bk_completion_tick`.
    bool is_edit;      // `suggestionMakesTextEdit`, of the one that is selected.
    bool is_ready;     // A letter may accept it: nothing was asked since it was selected.

    // `_context`: where the cursor was when the proposals were asked.
    bk_completion_place context;
    bool has_context;
    bool has_model; // `_completionModel`: the proposals are of this context.
    bool is_shy;    // They are for `best`, and nobody sees them.
    const uint32_t *distances;
    uint64_t kept;      // Sources whose proposals stay for the answer.
    uint64_t requested; // `_requestedProviders`.
    bool has_shown;     // `_showedItems`.
    bool has_closed;    // `_closedWithoutMatch`, with the next two.
    bk_completion_prefix closed_prefix;
    bk_line closed_line;

    // What it saw of the editor the last time.
    bk_selection last;   // `_currentSelection`.
    uint64_t last_hash;  // Of the selections.
    uint64_t last_state; // Of everything that the cursors keep.
    uint64_t last_version;
    uint32_t typed_point;    // The last letter that is being typed, or 0.
    uint32_t choice;         // The marker of the options of a snippet, or BK_MARKER_NONE.
    uint64_t choice_content; // When its snippet was written.
    uint32_t choice_ones;
    uint32_t opened; // How many times other proposals took the place of the ones of the list.
    bool is_in_snippet;
    bool is_composing;

    bk_completion_suffix suffix;
    bk_completion_late late;
    bk_completion_others others;
    bk_completion_best best;
} bk_completion;

/// The sources of the app are the ones from 0 to `count - 1`, with the letters that open each one.
/// BK_LIMIT_REACHED, and nothing changes, if there are too many letters. If proposals are seen,
/// they are asked again.
bk_result bk_completion_sources_set(bk_completion *self, const bk_name *letters, uint32_t count);

/// After each command of the editor, and after each change that somebody else made.
void bk_completion_did(bk_completion *self, bk_completion_event event);

/// After the delay, if `is_quick`. BK_NEEDS_TOKENS if the kind of the code before the cursor is not
/// known yet: `*need` says which line, and it still waits.
bk_result bk_completion_tick(bk_completion *self, bk_tokens_need *need);

/// `editor.action.triggerSuggest`: a person asks for them.
void bk_completion_ask(bk_completion *self);

/// `insertBestCompletion`, of `tabCompletion`: asks, and then `task` says what to do.
void bk_completion_best_ask(bk_completion *self);

/// Closes them, as Escape does, or when the editor loses the focus.
void bk_completion_cancel(bk_completion *self);

/// The answer to a request: first this, then the proposals of each source, and then
/// `bk_completion_show`. False if nobody waits for that number, and then the answer is of no use.
bool bk_completion_open(bk_completion *self, uint32_t number);

/// The proposals of a source, or some of them. Answers how many did not fit.
uint32_t bk_completion_add_some(bk_completion *self, uint32_t source, bool is_incomplete,
    const bk_completion_proposal *proposals, uint32_t count);

/// Puts them in order and filters them. `blocks` are the brackets around the place of the request,
/// from the smallest pair, for `has_locality`.
void bk_completion_show(
    bk_completion *self, const bk_completion_block *blocks, uint32_t blocks_count);

typedef enum bk_completion_go {
    BK_COMPLETION_GO_NEXT, // After the last one, the first one.
    BK_COMPLETION_GO_PREVIOUS,
    BK_COMPLETION_GO_FIRST,
    BK_COMPLETION_GO_LAST,
} bk_completion_go;

void bk_completion_select(bk_completion *self, bk_completion_go go);

/// Selects one of the ones that are seen.
void bk_completion_select_at(bk_completion *self, uint32_t at);

/// Whether Enter accepts the one that is selected.
bool bk_completion_is_enter(const bk_completion *self);

/// `atEndOfWord`: whether Tab may complete.
bool bk_completion_is_word_end(bk_completion *self);

/// For who accepts one. Ends the session: `cancel` of `SuggestModel`. When it starts again at once,
/// what is seen stays.
void bk_completion_end(bk_completion *self, bool is_again);

/// The proposals are asked again after one was accepted.
void bk_completion_ask_again(bk_completion *self);

/// Looks at the editor for the first time.
void bk_completion_start(bk_completion *self);

/// In the middle of accepting: only where the cursors are now.
void bk_completion_follow(bk_completion *self);

/// Both are zero without anchors.
bk_completion_suffix_place bk_completion_suffix_at(const bk_completion *self);
/// Puts the anchors again in the places where they were. The ones of before were taken away.
void bk_completion_suffix_put(bk_completion *self, bk_completion_suffix_place place);
/// Before each change of the document.
void bk_completion_suffix_leave(bk_completion *self, const bk_change *change);
/// How many units after the cursor go out, if the range of a proposal ends `units` after where it
/// was asked. Nothing that another person wrote there since then.
int64_t bk_completion_suffix_units(const bk_completion *self, int64_t units);
/// Takes the anchors away.
void bk_completion_suffix_end(bk_completion *self);

/// The last letter of a text that has some.
uint32_t bk_completion_last_letter(bk_name text);

/// Whether the proposal `at` of the ones that are seen would change the text.
bool bk_completion_is_change(bk_completion *self, uint32_t at);

/// Where the cursor is, for the picks. The texts are valid until the next call.
bk_completion_pick_place bk_completion_pick_place_read(bk_completion *self);
