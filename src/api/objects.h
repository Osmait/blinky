// What the objects of the app know of each other: an editor tells its view what it did, and a view
// reads its editor.
#pragma once

#define BLK_UNSTABLE
#include "blinky.h"

#include "api/growth.h"
#include "base/result.h"
#include "base/users.h"
#include "edit/colours.h"
#include "edit/editor.h"
#include "edit/snippet_variables.h"
#include "edit/tokens.h"
#include "features/completion_picks.h"
#include "features/completion_session.h"
#include "language/bracket_pairs.h"
#include "language/fold_ranges.h"
#include "language/given_tokens.h"
#include "language/grow.h"
#include "language/indents.h"
#include "rules/language.h"
#include "text/document.h"
#include "view/decorations.h"
#include "view/layers.h"
#include "view/projection.h"
#include "view/scroll.h"

#include <stdbool.h>
#include <stdint.h>

/// The last command of `blk_editor_do`. A test that gives any of them goes up to here, and not up
/// to one that was the last some day.
#define BK_API_DO_LAST BLK_DO_LINE_BREAK

/// What an app calls the colours of a document: one, with the memory that it asked for.
typedef struct api_colours {
    blk_allocator allocator;
    uint64_t memory_bytes;
    bk_colours colours;
    bk_bracket_pairs *brackets; // The ones that read these colours, or NULL.
    bk_users users;             // Editors.
    bk_users *document;         // What this uses.
    bk_users *languages;
    api_growth growth; // Of the states.
} api_colours;

api_colours *bk_api_colours(blk_document_colours *colours);

bk_editor *bk_api_editor(blk_editor *editor);

// Who uses each object, for who starts to use it. `base/users.h` says how.
bk_users *bk_api_editor_users(blk_editor *editor);
bk_users *bk_api_view_users(blk_view *view);
bk_users *bk_api_brackets_users(blk_document_brackets *brackets);
bk_users *bk_api_indents_users(blk_document_indents *indents);
bk_users *bk_api_growing_users(blk_growing *growing);
bk_users *bk_api_picks_users(blk_picks *picks);
bk_users *bk_api_decorations_users(blk_decorations *decorations);
bk_users *bk_api_given_users(const blk_given *given);
bk_users *bk_api_finding_users(blk_finding *finding);
bk_users *bk_api_echoes_users(blk_echoes *echoes);

/// The colours that an editor uses from now on, or NULL.
void bk_api_editor_colours_use(blk_editor *editor, bk_users *colours);
/// How many times they were other ones. New ones may be in the place of the ones before and count
/// everything the same, so who keeps something of them looks at this too.
uint64_t bk_api_editor_colours_times(blk_editor *editor);

/// The brackets inside of the ones of the app.
bk_bracket_pairs *bk_api_brackets(blk_document_brackets *brackets);

/// How each line starts, inside of what the app has. And another tab for it.
bk_indents *bk_api_indents(blk_document_indents *indents);
void bk_api_indents_tab_set(blk_document_indents *indents, uint32_t tab_size);

/// The one that an editor uses, or NULL.
bk_indents *bk_api_editor_indents(blk_editor *editor);

/// The folds of an editor, or NULL.
blk_folds *bk_api_editor_folds(blk_editor *editor);
void bk_api_editor_folds_set(blk_editor *editor, blk_folds *folds);

/// The ones that there are, without following the text first.
const bk_fold_list *bk_api_folds_shown(const blk_folds *folds);

/// From now on they hide the lines of this view. NULL for none.
bk_result bk_api_folds_view_set(blk_folds *folds, blk_view *view);

/// The proposals of an editor, or NULL.
blk_completion *bk_api_editor_completion(blk_editor *editor);
void bk_api_editor_completion_set(blk_editor *editor, blk_completion *completion);

/// What was accepted before.
bk_completion_picks *bk_api_picks(blk_picks *picks);

/// The editor did something, or is going to type a text from the keyboard.
void bk_api_completion_did(blk_completion *completion, bk_completion_event event);
void bk_api_completion_type(blk_completion *completion, bk_name text);
/// Not all of it went in: the last letter that did, or zero. Before it knows what the editor did.
void bk_api_completion_typed(blk_completion *completion, uint32_t last);

/// Runs edits of the core in a group of undo of their own, as a command of the app: the view and
/// the objects of the editor know it.
blk_result bk_api_editor_edits(blk_editor *editor, const bk_do *command, blk_editor_answer *answer);

/// The answer of a command that was refused before it ran.
blk_result bk_api_editor_full(bk_limit limit, blk_editor_answer *answer);

/// Something that is no command of the app changed the text of an editor or moved its cursors: a
/// proposal, a find, or going to another echo. It tells the objects that look at it, and the
/// proposals only if they do not know.
void bk_api_editor_did(blk_editor *editor, const bk_done *done, bool is_of_completion);

/// The signatures of an editor, or NULL. They are told what it did: `typed_last` is the last letter
/// of a text from the keyboard, or zero.
blk_signatures *bk_api_editor_signatures(blk_editor *editor);
void bk_api_editor_signatures_set(blk_editor *editor, blk_signatures *signatures);
void bk_api_signatures_did(blk_signatures *signatures, bool is_mouse, uint32_t typed_last);

/// What asks for a formatter, or NULL. It is told what the editor did: the last letter that the
/// keyboard typed, or that it was a paste and where the main selection started before it.
blk_formatting *bk_api_editor_formatting(blk_editor *editor);
void bk_api_editor_formatting_set(blk_editor *editor, blk_formatting *formatting);
void bk_api_formatting_did(
    blk_formatting *formatting, uint32_t typed_last, bool is_paste, bk_spot paste_start);

/// Whether what the app says of a snippet is right, and what is there for its variables.
blk_result bk_api_snippet_check(const blk_snippet *snippet);
bk_snippet_values bk_api_snippet_values(const blk_snippet *snippet);

/// What remembers how the selections of an editor grew. From now on it starts again.
bk_grow *bk_api_growing(blk_growing *growing);

/// The brackets that an editor uses, or NULL.
bk_bracket_pairs *bk_api_editor_brackets(blk_editor *editor);

/// The view of an editor, or NULL.
blk_view *bk_api_editor_view(blk_editor *editor);
/// From now on this is its view, whose page has so many rows. NULL for none.
void bk_api_editor_view_set(blk_editor *editor, blk_view *view, uint32_t page_size);

/// Before a command of the editor, and after it: the view shows what the command leaves on the
/// screen, or goes back if nothing was done because some width is missing.
bk_scroll_state bk_api_view_before(blk_view *view);
void bk_api_view_after(blk_view *view, const bk_scroll_state *before, const bk_done *done);

/// The brackets or the colours of the editor are others: every row is painted again.
void bk_api_view_forget(blk_view *view);

/// The settings of the editor are others.
void bk_api_view_refresh(blk_view *view);

/// The rows of a view, for what hides them.
bk_projection *bk_api_view_projection(blk_view *view);

/// The place where the main selection starts is seen, in the middle if it was outside.
void bk_api_view_reveal_main(blk_view *view);

/// The decorations inside of the ones of the app, or NULL if they are of another document.
const bk_decorations *bk_api_decorations(
    const blk_decorations *decorations, const bk_document *document);

/// The same with given tokens.
const bk_given *bk_api_given(const blk_given *given, const bk_document *document);

/// The tokens that an app gives, if they are of the text as it is now and fit in it. `languages`
/// are the ones that they name, or NULL. The arrays are still the ones of the app.
blk_result bk_api_code_tokens(const blk_code_tokens *said, const bk_document *document,
    const bk_languages *languages, bk_tokens *tokens);

#define API_FINDING_LAYERS_MAX 4U
#define API_BRACKET_LAYERS_MAX 2U
#define API_ECHO_LAYERS_MAX 3U
#define API_ECHO_PLACES 2U // Of the selection, and of the word.
_Static_assert(
    API_FINDING_LAYERS_MAX + API_BRACKET_LAYERS_MAX + (API_ECHO_LAYERS_MAX * API_ECHO_PLACES) <=
        BK_LAYERS_MAX,
    "all of them fit");

/// What a box of find marks in the text of an editor. There is room for `API_FINDING_LAYERS_MAX`,
/// and it gives how many there are: none if the box is not open there.
uint32_t bk_api_finding_layers(
    const blk_finding *finding, const bk_editor *editor, bk_layer *layers);

/// The same with what is equal to the selection or to the word: up to `API_ECHO_LAYERS_MAX`.
uint32_t bk_api_echo_layers(blk_echoes *echoes, const bk_editor *editor, bk_layer *layers);
