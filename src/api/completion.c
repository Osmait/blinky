// The part of `blinky.h` about proposals. `src/features/completion_session.h` does the work, and
// here what the app gives is checked: most of it comes from a language server.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "api/pieces.h"
#include "base/app_memory.h"
#include "base/app_structs.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/users.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/snippet_variables.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "features/completion.h"
#include "features/completion_accept.h"
#include "features/completion_list.h"
#include "features/completion_model.h"
#include "features/completion_near.h"
#include "features/completion_session.h"
#include "features/fuzzy_text.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"
#include "view/scroll.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ITEMS_USUAL 10000U
#define ITEMS_MAX (1U << 24U)
#define BLOCKS_MAX 64U // `BLK_COMPLETION_BLOCKS_MAX`.
#define FLAGS_ALL 511U
#define PROPOSAL_FLAGS_ALL 63U
#define ACCEPT_FLAGS_ALL 127U
#define KINDS_ALL ((1U << (uint32_t)BK_COMPLETION_KINDS) - 1U)

_Static_assert(BLOCKS_MAX == BLK_COMPLETION_BLOCKS_MAX, "what the app may give");
_Static_assert(FLAGS_ALL == 2U * BLK_COMPLETION_LOCALITY - 1U, "every setting");
_Static_assert(PROPOSAL_FLAGS_ALL == 2U * BLK_PROPOSAL_EDITS - 1U, "all that one says");
_Static_assert(ACCEPT_FLAGS_ALL == 2U * BLK_ACCEPT_LATE - 1U, "every way to accept");
_Static_assert(BLK_PROPOSAL_KINDS == (uint32_t)BK_COMPLETION_KINDS, "the same number");
_Static_assert(BLK_PROPOSAL_SNIPPET == (uint32_t)BK_COMPLETION_SNIPPET, "the same number");
_Static_assert(BLK_COMPLETION_FROZEN == (uint32_t)BK_COMPLETION_FROZEN, "the same number");
_Static_assert(BLK_COMPLETION_FALL_BACK == (uint32_t)BK_COMPLETION_TASK_FALL_BACK, "the same");
_Static_assert(
    BLK_COMPLETION_INCOMPLETE == (uint32_t)BK_COMPLETION_CAUSE_INCOMPLETE, "the same number");
_Static_assert(
    BLK_QUICK_WITHOUT_GHOST == (uint32_t)BK_COMPLETION_QUICK_WITHOUT_GHOST, "the same number");
_Static_assert(BLK_FOCUS_QUICK == (uint32_t)BK_COMPLETION_FOCUS_QUICK, "the same number");
_Static_assert(BLK_ENTER_SMART == (uint32_t)BK_COMPLETION_ENTER_SMART, "the same number");
_Static_assert(BLK_SNIPPETS_NONE == (uint32_t)BK_COMPLETION_SNIPPETS_NONE, "the same number");
_Static_assert(BLK_COMPLETION_LAST == (uint32_t)BK_COMPLETION_GO_LAST, "the same number");
_Static_assert(
    BLK_COMPLETION_SOURCES_MAX == BK_COMPLETION_SOURCE_CHOICES, "the last one is of the core");

static bool answer_flag(uint32_t flags, uint32_t which) {
    BK_ASSERT(which != 0);
    BK_ASSERT((which & (which - 1U)) == 0);
    return (flags & which) != 0;
}

static uint32_t number_or(uint32_t asked, uint32_t usual) {
    BK_ASSERT(usual > 0);
    BK_ASSERT(usual < UINT32_MAX);
    return asked > 0 ? asked : usual;
}

// The proposals of an editor ---------------------------------------------------------------------

// One block of the allocator of the app: this, then the session.
typedef struct api_completion {
    bk_completion inside;
    bk_completion_edit *edits; // Of the app, while one is accepted.
    bk_completion_block blocks[BLOCKS_MAX];
    blk_allocator allocator;
    uint64_t memory_bytes;
    blk_editor *editor;
    blk_completion_settings settings; // As the app gave them.
    bk_users *picks;                  // What it uses.
    uint32_t left_out;                // Of the last answer.
    bool has_will_type;               // The app told that it is going to type.
} api_completion;

static api_completion *completion_of(blk_completion *completion) {
    BK_ASSERT(completion != NULL);
    api_completion *same = (api_completion *)completion;
    BK_ASSERT(same->memory_bytes > sizeof(*same));
    BK_ASSERT(same->inside.editor != NULL);
    return same;
}

// The picks remember the language of the text by its name.
static void completion_language(api_completion *self) {
    bk_completion *inside = &self->inside;
    const bk_editor *editor = inside->editor;
    BK_ASSERT(editor != NULL);
    BK_ASSERT(editor->languages != NULL || editor->language == BK_INDEX_NONE);
    inside->language_name = (bk_name){.text = NULL};
    if (editor->language == BK_INDEX_NONE) return;
    const bk_language *language = &editor->languages->languages[editor->language];
    inside->language_name = bk_names_at(&editor->languages->names, language->name);
}

blk_result blk_completion_settings_usual(blk_completion_settings *settings) {
    BK_ASSERT(settings != NULL);
    const blk_result known = bk_app_completion_settings_fits(settings);
    if (known != BLK_OK) return known;
    const bk_completion_settings usual = bk_completion_settings_usual();
    BK_ASSERT(usual.enter <= BK_COMPLETION_ENTER_SMART);
    uint32_t flags = 0;
    if (usual.has_deprecated) flags |= BLK_COMPLETION_DEPRECATED;
    if (usual.has_letters) flags |= BLK_COMPLETION_LETTERS;
    if (usual.has_commits) flags |= BLK_COMPLETION_COMMITS;
    if (usual.is_replacing) flags |= BLK_COMPLETION_REPLACE;
    if (usual.is_graceful) flags |= BLK_COMPLETION_GRACEFUL;
    if (usual.is_weak_allowed) flags |= BLK_COMPLETION_WEAK;
    if (usual.is_reopening) flags |= BLK_COMPLETION_REOPEN;
    if (usual.is_quiet_in_snippets) flags |= BLK_COMPLETION_QUIET_IN_SNIPPETS;
    if (usual.has_locality) flags |= BLK_COMPLETION_LOCALITY;
    const blk_completion_settings own = {.flags = flags,
        .quick_plain = usual.quick_plain,
        .quick_comments = usual.quick_comments,
        .quick_strings = usual.quick_strings,
        .snippets = usual.snippets,
        .focus = usual.focus,
        .enter = usual.enter,
        .hidden_kinds = usual.hidden_kinds};
    bk_app_completion_settings_write(settings, &own);
    return BLK_OK;
}

static blk_result choices_check(const blk_completion_settings *settings) {
    BK_ASSERT(settings != NULL);
    if (settings->reserved != 0) return BLK_UNSUPPORTED;
    if ((settings->flags & ~FLAGS_ALL) != 0) return BLK_UNSUPPORTED;
    if ((settings->hidden_kinds & ~KINDS_ALL) != 0) return BLK_UNSUPPORTED;
    if (settings->quick_plain > BLK_QUICK_WITHOUT_GHOST) return BLK_UNSUPPORTED;
    if (settings->quick_comments > BLK_QUICK_WITHOUT_GHOST) return BLK_UNSUPPORTED;
    if (settings->quick_strings > BLK_QUICK_WITHOUT_GHOST) return BLK_UNSUPPORTED;
    if (settings->snippets > BLK_SNIPPETS_NONE || settings->focus > BLK_FOCUS_QUICK)
        return BLK_UNSUPPORTED;
    return settings->enter > BLK_ENTER_SMART ? BLK_UNSUPPORTED : BLK_OK;
}

static bk_completion_settings choices_inside(const blk_completion_settings *settings) {
    BK_ASSERT(choices_check(settings) == BLK_OK);
    const uint32_t flags = settings->flags;
    BK_ASSERT((flags & ~FLAGS_ALL) == 0);
    return (bk_completion_settings){
        .quick_plain = (bk_completion_quick)settings->quick_plain,
        .quick_comments = (bk_completion_quick)settings->quick_comments,
        .quick_strings = (bk_completion_quick)settings->quick_strings,
        .snippets = (bk_completion_snippets)settings->snippets,
        .focus = (bk_completion_focus)settings->focus,
        .enter = (bk_completion_enter)settings->enter,
        .hidden_kinds = settings->hidden_kinds,
        .has_deprecated = answer_flag(flags, BLK_COMPLETION_DEPRECATED),
        .has_letters = answer_flag(flags, BLK_COMPLETION_LETTERS),
        .has_commits = answer_flag(flags, BLK_COMPLETION_COMMITS),
        .is_replacing = answer_flag(flags, BLK_COMPLETION_REPLACE),
        .is_graceful = answer_flag(flags, BLK_COMPLETION_GRACEFUL),
        .is_weak_allowed = answer_flag(flags, BLK_COMPLETION_WEAK),
        .is_reopening = answer_flag(flags, BLK_COMPLETION_REOPEN),
        .is_quiet_in_snippets = answer_flag(flags, BLK_COMPLETION_QUIET_IN_SNIPPETS),
        .has_locality = answer_flag(flags, BLK_COMPLETION_LOCALITY),
    };
}

static blk_result completion_options_check(const blk_completion_options *options) {
    BK_ASSERT(options != NULL);
    if (options->editor == NULL || options->picks == NULL) return BLK_INVALID;
    if (options->items_max > ITEMS_MAX || options->near_max > ITEMS_MAX) return BLK_INVALID;
    if (options->insert_bytes_max > INT32_MAX || options->text_bytes_max > INT32_MAX)
        return BLK_INVALID;
    if (options->typed_bytes_max > INT32_MAX || options->letters_max > ITEMS_MAX)
        return BLK_INVALID;
    if (options->edits_max > ITEMS_MAX || options->settings == NULL) return BLK_INVALID;
    return choices_check(options->settings);
}

// Its settings have a version of their own. `own` has the ones of `settings`.
static blk_result completion_options_read(blk_completion_options *own,
    blk_completion_settings *settings, const blk_completion_options *options) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(own != options);
    blk_result known = bk_app_completion_options_read(own, options);
    if (known != BLK_OK) return known;
    if (own->settings == NULL) {
        *settings = (blk_completion_settings){.size = sizeof(*settings)};
        known = blk_completion_settings_usual(settings);
    } else {
        known = bk_app_completion_settings_read(settings, own->settings);
    }
    if (known != BLK_OK) return known;
    own->settings = settings;
    return completion_options_check(own);
}

static bk_completion_limits completion_limits(const blk_completion_options *options) {
    BK_ASSERT(completion_options_check(options) == BLK_OK);
    BK_ASSERT(options->items_max <= ITEMS_MAX);
    const uint32_t items_max = number_or(options->items_max, ITEMS_USUAL);
    const bk_completion_limits usual = bk_completion_usual_limits(items_max);
    BK_ASSERT(usual.items_max == items_max);
    return (bk_completion_limits){.items_max = items_max,
        .text_bytes_max = number_or(options->text_bytes_max, usual.text_bytes_max),
        .near_max = options->near_max,
        .insert_bytes_max = number_or(options->insert_bytes_max, usual.insert_bytes_max),
        .edits_max = number_or(options->edits_max, usual.edits_max),
        .typed_bytes_max = number_or(options->typed_bytes_max, usual.typed_bytes_max),
        .letters_max = number_or(options->letters_max, usual.letters_max)};
}

// The same layout when it measures and when it makes. When it makes, `result` says whether the
// document has room for one more that follows it.
static api_completion *completion_layout(bk_arena *arena, const bk_completion_limits *limits,
    const blk_completion_options *options, bk_result *result) {
    api_completion *self = bk_arena_take(arena, sizeof(api_completion), alignof(api_completion));
    bk_completion_edit *edits = bk_arena_take(arena,
        (uint64_t)limits->edits_max * sizeof(bk_completion_edit), alignof(bk_completion_edit));
    bk_completion measured;
    bk_editor *editor = bk_api_editor(options->editor);
    BK_ASSERT((self == NULL) == bk_arena_is_measuring(arena));
    BK_ASSERT(limits->edits_max > 0);
    *result = bk_completion_create(self == NULL ? &measured : &self->inside, arena, limits, editor,
        bk_api_picks(options->picks));
    if (self != NULL) self->edits = edits;
    return self;
}

blk_result blk_completion_create(
    const blk_completion_options *options, blk_completion **completion) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(completion != NULL);
    blk_completion_options own;
    blk_completion_settings settings;
    const blk_result known = completion_options_read(&own, &settings, options);
    if (known != BLK_OK) return known;
    if (bk_api_editor_completion(own.editor) != NULL) return BLK_BUSY;
    const bk_completion_limits limits = completion_limits(&own);
    bk_result result = BK_OK;
    bk_arena arena = bk_arena_measure();
    (void)completion_layout(&arena, &limits, &own, &result);
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_completion *self = completion_layout(&arena, &limits, &own, &result);
    bk_arena_seal(&arena);
    BK_ASSERT(arena.used_bytes == arena.size_bytes);
    BK_ASSERT((void *)self == (void *)arena.memory);
    if (result != BK_OK) {
        bk_app_memory_release(&own.allocator, self, arena.size_bytes);
        return bk_api_result(result);
    }
    self->allocator = own.allocator;
    self->memory_bytes = arena.size_bytes;
    self->editor = own.editor;
    self->left_out = 0;
    self->has_will_type = false;
    self->picks = NULL;
    bk_users_use(&self->picks, bk_api_picks_users(own.picks));
    BK_ASSERT(self->inside.seen == BK_COMPLETION_HIDDEN);
    self->inside.settings = choices_inside(&settings);
    self->settings = settings;
    bk_api_editor_completion_set(own.editor, (blk_completion *)self);
    *completion = (blk_completion *)self;
    return BLK_OK;
}

void blk_completion_destroy(blk_completion *completion) {
    api_completion *self = completion_of(completion);
    BK_ASSERT(bk_api_editor_completion(self->editor) == completion);
    bk_api_editor_completion_set(self->editor, NULL);
    bk_completion_close(&self->inside);
    bk_users_use(&self->picks, NULL);
    BK_ASSERT(self->memory_bytes > sizeof(*self));
    bk_app_memory_release(&self->allocator, self, self->memory_bytes);
}

// The same, after any change of the text that nobody told it.
static api_completion *completion_now(blk_completion *completion) {
    api_completion *self = completion_of(completion);
    BK_ASSERT(self->inside.last_version <= self->inside.editor->document->version);
    if (self->inside.last_version != self->inside.editor->document->version) {
        blk_completion_follow(completion);
    }
    return self;
}

blk_result blk_completion_settings_set(
    blk_completion *completion, const blk_completion_settings *settings) {
    api_completion *self = completion_now(completion);
    BK_ASSERT(settings != NULL);
    blk_completion_settings own;
    blk_result known = bk_app_completion_settings_read(&own, settings);
    if (known == BLK_OK) known = choices_check(&own);
    if (known != BLK_OK) return known;
    BK_ASSERT(self->editor != NULL);
    // Monaco starts again when an option changes, and a list that was filtered with another one is
    // of no use.
    bk_completion_cancel(&self->inside);
    self->inside.settings = choices_inside(&own);
    self->settings = own;
    BK_ASSERT(self->inside.selected == BK_INDEX_NONE);
    return BLK_OK;
}

blk_result blk_completion_settings_get(
    const blk_completion *completion, blk_completion_settings *settings) {
    BK_ASSERT(completion != NULL);
    const api_completion *self = (const api_completion *)completion;
    BK_ASSERT(settings != NULL);
    const blk_result known = bk_app_completion_settings_fits(settings);
    if (known != BLK_OK) return known;
    BK_ASSERT(choices_check(&self->settings) == BLK_OK);
    bk_app_completion_settings_write(settings, &self->settings);
    return BLK_OK;
}

blk_result blk_completion_sources_set(
    blk_completion *completion, const blk_piece *letters, uint32_t count) {
    api_completion *self = completion_now(completion);
    BK_ASSERT(letters != NULL || count == 0);
    if (count > BLK_COMPLETION_SOURCES_MAX) return BLK_LIMIT_REACHED;
    bk_name names[BLK_COMPLETION_SOURCES_MAX];
    for (uint32_t index = 0; index < count; index += 1) {
        if (!bk_api_piece_is_good(&letters[index])) return BLK_INVALID;
        names[index] = bk_api_piece_name(&letters[index]);
    }
    BK_ASSERT(self->inside.letters_max > 0);
    return bk_api_result(bk_completion_sources_set(&self->inside, names, count));
}

void blk_completion_ghost_set(blk_completion *completion, uint32_t has_ghost) {
    api_completion *self = completion_of(completion);
    self->inside.has_ghost = has_ghost != 0;
    BK_ASSERT(self->inside.has_ghost == (has_ghost != 0));
}

// What the editor did ----------------------------------------------------------------------------

void bk_api_completion_did(blk_completion *completion, bk_completion_event event) {
    api_completion *self = completion_of(completion);
    BK_ASSERT(event != BK_COMPLETION_EVENT_COMMIT);
    BK_ASSERT(!self->inside.editor->is_in_sequence);
    self->has_will_type = false;
    completion_language(self);
    bk_completion_did(&self->inside, event);
}

void bk_api_completion_type(blk_completion *completion, bk_name text) {
    api_completion *self = completion_of(completion);
    BK_ASSERT(text.text != NULL || text.size == 0);
    if (self->has_will_type) return;
    // The app may have changed the text since the last command, and what is selected is read here.
    bk_editor_follow(self->inside.editor);
    const bool accepts = bk_completion_will_type(&self->inside, text, (bk_name){.text = NULL});
    BK_ASSERT(!accepts);
    self->has_will_type = true;
}

void bk_api_completion_typed(blk_completion *completion, uint32_t last) {
    api_completion *self = completion_of(completion);
    BK_ASSERT(last <= 0x10FFFFU);
    BK_ASSERT(!self->inside.editor->is_in_sequence);
    self->inside.typed_point = last;
}

void blk_completion_follow(blk_completion *completion) {
    api_completion *self = completion_of(completion);
    if (self->inside.editor->is_in_sequence) return;
    bk_api_completion_did(completion, BK_COMPLETION_EVENT_OTHER);
    BK_ASSERT(!self->has_will_type);
}

blk_result blk_completion_tick(blk_completion *completion, uint32_t *line_needed) {
    api_completion *self = completion_now(completion);
    BK_ASSERT(line_needed != NULL);
    *line_needed = 0;
    if (self->inside.editor->is_in_sequence) return BLK_BUSY;
    bk_tokens_need need = {.line = 0};
    completion_language(self);
    const bk_result result = bk_completion_tick(&self->inside, &need);
    BK_ASSERT(result != BK_NEEDS_TOKENS || self->inside.is_quick);
    if (result == BK_NEEDS_TOKENS) *line_needed = need.line;
    return bk_api_result(result);
}

blk_result blk_completion_ask(blk_completion *completion, uint32_t is_best) {
    api_completion *self = completion_now(completion);
    BK_ASSERT(self->editor != NULL);
    if (self->inside.editor->is_in_sequence) return BLK_BUSY;
    completion_language(self);
    if (is_best != 0) {
        bk_completion_best_ask(&self->inside);
    } else {
        bk_completion_ask(&self->inside);
    }
    BK_ASSERT(self->inside.request.number > 0);
    return BLK_OK;
}

void blk_completion_cancel(blk_completion *completion) {
    api_completion *self = completion_now(completion);
    bk_completion_cancel(&self->inside);
    BK_ASSERT(self->inside.seen == BK_COMPLETION_HIDDEN);
    BK_ASSERT(self->inside.selected == BK_INDEX_NONE);
}

// The answer of the app --------------------------------------------------------------------------

static bool unit_range_is_good(const blk_unit_range *range) {
    BK_ASSERT(range != NULL);
    if (range->line == UINT32_MAX || range->line_end == UINT32_MAX) return false;
    return range->line < range->line_end ||
           (range->line == range->line_end && range->start <= range->end);
}

static bk_completion_range unit_range_inside(const blk_unit_range *range) {
    BK_ASSERT(range != NULL);
    BK_ASSERT(range->line < UINT32_MAX);
    // Some servers write the largest number for the end of a line, and no line has so many.
    return (bk_completion_range){.line = range->line,
        .start = range->start < INT32_MAX ? range->start : INT32_MAX,
        .line_end = range->line_end,
        .end = range->end < INT32_MAX ? range->end : INT32_MAX};
}

static blk_result proposal_check(const blk_proposal *proposal) {
    BK_ASSERT(proposal != NULL);
    if (proposal->kind >= BLK_PROPOSAL_KINDS || proposal->reserved != 0) return BLK_UNSUPPORTED;
    if ((proposal->flags & ~PROPOSAL_FLAGS_ALL) != 0) return BLK_UNSUPPORTED;
    if (!bk_api_piece_is_good(&proposal->label) || !bk_api_piece_is_good(&proposal->filter))
        return BLK_INVALID;
    if (!bk_api_piece_is_good(&proposal->sort) || !bk_api_piece_is_good(&proposal->insert))
        return BLK_INVALID;
    if (!answer_flag(proposal->flags, BLK_PROPOSAL_RANGE)) return BLK_OK;
    return (unit_range_is_good(&proposal->range_insert) &&
               unit_range_is_good(&proposal->range_replace))
               ? BLK_OK
               : BLK_INVALID;
}

static bk_completion_proposal proposal_inside(const blk_proposal *proposal) {
    BK_ASSERT(proposal_check(proposal) == BLK_OK);
    const uint32_t flags = proposal->flags;
    BK_ASSERT((flags & ~PROPOSAL_FLAGS_ALL) == 0);
    bk_completion_proposal inside = {.label = bk_api_piece_name(&proposal->label),
        .filter = bk_api_piece_name(&proposal->filter),
        .sort = bk_api_piece_name(&proposal->sort),
        .insert = bk_api_piece_name(&proposal->insert),
        .kind = (bk_completion_kind)proposal->kind,
        .id = proposal->id,
        .has_range = answer_flag(flags, BLK_PROPOSAL_RANGE),
        .is_snippet = answer_flag(flags, BLK_PROPOSAL_TEMPLATE),
        .is_keeping_blanks = answer_flag(flags, BLK_PROPOSAL_KEEPS_BLANKS),
        .is_preselected = answer_flag(flags, BLK_PROPOSAL_PRESELECTED),
        .is_deprecated = answer_flag(flags, BLK_PROPOSAL_IS_DEPRECATED),
        .has_edits = answer_flag(flags, BLK_PROPOSAL_EDITS)};
    if (inside.has_range) {
        inside.range_insert = unit_range_inside(&proposal->range_insert);
        inside.range_replace = unit_range_inside(&proposal->range_replace);
    }
    return inside;
}

// Whether some text is one that this object gave: the list is empty before the texts are copied.
static bool proposal_is_own(const bk_completion_list *list, const blk_proposal *proposal) {
    const blk_piece *pieces[] = {
        &proposal->label, &proposal->filter, &proposal->sort, &proposal->insert};
    BK_ASSERT(list->texts != NULL);
    BK_ASSERT(list->texts_used <= list->texts_max);
    for (uint32_t index = 0; index < 4U; index += 1) {
        const blk_piece *one = pieces[index];
        if (bk_memory_has(list->texts, list->texts_max, one->text, one->text_bytes)) return true;
    }
    return false;
}

static blk_result answer_lists_check(
    const bk_completion_list *own, const blk_completion_answer *answer, uint64_t asked) {
    BK_ASSERT(answer != NULL);
    BK_ASSERT(answer->lists != NULL || answer->lists_count == 0);
    uint64_t left = asked;
    for (uint32_t index = 0; index < answer->lists_count; index += 1) {
        const blk_completion_list *list = &answer->lists[index];
        if (list->source >= BLK_COMPLETION_SOURCES_MAX) return BLK_INVALID;
        // One that was not asked keeps the proposals that it gave, and nobody answers twice.
        if (((left >> list->source) & 1U) == 0) return BLK_INVALID;
        left &= ~(UINT64_C(1) << list->source);
        if (list->reserved != 0) return BLK_UNSUPPORTED;
        if (list->proposals == NULL && list->count > 0) return BLK_INVALID;
        for (uint32_t at = 0; at < list->count; at += 1) {
            const blk_result known = proposal_check(&list->proposals[at]);
            if (known != BLK_OK) return known;
            if (proposal_is_own(own, &list->proposals[at])) return BLK_INVALID;
        }
    }
    return BLK_OK;
}

// The blocks go from the smallest one, and each one is around the one before.
static bool blocks_read(api_completion *self, const blk_completion_answer *answer) {
    const bk_reader reader = bk_document_reader(self->inside.editor->document);
    const uint64_t text_end = bk_reader_end(&reader).of[BK_SUM_BYTES];
    BK_ASSERT(answer->blocks_count <= BLOCKS_MAX);
    BK_ASSERT(answer->blocks != NULL || answer->blocks_count == 0);
    for (uint32_t index = 0; index < answer->blocks_count; index += 1) {
        const blk_range *block = &answer->blocks[index];
        if (block->start > block->end || block->end > text_end) return false;
        if (!bk_api_range_is_good(self->inside.editor->document, block->start, block->end)) {
            return false;
        }
        const blk_range *before = index == 0 ? block : &answer->blocks[index - 1U];
        if (block->start > before->start || block->end < before->end) return false;
        self->blocks[index] = (bk_completion_block){
            .start = (uint32_t)block->start, .end = (uint32_t)block->end};
    }
    return true;
}

blk_result blk_completion_answer_give(
    blk_completion *completion, const blk_completion_answer *answer) {
    api_completion *self = completion_now(completion);
    BK_ASSERT(answer != NULL);
    blk_completion_answer own;
    blk_result known = bk_app_completion_answer_read(&own, answer);
    if (known != BLK_OK) return known;
    if (own.reserved != 0) return BLK_UNSUPPORTED;
    if (own.lists == NULL && own.lists_count > 0) return BLK_INVALID;
    if (own.blocks == NULL && own.blocks_count > 0) return BLK_INVALID;
    if (own.blocks_count > BLOCKS_MAX) return BLK_LIMIT_REACHED;
    if (self->inside.editor->is_in_sequence) return BLK_BUSY;
    // One that comes late is of no use, and its places may no longer be of the text.
    const bk_completion_request *request = &self->inside.request;
    if (!request->is_waiting || request->number != own.request) return BLK_NOTHING_TO_DO;
    known = answer_lists_check(&self->inside.list, &own, request->sources);
    if (known != BLK_OK) return known;
    if (!blocks_read(self, &own)) return BLK_INVALID;
    completion_language(self);
    const bool is_open = bk_completion_open(&self->inside, own.request);
    BK_ASSERT(is_open);
    BK_ASSERT(self->inside.kept == 0);
    self->left_out = 0;
    for (uint32_t index = 0; index < own.lists_count; index += 1) {
        const blk_completion_list *list = &own.lists[index];
        for (uint32_t at = 0; at < list->count; at += 1) {
            const bk_completion_proposal inside = proposal_inside(&list->proposals[at]);
            self->left_out += bk_completion_add_some(
                &self->inside, list->source, list->is_incomplete != 0, &inside, 1);
        }
    }
    bk_completion_show(&self->inside, self->blocks, own.blocks_count);
    return BLK_OK;
}

// What is seen -----------------------------------------------------------------------------------

static uint32_t shown_count(const bk_completion *inside) {
    BK_ASSERT(inside->seen <= BK_COMPLETION_FROZEN);
    BK_ASSERT(inside->model.shown_count <= inside->list.count);
    return inside->seen >= BK_COMPLETION_OPEN ? inside->model.shown_count : 0;
}

static blk_completion_state completion_state(const api_completion *self) {
    const bk_completion *inside = &self->inside;
    const bk_completion_request *request = &inside->request;
    blk_completion_state own = {.selected = BLK_COMPLETION_NONE, .best = BLK_COMPLETION_NONE};
    // The text is another one: the next call closes what there was, or looks at it again.
    if (inside->last_version != inside->editor->document->version) return own;
    const bool has_best = inside->task == BK_COMPLETION_TASK_ACCEPT;
    own = (blk_completion_state){.seen = (uint32_t)inside->seen,
        .count = shown_count(inside),
        .selected = inside->selected == BK_INDEX_NONE ? BLK_COMPLETION_NONE : inside->selected,
        .is_quick = inside->is_quick ? 1U : 0U,
        .is_enter = bk_completion_is_enter(inside) ? 1U : 0U,
        .task = (uint32_t)inside->task,
        .best = has_best ? inside->best_at : BLK_COMPLETION_NONE,
        .left_out = self->left_out,
        .others_are_ready = bk_completion_has_others(inside) ? 1U : 0U};
    if (!request->is_waiting) return own;
    own.request = request->number;
    own.cause = (uint32_t)request->cause;
    own.letter = request->cause == BK_COMPLETION_CAUSE_LETTER ? request->letter : 0;
    own.sources = request->sources;
    own.line = request->spot.line.at;
    own.unit = inside->context.column;
    BK_ASSERT(own.request > 0);
    BK_ASSERT(own.count <= inside->list.count);
    return own;
}

blk_result blk_completion_state_get(const blk_completion *completion, blk_completion_state *state) {
    BK_ASSERT(completion != NULL);
    BK_ASSERT(state != NULL);
    const blk_result known = bk_app_completion_state_fits(state);
    if (known != BLK_OK) return known;
    const blk_completion_state own = completion_state((const api_completion *)completion);
    bk_app_completion_state_write(state, &own);
    return BLK_OK;
}

// The options of a snippet have a source of their own, which is another number for the app.
static uint32_t source_of(uint32_t inside) {
    BK_ASSERT(inside <= BK_COMPLETION_SOURCE_CHOICES);
    BK_ASSERT(BK_COMPLETION_SOURCE_CHOICES < BLK_COMPLETION_CHOICES);
    return inside == BK_COMPLETION_SOURCE_CHOICES ? BLK_COMPLETION_CHOICES : inside;
}

blk_result blk_completion_get(blk_completion *completion, uint32_t at, blk_completion_item *item) {
    api_completion *self = completion_now(completion);
    BK_ASSERT(item != NULL);
    if (at >= shown_count(&self->inside)) return BLK_INVALID;
    const uint32_t index = bk_completion_model_item(&self->inside.model, at);
    BK_ASSERT(index < self->inside.list.count);
    const bk_completion_item *inside = &self->inside.list.items[index];
    const bk_name label = bk_completion_item_label(&self->inside.list, index);
    *item = (blk_completion_item){.label = {.text = label.text, .text_bytes = label.size},
        .id = inside->id,
        .source = source_of(inside->source),
        .kind = inside->kind};
    return BLK_OK;
}

uint32_t blk_completion_letters(
    blk_completion *completion, uint32_t at, uint32_t *places, uint32_t places_max) {
    api_completion *self = completion_now(completion);
    BK_ASSERT(places != NULL || places_max == 0);
    if (at >= shown_count(&self->inside)) return 0;
    uint32_t found[BK_FUZZY_LETTERS_MAX];
    uint32_t count = 0;
    bk_completion_model_places(&self->inside.model, at, found, &count);
    BK_ASSERT(count <= BK_FUZZY_LETTERS_MAX);
    for (uint32_t index = 0; index < count && index < places_max; index += 1) {
        places[index] = found[index];
    }
    return count;
}

blk_result blk_completion_select(blk_completion *completion, uint32_t go) {
    api_completion *self = completion_now(completion);
    if (go > BLK_COMPLETION_LAST) return BLK_UNSUPPORTED;
    BK_ASSERT(self->inside.seen <= BK_COMPLETION_FROZEN);
    if (shown_count(&self->inside) == 0) return BLK_NOTHING_TO_DO;
    bk_completion_select(&self->inside, (bk_completion_go)go);
    BK_ASSERT(self->inside.selected < self->inside.model.shown_count);
    return BLK_OK;
}

blk_result blk_completion_select_at(blk_completion *completion, uint32_t at) {
    api_completion *self = completion_now(completion);
    if (at >= shown_count(&self->inside)) return BLK_INVALID;
    BK_ASSERT(self->inside.seen >= BK_COMPLETION_OPEN);
    bk_completion_select_at(&self->inside, at);
    BK_ASSERT(self->inside.selected == at);
    return BLK_OK;
}

uint32_t blk_completion_is_word_end(blk_completion *completion) {
    api_completion *self = completion_now(completion);
    BK_ASSERT(self->inside.editor->cursors.count > 0);
    return bk_completion_is_word_end(&self->inside) ? 1U : 0U;
}

// Accepting --------------------------------------------------------------------------------------

// The edits of a server are in lines and units, and one that is not of the text is wrong.
static bool edits_read(api_completion *self, const blk_unit_edit *edits, uint32_t count) {
    const bk_reader reader = bk_document_reader(self->inside.editor->document);
    const uint32_t lines = bk_reader_end(&reader).of[BK_SUM_BREAKS] + 1U;
    BK_ASSERT(count <= self->inside.edits_max);
    BK_ASSERT(edits != NULL || count == 0);
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_unit_edit *edit = &edits[index];
        if (!unit_range_is_good(&edit->range) || edit->range.line_end >= lines) return false;
        if (!bk_api_piece_is_good(&edit->text)) return false;
        self->edits[index] = (bk_completion_edit){
            .range = unit_range_inside(&edit->range), .text = bk_api_piece_name(&edit->text)};
    }
    return true;
}

blk_result blk_completion_will_type(
    blk_completion *completion, blk_piece text, blk_piece commits, uint32_t *accepts) {
    api_completion *self = completion_now(completion);
    BK_ASSERT(accepts != NULL);
    *accepts = 0;
    if (!bk_api_piece_is_good(&text) || !bk_api_piece_is_good(&commits)) return BLK_INVALID;
    if (self->inside.editor->is_in_sequence) return BLK_BUSY;
    if (bk_completion_will_type(
            &self->inside, bk_api_piece_name(&text), bk_api_piece_name(&commits)))
        *accepts = 1;
    self->has_will_type = *accepts == 0;
    BK_ASSERT(*accepts <= 1U);
    return BLK_OK;
}

// Whether the one to accept is there, by the way it is accepted.
static bool accept_is_there(const bk_completion *inside, const blk_completion_accept *accept) {
    BK_ASSERT(inside->model.shown_count <= inside->list.count);
    BK_ASSERT((accept->flags & ~ACCEPT_FLAGS_ALL) == 0);
    const bool is_best = answer_flag(accept->flags, BLK_ACCEPT_BEST);
    if (answer_flag(accept->flags, BLK_ACCEPT_INSTEAD)) {
        return !is_best && bk_completion_has_others(inside) && accept->at == inside->others.at;
    }
    if (is_best) {
        return inside->task == BK_COMPLETION_TASK_ACCEPT && accept->at == inside->best_at;
    }
    return accept->at < shown_count(inside);
}

static void accepted_give(const bk_completion_accepted *from, blk_completion_accepted *accepted) {
    const bk_done *done = &from->done;
    BK_ASSERT(done->result != BK_OK || done->answer.missing_bytes == 0);
    BK_ASSERT(!done->is_open);
    if (accepted == NULL) return;
    const blk_completion_accepted own = {.id = from->id,
        .source = source_of(from->source),
        .line_needed = done->result == BK_NEEDS_TOKENS ? done->need.line : 0,
        .missing_bytes = done->answer.missing_bytes,
        .undo_forgotten = done->answer.forgotten_records,
        .is_almost_full = done->answer.is_almost_full ? 1U : 0U};
    bk_app_completion_accepted_write(accepted, &own);
}

blk_result blk_completion_accept_one(blk_completion *completion,
    const blk_completion_accept *accept, blk_completion_accepted *accepted) {
    api_completion *self = completion_now(completion);
    BK_ASSERT(accept != NULL);
    blk_completion_accept own;
    blk_result known = bk_app_completion_accept_read(&own, accept);
    if (known != BLK_OK) return known;
    if ((own.flags & ~ACCEPT_FLAGS_ALL) != 0) return BLK_UNSUPPORTED;
    known = accepted == NULL ? BLK_OK : bk_app_completion_accepted_fits(accepted);
    if (known != BLK_OK) return known;
    if (own.edits == NULL && own.edits_count > 0) return BLK_INVALID;
    blk_snippet snippet = {.flags = 0};
    if (own.values != NULL) {
        known = bk_app_snippet_read(&snippet, own.values);
        if (known != BLK_OK) return known;
        known = bk_api_snippet_check(&snippet);
        if (known != BLK_OK) return known;
    }
    if (self->inside.editor->is_in_sequence) return BLK_BUSY;
    if (!accept_is_there(&self->inside, &own)) return BLK_INVALID;
    if (own.edits_count > self->inside.edits_max) return BLK_LIMIT_REACHED;
    if (!edits_read(self, own.edits, own.edits_count)) return BLK_INVALID;
    bk_snippet_values values = bk_api_snippet_values(&snippet);
    const uint32_t flags = own.flags;
    const bk_completion_accept inside = {.at = own.at,
        .is_other_mode = answer_flag(flags, BLK_ACCEPT_OTHER_MODE),
        .has_others = answer_flag(flags, BLK_ACCEPT_WITH_OTHERS),
        .is_commit = answer_flag(flags, BLK_ACCEPT_COMMIT),
        .is_best = answer_flag(flags, BLK_ACCEPT_BEST),
        .is_instead = answer_flag(flags, BLK_ACCEPT_INSTEAD),
        .is_asking = answer_flag(flags, BLK_ACCEPT_ASKS),
        .is_late = answer_flag(flags, BLK_ACCEPT_LATE),
        .edits = own.edits_count == 0 ? NULL : self->edits,
        .edits_count = own.edits_count,
        .values = &values};
    completion_language(self);
    blk_view *view = bk_api_editor_view(self->editor);
    bk_scroll_state before = {.place = 0};
    if (view != NULL) before = bk_api_view_before(view);
    const bk_completion_accepted done = bk_completion_accept_one(&self->inside, &inside);
    if (view != NULL) bk_api_view_after(view, &before, &done.done);
    bk_api_editor_did(self->editor, &done.done, true);
    // The letter that accepts it comes next, and it was already told.
    self->has_will_type = inside.is_commit;
    accepted_give(&done, accepted);
    BK_ASSERT(self->inside.selected == BK_INDEX_NONE || self->inside.model.shown_count > 0);
    return bk_api_result(done.done.result);
}

blk_result blk_completion_preview(blk_completion *completion, uint32_t at, uint32_t flags,
    uint8_t *text, uint64_t text_bytes_max, blk_edit *edit) {
    api_completion *self = completion_now(completion);
    BK_ASSERT(edit != NULL);
    if ((flags & ~BLK_ACCEPT_OTHER_MODE) != 0) return BLK_UNSUPPORTED;
    if (text == NULL && text_bytes_max > 0) return BLK_INVALID;
    if (self->inside.editor->is_in_sequence) return BLK_BUSY;
    if (at >= shown_count(&self->inside)) return BLK_INVALID;
    const uint32_t room = text_bytes_max < UINT32_MAX ? (uint32_t)text_bytes_max : UINT32_MAX;
    bk_selection range = {.anchor = {.column = 0}};
    uint32_t bytes = 0;
    const bk_completion_accept accept = {.at = at, .is_other_mode = flags != 0};
    const bk_result result = bk_completion_preview(
        &self->inside, &accept, &range, text, room, &bytes);
    *edit = (blk_edit){.text = text, .text_bytes = bytes};
    if (result != BK_OK) return bk_api_result(result);
    const bk_reader reader = bk_document_reader(self->inside.editor->document);
    edit->start = bk_spot_byte(&reader, range.anchor);
    edit->end = bk_spot_byte(&reader, range.place);
    BK_ASSERT(edit->start <= edit->end);
    return BLK_OK;
}

blk_result blk_completion_other(blk_completion *completion, uint32_t is_next, uint32_t *at) {
    api_completion *self = completion_now(completion);
    BK_ASSERT(at != NULL);
    BK_ASSERT(self->editor != NULL);
    const uint32_t other = bk_completion_other(&self->inside, is_next != 0);
    if (other == BK_INDEX_NONE) return BLK_NOTHING_TO_DO;
    BK_ASSERT(other < self->inside.model.shown_count);
    *at = other;
    return BLK_OK;
}

blk_result blk_completion_late_edits(blk_completion *completion, const blk_unit_edit *edits,
    uint32_t edits_count, blk_completion_accepted *accepted) {
    api_completion *self = completion_now(completion);
    BK_ASSERT(edits != NULL || edits_count == 0);
    const blk_result known = accepted == NULL ? BLK_OK : bk_app_completion_accepted_fits(accepted);
    if (known != BLK_OK) return known;
    if (self->inside.editor->is_in_sequence) return BLK_BUSY;
    if (edits_count > self->inside.edits_max) return BLK_LIMIT_REACHED;
    if (!edits_read(self, edits, edits_count)) return BLK_INVALID;
    completion_language(self);
    bk_completion_accepted late = {.id = 0};
    const uint32_t item = self->inside.late.item;
    if (self->inside.late.is_on && item != BK_INDEX_NONE) {
        late.id = self->inside.list.items[item].id;
        late.source = self->inside.list.items[item].source;
    }
    BK_ASSERT(edits_count <= self->inside.edits_max);
    late.done = bk_completion_late_edits(
        &self->inside, edits_count == 0 ? NULL : self->edits, edits_count);
    bk_api_editor_did(self->editor, &late.done, true);
    accepted_give(&late, accepted);
    return bk_api_result(late.done.result);
}
