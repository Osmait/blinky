// The part of `blinky.h` about the suggestions inside of the text. `src/features/suggestions.h` has
// the list, and here is what the editor and its cursors add.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/objects.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/units.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "features/ghost_text.h"
#include "features/letter_diff.h"
#include "features/suggestion_accept.h"
#include "features/suggestions.h"
#include "rules/grammar.h"
#include "rules/names.h"
#include "rules/pattern_match.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/followers.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SUGGESTIONS_COUNT_MAX (1U << 16U)
#define SUGGESTIONS_TEXT_MAX (1U << 28U)
#define SUGGESTIONS_PARTS_MAX (1U << 16U)
#define SUGGESTIONS_ROUNDS 512U // More letters than these are never painted together.

_Static_assert(BLK_SUGGESTIONS_PREFIX == (uint32_t)BK_GHOST_PREFIX, "the same");
_Static_assert(BLK_SUGGESTIONS_SUBWORD == (uint32_t)BK_GHOST_SUBWORD, "the same");
_Static_assert(BLK_SUGGESTIONS_SUBWORD_SMART == (uint32_t)BK_GHOST_SUBWORD_SMART, "the same");
_Static_assert(BLK_SUGGESTIONS_ALL == (uint32_t)BK_ACCEPT_ALL, "the same");
_Static_assert(BLK_SUGGESTIONS_WORD == (uint32_t)BK_ACCEPT_WORD, "the same");
_Static_assert(BLK_SUGGESTIONS_LINE == (uint32_t)BK_ACCEPT_LINE, "the same");

// One block of the allocator of the app.
typedef struct api_suggestions {
    bk_suggestions inside;
    blk_allocator allocator;
    uint64_t size_bytes;
    blk_editor *editor;
    bk_ghost_mode mode;
    uint32_t cursors_max;
    bk_letter_diff diff;
    bk_ghost_parts parts;
    blk_ghost_part *shown; // The same, as the app reads them.
    bk_byte *cursors;      // One of each of these for each cursor.
    bk_spot *ends;
    uint32_t *order;
    bk_suggestion_edit *edits;
    blk_edit *written;
    bk_selection *selections;
    bk_pattern_room patterns;
} api_suggestions;

typedef struct suggestions_sizes {
    bk_suggestions_limits list;
    uint32_t parts;
    uint32_t cursors;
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
    const uint64_t cursors = sizes->cursors;
    const bk_letter_diff_limits letters = {
        .letters_max = BK_GHOST_LETTERS_MAX, .rounds_max = SUGGESTIONS_ROUNDS};
    api_suggestions *self = bk_arena_take(arena, sizeof(*self), alignof(api_suggestions));
    api_suggestions made = {.cursors_max = sizes->cursors};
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

static bool suggestions_options_are_good(const blk_suggestions_options *options) {
    BK_ASSERT(options != NULL);
    if (options->size != sizeof(*options) || options->reserved != 0) return false;
    if (options->allocator.allocate == NULL || options->allocator.release == NULL) return false;
    if (options->mode > BLK_SUGGESTIONS_SUBWORD_SMART) return false;
    BK_ASSERT(options->size > 0);
    return options->editor != NULL;
}

blk_result blk_suggestions_create(
    const blk_suggestions_options *options, blk_suggestions **suggestions) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(suggestions != NULL);
    if (!suggestions_options_are_good(options)) return BLK_INVALID;
    bk_editor *editor = bk_api_editor(options->editor);
    const suggestions_sizes sizes = {
        .list = {.count = suggestions_or(options->count_max, 64),
            .text_bytes = suggestions_or(options->text_bytes_max, 1U << 18U)},
        .parts = suggestions_or(options->parts_max, 256),
        .cursors = editor->cursors.count_max};
    if (sizes.list.count > SUGGESTIONS_COUNT_MAX) return BLK_LIMIT_REACHED;
    if (sizes.list.text_bytes > SUGGESTIONS_TEXT_MAX) return BLK_LIMIT_REACHED;
    if (sizes.parts > SUGGESTIONS_PARTS_MAX) return BLK_LIMIT_REACHED;
    bk_arena arena = bk_arena_measure();
    (void)suggestions_layout(&arena, &sizes);
    const uint64_t size_bytes = arena.used_bytes;
    if (size_bytes > SIZE_MAX) return BLK_OUT_OF_MEMORY;
    const blk_allocator *allocator = &options->allocator;
    void *memory = allocator->allocate(
        allocator->context, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
    if (memory == NULL) return BLK_OUT_OF_MEMORY;
    arena = bk_arena_open(memory, size_bytes);
    api_suggestions *self = suggestions_layout(&arena, &sizes);
    bk_arena_seal(&arena);
    self->allocator = *allocator;
    self->size_bytes = size_bytes;
    self->editor = options->editor;
    self->mode = (bk_ghost_mode)options->mode;
    const bk_follower follower = {
        .context = self, .leave = suggestions_leave, .follow = suggestions_follow};
    const bk_result added = bk_followers_add(editor->document, &follower);
    if (added != BK_OK) {
        bk_memory_allow(self, size_bytes);
        allocator->release(allocator->context, self, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
        return bk_api_result(added);
    }
    *suggestions = (blk_suggestions *)self;
    return BLK_OK;
}

void blk_suggestions_destroy(blk_suggestions *suggestions) {
    api_suggestions *self = suggestions_of(suggestions);
    const blk_allocator allocator = self->allocator;
    const uint64_t size_bytes = self->size_bytes;
    BK_ASSERT(size_bytes >= sizeof(*self));
    BK_ASSERT(allocator.release != NULL);
    bk_followers_remove(bk_api_editor(self->editor)->document, self);
    bk_memory_allow(self, size_bytes);
    allocator.release(allocator.context, self, size_bytes, BK_ARENA_ALIGNMENT_BYTES_MAX);
}

static bk_byte cursor_byte(const bk_reader *reader, const bk_cursor *cursor) {
    const bk_line_bytes line = bk_reader_line(reader, cursor->place.line);
    BK_ASSERT(line.start <= line.end);
    BK_ASSERT(cursor->place.column <= line.end - line.start);
    return (bk_byte){line.start + cursor->place.column};
}

// The cursors as they are now, and the text.
static bk_reader suggestions_look(api_suggestions *self) {
    bk_editor *editor = bk_api_editor(self->editor);
    bk_editor_follow(editor);
    const bk_reader reader = bk_document_reader(editor->document);
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->cursors.count <= self->cursors_max);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        self->cursors[index] = cursor_byte(&reader, &editor->cursors.cursors[index]);
    }
    return reader;
}

static bool suggestion_is_right(const bk_document *document, const blk_suggestion *one) {
    BK_ASSERT(one != NULL);
    BK_ASSERT(document != NULL);
    if (one->reserved != 0 || one->id == BK_INDEX_NONE) return false;
    if (one->text.text == NULL && one->text.text_bytes > 0) return false;
    if (!bk_api_range_is_good(document, one->start, one->end)) return false;
    return bk_api_text_is_good(one->text.text, one->text.text_bytes);
}

blk_result blk_suggestions_set(
    blk_suggestions *suggestions, const blk_suggestion *list, uint32_t count, uint32_t flags) {
    api_suggestions *self = suggestions_of(suggestions);
    BK_ASSERT(self->inside.count <= self->inside.limits.count);
    if (list == NULL && count > 0) return BLK_INVALID;
    if ((flags & ~BLK_SUGGESTIONS_KEEP) != 0) return BLK_INVALID;
    const bk_document *document = bk_api_editor(self->editor)->document;
    for (uint32_t index = 0; index < count; index += 1) {
        if (!suggestion_is_right(document, &list[index])) return BLK_INVALID;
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

// What the parts of a cursor are: of the suggestion, or of the same one at another cursor.
static bool suggestions_paint(api_suggestions *self, const bk_reader *reader,
    const bk_suggestion_edit *edit, uint32_t cursor) {
    bk_suggestion_edit own = *edit;
    BK_ASSERT(cursor < self->cursors_max);
    self->parts.count = 0;
    if (cursor > 0 &&
        !bk_suggestion_repeat(reader, edit, self->cursors[0], self->cursors[cursor], &own)) {
        return false;
    }
    const bk_ghost_question question = {.start = own.start,
        .end = own.end,
        .text = own.text.text,
        .text_bytes = own.text.size,
        .cursor = self->cursors[cursor].at,
        .mode = self->mode};
    if (!bk_ghost_text(reader, &question, &self->diff, &self->parts)) self->parts.count = 0;
    for (uint32_t index = 0; index < self->parts.count; index += 1) {
        const bk_ghost_part *part = &self->parts.parts[index];
        self->shown[index] = (blk_ghost_part){.place = part->place.at,
            .text = {.text = &own.text.text[part->start], .text_bytes = part->end - part->start}};
    }
    BK_ASSERT(self->parts.count <= self->parts.max);
    return self->parts.count > 0;
}

blk_result blk_suggestions_state_get(
    blk_suggestions *suggestions, uint32_t cursor, blk_suggestions_state *state) {
    api_suggestions *self = suggestions_of(suggestions);
    BK_ASSERT(state != NULL);
    if (state->size != sizeof(*state)) return BLK_INVALID;
    const bk_reader reader = suggestions_look(self);
    if (cursor >= bk_api_editor(self->editor)->cursors.count) return BLK_INVALID;
    const bk_suggestions_seen seen = bk_suggestions_look(&self->inside, &reader, self->cursors[0]);
    *state = (blk_suggestions_state){.size = sizeof(*state),
        .count = seen.count,
        .index = seen.index,
        .id = BK_INDEX_NONE,
        .parts = self->shown};
    if (seen.at == BK_INDEX_NONE) return BLK_OK;
    BK_ASSERT(seen.index < seen.count);
    state->id = self->inside.items[seen.at].id;
    const bk_suggestion_edit edit = bk_suggestions_edit(&self->inside, seen.at);
    // Without a ghost text at the main cursor, there is none at the others.
    if (!suggestions_paint(self, &reader, &edit, 0)) return BLK_OK;
    if (cursor > 0 && !suggestions_paint(self, &reader, &edit, cursor)) return BLK_OK;
    state->parts_count = self->parts.count;
    return BLK_OK;
}

void blk_suggestions_select(blk_suggestions *suggestions, uint32_t is_next) {
    api_suggestions *self = suggestions_of(suggestions);
    BK_ASSERT(is_next <= 1U);
    const bk_reader reader = suggestions_look(self);
    BK_ASSERT(self->cursors[0].at <= bk_reader_end(&reader).of[BK_SUM_BYTES]);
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

blk_result blk_suggestions_accept(
    blk_suggestions *suggestions, uint32_t part, blk_editor_answer *answer) {
    api_suggestions *self = suggestions_of(suggestions);
    if (part > BLK_SUGGESTIONS_LINE) return BLK_INVALID;
    if (answer != NULL && answer->size != sizeof(*answer)) return BLK_INVALID;
    bk_editor *editor = bk_api_editor(self->editor);
    if (editor->is_in_sequence) return BLK_BUSY;
    const bk_reader reader = suggestions_look(self);
    const bk_suggestions_seen seen = bk_suggestions_look(&self->inside, &reader, self->cursors[0]);
    if (seen.at == BK_INDEX_NONE) return BLK_NOTHING_TO_DO;
    const bk_suggestion_edit edit = bk_suggestions_edit(&self->inside, seen.at);
    const bk_accept_question question = {.edit = &edit,
        .cursors = self->cursors,
        .cursors_count = editor->cursors.count,
        .mode = self->mode,
        .part = (bk_accept_part)part,
        .language = suggestions_language(editor),
        .patterns = &self->patterns};
    BK_ASSERT(editor->cursors.count <= self->cursors_max);
    bk_accept_edits accepted = {.edits = self->edits, .ends = self->ends, .order = self->order};
    if (!bk_suggestion_accept(&reader, &question, &self->diff, &self->parts, &accepted)) {
        return BLK_NOTHING_TO_DO;
    }
    BK_ASSERT(accepted.count > 0);
    for (uint32_t index = 0; index < accepted.count; index += 1) {
        const bk_suggestion_edit *one = &self->edits[index];
        self->written[index] = (blk_edit){.start = one->start.at,
            .end = one->end.at,
            .text = one->text.text,
            .text_bytes = one->text.size};
        self->selections[index] = (bk_selection){
            .anchor = self->ends[index], .place = self->ends[index]};
    }
    const bk_do command = {.kind = BK_DO_EDITS,
        .edits = self->written,
        .edits_count = accepted.count,
        .selections = self->selections,
        .selections_count = accepted.count};
    const blk_result result = bk_api_editor_edits(self->editor, &command, answer);
    if (result == BLK_OK && accepted.is_whole) bk_suggestions_clear(&self->inside);
    return result;
}
