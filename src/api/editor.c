// The part of `blinky.h` about editors: cursors over a document, and the commands of Monaco. The
// numbers of the app are checked here, and then the editor of `src/edit` does the work.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "api/pieces.h"
#include "base/app_memory.h"
#include "base/app_structs.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/users.h"
#include "base/utf8.h"
#include "edit/brackets.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/indent.h"
#include "edit/links.h"
#include "edit/occurrences.h"
#include "edit/paste.h"
#include "edit/snippet.h"
#include "edit/snippet_insert.h"
#include "edit/snippet_variables.h"
#include "edit/snippets.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "edit/word_at.h"
#include "features/completion_session.h"
#include "language/block_at.h"
#include "language/bracket_match.h"
#include "language/bracket_pairs.h"
#include "language/grow.h"
#include "language/grow_ranges.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/lexer.h"
#include "rules/names.h"
#include "text/document.h"
#include "text/reader.h"
#include "view/scroll.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CURSORS_USUAL 10000U
#define EDITS_USUAL 16384U
#define TEXT_BYTES_USUAL 1048576U // 1 MiB.
#define UNDO_GROUPS_USUAL 1000U
#define SELECTIONS_USUAL 16384U
#define LINE_BYTES_USUAL 65536U
#define CLOSED_USUAL 1024U
#define SORT_LINES_USUAL 100000U
#define FIND_BYTES_USUAL 16384U
#define SNIPPET_MARKERS_USUAL 65536U
#define SNIPPET_BYTES_USUAL 1048576U // 1 MiB.
#define SNIPPET_EDITS_USUAL 1024U
#define LINKS_USUAL 1024U
#define SNIPPET_FLAGS_ALL 127U
#define TAB_SIZE_USUAL 4U
#define EDITOR_LIMIT_MAX (UINT32_MAX / 4U)
#define TAB_SIZE_MAX 100U // As the option `tabSize` of Monaco.
#define SETTINGS_ALL 16383U
#define HOWS_ALL 32767U
#define GROWS_ALL (BLK_GROW_LINES | BLK_GROW_SUBWORDS)

// The numbers of the app are the ones of the core.
_Static_assert(BLK_DO_MOVE_TO == (uint32_t)BK_DO_MOVE_TO, "the same number");
_Static_assert(BLK_DO_TYPE == (uint32_t)BK_DO_TYPE, "the same number");
_Static_assert(BLK_DO_PASTE == (uint32_t)BK_DO_PASTE, "the same number");
_Static_assert(BLK_DO_CASE == (uint32_t)BK_DO_CASE, "the same number");
_Static_assert(BLK_DO_TRIM_WHITESPACE == (uint32_t)BK_DO_TRIM_WHITESPACE, "the same number");
_Static_assert(BLK_DO_CURSOR_UNDO == (uint32_t)BK_DO_CURSOR_UNDO, "the same number");
_Static_assert(BLK_DO_REDO == (uint32_t)BK_DO_REDO, "the same number");
_Static_assert(
    BLK_DO_INDENTATION_TO_TABS == (uint32_t)BK_DO_INDENTATION_TO_TABS, "the same number");
_Static_assert(BLK_DO_SEQUENCE_CANCEL == (uint32_t)BK_DO_SEQUENCE_CANCEL, "the same number");
_Static_assert(BLK_DO_ADD_NEXT_MATCH == (uint32_t)BK_DO_ADD_NEXT_MATCH, "the same number");
_Static_assert(BLK_DO_SELECT_MATCHES == (uint32_t)BK_DO_SELECT_MATCHES, "the same number");
_Static_assert(BLK_DO_SNIPPET_LEAVE == (uint32_t)BK_DO_SNIPPET_LEAVE, "the same number");
_Static_assert(BLK_DO_UNUSUAL_BREAKS == (uint32_t)BK_DO_UNUSUAL_BREAKS, "the same number");
_Static_assert(BLK_DO_LINE_BREAK - BLK_DO_ADD_LINE_ENDS ==
                   (uint32_t)BK_DO_LINE_BREAK - (uint32_t)BK_DO_ADD_LINE_ENDS,
    "in the same order");
_Static_assert(BLK_DO_BRACKET_REMOVE - BLK_DO_BRACKET_JUMP == (uint32_t)BK_BRACKET_REMOVE,
    "in the same order");
_Static_assert(BLK_BLANKS_KEPT == (uint32_t)BK_BLANKS_KEPT, "the same number");
_Static_assert(
    SNIPPET_FLAGS_ALL == 2U * BLK_SNIPPET_WITHOUT_TOKENS - 1U, "every way a snippet goes");
_Static_assert(BLK_MATCH_ANY_CASE == (uint32_t)BK_MATCH_ANY_CASE, "the same number");
_Static_assert(BLK_FIND_MATCHING_CASE == BK_FIND_MATCHING_CASE, "the same number");
_Static_assert(BLK_WORD_PART == (uint32_t)BK_WORD_PART, "the same number");
_Static_assert(BLK_CASE_KEBAB == (uint32_t)BK_CASE_KEBAB, "the same number");
_Static_assert(BLK_COMMENT_REMOVE == (uint32_t)BK_COMMENT_REMOVE, "the same number");
_Static_assert(BLK_CLOSE_NEVER == (uint32_t)BK_CLOSE_NEVER, "the same number");
_Static_assert(BLK_CLOSED_NEVER == (uint32_t)BK_CLOSED_NEVER, "the same number");
_Static_assert(BLK_SURROUND_NEVER == (uint32_t)BK_SURROUND_NEVER, "the same number");
_Static_assert(BLK_PASTE_FULL == (uint32_t)BK_PASTE_FULL, "the same number");
_Static_assert(SETTINGS_ALL == 2U * BLK_SETTING_TRIMS_ON_DELETE - 1U, "every setting");
_Static_assert(HOWS_ALL == 2U * BLK_HOW_KEEPING_STRINGS - 1U, "every way a command goes");

// What a command is for the objects that look at the editor.
typedef struct event_told {
    bk_completion_event event;
    uint32_t typed_last; // The last letter that the keyboard typed and that went in, or zero.
    bool is_refused;     // All of what was typed, or its last letters.
    bool is_mouse;
    bool is_paste;
    bk_spot paste_start;   // Where the main selection started before it.
    bool is_of_completion; // The proposals did it, and know it.
} event_told;

// What an editor uses, which is destroyed after it.
enum {
    USES_DOCUMENT,
    USES_LANGUAGES,
    USES_COLOURS,
    USES_BRACKETS,
    USES_INDENTS,
    USES_GROWING,
    USES_COUNT,
};

// One block of the allocator of the app: this, then the editor.
typedef struct api_editor {
    bk_editor editor;
    blk_allocator allocator;
    uint64_t size_bytes;
    blk_editor_settings settings; // As the app gave them.
    bk_selection *selections;     // One for each cursor, to copy them.
    bk_copied *copied;            // The same.
    bk_link *links;               // One for each linked range.
    bk_name *texts;               // One for each cursor, for a paste.
    bk_snippet_edit *snippet_edits;
    blk_view *view;                // Or NULL.
    bk_bracket_pairs *brackets;    // Or NULL.
    blk_document_indents *indents; // Or NULL.
    blk_folds *folds;              // Or NULL.
    blk_completion *completion;    // Or NULL.
    blk_signatures *signatures;    // Or NULL.
    blk_formatting *formatting;    // Or NULL.
    bk_grow *growing;              // Or NULL.
    bk_grow_options grow_options;
    uint64_t colours_times; // How many times the colours were of another object.
    uint32_t snippet_edits_max;
    uint32_t cursors_max;
    uint32_t page_seen;
    event_told event; // Of the sequence that is open, or of what the app types.
    bool is_event_kept;
    bool is_typing; // Between `blk_editor_typing_start` and its end.
    // Suggestions, a next edit, finds and echoes that are open, and who said it: `use_start`.
    bk_users users;
    bk_users *used[USES_COUNT];
} api_editor;

static api_editor *api_of(blk_editor *editor) {
    BK_ASSERT(editor != NULL);
    api_editor *same = (api_editor *)editor;
    BK_ASSERT(same->editor.document != NULL);
    BK_ASSERT(same->cursors_max == same->editor.cursors.count_max);
    return same;
}

static uint32_t usual_or(uint32_t limit, uint32_t usual) {
    BK_ASSERT(usual > 0);
    BK_ASSERT(usual <= SORT_LINES_USUAL || usual == TEXT_BYTES_USUAL);
    return limit == 0 ? usual : limit;
}

// Settings ---------------------------------------------------------------------------------------

static int32_t api_compare(void *context, bk_name a, bk_name b) {
    const api_editor *self = context;
    const blk_editor_settings *settings = &self->settings;
    BK_ASSERT(settings->compare != NULL);
    BK_ASSERT(a.text != NULL || a.size == 0);
    BK_ASSERT(b.text != NULL || b.size == 0);
    return settings->compare(settings->compare_context, a.text, a.size, b.text, b.size);
}

static blk_result settings_check(const blk_editor_settings *settings) {
    BK_ASSERT(settings != NULL);
    if ((settings->flags & ~SETTINGS_ALL) != 0) return BLK_UNSUPPORTED;
    if (settings->tab_size > TAB_SIZE_MAX || settings->indent_size > TAB_SIZE_MAX)
        return BLK_INVALID;
    if (settings->auto_indent > BLK_INDENT_NONE) return BLK_UNSUPPORTED;
    if (settings->close_brackets > BLK_CLOSE_NEVER) return BLK_UNSUPPORTED;
    if (settings->close_quotes > BLK_CLOSE_NEVER) return BLK_UNSUPPORTED;
    if (settings->close_comments > BLK_CLOSE_NEVER) return BLK_UNSUPPORTED;
    if (settings->overtype_closed > BLK_CLOSED_NEVER) return BLK_UNSUPPORTED;
    if (settings->delete_closed > BLK_CLOSED_NEVER) return BLK_UNSUPPORTED;
    if (settings->surround > BLK_SURROUND_NEVER) return BLK_UNSUPPORTED;
    if (settings->multi_paste > BLK_PASTE_FULL) return BLK_UNSUPPORTED;
    if (settings->match_mode > BLK_MATCH_ANY_CASE || settings->reserved != 0)
        return BLK_UNSUPPORTED;
    BK_ASSERT(settings->flags <= SETTINGS_ALL);
    return bk_api_text_is_good(settings->word_separators, settings->word_separators_bytes)
               ? BLK_OK
               : BLK_INVALID;
}

static bool flag(uint32_t flags, uint32_t one) {
    BK_ASSERT(one != 0);
    BK_ASSERT((one & (one - 1U)) == 0);
    return (flags & one) != 0;
}

// `autoIndent` goes from full to none in the API, and the other way in the core.
static bk_indent_level indent_of(uint32_t auto_indent) {
    BK_ASSERT(auto_indent <= BLK_INDENT_NONE);
    BK_ASSERT((uint32_t)BK_LEVEL_FULL == BLK_INDENT_NONE);
    return (bk_indent_level)(BLK_INDENT_NONE - auto_indent);
}

// Without the order of lines of the app, which needs the editor.
static bk_editor_settings settings_plain(const blk_editor_settings *settings) {
    BK_ASSERT(settings_check(settings) == BLK_OK);
    const uint32_t flags = settings->flags;
    const uint32_t tab_size = usual_or(settings->tab_size, TAB_SIZE_USUAL);
    return (bk_editor_settings){
        .tab_size = tab_size,
        .indent_size = usual_or(settings->indent_size, tab_size),
        .cursors_limit = usual_or(settings->cursors_limit, CURSORS_USUAL),
        .page_size = usual_or(settings->page_size, 1),
        .is_inserting_spaces = !flag(flags, BLK_SETTING_TABS),
        .is_sticky_tab_stops = flag(flags, BLK_SETTING_STICKY_TAB_STOPS),
        .is_merging_overlaps = !flag(flags, BLK_SETTING_KEEPS_OVERLAPS),
        .is_using_tab_stops = !flag(flags, BLK_SETTING_IGNORES_TAB_STOPS),
        .is_overtyping = flag(flags, BLK_SETTING_OVERTYPE),
        .is_trimming = !flag(flags, BLK_SETTING_KEEPS_AUTO_SPACES),
        .auto_indent = indent_of(settings->auto_indent),
        .close_brackets = (bk_auto_close)settings->close_brackets,
        .close_quotes = (bk_auto_close)settings->close_quotes,
        .close_comments = (bk_auto_close)settings->close_comments,
        .overtype_closed = (bk_closed_edit)settings->overtype_closed,
        .delete_closed = (bk_closed_edit)settings->delete_closed,
        .surround = (bk_auto_surround)settings->surround,
        .word_separators = {.text = settings->word_separators,
            .size = (uint32_t)settings->word_separators_bytes},
        .multi_paste = (bk_multi_paste)settings->multi_paste,
        .is_overtyping_paste = !flag(flags, BLK_SETTING_PASTE_INSERTS),
        .is_cutting_lines = !flag(flags, BLK_SETTING_EMPTY_CUTS_NOTHING),
        .is_comment_spaced = !flag(flags, BLK_SETTING_COMMENT_NO_SPACE),
        .is_comment_skipping_blank = !flag(flags, BLK_SETTING_COMMENT_BLANKS),
        .is_trimming_on_delete = flag(flags, BLK_SETTING_TRIMS_ON_DELETE),
        .is_read_only = flag(flags, BLK_SETTING_READ_ONLY),
        .match_mode = (bk_match_mode)settings->match_mode,
        .is_indenting_pasted_strings = !flag(flags, BLK_SETTING_PASTE_STRINGS_KEPT),
        .is_indenting_pastes = flag(flags, BLK_SETTING_PASTE_INDENTS),
        .compare = NULL,
        .compare_context = NULL,
    };
}

static bk_editor_settings settings_inside(api_editor *self, const blk_editor_settings *settings) {
    BK_ASSERT(self != NULL);
    bk_editor_settings inside = settings_plain(settings);
    BK_ASSERT(inside.compare == NULL);
    self->settings = *settings;
    if (settings->compare != NULL) {
        inside.compare = api_compare;
        inside.compare_context = self;
    }
    return inside;
}

static void page_set(api_editor *self) {
    const uint32_t seen = self->view == NULL ? 0 : self->page_seen;
    const uint32_t page = self->settings.page_size > 0 ? self->settings.page_size : seen;
    BK_ASSERT(self->view != NULL || seen == 0);
    self->editor.settings.page_size = page > 0 ? page : 1U;
    BK_ASSERT(self->editor.settings.page_size > 0);
}

blk_result blk_editor_settings_set(blk_editor *editor, const blk_editor_settings *settings) {
    api_editor *self = api_of(editor);
    BK_ASSERT(settings != NULL);
    blk_editor_settings own;
    blk_result known = bk_app_editor_settings_read(&own, settings);
    if (known == BLK_OK) known = settings_check(&own);
    if (known != BLK_OK) return known;
    const bk_editor_settings inside = settings_inside(self, &own);
    bk_editor_settings_set(&self->editor, &inside);
    page_set(self);
    if (self->brackets != NULL) bk_bracket_pairs_tab_size(self->brackets, inside.tab_size);
    if (self->indents != NULL) bk_api_indents_tab_set(self->indents, inside.tab_size);
    if (self->view != NULL) bk_api_view_refresh(self->view);
    BK_ASSERT(self->editor.settings.tab_size > 0);
    return BLK_OK;
}

static const api_editor *api_of_const(const blk_editor *editor) {
    BK_ASSERT(editor != NULL);
    const api_editor *same = (const api_editor *)editor;
    BK_ASSERT(same->editor.document != NULL);
    return same;
}

blk_result blk_editor_settings_get(const blk_editor *editor, blk_editor_settings *settings) {
    const api_editor *self = api_of_const(editor);
    BK_ASSERT(settings != NULL);
    const blk_result known = bk_app_editor_settings_fits(settings);
    if (known != BLK_OK) return known;
    BK_ASSERT(settings_check(&self->settings) == BLK_OK);
    bk_app_editor_settings_write(settings, &self->settings);
    return BLK_OK;
}

blk_document *blk_editor_document(const blk_editor *editor) {
    const api_editor *self = api_of_const(editor);
    BK_ASSERT(self->editor.document != NULL);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    return (blk_document *)self->editor.document;
}

void blk_editor_use_start(blk_editor *editor) {
    bk_users *users = bk_api_editor_users(editor);
    bk_users *used = NULL;
    bk_users_use(&used, users);
    BK_ASSERT(used == users);
    BK_ASSERT(bk_users_has_any(users));
}

void blk_editor_use_end(blk_editor *editor) {
    bk_users *used = bk_api_editor_users(editor);
    BK_ASSERT(bk_users_has_any(used));
    bk_users_use(&used, NULL);
    BK_ASSERT(used == NULL);
}

bk_editor *bk_api_editor(blk_editor *editor) {
    api_editor *self = api_of(editor);
    BK_ASSERT(self->editor.document != NULL);
    BK_ASSERT(self->cursors_max > 0);
    return &self->editor;
}

bk_users *bk_api_editor_users(blk_editor *editor) {
    api_editor *self = api_of(editor);
    BK_ASSERT(self->used[USES_DOCUMENT] != NULL);
    BK_ASSERT(self->cursors_max > 0);
    return &self->users;
}

uint64_t bk_api_editor_colours_times(blk_editor *editor) {
    const api_editor *self = api_of(editor);
    BK_ASSERT(self->editor.tokens.colours == NULL || self->colours_times > 0);
    return self->colours_times;
}

void bk_api_editor_colours_use(blk_editor *editor, bk_users *colours) {
    api_editor *self = api_of(editor);
    if (self->used[USES_COLOURS] != colours) self->colours_times += 1;
    BK_ASSERT(colours == NULL || self->editor.tokens.colours != NULL);
    bk_users_use(&self->used[USES_COLOURS], colours);
    BK_ASSERT(self->used[USES_COLOURS] == colours);
}

blk_view *bk_api_editor_view(blk_editor *editor) {
    const api_editor *self = api_of(editor);
    BK_ASSERT(self->editor.document != NULL);
    BK_ASSERT(self->view != NULL || self->page_seen == 0);
    return self->view;
}

void bk_api_editor_view_set(blk_editor *editor, blk_view *view, uint32_t page_size) {
    api_editor *self = api_of(editor);
    BK_ASSERT(view == NULL || page_size > 0);
    BK_ASSERT(self->view == NULL || view == NULL || self->view == view);
    self->view = view;
    self->page_seen = page_size;
    page_set(self);
}

// Making and destroying --------------------------------------------------------------------------

// None of them is so large that a sum of some of them goes around.
static bool limits_are_good(const blk_editor_options *options) {
    BK_ASSERT(options != NULL);
    const uint32_t all[] = {options->cursors_max, options->edits_max, options->text_bytes_max,
        options->undo_groups_max, options->undo_selections_max, options->line_bytes_max,
        options->closed_max, options->compose_bytes_max, options->sort_lines_max,
        options->cursor_undo_selections_max, options->find_bytes_max, options->snippet_markers_max,
        options->snippet_bytes_max, options->snippet_edits_max, options->linked_ranges_max};
    for (uint32_t at = 0; at < sizeof(all) / sizeof(all[0]); at += 1) {
        if (all[at] >= EDITOR_LIMIT_MAX) return false;
    }
    BK_ASSERT(options->edits_max < EDITOR_LIMIT_MAX);
    return options->snippet_markers_max != 1; // The snippet is one, and what it has is another.
}

static blk_result editor_options_check(const blk_editor_options *options) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(options->size > 0);
    if (options->document == NULL || !limits_are_good(options)) return BLK_INVALID;
    if (!bk_app_allocator_is_good(&options->allocator)) return BLK_INVALID;
    return options->settings == NULL ? BLK_INVALID : settings_check(options->settings);
}

// Its settings have a version of their own. `own` has the ones of `settings`.
static blk_result options_read(
    blk_editor_options *own, blk_editor_settings *settings, const blk_editor_options *options) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(own != options);
    blk_result known = bk_app_editor_options_read(own, options);
    if (known != BLK_OK) return known;
    const blk_editor_settings usual = {.size = sizeof(usual)};
    const blk_editor_settings *given = own->settings == NULL ? &usual : own->settings;
    known = bk_app_editor_settings_read(settings, given);
    if (known != BLK_OK) return known;
    own->settings = settings;
    return editor_options_check(own);
}

static bk_editor_options options_inside(const blk_editor_options *options) {
    BK_ASSERT(editor_options_check(options) == BLK_OK);
    const bk_lexer_limits lexer = bk_lexer_limits_usual();
    const uint32_t selections = usual_or(options->undo_selections_max, SELECTIONS_USUAL);
    const uint32_t cursors = usual_or(options->cursors_max, CURSORS_USUAL);
    // The pairs that one letter closes, one at each cursor, fit.
    const uint32_t closed_usual = cursors > CLOSED_USUAL ? cursors : CLOSED_USUAL;
    BK_ASSERT(lexer.ways_max > 0);
    return (bk_editor_options){
        .document = bk_api_document(options->document),
        .cursors_max = cursors,
        .edits_max = usual_or(options->edits_max, EDITS_USUAL),
        .text_bytes_max = usual_or(options->text_bytes_max, TEXT_BYTES_USUAL),
        .undo_groups_max = usual_or(options->undo_groups_max, UNDO_GROUPS_USUAL),
        .undo_selections_max = selections,
        .line_bytes_max = usual_or(options->line_bytes_max, LINE_BYTES_USUAL),
        .pattern_ways_max = lexer.ways_max,
        .pattern_marks_words = lexer.marks_words,
        .closed_max = options->closed_max == 0 ? closed_usual : options->closed_max,
        .compose_bytes_max = usual_or(options->compose_bytes_max, LINE_BYTES_USUAL),
        .sort_lines_max = usual_or(options->sort_lines_max, SORT_LINES_USUAL),
        .cursor_undo_selections_max = usual_or(
            options->cursor_undo_selections_max, SELECTIONS_USUAL),
        .find_bytes_max = usual_or(options->find_bytes_max, FIND_BYTES_USUAL),
        .snippets = {.markers_max = usual_or(options->snippet_markers_max, SNIPPET_MARKERS_USUAL),
            .text_bytes_max = usual_or(options->snippet_bytes_max, SNIPPET_BYTES_USUAL)},
        .links_max = usual_or(options->linked_ranges_max, LINKS_USUAL),
        .settings = settings_plain(options->settings),
    };
}

// The same layout when it measures and when it makes.
static api_editor *api_layout(
    bk_arena *arena, const bk_editor_options *inside, uint32_t snippet_edits_max) {
    BK_ASSERT(inside->cursors_max > 0);
    api_editor *self = bk_arena_take(arena, sizeof(api_editor), alignof(api_editor));
    const uint64_t cursors = inside->cursors_max;
    bk_selection *selections = bk_arena_take(
        arena, sizeof(bk_selection) * cursors, alignof(bk_selection));
    bk_copied *copied = bk_arena_take(arena, sizeof(bk_copied) * cursors, alignof(bk_copied));
    const uint64_t links_max = inside->links_max;
    bk_link *links = bk_arena_take(arena, sizeof(bk_link) * links_max, alignof(bk_link));
    bk_name *texts = bk_arena_take(arena, sizeof(bk_name) * cursors, alignof(bk_name));
    bk_snippet_edit *snippet_edits = bk_arena_take(
        arena, sizeof(bk_snippet_edit) * snippet_edits_max, alignof(bk_snippet_edit));
    const bk_editor editor = bk_editor_create(arena, inside);
    if (bk_arena_is_measuring(arena)) return NULL;
    BK_ASSERT(self != NULL);
    self->editor = editor;
    self->selections = selections;
    self->copied = copied;
    self->links = links;
    self->texts = texts;
    self->snippet_edits = snippet_edits;
    self->snippet_edits_max = snippet_edits_max;
    self->cursors_max = inside->cursors_max;
    self->view = NULL;
    self->brackets = NULL;
    self->indents = NULL;
    self->folds = NULL;
    self->completion = NULL;
    self->signatures = NULL;
    self->formatting = NULL;
    self->growing = NULL;
    self->grow_options = (bk_grow_options){.has_lines = false};
    self->event = (event_told){.event = BK_COMPLETION_EVENT_OTHER};
    self->is_event_kept = false;
    self->is_typing = false;
    self->page_seen = 0;
    self->colours_times = 0;
    bk_users_open(&self->users);
    for (uint32_t what = 0; what < USES_COUNT; what += 1) self->used[what] = NULL;
    return self;
}

blk_result blk_editor_create(const blk_editor_options *options, blk_editor **editor) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(editor != NULL);
    blk_editor_options own;
    blk_editor_settings settings;
    const blk_result known = options_read(&own, &settings, options);
    if (known != BLK_OK) return known;
    const bk_editor_options inside = options_inside(&own);
    const uint32_t edits_max = usual_or(own.snippet_edits_max, SNIPPET_EDITS_USUAL);
    bk_arena arena = bk_arena_measure();
    (void)api_layout(&arena, &inside, edits_max);
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_editor *self = api_layout(&arena, &inside, edits_max);
    bk_arena_seal(&arena);
    BK_ASSERT((void *)self == (void *)arena.memory);
    self->allocator = own.allocator;
    self->size_bytes = arena.size_bytes;
    self->editor.settings = settings_inside(self, &settings);
    bk_users_use(&self->used[USES_DOCUMENT], &self->editor.document->users);
    *editor = (blk_editor *)self;
    return BLK_OK;
}

void blk_editor_destroy(blk_editor *editor) {
    api_editor *self = api_of(editor);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    BK_ASSERT(self->view == NULL); // The view goes first.
    BK_ASSERT(self->completion == NULL);
    BK_ASSERT(self->signatures == NULL);
    BK_ASSERT(self->formatting == NULL);
    BK_ASSERT(self->folds == NULL);
    BK_ASSERT(!bk_users_has_any(&self->users));
    bk_editor_leave(&self->editor);
    for (uint32_t what = 0; what < USES_COUNT; what += 1) bk_users_use(&self->used[what], NULL);
    BK_ASSERT(self->editor.anchors_count == 0);
    bk_app_memory_release(&self->allocator, self, self->size_bytes);
}

blk_result blk_editor_language_set(
    blk_editor *editor, const blk_languages *languages, uint32_t language) {
    api_editor *self = api_of(editor);
    uint32_t inside = BK_INDEX_NONE;
    if (!bk_api_language(languages, language, &inside)) return BLK_INVALID;
    const bool has_one = inside != BK_INDEX_NONE;
    const bk_languages *known = has_one ? bk_api_languages(languages) : NULL;
    bk_editor_language(&self->editor, known, inside);
    bk_users_use(&self->used[USES_LANGUAGES], known == NULL ? NULL : known->users);
    BK_ASSERT(self->editor.language == inside);
    BK_ASSERT((self->editor.languages != NULL) == has_one);
    return BLK_OK;
}

blk_result blk_editor_indents_set(blk_editor *editor, blk_document_indents *indents) {
    api_editor *self = api_of(editor);
    if (self->folds != NULL && indents != self->indents) return BLK_BUSY;
    BK_ASSERT(self->editor.document != NULL);
    if (indents != NULL) {
        if (bk_api_indents(indents)->document != self->editor.document) return BLK_INVALID;
        bk_api_indents_tab_set(indents, self->editor.settings.tab_size);
    }
    self->indents = indents;
    bk_users_use(&self->used[USES_INDENTS], indents == NULL ? NULL : bk_api_indents_users(indents));
    BK_ASSERT(self->folds == NULL || self->indents != NULL);
    return BLK_OK;
}

bk_indents *bk_api_editor_indents(blk_editor *editor) {
    api_editor *self = api_of(editor);
    if (self->indents == NULL) return NULL;
    bk_indents *inside = bk_api_indents(self->indents);
    BK_ASSERT(inside->document == self->editor.document);
    BK_ASSERT(inside->rules.tab_size > 0);
    return inside;
}

blk_folds *bk_api_editor_folds(blk_editor *editor) {
    api_editor *self = api_of(editor);
    BK_ASSERT(self->folds == NULL || self->indents != NULL);
    BK_ASSERT(self->editor.document != NULL);
    return self->folds;
}

void bk_api_editor_folds_set(blk_editor *editor, blk_folds *folds) {
    api_editor *self = api_of(editor);
    BK_ASSERT((folds == NULL) != (self->folds == NULL));
    BK_ASSERT(self->indents != NULL);
    self->folds = folds;
}

blk_result blk_editor_brackets_set(blk_editor *editor, blk_document_brackets *brackets) {
    api_editor *self = api_of(editor);
    bk_bracket_pairs *pairs = brackets == NULL ? NULL : bk_api_brackets(brackets);
    if (pairs != NULL && pairs->document != self->editor.document) return BLK_INVALID;
    self->brackets = pairs;
    bk_users_use(
        &self->used[USES_BRACKETS], brackets == NULL ? NULL : bk_api_brackets_users(brackets));
    BK_ASSERT(pairs == NULL || pairs->tokens != NULL);
    bk_brackets_index_set(&self->editor.brackets, pairs == NULL ? NULL : &pairs->index);
    if (pairs != NULL) bk_bracket_pairs_tab_size(pairs, self->editor.settings.tab_size);
    if (self->view != NULL) bk_api_view_forget(self->view);
    BK_ASSERT((self->brackets == NULL) == (brackets == NULL));
    return BLK_OK;
}

blk_completion *bk_api_editor_completion(blk_editor *editor) {
    const api_editor *self = api_of(editor);
    BK_ASSERT(self->cursors_max > 0);
    BK_ASSERT(self->editor.document != NULL);
    return self->completion;
}

void bk_api_editor_completion_set(blk_editor *editor, blk_completion *completion) {
    api_editor *self = api_of(editor);
    BK_ASSERT((self->completion == NULL) != (completion == NULL));
    if (self->is_typing) BK_SEEN(PROPOSALS_WHILE_TYPING);
    self->completion = completion;
    BK_ASSERT(self->completion == completion);
}

blk_signatures *bk_api_editor_signatures(blk_editor *editor) {
    const api_editor *self = api_of(editor);
    BK_ASSERT(self->editor.document != NULL);
    BK_ASSERT(self->cursors_max > 0);
    return self->signatures;
}

void bk_api_editor_signatures_set(blk_editor *editor, blk_signatures *signatures) {
    api_editor *self = api_of(editor);
    BK_ASSERT((self->signatures == NULL) != (signatures == NULL));
    self->signatures = signatures;
    BK_ASSERT(self->signatures == signatures);
}

blk_formatting *bk_api_editor_formatting(blk_editor *editor) {
    const api_editor *self = api_of(editor);
    BK_ASSERT(self->editor.document != NULL);
    BK_ASSERT(self->cursors_max > 0);
    return self->formatting;
}

void bk_api_editor_formatting_set(blk_editor *editor, blk_formatting *formatting) {
    api_editor *self = api_of(editor);
    BK_ASSERT((self->formatting == NULL) != (formatting == NULL));
    self->formatting = formatting;
    BK_ASSERT(self->formatting == formatting);
}

bk_bracket_pairs *bk_api_editor_brackets(blk_editor *editor) {
    api_editor *self = api_of(editor);
    BK_ASSERT(self->cursors_max > 0);
    BK_ASSERT(self->brackets == NULL || self->brackets->document == self->editor.document);
    return self->brackets;
}

void blk_editor_focus_set(blk_editor *editor, uint32_t has_focus) {
    api_editor *self = api_of(editor);
    // An app has one focus: the one that find reads, and the one whose events end the occurrences.
    bk_editor_text_focus(&self->editor, has_focus != 0);
    bk_editor_focus(&self->editor, has_focus != 0);
    BK_ASSERT(self->editor.has_focus == (has_focus != 0));
}

blk_result blk_editor_find_set(blk_editor *editor, const blk_find *find) {
    api_editor *self = api_of(editor);
    BK_ASSERT(find != NULL);
    blk_find own;
    const blk_result known = bk_app_find_read(&own, find);
    if (known != BLK_OK) return known;
    const bool is_good = (own.fields & ~BK_FIND_ALL) == 0 &&
                         (own.text != NULL || own.text_bytes == 0);
    if (!is_good) return BLK_INVALID;
    if (own.text_bytes > UINT32_MAX) return BLK_LIMIT_REACHED;
    if (!bk_api_text_is_good(own.text, own.text_bytes)) return BLK_INVALID;
    const bk_find_change change = {.fields = own.fields,
        .text = {.text = own.text, .size = (uint32_t)own.text_bytes},
        .is_revealed = own.is_revealed != 0,
        .is_regex = own.is_regex != 0,
        .is_whole_word = own.is_whole_word != 0,
        .is_matching_case = own.is_matching_case != 0};
    return bk_api_result(bk_editor_find(&self->editor, &change));
}

blk_result blk_editor_find_get(blk_editor *editor, blk_find *find) {
    api_editor *self = api_of(editor);
    BK_ASSERT(find != NULL);
    const blk_result known = bk_app_find_fits(find);
    if (known != BLK_OK) return known;
    const bk_find *inside = &self->editor.find;
    BK_ASSERT(inside->text != NULL || inside->text_bytes == 0);
    const blk_find own = {.fields = BK_FIND_ALL,
        .text_bytes = inside->text_bytes,
        .text = inside->text,
        .is_revealed = inside->is_revealed ? 1U : 0U,
        .is_regex = bk_find_is_regex(inside) ? 1U : 0U,
        .is_whole_word = bk_find_is_whole_word(inside) ? 1U : 0U,
        .is_matching_case = bk_find_is_matching_case(inside) ? 1U : 0U};
    bk_app_find_write(find, &own);
    return BLK_OK;
}

// Places -----------------------------------------------------------------------------------------

static bool spot_of(const bk_reader *reader, uint64_t place, bk_spot *spot) {
    BK_ASSERT(reader != NULL);
    BK_ASSERT(spot != NULL);
    if (!bk_reader_is_place(reader, place)) return false;
    *spot = bk_spot_at(reader, place);
    BK_ASSERT(bk_spot_byte(reader, *spot) == place);
    return true;
}

uint32_t blk_editor_selections(
    blk_editor *editor, blk_selection *selections, uint32_t selections_max) {
    api_editor *self = api_of(editor);
    BK_ASSERT(selections != NULL || selections_max == 0);
    const uint32_t count = bk_editor_selections(&self->editor, self->selections, self->cursors_max);
    BK_ASSERT(count > 0);
    BK_ASSERT(count <= self->cursors_max);
    const bk_reader reader = bk_document_reader(self->editor.document);
    for (uint32_t index = 0; index < count && index < selections_max; index += 1) {
        selections[index] = (blk_selection){
            .anchor = bk_spot_byte(&reader, self->selections[index].anchor),
            .cursor = bk_spot_byte(&reader, self->selections[index].place),
        };
    }
    return count;
}

blk_result blk_editor_link(blk_editor *editor, const blk_range *ranges, uint32_t ranges_count,
    blk_first_word first_word, void *context) {
    api_editor *self = api_of(editor);
    BK_ASSERT(ranges != NULL || ranges_count == 0);
    const bk_reader reader = bk_document_reader(self->editor.document);
    for (uint32_t index = 0; index < ranges_count; index += 1) {
        const blk_range *range = &ranges[index];
        if (range->start > range->end) return BLK_INVALID;
        if (!bk_reader_is_place(&reader, range->start)) return BLK_INVALID;
        if (!bk_reader_is_place(&reader, range->end)) return BLK_INVALID;
    }
    if (self->editor.is_in_sequence) return BLK_BUSY;
    bk_links_end(&self->editor);
    if (ranges_count == 0) return BLK_OK;
    if (ranges_count > self->editor.links.ranges_max) return BLK_LIMIT_REACHED;
    for (uint32_t index = 0; index < ranges_count; index += 1) {
        self->links[index] = (bk_link){.start = ranges[index].start, .end = ranges[index].end};
    }
    return bk_api_result(
        bk_links_set(&self->editor, self->links, ranges_count, first_word, context));
}

uint32_t blk_editor_linked(blk_editor *editor, blk_range *ranges, uint32_t ranges_max) {
    api_editor *self = api_of(editor);
    BK_ASSERT(ranges != NULL || ranges_max == 0);
    // What others did may have ended them.
    bk_editor_follow(&self->editor);
    const uint32_t count = self->editor.links.count;
    for (uint32_t index = 0; index < count && index < ranges_max; index += 1) {
        const bk_link range = bk_links_range(&self->editor, index);
        ranges[index] = (blk_range){.start = range.start, .end = range.end};
    }
    BK_ASSERT(count <= self->editor.links.ranges_max);
    return count;
}

blk_result blk_editor_word(blk_editor *editor, uint64_t place, blk_range *word) {
    api_editor *self = api_of(editor);
    BK_ASSERT(word != NULL);
    const bk_reader reader = bk_document_reader(self->editor.document);
    bk_spot spot = {.line = {0}, .column = 0};
    if (!spot_of(&reader, place, &spot)) return BLK_INVALID;
    bk_word found = {.start = 0};
    const bk_result result = bk_word_at_spot(&self->editor, spot, &found);
    if (result != BK_OK) return bk_api_result(result);
    BK_ASSERT(found.start < found.end);
    const uint64_t line = place - spot.column;
    *word = (blk_range){.start = line + found.start, .end = line + found.end};
    return BLK_OK;
}

static blk_result new_line_ask(blk_editor *editor, uint64_t place, uint32_t tab_size,
    uint32_t indent_size, uint32_t flags, blk_block_indent *found) {
    api_editor *self = api_of(editor);
    BK_ASSERT(found != NULL);
    if ((flags & ~BLK_HOW_WITHOUT_TOKENS) != 0) return BLK_UNSUPPORTED;
    if (tab_size > TAB_SIZE_MAX || indent_size > TAB_SIZE_MAX) return BLK_INVALID;
    const bk_reader reader = bk_document_reader(self->editor.document);
    bk_spot spot = {.line = {0}, .column = 0};
    if (!spot_of(&reader, place, &spot)) return BLK_INVALID;
    const bk_editor_settings *settings = &self->editor.settings;
    // As in the settings, an indentation without a size is a tab.
    const uint32_t indent_usual = tab_size > 0 ? tab_size : settings->indent_size;
    const bk_indent_asked asked = {.tab_size = usual_or(tab_size, settings->tab_size),
        .indent_size = usual_or(indent_size, indent_usual),
        .is_without_tokens = (flags & BLK_HOW_WITHOUT_TOKENS) != 0};
    uint32_t width = 0;
    uint32_t inside = 0;
    const bk_result result = bk_indent_new_line(&self->editor, spot, &asked, &width, &inside);
    if (result != BK_OK) return bk_api_result(result);
    BK_ASSERT(width != BK_INDEX_NONE);
    *found = (blk_block_indent){.inside = inside, .after = width};
    return BLK_OK;
}

blk_result blk_editor_new_line_indent(blk_editor *editor, uint64_t place, uint32_t tab_size,
    uint32_t indent_size, uint32_t flags, uint32_t *columns) {
    BK_ASSERT(columns != NULL);
    BK_ASSERT(editor != NULL);
    blk_block_indent found = {.inside = 0};
    const blk_result result = new_line_ask(editor, place, tab_size, indent_size, flags, &found);
    if (result == BLK_OK) *columns = found.after;
    return result;
}

blk_result blk_editor_new_block_indent(blk_editor *editor, uint64_t place, uint32_t tab_size,
    uint32_t indent_size, uint32_t flags, blk_block_indent *indent) {
    BK_ASSERT(indent != NULL);
    BK_ASSERT(editor != NULL);
    blk_block_indent found = {.inside = 0};
    const blk_result result = new_line_ask(editor, place, tab_size, indent_size, flags, &found);
    if (result != BLK_OK) return result;
    if (found.inside == BK_INDEX_NONE) return BLK_NOTHING_TO_DO;
    *indent = found;
    return BLK_OK;
}

blk_result blk_editor_block(blk_editor *editor, uint64_t place, blk_range *block) {
    api_editor *self = api_of(editor);
    BK_ASSERT(block != NULL);
    const bk_reader reader = bk_document_reader(self->editor.document);
    bk_spot spot = {.line = {0}, .column = 0};
    if (!spot_of(&reader, place, &spot)) return BLK_INVALID;
    bk_inside found = {.start = 0};
    if (!bk_block_at(&self->editor, bk_api_editor_brackets(editor), spot, &found)) {
        return BLK_NOTHING_TO_DO;
    }
    BK_ASSERT(found.start <= found.end);
    *block = (blk_range){.start = found.start, .end = found.end};
    return BLK_OK;
}

uint32_t blk_editor_copied(blk_editor *editor, blk_copied *copied, uint32_t copied_max) {
    api_editor *self = api_of(editor);
    BK_ASSERT(copied != NULL || copied_max == 0);
    // The cursors follow what others did first.
    bk_editor_follow(&self->editor);
    const uint32_t count = bk_paste_copied(&self->editor, self->copied, self->cursors_max);
    BK_ASSERT(count <= self->cursors_max);
    const bk_reader reader = bk_document_reader(self->editor.document);
    for (uint32_t index = 0; index < count && index < copied_max; index += 1) {
        const bk_copied *part = &self->copied[index];
        copied[index] = (blk_copied){.start = bk_spot_byte(&reader, part->range.anchor),
            .end = bk_spot_byte(&reader, part->range.place),
            .is_line = part->is_line ? 1U : 0U};
    }
    return count;
}

_Static_assert((uint32_t)BK_LIMIT_TEXT == BLK_FULL_TEXT, "a limit is the one of the app");
_Static_assert((uint32_t)BK_LIMIT_FIND == BLK_FULL_FIND, "a limit is the one of the app");
_Static_assert((uint32_t)BK_LIMIT_AUTHOR == BLK_FULL_AUTHOR, "a limit is the one of the app");

static blk_result editor_answer_check(const blk_editor_answer *answer) {
    return answer == NULL ? BLK_OK : bk_app_editor_answer_fits(answer);
}

// The number of the text, to know after a call whether it is another one.
static uint64_t content_of(const api_editor *self) {
    const bk_document *document = self->editor.document;
    BK_ASSERT(document != NULL);
    BK_ASSERT(document->content <= document->content_count);
    return document->content;
}

// `content` is the one of before the call.
static blk_result editor_answer_give(
    const api_editor *self, uint64_t content, const bk_done *done, blk_editor_answer *answer) {
    BK_ASSERT(done != NULL);
    BK_ASSERT(done->result != BK_OK || done->answer.missing_bytes == 0);
    if (answer != NULL) {
        const blk_editor_answer own = {
            .cursors_left_out = done->cursors_left_out,
            .missing_bytes = done->answer.missing_bytes,
            .undo_forgotten = done->answer.forgotten_records,
            .is_almost_full = done->answer.is_almost_full ? 1U : 0U,
            .line_needed = done->result == BK_NEEDS_TOKENS ? done->need.line : 0,
            .is_open = done->is_open ? 1U : 0U,
            .is_showing_find_options = done->is_showing_find_options ? 1U : 0U,
            .text_done = done->text_done,
            .transforms_left_out = done->transforms_left_out,
            .is_edited = content_of(self) != content ? 1U : 0U,
            .limit_full = (uint32_t)done->answer.limit,
        };
        bk_app_editor_answer_write(answer, &own);
    }
    return bk_api_result(done->result);
}

// What a command is for the proposals: where Monaco says that the cursors moved from.
static bk_completion_event completion_event(const blk_editor_command *command) {
    BK_ASSERT(command != NULL);
    BK_ASSERT(command->kind <= BK_API_DO_LAST);
    const uint32_t kind = command->kind;
    const bool is_keyboard = flag(command->flags, BLK_HOW_KEYBOARD);
    switch (kind) {
    case BLK_DO_TYPE:
        return is_keyboard ? BK_COMPLETION_EVENT_TYPED : BK_COMPLETION_EVENT_EDITED;
    case BLK_DO_COMPOSE:
        return BK_COMPLETION_EVENT_TYPED;
    case BLK_DO_COMPOSE_START:
        return BK_COMPLETION_EVENT_COMPOSE_START;
    case BLK_DO_COMPOSE_END:
        return BK_COMPLETION_EVENT_COMPOSE_END;
    case BLK_DO_CUT:
        return BK_COMPLETION_EVENT_CUT;
    case BLK_DO_DELETE_LEFT:
        return BK_COMPLETION_EVENT_DELETED_LEFT;
    case BLK_DO_DELETE_RIGHT:
    case BLK_DO_PASTE:
    case BLK_DO_TAB:
    case BLK_DO_OUTDENT:
        return BK_COMPLETION_EVENT_EDITED;
    default:
        break;
    }
    // The cursors, with the keys that move them. The ones that go by words say another thing.
    const bool is_move = (kind >= BLK_DO_LEFT && kind <= BLK_DO_SELECT_ALL) ||
                         kind == BLK_DO_ADD_UP || kind == BLK_DO_ADD_DOWN;
    return is_move ? BK_COMPLETION_EVENT_MOVED : BK_COMPLETION_EVENT_OTHER;
}

static bool command_is_of_mouse(uint32_t kind) {
    BK_ASSERT(kind <= BK_API_DO_LAST);
    switch (kind) {
    case BLK_DO_MOVE_TO:
    case BLK_DO_LAST_MOVE_TO:
    case BLK_DO_LINE_SELECT:
    case BLK_DO_LAST_LINE_SELECT:
    case BLK_DO_COLUMN_SELECT:
    case BLK_DO_CREATE_CURSOR:
    case BLK_DO_WORD_SELECT:
    case BLK_DO_LAST_WORD_SELECT:
        return true;
    default:
        return false;
    }
}

// The last letter of a text, or zero.
static uint32_t text_last(const uint8_t *text, uint64_t size) {
    BK_ASSERT(text != NULL || size == 0);
    BK_ASSERT(size <= UINT32_MAX);
    if (size == 0) return 0;
    uint64_t start = size - 1U;
    while (start > 0 && bk_utf8_is_tail(text[start])) start -= 1;
    return bk_utf8_point(&text[start]);
}

// What a command is for them, before it runs.
static event_told event_of(const blk_editor_command *command) {
    BK_ASSERT(command != NULL);
    BK_ASSERT(command->text_bytes <= UINT32_MAX);
    event_told told = {
        .event = completion_event(command), .is_mouse = command_is_of_mouse(command->kind)};
    const bool is_typed = command->kind == BLK_DO_TYPE && flag(command->flags, BLK_HOW_KEYBOARD);
    if (is_typed) told.typed_last = text_last(command->text, command->text_bytes);
    return told;
}

// The same once it ran: a letter that was refused is as if nobody had typed it. Going over one that
// closes a pair is not a refusal.
static event_told event_after(
    event_told told, const blk_editor_command *command, const bk_done *done) {
    BK_ASSERT(done->text_done <= command->text_bytes);
    BK_ASSERT(done->result != BK_OK || done->text_done == 0);
    if (done->result == BK_OK) return told;
    told.is_refused = true;
    if (told.typed_last != 0) told.typed_last = text_last(command->text, done->text_done);
    return told;
}

// Where a paste started, once the ranges that change together got their text: they only copy what
// is in one line, the one of the cursor.
static bk_spot paste_start_after(bk_spot start, const bk_done *done) {
    BK_ASSERT(done->result == BK_OK);
    const int64_t line = (int64_t)start.line.at + done->lines_linked;
    const int64_t column = (int64_t)start.column + done->columns_linked;
    BK_ASSERT(line <= UINT32_MAX);
    BK_ASSERT(column <= UINT32_MAX);
    return (bk_spot){
        .line = {line < 0 ? 0U : (uint32_t)line}, .column = column < 0 ? 0U : (uint32_t)column};
}

// Tells the objects that look at the editor what a command did. One that stays open tells it at
// its end, to the ones that there are then: what is kept is of the command, whoever comes or goes.
static void editor_tell(api_editor *self, event_told told, const bk_done *done) {
    BK_ASSERT(done != NULL);
    BK_ASSERT(told.event <= BK_COMPLETION_EVENT_EDITED);
    if (self->editor.is_in_sequence || self->is_typing) {
        if (!self->is_event_kept) self->event = told;
        self->is_event_kept = true;
        return;
    }
    event_told kept = self->is_event_kept ? self->event : told;
    self->is_event_kept = false;
    // It has to be asked again, and nothing happened yet.
    const bool is_waiting = done->result == BK_NEEDS_TOKENS || done->result == BK_NEEDS_WIDTHS;
    if (is_waiting && done->text_done == 0) return;
    if (self->completion != NULL && !kept.is_of_completion) {
        if (kept.is_refused) bk_api_completion_typed(self->completion, kept.typed_last);
        bk_api_completion_did(self->completion, kept.event);
    }
    if (self->signatures != NULL) {
        bk_api_signatures_did(self->signatures, kept.is_mouse, kept.typed_last);
    }
    if (self->formatting == NULL) return;
    const bool is_paste = kept.is_paste && done->result == BK_OK;
    if (is_paste) kept.paste_start = paste_start_after(kept.paste_start, done);
    bk_api_formatting_did(self->formatting, kept.typed_last, is_paste, kept.paste_start);
}

blk_result blk_editor_select(blk_editor *editor, const blk_selection *selections, uint32_t count,
    blk_editor_answer *answer) {
    api_editor *self = api_of(editor);
    BK_ASSERT(selections != NULL || count == 0);
    if (count == 0 || count > self->cursors_max) return BLK_INVALID;
    const blk_result known = editor_answer_check(answer);
    if (known != BLK_OK) return known;
    const bk_reader reader = bk_document_reader(self->editor.document);
    for (uint32_t index = 0; index < count; index += 1) {
        bk_selection *inside = &self->selections[index];
        if (!spot_of(&reader, selections[index].anchor, &inside->anchor)) return BLK_INVALID;
        if (!spot_of(&reader, selections[index].cursor, &inside->place)) return BLK_INVALID;
    }
    bk_scroll_state before = {.place = 0};
    if (self->view != NULL) before = bk_api_view_before(self->view);
    const uint64_t content = content_of(self);
    bk_done done = bk_editor_select(&self->editor, self->selections, count);
    if (self->view != NULL) bk_api_view_after(self->view, &before, &done);
    BK_ASSERT(done.cursors_left_out < count);
    // Selecting edits nothing: only the cursors change, unless a sequence waits.
    if (done.result != BK_BUSY) done.result = BK_OK;
    editor_tell(self, (event_told){.event = BK_COMPLETION_EVENT_OTHER}, &done);
    return editor_answer_give(self, content, &done, answer);
}

blk_result blk_editor_growing_set(blk_editor *editor, blk_growing *growing, uint32_t flags) {
    api_editor *self = api_of(editor);
    if ((flags & ~GROWS_ALL) != 0) return BLK_UNSUPPORTED;
    bk_grow *inside = growing == NULL ? NULL : bk_api_growing(growing);
    if (inside != NULL && inside->count_max < self->cursors_max) return BLK_INVALID;
    self->growing = inside;
    bk_users_use(&self->used[USES_GROWING], growing == NULL ? NULL : bk_api_growing_users(growing));
    self->grow_options = (bk_grow_options){
        .has_lines = flag(flags, BLK_GROW_LINES), .has_subwords = flag(flags, BLK_GROW_SUBWORDS)};
    BK_ASSERT((self->growing == NULL) == (growing == NULL));
    BK_ASSERT(inside == NULL || inside->count == 0);
    return BLK_OK;
}

uint32_t blk_editor_growing_get(const blk_editor *editor) {
    BK_ASSERT(editor != NULL);
    const bk_grow_options *options = &api_of_const(editor)->grow_options;
    const uint32_t flags = (options->has_lines ? BLK_GROW_LINES : 0U) |
                           (options->has_subwords ? BLK_GROW_SUBWORDS : 0U);
    BK_ASSERT((flags & ~GROWS_ALL) == 0);
    return flags;
}

uint32_t blk_editor_pairs_count(const blk_editor *editor) {
    BK_ASSERT(editor != NULL);
    const bk_closed *closed = &api_of_const(editor)->editor.closed;
    BK_ASSERT(closed->count <= closed->count_max);
    return closed->count;
}

// Commands ---------------------------------------------------------------------------------------

// The ways of words, cases and comments, by the command.
static uint32_t ways_of(uint32_t kind) {
    BK_ASSERT(kind <= BK_API_DO_LAST);
    switch (kind) {
    case BLK_DO_WORD_LEFT:
    case BLK_DO_WORD_RIGHT:
    case BLK_DO_WORD_DELETE_LEFT:
    case BLK_DO_WORD_DELETE_RIGHT:
        return BLK_WORD_PART + 1U;
    case BLK_DO_CASE:
        return BLK_CASE_KEBAB + 1U;
    case BLK_DO_LINE_COMMENT:
        return BLK_COMMENT_REMOVE + 1U;
    default:
        return 1U;
    }
}

static blk_result command_check(const blk_editor_command *command) {
    BK_ASSERT(command != NULL);
    if (command->kind > BK_API_DO_LAST || (command->flags & ~HOWS_ALL) != 0) return BLK_UNSUPPORTED;
    if (command->way >= ways_of(command->kind)) return BLK_UNSUPPORTED;
    if (!bk_api_text_is_good(command->text, command->text_bytes)) return BLK_INVALID;
    if (command->texts == NULL && command->texts_count > 0) return BLK_INVALID;
    if (command->reserved != 0) return BLK_UNSUPPORTED;
    for (uint32_t index = 0; index < command->texts_count; index += 1) {
        if (!bk_api_piece_is_good(&command->texts[index])) return BLK_INVALID;
    }
    BK_ASSERT(command->kind <= BK_API_DO_LAST);
    return BLK_OK;
}

// Whether a command is of the brackets, or grows or shrinks, and not of the editor of the core.
static bool kind_is_apart(uint32_t kind) {
    BK_ASSERT(kind <= BK_API_DO_LAST);
    _Static_assert(BLK_DO_BRACKET_JUMP < BLK_DO_SHRINK, "they are together");
    return kind >= BLK_DO_BRACKET_JUMP && kind <= BLK_DO_SHRINK;
}

// One of the commands of the core, of the brackets, or the ones that grow and shrink.
typedef struct command_asked {
    const bk_do *command; // Of the core, or NULL.
    uint32_t kind;        // Without it: BLK_DO_...
} command_asked;

// For a command of something that the editor does not have. While a sequence is open it is refused
// as all of them, or the app would believe that the sequence ended.
static bk_done command_nothing(const api_editor *self) {
    const bool is_open = self->editor.is_in_sequence;
    BK_ASSERT(self->editor.document != NULL);
    BK_ASSERT(!is_open || self->editor.document->is_locked);
    if (is_open) BK_SEEN(SEQUENCE_REFUSES);
    return (bk_done){.result = is_open ? BK_BUSY : BK_NOTHING_TO_DO, .is_open = is_open};
}

static bk_done command_do(api_editor *self, const command_asked *asked) {
    BK_ASSERT(asked->kind <= BK_API_DO_LAST);
    if (asked->command != NULL) {
        BK_ASSERT(asked->command->kind <= BK_DO_REPLACE_MATCHES);
        return bk_editor_do(&self->editor, asked->command);
    }
    BK_ASSERT(kind_is_apart(asked->kind));
    if (asked->kind >= BLK_DO_GROW) {
        if (self->growing == NULL) return command_nothing(self);
        return bk_grow_do(self->growing, self->brackets, &self->editor, self->grow_options,
            asked->kind == BLK_DO_GROW);
    }
    if (self->brackets == NULL) return command_nothing(self);
    bk_bracket_match match = {.selections = self->selections, .count_max = self->cursors_max};
    const bk_bracket_do which = (bk_bracket_do)(asked->kind - BLK_DO_BRACKET_JUMP);
    return bk_bracket_match_do(&match, self->brackets, &self->editor, which);
}

// The number of a command in the core, where the last ones follow others.
static bk_do_kind kind_inside(uint32_t kind) {
    BK_ASSERT(!kind_is_apart(kind));
    if (kind < BLK_DO_ADD_LINE_ENDS) return (bk_do_kind)kind;
    BK_ASSERT(kind <= BK_API_DO_LAST);
    return (bk_do_kind)(kind - BLK_DO_ADD_LINE_ENDS + (uint32_t)BK_DO_ADD_LINE_ENDS);
}

// Runs a command, and its view shows what it leaves on the screen.
static bk_done command_run(api_editor *self, const command_asked *command) {
    BK_ASSERT(self->cursors_max > 0);
    if (self->view == NULL) return command_do(self, command);
    const bk_scroll_state before = bk_api_view_before(self->view);
    const bk_done done = command_do(self, command);
    bk_api_view_after(self->view, &before, &done);
    BK_ASSERT(self->view != NULL);
    return done;
}

static bk_do command_inside(
    api_editor *self, const blk_editor_command *command, bk_spot spot, bk_spot from) {
    BK_ASSERT(command_check(command) == BLK_OK);
    const uint32_t flags = command->flags;
    // More texts than cursors cannot be one for each: the whole text goes to each cursor.
    const bool has_texts = command->texts_count > 0 && command->texts_count <= self->cursors_max;
    for (uint32_t index = 0; has_texts && index < command->texts_count; index += 1) {
        self->texts[index] = (bk_name){
            .text = command->texts[index].text, .size = (uint32_t)command->texts[index].text_bytes};
    }
    BK_ASSERT(command->text_bytes <= UINT32_MAX);
    return (bk_do){
        .kind = kind_inside(command->kind),
        .count = command->count,
        .spot = spot,
        .from = from,
        .aside = command->aside,
        .visible = command->visible,
        .is_selecting = flag(flags, BLK_HOW_SELECTING),
        .is_sticky = flag(flags, BLK_HOW_STICKY),
        .is_paged = flag(flags, BLK_HOW_PAGED),
        .is_whole_line = flag(flags, BLK_HOW_WHOLE_LINE),
        .is_continuing = flag(flags, BLK_HOW_CONTINUING),
        .is_keyboard = flag(flags, BLK_HOW_KEYBOARD),
        .is_whole_line_text = flag(flags, BLK_HOW_WHOLE_LINE_TEXT),
        .is_block = flag(flags, BLK_HOW_BLOCK),
        .text = command->text,
        .text_bytes = (uint32_t)command->text_bytes,
        .texts = has_texts ? self->texts : NULL,
        .texts_count = has_texts ? command->texts_count : 0,
        .units_before = command->units_before,
        .units_after = command->units_after,
        .units_moved = command->units_moved,
        .word = (bk_word_way)command->way,
        .is_spacing = flag(flags, BLK_HOW_SPACING),
        .is_word_only = flag(flags, BLK_HOW_WORD_ONLY),
        .is_down = flag(flags, BLK_HOW_DOWN),
        .case_way = (bk_case_way)command->way,
        .comment_way = (bk_comment_way)command->way,
        .is_auto_save = flag(flags, BLK_HOW_AUTO_SAVE),
        .is_copying = flag(flags, BLK_HOW_COPYING),
        .is_keeping_strings = flag(flags, BLK_HOW_KEEPING_STRINGS),
        .is_without_tokens = flag(flags, BLK_HOW_WITHOUT_TOKENS),
    };
}

blk_result blk_editor_do(
    blk_editor *editor, const blk_editor_command *command, blk_editor_answer *answer) {
    api_editor *self = api_of(editor);
    BK_ASSERT(command != NULL);
    blk_editor_command own;
    blk_result known = bk_app_editor_command_read(&own, command);
    if (known == BLK_OK) known = command_check(&own);
    if (known != BLK_OK) return known;
    known = editor_answer_check(answer);
    if (known != BLK_OK) return known;
    const bool is_undo = own.kind == BLK_DO_UNDO || own.kind == BLK_DO_REDO;
    if (is_undo && self->editor.document->refuses_undo) {
        const bk_done nothing = command_nothing(self);
        return editor_answer_give(self, content_of(self), &nothing, answer);
    }
    bk_spot spot = {.line = {0}, .column = 0};
    const bk_reader reader = bk_document_reader(self->editor.document);
    if (!spot_of(&reader, own.place, &spot)) return BLK_INVALID;
    bk_spot from = {.line = {0}, .column = 0};
    if (!spot_of(&reader, own.from, &from)) return BLK_INVALID;
    event_told told = event_of(&own);
    if (own.kind == BLK_DO_PASTE && self->formatting != NULL) {
        bk_editor_follow(&self->editor);
        const bk_selection main = bk_cursor_selection(&self->editor.cursors.cursors[0]);
        told.is_paste = true;
        told.paste_start = bk_selection_first(&main);
    }
    if (self->completion != NULL && told.event == BK_COMPLETION_EVENT_TYPED) {
        const bk_name text = {.text = own.text, .size = (uint32_t)own.text_bytes};
        bk_api_completion_type(self->completion, text);
    }
    const uint64_t content = content_of(self);
    bk_done done;
    if (kind_is_apart(own.kind)) {
        const command_asked asked = {.kind = own.kind};
        done = command_run(self, &asked);
    } else {
        const bk_do inside = command_inside(self, &own, spot, from);
        const command_asked asked = {.command = &inside};
        done = command_run(self, &asked);
    }
    // Any number of cursors may be left out: a text has more matches than an editor has cursors.
    BK_ASSERT(self->editor.cursors.count <= self->cursors_max);
    // Undo took out all that was pasted, and there is nothing to format.
    if (own.kind == BLK_DO_SEQUENCE_CANCEL) self->event.is_paste = false;
    editor_tell(self, event_after(told, &own, &done), &done);
    return editor_answer_give(self, content, &done, answer);
}

blk_result blk_editor_typing_start(blk_editor *editor, blk_piece text) {
    api_editor *self = api_of(editor);
    if (!bk_api_piece_is_good(&text)) return BLK_INVALID;
    if (self->is_typing || self->editor.is_in_sequence) return BLK_BUSY;
    const bool is_text = text.text_bytes > 0;
    if (is_text && self->completion != NULL) {
        const bk_name name = {.text = text.text, .size = (uint32_t)text.text_bytes};
        bk_api_completion_type(self->completion, name);
    }
    self->event = (event_told){
        .event = is_text ? BK_COMPLETION_EVENT_TYPED : BK_COMPLETION_EVENT_DELETED_LEFT,
        .typed_last = text_last(text.text, text.text_bytes)};
    self->is_event_kept = true;
    self->is_typing = true;
    BK_ASSERT(!self->editor.is_in_sequence);
    return BLK_OK;
}

void blk_editor_typing_end(blk_editor *editor) {
    api_editor *self = api_of(editor);
    BK_ASSERT(self->is_typing);
    self->is_typing = false;
    const event_told told = self->event;
    self->is_event_kept = false;
    BK_ASSERT(told.event != BK_COMPLETION_EVENT_OTHER);
    const bk_done done = {.result = BK_OK};
    editor_tell(self, told, &done);
}

void bk_api_editor_did(blk_editor *editor, const bk_done *done, bool is_of_completion) {
    api_editor *self = api_of(editor);
    BK_ASSERT(done != NULL);
    BK_ASSERT(!is_of_completion || !self->editor.is_in_sequence);
    editor_tell(self,
        (event_told){.event = BK_COMPLETION_EVENT_OTHER, .is_of_completion = is_of_completion},
        done);
}

blk_result bk_api_editor_full(bk_limit limit, blk_editor_answer *answer) {
    BK_ASSERT(limit > BK_LIMIT_FIXED);
    BK_ASSERT(editor_answer_check(answer) == BLK_OK);
    const blk_editor_answer own = {.limit_full = (uint32_t)limit};
    if (answer != NULL) bk_app_editor_answer_write(answer, &own);
    return BLK_LIMIT_REACHED;
}

blk_result bk_api_editor_edits(
    blk_editor *editor, const bk_do *command, blk_editor_answer *answer) {
    api_editor *self = api_of(editor);
    BK_ASSERT(command->kind == BK_DO_EDITS);
    BK_ASSERT(editor_answer_check(answer) == BLK_OK);
    if (self->editor.is_in_sequence) return BLK_BUSY;
    bk_do inside = *command;
    inside.is_apart = true;
    const command_asked asked = {.command = &inside};
    const uint64_t content = content_of(self);
    const bk_done done = command_run(self, &asked);
    editor_tell(self, (event_told){.event = BK_COMPLETION_EVENT_OTHER}, &done);
    return editor_answer_give(self, content, &done, answer);
}

// Snippets ---------------------------------------------------------------------------------------

blk_result bk_api_snippet_check(const blk_snippet *snippet) {
    BK_ASSERT(snippet != NULL);
    BK_ASSERT(BK_SNIPPET_OFFSET_MAX < INT32_MAX);
    if ((snippet->flags & ~SNIPPET_FLAGS_ALL) != 0) return BLK_UNSUPPORTED;
    if (snippet->edits == NULL && snippet->edits_count > 0) return BLK_INVALID;
    if (snippet->edits_count > 0 && snippet->text.text_bytes > 0) return BLK_INVALID;
    if (snippet->offset_minutes < -BK_SNIPPET_OFFSET_MAX) return BLK_INVALID;
    if (snippet->offset_minutes > BK_SNIPPET_OFFSET_MAX) return BLK_INVALID;
    if (snippet->time_ms < -BK_SNIPPET_TIME_MAX) return BLK_INVALID;
    if (snippet->time_ms > BK_SNIPPET_TIME_MAX) return BLK_INVALID;
    if (!bk_api_piece_is_good(&snippet->text) || !bk_api_piece_is_good(&snippet->path))
        return BLK_INVALID;
    if (!bk_api_piece_is_good(&snippet->relative_path)) return BLK_INVALID;
    if (!bk_api_piece_is_good(&snippet->workspace_name)) return BLK_INVALID;
    if (!bk_api_piece_is_good(&snippet->workspace_folder)) return BLK_INVALID;
    return (bk_api_piece_is_good(&snippet->clipboard) && bk_api_piece_is_good(&snippet->timezone))
               ? BLK_OK
               : BLK_INVALID;
}

// The edits of the app, as the core has them. False if one is not of the text.
static blk_result snippet_edits_read(api_editor *self, const blk_snippet *snippet) {
    BK_ASSERT(snippet->edits_count <= self->snippet_edits_max);
    BK_ASSERT(snippet->edits != NULL || snippet->edits_count == 0);
    const bk_reader reader = bk_document_reader(self->editor.document);
    for (uint32_t index = 0; index < snippet->edits_count; index += 1) {
        const blk_snippet_edit *edit = &snippet->edits[index];
        bk_snippet_edit *inside = &self->snippet_edits[index];
        if (edit->blanks > BLK_BLANKS_KEPT || edit->reserved != 0) return BLK_UNSUPPORTED;
        if (edit->start > edit->end || !bk_api_piece_is_good(&edit->text)) return BLK_INVALID;
        if (!spot_of(&reader, edit->start, &inside->range.anchor)) return BLK_INVALID;
        if (!spot_of(&reader, edit->end, &inside->range.place)) return BLK_INVALID;
        inside->text = bk_api_piece_name(&edit->text);
        inside->blanks = (bk_snippet_blanks)edit->blanks;
    }
    return BLK_OK;
}

bk_snippet_values bk_api_snippet_values(const blk_snippet *snippet) {
    BK_ASSERT(snippet != NULL);
    BK_ASSERT(bk_api_snippet_check(snippet) == BLK_OK);
    const uint32_t flags = snippet->flags;
    return (bk_snippet_values){
        .path = bk_api_piece_name(&snippet->path),
        .relative_path = bk_api_piece_name(&snippet->relative_path),
        .workspace_name = bk_api_piece_name(&snippet->workspace_name),
        .workspace_folder = bk_api_piece_name(&snippet->workspace_folder),
        .clipboard = bk_api_piece_name(&snippet->clipboard),
        .timezone = bk_api_piece_name(&snippet->timezone),
        .time_ms = snippet->time_ms,
        .random = {snippet->random_first, snippet->random_second},
        .offset_minutes = snippet->offset_minutes,
        .has_time = flag(flags, BLK_SNIPPET_HAS_TIME),
        .has_random = flag(flags, BLK_SNIPPET_HAS_RANDOM),
        .is_windows = flag(flags, BLK_SNIPPET_WINDOWS_PATHS),
    };
}

blk_result blk_editor_edit(
    blk_editor *editor, const blk_edit *edits, uint32_t count, blk_editor_answer *answer) {
    api_editor *self = api_of(editor);
    const blk_result known = editor_answer_check(answer);
    if (known != BLK_OK) return known;
    if (edits == NULL && count > 0) return BLK_INVALID;
    if (self->editor.is_in_sequence) return BLK_BUSY;
    const blk_result checked = bk_api_edits_check(
        self->editor.document, edits, count, BLK_EDIT_MOVES_ANCHORS);
    if (checked != BLK_OK) return checked;
    if (count == 0) return BLK_NOTHING_TO_DO;
    BK_ASSERT(edits != NULL);
    const bk_do command = {.kind = BK_DO_EDITS, .edits = edits, .edits_count = count};
    return bk_api_editor_edits(editor, &command, answer);
}

blk_result blk_editor_snippet(
    blk_editor *editor, const blk_snippet *snippet, blk_editor_answer *answer) {
    api_editor *self = api_of(editor);
    BK_ASSERT(snippet != NULL);
    blk_snippet own;
    blk_result known = bk_app_snippet_read(&own, snippet);
    if (known == BLK_OK) known = bk_api_snippet_check(&own);
    if (known != BLK_OK) return known;
    known = editor_answer_check(answer);
    if (known != BLK_OK) return known;
    // A list without edits, and no text either. With a text, that is the snippet.
    const bool has_text = own.edits_count == 0 && (own.edits == NULL || own.text.text_bytes > 0);
    if (!has_text && own.edits_count == 0) return BLK_NOTHING_TO_DO;
    if (own.edits_count > self->snippet_edits_max) {
        return bk_api_editor_full(BK_LIMIT_SNIPPET_EDITS, answer);
    }
    known = snippet_edits_read(self, &own);
    if (known != BLK_OK) return known;
    const uint32_t flags = own.flags;
    bk_snippet_values values = bk_api_snippet_values(&own);
    const bk_snippet_insert insert = {
        .text = bk_api_piece_name(&own.text),
        .edits = has_text ? NULL : self->snippet_edits,
        .edits_count = own.edits_count,
        .units_before = own.units_before,
        .units_after = own.units_after,
        .is_keeping_blanks = flag(flags, BLK_SNIPPET_KEEPING_BLANKS),
        .is_joined_to_last = flag(flags, BLK_SNIPPET_JOINED_TO_LAST),
        .is_joined_to_next = flag(flags, BLK_SNIPPET_JOINED_TO_NEXT),
        .values = &values,
    };
    BK_ASSERT(insert.edits_count <= self->snippet_edits_max);
    const bk_do inside = {.kind = BK_DO_SNIPPET,
        .snippet = &insert,
        .is_without_tokens = flag(flags, BLK_SNIPPET_WITHOUT_TOKENS)};
    const command_asked asked = {.command = &inside};
    const uint64_t content = content_of(self);
    const bk_done done = command_run(self, &asked);
    editor_tell(self, (event_told){.event = BK_COMPLETION_EVENT_OTHER}, &done);
    return editor_answer_give(self, content, &done, answer);
}

blk_result blk_editor_snippet_state(blk_editor *editor, blk_snippet_state *state) {
    api_editor *self = api_of(editor);
    BK_ASSERT(state != NULL);
    const blk_result known = bk_app_snippet_state_fits(state);
    if (known != BLK_OK) return known;
    bk_editor_follow(&self->editor);
    const bk_snippet_state inside = bk_snippets_state(&self->editor);
    const bool has_choice = inside.choice != BK_MARKER_NONE;
    BK_ASSERT(inside.is_open || !has_choice);
    const blk_snippet_state own = {
        .is_open = inside.is_open ? 1U : 0U,
        .has_previous = inside.has_previous ? 1U : 0U,
        .has_next = inside.has_next ? 1U : 0U,
        .options_count = has_choice ? self->editor.snippets.room.markers[inside.choice].count : 0,
        .choice_start = inside.choice_range.start,
        .choice_end = inside.choice_range.end,
    };
    bk_app_snippet_state_write(state, &own);
    return BLK_OK;
}

blk_result blk_editor_snippet_option(blk_editor *editor, uint32_t index, blk_piece *option) {
    api_editor *self = api_of(editor);
    BK_ASSERT(option != NULL);
    bk_editor_follow(&self->editor);
    const bk_snippet_state state = bk_snippets_state(&self->editor);
    const bk_snippet_room *room = &self->editor.snippets.room;
    if (state.choice == BK_MARKER_NONE) return BLK_INVALID;
    const bk_marker *choice = &room->markers[state.choice];
    if (index >= choice->count) return BLK_INVALID;
    const bk_name text = bk_slice_name(room, bk_marker_option(room, state.choice, index));
    *option = (blk_piece){.text = text.text, .text_bytes = text.size};
    return BLK_OK;
}
