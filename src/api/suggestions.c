// The part of `blinky.h` about the suggestions inside of the text. `src/features/suggestions.h` has
// the list, and here is what the editor and its cursors add.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "base/app_memory.h"
#include "base/app_structs.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "base/users.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/spots.h"
#include "features/ghost_text.h"
#include "features/letter_diff.h"
#include "features/suggestion_accept.h"
#include "features/suggestions.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/followers.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SUGGESTIONS_COUNT_MAX (1U << 16U)
#define SUGGESTIONS_TEXT_MAX (1U << 28U)
#define SUGGESTIONS_PARTS_MAX (1U << 16U)
#define SUGGESTIONS_EDITS_MAX (1U << 16U)
#define SUGGESTIONS_ROUNDS 512U // More letters than these are never painted together.

_Static_assert(BLK_SUGGESTIONS_PREFIX == (uint32_t)BK_GHOST_PREFIX, "the same");
_Static_assert(BLK_SUGGESTIONS_SUBWORD == (uint32_t)BK_GHOST_SUBWORD, "the same");
_Static_assert(BLK_SUGGESTIONS_SUBWORD_SMART == (uint32_t)BK_GHOST_SUBWORD_SMART, "the same");
_Static_assert(BLK_SUGGESTIONS_ALL == (uint32_t)BK_ACCEPT_ALL, "the same");
_Static_assert(BLK_SUGGESTIONS_WORD == (uint32_t)BK_ACCEPT_WORD, "the same");
_Static_assert(BLK_SUGGESTIONS_LINE == (uint32_t)BK_ACCEPT_LINE, "the same");

// What accepting a proposal of a list would write.
typedef struct api_proposal {
    bk_suggestion_edit edit;
    uint8_t *text;
    uint32_t text_bytes_max;
    bk_ghost_mode mode;
    uint64_t version; // Of the document that it is for.
    bool is_there;
    bool is_preview; // It is seen also without a suggestion that goes on from it.
} api_proposal;

// What is seen now.
typedef struct suggestion_seen {
    bk_suggestion_edit edit;
    uint32_t at; // In the list, or BK_INDEX_NONE.
    uint32_t index;
    uint32_t count;
    uint32_t preview_bytes;
    bk_ghost_mode mode;
    bool has_edit; // Of the list, or of a proposal alone.
} suggestion_seen;

// What was worked out for the main cursor, for an app that asks about all of them one by one: all
// of a suggestion is read for it. It is good while the text, the list, the proposal, what is chosen
// and the place of that cursor are the same.
typedef struct suggestion_known {
    suggestion_seen seen;
    bk_suggestion_edit trimmed; // `seen.edit`, for the other cursors.
    bk_byte cursor;
    bool has_seen;
    bool has_trimmed;
    bool is_painted; // Something is, at the main cursor. With `has_trimmed`.
} suggestion_known;

// One block of the allocator of the app.
typedef struct api_suggestions {
    bk_suggestions inside;
    blk_allocator allocator;
    uint64_t size_bytes;
    blk_editor *editor;
    bk_users *used; // The one of `editor`.
    api_proposal proposal;
    // What was read of the lines of the cursors, while the text has this version.
    uint64_t lines_version;
    bk_suggestion_line line; // Of the main one, where it was.
    bk_ghost_line lines[2];  // As `bk_accept_question` has them.
    bool has_lines;
    suggestion_known known;
    bk_ghost_mode mode;
    uint32_t cursors_max;
    uint32_t others_max;   // Edits that the app adds.
    uint32_t others_count; // In the command that runs.
    bk_letter_diff diff;
    bk_ghost_parts parts;
    blk_ghost_part *shown; // The same, as the app reads them.
    bk_byte *cursors;      // One of each of these for each cursor, and for each other edit.
    bk_spot *ends;
    uint32_t *order;
    bk_suggestion_edit *edits;
    blk_edit *written;
    bk_selection *selections;
} api_suggestions;

typedef struct suggestions_sizes {
    bk_suggestions_limits list;
    uint32_t parts;
    uint32_t cursors;
    uint32_t others;
    uint32_t proposal_bytes;
} suggestions_sizes;

static api_suggestions *suggestions_of(blk_suggestions *suggestions) {
    BK_ASSERT(suggestions != NULL);
    api_suggestions *same = (api_suggestions *)suggestions;
    BK_ASSERT(same->editor != NULL);
    BK_ASSERT(same->allocator.release != NULL);
    return same;
}

static void suggestions_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool moves_all) {
    const api_suggestions *self = context;
    (void)moves_all;
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(change->end_old.of[BK_SUM_BYTES] <= bk_reader_end(reader).of[BK_SUM_BYTES]);
}

static void suggestions_follow(void *context, const bk_reader *reader, const bk_change *change) {
    api_suggestions *self = context;
    BK_ASSERT(self->editor != NULL);
    bk_suggestions_follow(&self->inside, reader, change);
    BK_ASSERT(self->inside.count <= self->inside.limits.count);
}

static api_suggestions *suggestions_layout(bk_arena *arena, const suggestions_sizes *sizes) {
    const uint64_t cursors = (uint64_t)sizes->cursors + sizes->others;
    const bk_letter_diff_limits letters = {
        .letters_max = BK_GHOST_LETTERS_MAX, .rounds_max = SUGGESTIONS_ROUNDS};
    api_suggestions *self = bk_arena_take(arena, sizeof(*self), alignof(api_suggestions));
    api_suggestions made = {.cursors_max = sizes->cursors, .others_max = sizes->others};
    BK_ASSERT(cursors > 0);
    BK_ASSERT(sizes->parts > 0);
    made.inside = bk_suggestions_create(arena, &sizes->list);
    made.diff = bk_letter_diff_create(arena, &letters);
    made.parts.max = sizes->parts;
    made.parts.parts = bk_arena_take(
        arena, (uint64_t)sizes->parts * sizeof(bk_ghost_part), alignof(bk_ghost_part));
    made.shown = bk_arena_take(
        arena, (uint64_t)sizes->parts * sizeof(blk_ghost_part), alignof(blk_ghost_part));
    made.cursors = bk_arena_take(arena, cursors * sizeof(bk_byte), alignof(bk_byte));
    made.ends = bk_arena_take(arena, cursors * sizeof(bk_spot), alignof(bk_spot));
    made.order = bk_arena_take(arena, cursors * sizeof(uint32_t), alignof(uint32_t));
    made.edits = bk_arena_take(
        arena, cursors * sizeof(bk_suggestion_edit), alignof(bk_suggestion_edit));
    made.written = bk_arena_take(arena, cursors * sizeof(blk_edit), alignof(blk_edit));
    made.proposal.text_bytes_max = sizes->proposal_bytes;
    made.proposal.text = bk_arena_take(arena, sizes->proposal_bytes, 1);
    made.selections = bk_arena_take(arena, cursors * sizeof(bk_selection), alignof(bk_selection));
    if (bk_arena_is_measuring(arena)) return NULL;
    *self = made;
    return self;
}

static uint32_t suggestions_or(uint32_t value, uint32_t usual) {
    BK_ASSERT(usual > 0);
    const uint32_t chosen = value == 0 ? usual : value;
    BK_ASSERT(chosen > 0);
    return chosen;
}

static blk_result suggestions_options_check(const blk_suggestions_options *options) {
    BK_ASSERT(options != NULL);
    if (options->reserved != 0) return BLK_UNSUPPORTED;
    if (options->mode > BLK_SUGGESTIONS_SUBWORD_SMART) return BLK_UNSUPPORTED;
    return options->editor != NULL ? BLK_OK : BLK_INVALID;
}

blk_result blk_suggestions_create(
    const blk_suggestions_options *options, blk_suggestions **suggestions) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(suggestions != NULL);
    blk_suggestions_options own;
    blk_result known = bk_app_suggestions_options_read(&own, options);
    if (known == BLK_OK) known = suggestions_options_check(&own);
    if (known != BLK_OK) return known;
    bk_editor *editor = bk_api_editor(own.editor);
    const suggestions_sizes sizes = {
        .list = {.count = suggestions_or(own.count_max, 64),
            .text_bytes = suggestions_or(own.text_bytes_max, 1U << 18U)},
        .parts = suggestions_or(own.parts_max, 256),
        .cursors = editor->cursors.count_max,
        .others = suggestions_or(own.edits_max, 64),
        .proposal_bytes = suggestions_or(own.proposal_bytes_max, 1U << 14U)};
    if (sizes.list.count > SUGGESTIONS_COUNT_MAX) return BLK_LIMIT_REACHED;
    if (sizes.list.text_bytes > SUGGESTIONS_TEXT_MAX) return BLK_LIMIT_REACHED;
    if (sizes.parts > SUGGESTIONS_PARTS_MAX) return BLK_LIMIT_REACHED;
    if (sizes.others > SUGGESTIONS_EDITS_MAX) return BLK_LIMIT_REACHED;
    if (sizes.proposal_bytes > SUGGESTIONS_TEXT_MAX) return BLK_LIMIT_REACHED;
    bk_arena arena = bk_arena_measure();
    (void)suggestions_layout(&arena, &sizes);
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_suggestions *self = suggestions_layout(&arena, &sizes);
    bk_arena_seal(&arena);
    self->allocator = own.allocator;
    self->size_bytes = arena.size_bytes;
    self->editor = own.editor;
    self->mode = (bk_ghost_mode)own.mode;
    const bk_follower follower = {
        .context = self, .leave = suggestions_leave, .follow = suggestions_follow};
    const bk_result added = bk_followers_add(editor->document, &follower);
    if (added != BK_OK) {
        bk_app_memory_release(&own.allocator, self, arena.size_bytes);
        return bk_api_result(added);
    }
    self->used = NULL;
    bk_users_use(&self->used, bk_api_editor_users(own.editor));
    *suggestions = (blk_suggestions *)self;
    return BLK_OK;
}

void blk_suggestions_destroy(blk_suggestions *suggestions) {
    api_suggestions *self = suggestions_of(suggestions);
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    bk_followers_remove(bk_api_editor(self->editor)->document, self);
    bk_users_use(&self->used, NULL);
    bk_app_memory_release(&self->allocator, self, self->size_bytes);
}

// The text as it is now, and the first cursor. What needs another one looks for it.
static bk_reader suggestions_look(api_suggestions *self) {
    bk_editor *editor = bk_api_editor(self->editor);
    bk_editor_follow(editor);
    const bk_reader reader = bk_document_reader(editor->document);
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->cursors.count <= self->cursors_max);
    self->cursors[0] = (bk_byte){(uint32_t)bk_spot_byte(&reader, editor->cursors.cursors[0].place)};
    const bool is_same = self->has_lines && self->lines_version == editor->document->version;
    if (!is_same) {
        self->lines[0] = self->lines[1] = (bk_ghost_line){.is_known = false};
    }
    if (!is_same || self->known.cursor.at != self->cursors[0].at) {
        self->known = (suggestion_known){.cursor = self->cursors[0]};
    }
    if (!is_same || self->line.cursor.at != self->cursors[0].at) {
        self->line = bk_suggestion_line_open(&reader, self->cursors[0]);
    }
    self->lines_version = editor->document->version;
    self->has_lines = true;
    return reader;
}

static blk_result suggestion_check(const bk_document *document, const blk_suggestion *one) {
    BK_ASSERT(one != NULL);
    BK_ASSERT(document != NULL);
    if (one->reserved != 0) return BLK_UNSUPPORTED;
    if (one->id == BK_INDEX_NONE) return BLK_INVALID;
    if (one->text.text == NULL && one->text.text_bytes > 0) return BLK_INVALID;
    if (!bk_api_range_is_good(document, one->start, one->end)) return BLK_INVALID;
    return bk_api_text_is_inside(one->text.text, one->text.text_bytes) ? BLK_OK : BLK_INVALID;
}

blk_result blk_suggestions_set(
    blk_suggestions *suggestions, const blk_suggestion *list, uint32_t count, uint32_t flags) {
    api_suggestions *self = suggestions_of(suggestions);
    BK_ASSERT(self->inside.count <= self->inside.limits.count);
    self->known.has_seen = self->known.has_trimmed = false;
    if (list == NULL && count > 0) return BLK_INVALID;
    if ((flags & ~BLK_SUGGESTIONS_KEEP) != 0) return BLK_UNSUPPORTED;
    const bk_document *document = bk_api_editor(self->editor)->document;
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_result known = suggestion_check(document, &list[index]);
        if (known != BLK_OK) return known;
        const blk_piece *text = &list[index].text;
        if (bk_memory_has(
                self->inside.text, self->inside.limits.text_bytes, text->text, text->text_bytes)) {
            return BLK_INVALID;
        }
    }
    if (count == 0) {
        bk_suggestions_clear(&self->inside);
        BK_ASSERT(self->inside.count == 0);
        return BLK_OK;
    }
    const bk_reader reader = suggestions_look(self);
    bk_suggestions_start(
        &self->inside, &reader, self->cursors[0], (flags & BLK_SUGGESTIONS_KEEP) != 0);
    for (uint32_t index = 0; index < count; index += 1) {
        const blk_suggestion *one = &list[index];
        const bk_suggestion_edit edit = {.start = {(uint32_t)one->start},
            .end = {(uint32_t)one->end},
            .text = {.text = one->text.text, .size = (uint32_t)one->text.text_bytes}};
        if (!bk_suggestions_add(&self->inside, &reader, &edit, one->id)) return BLK_LIMIT_REACHED;
    }
    return BLK_OK;
}

blk_result blk_suggestions_behind(
    blk_suggestions *suggestions, const blk_edit *proposal, uint32_t mode, uint32_t is_preview) {
    api_suggestions *self = suggestions_of(suggestions);
    api_proposal *own = &self->proposal;
    self->known.has_seen = self->known.has_trimmed = false;
    if (mode > BLK_SUGGESTIONS_SUBWORD_SMART) return BLK_UNSUPPORTED;
    const bk_document *document = bk_api_editor(self->editor)->document;
    if (proposal != NULL) {
        const blk_result known = bk_api_edits_check(document, proposal, 1, 0);
        if (known != BLK_OK) return known;
        if (!bk_api_text_is_inside(proposal->text, proposal->text_bytes)) return BLK_INVALID;
        if (bk_memory_has(own->text, own->text_bytes_max, proposal->text, proposal->text_bytes)) {
            return BLK_INVALID;
        }
    }
    own->is_there = false;
    if (proposal == NULL) return BLK_OK;
    // One that has no room is a proposal still: nothing is seen behind it.
    own->is_there = true;
    own->version = document->version;
    own->mode = (bk_ghost_mode)mode;
    own->is_preview = is_preview != 0;
    const bool fits = proposal->text_bytes <= own->text_bytes_max;
    const uint32_t bytes = fits ? (uint32_t)proposal->text_bytes : 0;
    if (bytes > 0) bk_memory_copy(own->text, proposal->text, bytes);
    BK_ASSERT(own->text != NULL || own->text_bytes_max == 0);
    BK_ASSERT(proposal->end <= UINT32_MAX);
    const bk_reader reader = bk_document_reader(document);
    const bk_suggestion_edit whole = {.start = {(uint32_t)proposal->start},
        .end = {(uint32_t)proposal->end},
        .text = {.text = own->text, .size = bytes}};
    own->edit = bk_suggestion_unprefix(&reader, &whole, whole.end);
    if (!fits) own->version = document->version - 1U;
    return fits ? BLK_OK : BLK_LIMIT_REACHED;
}

// Without a list of proposals, the one of the list that is chosen. With one, only what goes on from
// its proposal.
static suggestion_seen suggestions_look_for(api_suggestions *self, const bk_reader *reader) {
    const api_proposal *own = &self->proposal;
    suggestion_seen seen = {.at = BK_INDEX_NONE, .mode = self->mode};
    BK_ASSERT(self->inside.count <= self->inside.limits.count);
    if (!own->is_there) {
        const bk_suggestions_seen looked = bk_suggestions_look(&self->inside, reader, &self->line);
        seen.at = looked.at;
        seen.index = looked.index;
        seen.count = looked.count;
        seen.has_edit = seen.at != BK_INDEX_NONE;
        if (seen.has_edit) seen.edit = bk_suggestions_edit(&self->inside, seen.at);
        return seen;
    }
    if (own->version != bk_api_editor(self->editor)->document->version) return seen;
    seen.mode = own->mode;
    seen.at = bk_suggestions_behind(&self->inside, reader, &own->edit, &seen.edit);
    if (seen.at == BK_INDEX_NONE) {
        seen.has_edit = own->is_preview;
        seen.edit = own->edit;
        return seen;
    }
    BK_ASSERT(seen.edit.text.size >= own->edit.text.size);
    seen.has_edit = true;
    seen.count = 1;
    seen.preview_bytes = seen.edit.text.size - own->edit.text.size;
    return seen;
}

static const suggestion_seen *suggestions_seen(api_suggestions *self, const bk_reader *reader) {
    suggestion_known *known = &self->known;
    BK_ASSERT(self->has_lines);
    BK_ASSERT(known->cursor.at == self->cursors[0].at);
    if (!known->has_seen) {
        known->seen = suggestions_look_for(self, reader);
        known->has_seen = true;
        known->has_trimmed = false;
    }
    return &known->seen;
}

// What the parts of a cursor are: of the suggestion, or of the same one at another cursor.
static bool suggestions_paint(
    api_suggestions *self, const bk_reader *reader, const suggestion_seen *seen, uint32_t cursor) {
    const bk_accept_question question = {.edit = &seen->edit,
        .trimmed = cursor == 0 ? NULL : &self->known.trimmed,
        .cursors = self->cursors,
        .cursors_count = cursor + 1U,
        .preview_bytes = seen->preview_bytes,
        .mode = seen->mode,
        .lines = self->lines};
    bk_suggestion_edit own;
    BK_ASSERT(cursor < self->cursors_max);
    if (!bk_suggestion_paint(reader, &question, cursor, &self->diff, &self->parts, &own)) {
        return false;
    }
    for (uint32_t index = 0; index < self->parts.count; index += 1) {
        const bk_ghost_part *part = &self->parts.parts[index];
        self->shown[index] = (blk_ghost_part){.place = part->place.at,
            .text = {.text = &own.text.text[part->start], .text_bytes = part->end - part->start},
            .is_further = part->is_preview ? 1U : 0U};
    }
    BK_ASSERT(self->parts.count <= self->parts.max);
    return true;
}

// How many parts there are at a cursor.
static uint32_t suggestions_paint_at(
    api_suggestions *self, const bk_reader *reader, const suggestion_seen *seen, uint32_t cursor) {
    BK_ASSERT(cursor < bk_api_editor(self->editor)->cursors.count);
    if (!seen->has_edit) return 0;
    BK_ASSERT(seen->index < seen->count || seen->at == BK_INDEX_NONE);
    suggestion_known *known = &self->known;
    if (cursor == 0) return suggestions_paint(self, reader, seen, 0) ? self->parts.count : 0;
    if (!known->has_trimmed) {
        known->is_painted = suggestions_paint(self, reader, seen, 0);
        known->trimmed = bk_suggestion_trim(reader, &seen->edit);
        known->has_trimmed = true;
    }
    // Without a ghost text at the main cursor, there is none at the others.
    if (!known->is_painted) return 0;
    const bk_editor *editor = bk_api_editor(self->editor);
    BK_ASSERT(editor->document != NULL);
    self->cursors[cursor] = (bk_byte){
        (uint32_t)bk_spot_byte(reader, editor->cursors.cursors[cursor].place)};
    return suggestions_paint(self, reader, seen, cursor) ? self->parts.count : 0;
}

blk_result blk_suggestions_state_get(
    blk_suggestions *suggestions, uint32_t cursor, blk_suggestions_state *state) {
    api_suggestions *self = suggestions_of(suggestions);
    BK_ASSERT(state != NULL);
    const blk_result known = bk_app_suggestions_state_fits(state);
    if (known != BLK_OK) return known;
    const bk_reader reader = suggestions_look(self);
    if (cursor >= bk_api_editor(self->editor)->cursors.count) return BLK_INVALID;
    const suggestion_seen *seen = suggestions_seen(self, &reader);
    const blk_suggestions_state own = {.count = seen->count,
        .index = seen->index,
        .id = seen->at == BK_INDEX_NONE ? BK_INDEX_NONE : self->inside.items[seen->at].id,
        .parts = self->shown,
        .parts_count = suggestions_paint_at(self, &reader, seen, cursor)};
    BK_ASSERT(own.count == 0 || own.index < own.count);
    bk_app_suggestions_state_write(state, &own);
    return BLK_OK;
}

void blk_suggestions_select(blk_suggestions *suggestions, uint32_t is_next) {
    api_suggestions *self = suggestions_of(suggestions);
    const bk_reader reader = suggestions_look(self);
    BK_ASSERT(self->cursors[0].at <= bk_reader_end(&reader).of[BK_SUM_BYTES]);
    self->known.has_seen = self->known.has_trimmed = false;
    bk_suggestions_select(&self->inside, &reader, self->cursors[0], is_next != 0);
    BK_ASSERT(self->inside.count <= self->inside.limits.count);
}

// The one of the text, whose words are the ones that are accepted.
static const bk_language *suggestions_language(const bk_editor *editor) {
    BK_ASSERT(editor != NULL);
    BK_ASSERT(editor->languages != NULL || editor->language == BK_INDEX_NONE);
    if (editor->language == BK_INDEX_NONE) return NULL;
    return &editor->languages->languages[editor->language];
}

// Adds the other edits of the app after the ones of the cursors, and writes all of them.
static blk_result suggestions_write(api_suggestions *self, const bk_reader *reader,
    bk_accept_edits *accepted, const blk_edit *others, blk_editor_answer *answer) {
    const uint32_t cursors = accepted->count - self->others_count;
    BK_ASSERT(cursors > 0);
    BK_ASSERT(cursors <= self->cursors_max);
    if (self->others_count > 0) bk_suggestion_ends(reader, accepted, true);
    for (uint32_t index = 0; index < accepted->count; index += 1) {
        const bk_suggestion_edit *one = &self->edits[index];
        self->written[index] = (blk_edit){.start = one->start.at,
            .end = one->end.at,
            .text = one->text.text,
            .text_bytes = one->text.size};
        self->selections[index] = (bk_selection){
            .anchor = self->ends[index], .place = self->ends[index]};
    }
    // As the app gave them, and not clean: the command cleans them, and doing it twice takes out a
    // second `\r`.
    for (uint32_t index = 0; index < self->others_count; index += 1) {
        self->written[cursors + index].text_bytes = others[index].text_bytes;
    }
    const bk_do command = {.kind = BK_DO_EDITS,
        .edits = self->written,
        .edits_count = accepted->count,
        .selections = self->selections,
        .selections_count = cursors};
    const blk_result result = bk_api_editor_edits(self->editor, &command, answer);
    if (result != BLK_OK || !accepted->is_whole) return result;
    self->known.has_seen = self->known.has_trimmed = false;
    bk_suggestions_clear(&self->inside);
    self->proposal.is_there = false;
    return result;
}

blk_result blk_suggestions_accept(blk_suggestions *suggestions, uint32_t part,
    const blk_edit *others, uint32_t others_count, blk_editor_answer *answer) {
    api_suggestions *self = suggestions_of(suggestions);
    if (part > BLK_SUGGESTIONS_LINE) return BLK_UNSUPPORTED;
    blk_result known = answer == NULL ? BLK_OK : bk_app_editor_answer_fits(answer);
    if (known != BLK_OK) return known;
    if (others == NULL && others_count > 0) return BLK_INVALID;
    bk_editor *editor = bk_api_editor(self->editor);
    if (editor->is_in_sequence) return BLK_BUSY;
    if (others_count > self->others_max) return bk_api_editor_full(BK_LIMIT_OTHER_EDITS, answer);
    known = bk_api_edits_check(editor->document, others, others_count, 0);
    if (known != BLK_OK) return known;
    const bk_reader reader = suggestions_look(self);
    const suggestion_seen seen = *suggestions_seen(self, &reader);
    // What is seen of a proposal alone is accepted with its list.
    if (seen.at == BK_INDEX_NONE) return BLK_NOTHING_TO_DO;
    for (uint32_t index = 1; index < editor->cursors.count; index += 1) {
        self->cursors[index] = (bk_byte){
            (uint32_t)bk_spot_byte(&reader, editor->cursors.cursors[index].place)};
    }
    const bk_accept_question question = {.edit = &seen.edit,
        .cursors = self->cursors,
        .cursors_count = editor->cursors.count,
        .preview_bytes = seen.preview_bytes,
        .mode = seen.mode,
        .lines = self->lines,
        .part = (bk_accept_part)part,
        .language = suggestions_language(editor),
        .patterns = &editor->room};
    BK_ASSERT(editor->cursors.count <= self->cursors_max);
    bk_accept_edits accepted = {.edits = self->edits, .ends = self->ends, .order = self->order};
    if (!bk_suggestion_accept(&reader, &question, &self->diff, &self->parts, &accepted)) {
        return BLK_NOTHING_TO_DO;
    }
    self->others_count = accepted.is_whole ? others_count : 0;
    for (uint32_t index = 0; index < self->others_count; index += 1) {
        self->written[index] = others[index];
    }
    bk_edits_clean(editor->document, self->written, self->others_count);
    for (uint32_t index = 0; index < self->others_count; index += 1) {
        const blk_edit *one = &self->written[index];
        self->edits[accepted.count] = (bk_suggestion_edit){.start = {(uint32_t)one->start},
            .end = {(uint32_t)one->end},
            .text = {.text = one->text, .size = (uint32_t)one->text_bytes}};
        accepted.count += 1U;
    }
    BK_ASSERT(accepted.count <= self->cursors_max + self->others_max);
    return suggestions_write(self, &reader, &accepted, others, answer);
}
