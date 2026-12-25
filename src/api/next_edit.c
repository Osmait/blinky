// The part of `blinky.h` about the edits that a source suggests anywhere in the text.
// `src/features/next_edit.h` has the pieces, and `src/features/rename_guess.h` the names.
#define BLK_UNSTABLE
#include "blinky.h"

#include "api/convert.h"
#include "api/next_edit.h"
#include "api/objects.h"
#include "api/view.h"
#include "base/app_memory.h"
#include "base/app_structs.h"
#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/units.h"
#include "base/users.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "features/edit_boxes.h"
#include "features/edit_colours.h"
#include "features/edit_life.h"
#include "features/edit_lines.h"
#include "features/edit_piece.h"
#include "features/next_edit.h"
#include "features/rename_guess.h"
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
#include "text/room.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NEXT_EDIT_TEXT_MAX (1U << 24U)
#define NEXT_EDIT_PIECES_MAX (1U << 16U)
#define NEXT_EDIT_LINES_MAX (1U << 18U)
// Of the diff: up to 22 ms (`docs/budgets/suggestions.md`). Monaco gives it 50.
#define NEXT_EDIT_STEPS (1ULL << 22U)
#define NEXT_EDIT_BOXES_MAX (1U << 16U)
#define LINES_BYTES_USUAL (1U << 16U)
#define LETTERS_OF_COLOUR 8U // For each colour of the new lines there is room for.
#define OFFER_ALL (BLK_OFFER_PLACE | BLK_OFFER_LABEL | BLK_OFFER_RENAME | BLK_OFFER_ASKED)

// What it is made with.
typedef struct next_edit_limits {
    bk_next_edit_limits inside;
    uint32_t boxes;
    uint32_t lines_bytes;
} next_edit_limits;

api_next_edit *bk_api_next_edit(blk_next_edit *next_edit) {
    BK_ASSERT(next_edit != NULL);
    api_next_edit *same = (api_next_edit *)next_edit;
    BK_ASSERT(same->editor != NULL);
    BK_ASSERT(same->allocator.release != NULL);
    return same;
}

static void next_edit_leave(
    void *context, const bk_reader *reader, const bk_change *change, bool moves_all) {
    const api_next_edit *self = context;
    (void)moves_all;
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(change->end_old.of[BK_SUM_BYTES] <= bk_reader_end(reader).of[BK_SUM_BYTES]);
}

// `applyToOffsetOrUndefined`, for the place of an offer. False if it was taken out.
static bool next_place_follow(api_next_edit *self, const bk_change *change) {
    const uint32_t start = change->start.of[BK_SUM_BYTES];
    const uint32_t end_old = change->end_old.of[BK_SUM_BYTES];
    const uint32_t end_new = change->end_new.of[BK_SUM_BYTES];
    BK_ASSERT(start <= end_old);
    BK_ASSERT(start <= end_new);
    if (start > self->place.at) return true;
    if (self->place.at < end_old) return false;
    self->place.at = self->place.at - end_old + end_new;
    return true;
}

static void next_edit_follow(void *context, const bk_reader *reader, const bk_change *change) {
    api_next_edit *self = context;
    BK_ASSERT(self->editor != NULL);
    const uint64_t version = bk_api_editor(self->editor)->document->version;
    bk_next_edit_follow(&self->inside, reader, change, version);
    BK_ASSERT(self->inside.count <= self->inside.limits.pieces);
    if (!self->life.is_there || self->is_accepting) return;
    bool is_lost = self->inside.is_lost;
    if ((self->flags & (BLK_OFFER_PLACE | BLK_OFFER_LABEL)) != 0 &&
        !next_place_follow(self, change)) {
        // An edit without its label is as any other.
        is_lost = is_lost || (self->flags & BLK_OFFER_PLACE) != 0;
        self->flags &= ~BLK_OFFER_LABEL;
    }
    const bool is_place = (self->flags & BLK_OFFER_PLACE) != 0;
    if (!is_lost && (is_place || self->inside.count > 0)) return;
    bk_edit_life_end(&self->life, BK_EDIT_IGNORED, is_lost);
}

static api_next_show *next_show_layout(bk_arena *arena, const next_edit_limits *limits) {
    BK_ASSERT(limits->boxes > 0);
    BK_ASSERT(limits->lines_bytes > 0);
    api_next_show *self = bk_arena_take(arena, sizeof(*self), alignof(api_next_show));
    const bk_edit_lines_limits lines = {.pieces = limits->inside.pieces,
        .lines = limits->inside.lines,
        .text_bytes = limits->lines_bytes};
    // Each line has one colour at least.
    const uint32_t colours = (limits->lines_bytes / LETTERS_OF_COLOUR) + limits->inside.lines;
    const api_next_show made = {.lines = bk_edit_lines_create(arena, &lines),
        .boxes = bk_edit_boxes_create(arena, limits->boxes, limits->inside.pieces),
        .colours = bk_edit_colours_create(arena, colours, limits->inside.lines)};
    if (bk_arena_is_measuring(arena)) return NULL;
    *self = made;
    return self;
}

static api_next_edit *next_edit_layout(bk_arena *arena, const next_edit_limits *all) {
    const bk_next_edit_limits *limits = &all->inside;
    api_next_edit *self = bk_arena_take(arena, sizeof(*self), alignof(api_next_edit));
    api_next_edit made = {.inside = bk_next_edit_create(arena, limits)};
    BK_ASSERT(limits->pieces > 0);
    BK_ASSERT(limits->text_bytes > 0);
    made.guess = bk_rename_guess_create(arena);
    made.copy = bk_arena_take(arena, limits->text_bytes, 1);
    made.edits = bk_arena_take(
        arena, (uint64_t)limits->pieces * sizeof(blk_edit), alignof(blk_edit));
    made.written = bk_arena_take(
        arena, (uint64_t)limits->pieces * sizeof(bk_suggestion_edit), alignof(bk_suggestion_edit));
    made.ends = bk_arena_take(arena, (uint64_t)limits->pieces * sizeof(bk_spot), alignof(bk_spot));
    made.order = bk_arena_take(
        arena, (uint64_t)limits->pieces * sizeof(uint32_t), alignof(uint32_t));
    made.parts = bk_arena_take(
        arena, (uint64_t)made.guess.diff.changes_max * sizeof(blk_edit), alignof(blk_edit));
    if (all->boxes > 0) made.show = next_show_layout(arena, all);
    if (bk_arena_is_measuring(arena)) return NULL;
    *self = made;
    return self;
}

static uint32_t next_edit_or(uint32_t value, uint32_t usual) {
    BK_ASSERT(usual > 0);
    const uint32_t chosen = value == 0 ? usual : value;
    BK_ASSERT(chosen > 0);
    return chosen;
}

static void next_edit_release(api_next_edit *self) {
    BK_ASSERT(self->size_bytes >= sizeof(*self));
    for (uint32_t side = 0; side < API_NEXT_EDIT_SIDES; side += 1) {
        if (self->sides[side] == NULL) continue;
        const bk_result destroyed = bk_document_destroy(self->sides[side]);
        BK_ASSERT(destroyed == BK_OK);
    }
    bk_app_memory_release(&self->allocator, self, self->size_bytes);
}

static bk_result sides_create(api_next_edit *self) {
    const uint64_t text_bytes = self->inside.limits.text_bytes;
    // What was there before goes out with what comes in, so there is room for both.
    const bk_document_options options = {.allocator = self->allocator,
        .limits = {.text_bytes_max = (3U * text_bytes) + (1U << 16U),
            .undo_records_max = 1,
            .edits_max = 1,
            .anchors_max = 1}};
    BK_ASSERT(text_bytes <= NEXT_EDIT_TEXT_MAX);
    for (uint32_t side = 0; side < API_NEXT_EDIT_SIDES; side += 1) {
        const bk_result made = bk_document_create(&options, &self->sides[side]);
        BK_ASSERT((made == BK_OK) == (self->sides[side] != NULL));
        if (made != BK_OK) return made;
    }
    return BK_OK;
}

static blk_result next_edit_options_check(const blk_next_edit_options *options) {
    BK_ASSERT(options != NULL);
    if (options->text_bytes_max > NEXT_EDIT_TEXT_MAX) return BLK_INVALID;
    if (options->reserved != 0 || options->reserved_more != 0) return BLK_UNSUPPORTED;
    if (options->pieces_max > NEXT_EDIT_PIECES_MAX) return BLK_INVALID;
    if (options->lines_max > NEXT_EDIT_LINES_MAX) return BLK_INVALID;
    if (options->boxes_max > NEXT_EDIT_BOXES_MAX) return BLK_INVALID;
    if (options->lines_bytes_max > NEXT_EDIT_TEXT_MAX) return BLK_INVALID;
    if (options->boxes_max == 0 && options->lines_bytes_max > 0) return BLK_INVALID;
    return options->editor != NULL ? BLK_OK : BLK_INVALID;
}

blk_result blk_next_edit_create(const blk_next_edit_options *options, blk_next_edit **next_edit) {
    BK_ASSERT(options != NULL);
    BK_ASSERT(next_edit != NULL);
    blk_next_edit_options own;
    blk_result known = bk_app_next_edit_options_read(&own, options);
    if (known == BLK_OK) known = next_edit_options_check(&own);
    if (known != BLK_OK) return known;
    const next_edit_limits limits = {.inside = {.pieces = next_edit_or(own.pieces_max, 256),
                                         .text_bytes = next_edit_or(own.text_bytes_max, 1U << 16U),
                                         .lines = next_edit_or(own.lines_max, 2048)},
        .boxes = own.boxes_max,
        .lines_bytes = next_edit_or(own.lines_bytes_max, LINES_BYTES_USUAL)};
    bk_arena arena = bk_arena_measure();
    (void)next_edit_layout(&arena, &limits);
    const bk_result taken = bk_app_memory_take(&own.allocator, &arena);
    if (taken != BK_OK) return bk_api_result(taken);
    api_next_edit *self = next_edit_layout(&arena, &limits);
    bk_arena_seal(&arena);
    self->allocator = own.allocator;
    self->size_bytes = arena.size_bytes;
    self->editor = own.editor;
    bk_result made = sides_create(self);
    const bk_follower follower = {
        .context = self, .leave = next_edit_leave, .follow = next_edit_follow};
    if (made == BK_OK) {
        made = bk_followers_add(bk_api_editor(own.editor)->document, &follower);
    }
    if (made != BK_OK) {
        next_edit_release(self);
        return bk_api_result(made);
    }
    bk_users_use(&self->used, bk_api_editor_users(own.editor));
    BK_ASSERT(self->inside.count == 0);
    *next_edit = (blk_next_edit *)self;
    return BLK_OK;
}

void blk_next_edit_destroy(blk_next_edit *next_edit) {
    api_next_edit *self = bk_api_next_edit(next_edit);
    bk_followers_remove(bk_api_editor(self->editor)->document, self);
    bk_users_use(&self->used, NULL);
    BK_ASSERT(self->inside.count <= self->inside.limits.pieces);
    next_edit_release(self);
}

// The whole text of one side.
static bool side_set(bk_document *side, const uint8_t *text, uint32_t text_bytes) {
    const bk_reader reader = bk_document_reader(side);
    const blk_edit all = {.start = 0,
        .end = bk_reader_end(&reader).of[BK_SUM_BYTES],
        .text = text,
        .text_bytes = text_bytes};
    BK_ASSERT(text != NULL || text_bytes == 0);
    if (all.end == 0 && text_bytes == 0) return true;
    const bk_edit_batch batch = {.edits = &all, .count = 1, .forgets = true};
    bk_answer answer = {0};
    const bk_result result = bk_document_edit(side, &batch, &answer);
    BK_ASSERT(result != BK_INVALID);
    return result == BK_OK;
}

static blk_result next_edit_check(const api_next_edit *self, const blk_suggestion *edit) {
    const bk_document *document = bk_api_editor(self->editor)->document;
    BK_ASSERT(edit != NULL);
    BK_ASSERT(document != NULL);
    if (edit->reserved != 0) return BLK_UNSUPPORTED;
    if (edit->text.text == NULL && edit->text.text_bytes > 0) return BLK_INVALID;
    if (!bk_api_range_is_good(document, edit->start, edit->end)) return BLK_INVALID;
    return bk_api_text_is_inside(edit->text.text, edit->text.text_bytes) ? BLK_OK : BLK_INVALID;
}

// The pieces of an edit that was checked. If there are none, whatever there was is gone.
static blk_result pieces_set(api_next_edit *self, const blk_suggestion *edit) {
    bk_next_edit_clear(&self->inside);
    const uint32_t room = self->inside.limits.text_bytes;
    BK_ASSERT(edit->start <= edit->end);
    const uint64_t out = edit->end - edit->start;
    if (out > room || edit->text.text_bytes > room) return BLK_LIMIT_REACHED;
    const bk_document *document = bk_api_editor(self->editor)->document;
    const bk_reader reader = bk_document_reader(document);
    const bk_byte start = {(uint32_t)edit->start};
    BK_ASSERT(edit->end <= bk_reader_end(&reader).of[BK_SUM_BYTES]);
    const uint64_t copied = bk_reader_copy(&reader, start, self->copy, out);
    BK_ASSERT(copied == out);
    if (!side_set(self->sides[0], self->copy, (uint32_t)out)) return BLK_LIMIT_REACHED;
    if (!side_set(self->sides[1], edit->text.text, (uint32_t)edit->text.text_bytes)) {
        return BLK_LIMIT_REACHED;
    }
    const bk_reader original = bk_document_reader(self->sides[0]);
    const bk_reader modified = bk_document_reader(self->sides[1]);
    const bk_next_edit_question question = {.reader = &reader,
        .start = start,
        .original = &original,
        .modified = &modified,
        .version = document->version,
        .steps_max = NEXT_EDIT_STEPS};
    if (!bk_next_edit_set(&self->inside, &question)) return BLK_LIMIT_REACHED;
    return self->inside.count == 0 ? BLK_NOTHING_TO_DO : BLK_OK;
}

// What takes the place of the one that there was. With `result`, there is another one.
static blk_result offer_take(api_next_edit *self, const blk_offer *offer, blk_result result) {
    const bool is_place = (offer->flags & BLK_OFFER_PLACE) != 0;
    BK_ASSERT(result != BLK_OK || is_place || self->inside.count > 0);
    if (result != BLK_OK) {
        bk_edit_life_end(&self->life, BK_EDIT_IGNORED, false);
        return result;
    }
    // Without its flag, the label is any number.
    const uint64_t label = (offer->flags & BLK_OFFER_LABEL) != 0 ? offer->label : 0;
    const uint64_t place = is_place ? offer->edit.start : label;
    self->flags = offer->flags;
    self->place = (bk_byte){(uint32_t)place};
    self->times += 1U;
    const bool is_same = self->life.is_there && self->life.id == offer->edit.id;
    if (!is_same) self->wants_mark = false;
    const uint64_t version = bk_api_editor(self->editor)->document->version;
    if ((offer->flags & BLK_OFFER_ASKED) != 0) bk_edit_life_flow(&self->life, version);
    // What is on the screen only counts for one that comes after another one.
    bk_edit_life_begin(&self->life, offer->edit.id, false);
    blk_view *view = bk_api_editor_view(self->editor);
    if (view != NULL && bk_edit_life_flows(&self->life, version)) {
        const bk_reader reader = bk_document_reader(bk_api_editor(self->editor)->document);
        const api_next_target target = bk_api_next_target(self, &reader);
        const bool is_settled = bk_api_view_settle(bk_api_view(view));
        self->life.was_seen = is_settled && bk_api_next_is_seen(view, &target);
    }
    BK_ASSERT(self->life.is_there);
    return BLK_OK;
}

blk_result blk_next_edit_set(blk_next_edit *next_edit, const blk_suggestion *edit) {
    api_next_edit *self = bk_api_next_edit(next_edit);
    const blk_result known = edit == NULL ? BLK_OK : next_edit_check(self, edit);
    if (known != BLK_OK) return known;
    if (edit != NULL && edit->id == BK_INDEX_NONE) return BLK_INVALID;
    BK_ASSERT(!self->is_accepting);
    if (edit == NULL) {
        bk_next_edit_clear(&self->inside);
        bk_edit_life_end(&self->life, BK_EDIT_IGNORED, false);
        return BLK_OK;
    }
    const blk_offer offer = {.edit = *edit};
    return offer_take(self, &offer, pieces_set(self, edit));
}

blk_result blk_next_edit_offer(blk_next_edit *next_edit, const blk_offer *offer) {
    api_next_edit *self = bk_api_next_edit(next_edit);
    BK_ASSERT(offer != NULL);
    BK_ASSERT(!self->is_accepting);
    blk_offer own;
    blk_result known = bk_app_offer_read(&own, offer);
    if (known != BLK_OK) return known;
    if ((own.flags & ~OFFER_ALL) != 0) return BLK_UNSUPPORTED;
    const bool is_place = (own.flags & BLK_OFFER_PLACE) != 0;
    const bool has_label = (own.flags & BLK_OFFER_LABEL) != 0;
    if (own.edit.id == BK_INDEX_NONE || (is_place && has_label)) return BLK_INVALID;
    if (is_place) {
        own.edit.end = own.edit.start;
        own.edit.text = (blk_piece){.text = NULL, .text_bytes = 0};
    }
    known = next_edit_check(self, &own.edit);
    if (known != BLK_OK) return known;
    const bk_document *document = bk_api_editor(self->editor)->document;
    if (has_label && !bk_api_range_is_good(document, own.label, own.label)) return BLK_INVALID;
    if (!is_place) return offer_take(self, &own, pieces_set(self, &own.edit));
    bk_next_edit_clear(&self->inside);
    BK_ASSERT(self->inside.count == 0);
    return offer_take(self, &own, BLK_OK);
}

static blk_edit edit_of(const bk_suggestion_edit *edit) {
    BK_ASSERT(edit->start.at <= edit->end.at);
    BK_ASSERT(edit->text.text != NULL || edit->text.size == 0);
    return (blk_edit){.start = edit->start.at,
        .end = edit->end.at,
        .text = edit->text.text,
        .text_bytes = edit->text.size};
}

blk_result blk_next_edit_state_get(blk_next_edit *next_edit, blk_next_edit_state *state) {
    api_next_edit *self = bk_api_next_edit(next_edit);
    BK_ASSERT(state != NULL);
    const blk_result known = bk_app_next_edit_state_fits(state);
    if (known != BLK_OK) return known;
    const bk_next_edit *inside = &self->inside;
    blk_next_edit_state own = {.pieces = self->edits, .pieces_count = inside->count};
    if (inside->count == 0) {
        bk_app_next_edit_state_write(state, &own);
        return BLK_OK;
    }
    for (uint32_t index = 0; index < inside->count; index += 1) {
        self->edits[index] = edit_of(&inside->pieces[index].edit);
    }
    bk_editor *editor = bk_api_editor(self->editor);
    bk_editor_follow(editor);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_byte start = inside->pieces[0].edit.start;
    const bk_byte end = inside->pieces[inside->count - 1U].edit.end;
    const uint32_t first = bk_reader_place(&reader, start).of[BK_SUM_BREAKS];
    const uint32_t last = bk_reader_place(&reader, end).of[BK_SUM_BREAKS];
    const uint32_t line = editor->cursors.cursors[0].place.line.at;
    BK_ASSERT(first <= last);
    own.is_near = line + 1U >= first && line <= last + 1U ? 1U : 0U;
    own.is_typed = inside->is_typed ? 1U : 0U;
    bk_app_next_edit_state_write(state, &own);
    return BLK_OK;
}

blk_result blk_next_edit_accept(blk_next_edit *next_edit, blk_editor_answer *answer) {
    api_next_edit *self = bk_api_next_edit(next_edit);
    const blk_result known = answer == NULL ? BLK_OK : bk_app_editor_answer_fits(answer);
    if (known != BLK_OK) return known;
    bk_editor *editor = bk_api_editor(self->editor);
    if (editor->is_in_sequence) return BLK_BUSY;
    if (self->inside.count == 0) return BLK_NOTHING_TO_DO;
    bk_editor_follow(editor);
    const bk_reader reader = bk_document_reader(editor->document);
    const uint32_t count = self->inside.count;
    BK_ASSERT(count <= self->inside.limits.pieces);
    for (uint32_t index = 0; index < count; index += 1) {
        self->written[index] = self->inside.pieces[index].edit;
        self->edits[index] = edit_of(&self->written[index]);
    }
    bk_accept_edits accepted = {
        .edits = self->written, .ends = self->ends, .order = self->order, .count = count};
    bk_suggestion_ends(&reader, &accepted, false);
    const bk_spot end = self->ends[count - 1U];
    const bk_selection selection = {.anchor = end, .place = end};
    const bk_do command = {.kind = BK_DO_EDITS,
        .edits = self->edits,
        .edits_count = count,
        .selections = &selection,
        .selections_count = 1};
    self->is_accepting = true; // Or else, it would be written against itself.
    const blk_result result = bk_api_editor_edits(self->editor, &command, answer);
    self->is_accepting = false;
    if (result == BLK_OK) {
        bk_next_edit_clear(&self->inside);
        bk_edit_life_end(&self->life, BK_EDIT_ACCEPTED, false);
        bk_edit_life_flow(&self->life, editor->document->version);
    }
    BK_ASSERT(result != BLK_OK || self->inside.count == 0);
    return result;
}

static blk_piece piece_of(bk_name name) {
    BK_ASSERT(name.text != NULL);
    BK_ASSERT(name.size > 0);
    return (blk_piece){.text = name.text, .text_bytes = name.size};
}

blk_result blk_next_edit_rename(
    blk_next_edit *next_edit, const blk_suggestion *edit, blk_rename_guess *guess) {
    api_next_edit *self = bk_api_next_edit(next_edit);
    BK_ASSERT(guess != NULL);
    blk_result known = bk_app_rename_guess_fits(guess);
    if (known != BLK_OK) return known;
    if (edit == NULL) return BLK_INVALID;
    known = next_edit_check(self, edit);
    if (known != BLK_OK) return known;
    bk_editor *editor = bk_api_editor(self->editor);
    if (editor->is_in_sequence) return BLK_BUSY;
    if (edit->text.text_bytes > BK_RENAME_GUESS_BYTES_MAX) return BLK_NOTHING_TO_DO;
    const bk_suggestion_edit inside = {.start = {(uint32_t)edit->start},
        .end = {(uint32_t)edit->end},
        .text = {.text = edit->text.text, .size = (uint32_t)edit->text.text_bytes}};
    if (!bk_rename_guess_run(&self->guess, editor, &inside)) return BLK_NOTHING_TO_DO;
    uint32_t names = 0;
    uint32_t count = 0;
    for (uint32_t pass = 0; pass < 2U; pass += 1) {
        for (uint32_t index = 0; index < self->guess.parts_count; index += 1) {
            const bk_rename_part *part = &self->guess.parts[index];
            if (part->is_name != (pass == 0)) continue;
            self->parts[count] = edit_of(&part->edit);
            count += 1U;
        }
        if (pass == 0) names = count;
    }
    BK_ASSERT(names > 0);
    BK_ASSERT(count == self->guess.parts_count);
    const blk_rename_guess own = {.place = self->guess.place.at,
        .name_old = piece_of(self->guess.name_old),
        .name_new = piece_of(self->guess.name_new),
        .names = self->parts,
        .names_count = names,
        .others = &self->parts[names],
        .others_count = count - names};
    bk_app_rename_guess_write(guess, &own);
    return BLK_OK;
}
