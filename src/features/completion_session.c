#include "features/completion_session.h"

#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/snippet.h"
#include "edit/snippets.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "edit/word_at.h"
#include "features/completion_list.h"
#include "features/completion_model.h"
#include "features/completion_near.h"
#include "features/completion_picks.h"
#include "features/completion_place.h"
#include "features/completion_text.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "rules/pattern_set.h"
#include "text/anchors.h"
#include "text/blocks.h"
#include "text/change.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SESSION_ALL UINT64_MAX
#define SUFFIX_ALL UINT32_MAX
#define SESSION_CHOICES (1ULL << BK_COMPLETION_SOURCE_CHOICES)

bk_completion_settings bk_completion_settings_usual(void) {
    return (bk_completion_settings){
        .quick_plain = BK_COMPLETION_QUICK_ON,
        .snippets = BK_COMPLETION_SNIPPETS_INLINE,
        .focus = BK_COMPLETION_FOCUS_ALWAYS,
        .enter = BK_COMPLETION_ENTER_ON,
        .has_deprecated = true,
        .has_letters = true,
        .has_commits = true,
        .is_graceful = true,
    };
}

// `SuggestTriggerOptions`.
typedef struct session_ask {
    bool is_auto;
    bool is_shy;
    bool is_again; // `retrigger`.
    bk_completion_cause cause;
    uint32_t letter;
    uint64_t sources; // `providerFilter`.
    uint64_t kept;    // `providerItemsToReuse`.
} session_ask;

static bk_selection session_cursor_selection(const bk_reader *reader, const bk_cursor *cursor) {
    const bk_selection selection = bk_cursor_selection(cursor);
    BK_ASSERT(reader != NULL);
    BK_ASSERT(selection.anchor.line.at < bk_line_count(reader));
    const bk_spot place = bk_spot_in_units(reader, selection.place);
    if (bk_selection_is_empty(&selection)) return (bk_selection){.anchor = place, .place = place};
    return (bk_selection){.anchor = bk_spot_in_units(reader, selection.anchor), .place = place};
}

static bk_spot session_spot(const bk_completion *self) {
    const bk_reader reader = bk_document_reader(self->editor->document);
    BK_ASSERT(self->editor->cursors.count > 0);
    BK_ASSERT(self->editor->cursors.cursors != NULL);
    return bk_spot_in_units(&reader, self->editor->cursors.cursors[0].place);
}

static bk_completion_place session_cursor_place(bk_completion *self) {
    BK_ASSERT(self->line != NULL);
    BK_ASSERT(self->editor->cursors.count > 0);
    return bk_completion_place_read(self->editor, self->line);
}

static bool session_has_choices(const bk_completion *self) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT((self->sources & SESSION_CHOICES) == 0);
    return self->choice != BK_MARKER_NONE;
}

// Who may be asked now.
static uint64_t session_sources(const bk_completion *self) {
    const uint64_t sources = session_has_choices(self) ? SESSION_CHOICES : self->sources;
    BK_ASSERT(self->letters_count <= self->letters_max);
    BK_ASSERT(sources == SESSION_CHOICES || (sources & SESSION_CHOICES) == 0);
    return sources;
}

// `getItemsByProvider`: the sources that had something of what was looked at the last time.
static uint64_t session_loaded(const bk_completion *self) {
    uint64_t loaded = 0;
    BK_ASSERT(self->has_model);
    BK_ASSERT(self->model.is_ready);
    for (uint32_t source = 0; source < BK_COMPLETION_SOURCES_MAX; source += 1U) {
        if (self->model.sources[source].count > 0) loaded |= 1ULL << source;
    }
    return loaded;
}

// `getWordUntilPosition` has some letters.
static bool session_has_letters(const bk_completion_place *place) {
    BK_ASSERT(place->word_start <= place->column);
    BK_ASSERT(place->column <= place->word_end);
    return place->word_start < place->column;
}

// What there is after the cursor -----------------------------------------------------------------

void bk_completion_suffix_end(bk_completion *self) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->suffix.is_on || !self->suffix.has_anchors);
    if (self->suffix.has_anchors) {
        bk_anchor_remove(self->editor->document, self->suffix.after);
        bk_anchor_remove(self->editor->document, self->suffix.asked);
    }
    self->suffix = (bk_completion_suffix){.is_on = false};
}

bk_completion_suffix_place bk_completion_suffix_at(const bk_completion *self) {
    const bk_document *document = self->editor->document;
    BK_ASSERT(self->suffix.is_on || !self->suffix.has_anchors);
    if (!self->suffix.has_anchors) return (bk_completion_suffix_place){.asked = {0}};
    const bk_completion_suffix_place place = {
        .asked = bk_anchor_place(document, self->suffix.asked),
        .after = bk_anchor_place(document, self->suffix.after)};
    BK_ASSERT(place.asked.at <= place.after.at);
    return place;
}

void bk_completion_suffix_put(bk_completion *self, bk_completion_suffix_place place) {
    bk_document *document = self->editor->document;
    bk_completion_suffix *suffix = &self->suffix;
    BK_ASSERT(suffix->is_on);
    BK_ASSERT(place.asked.at <= place.after.at);
    suffix->has_anchors = false;
    if (bk_anchor_add(document, place.asked.at, BK_SIDE_BEFORE, &suffix->asked) != BK_OK) return;
    suffix->has_anchors = bk_anchor_add_apart(document, place.after.at, BK_SIDE_AFTER,
                              BK_SIDE_BEFORE, &suffix->after) == BK_OK;
    if (!suffix->has_anchors) bk_anchor_remove(document, suffix->asked);
}

void bk_completion_suffix_leave(bk_completion *self, const bk_change *change) {
    const bk_document *document = self->editor->document;
    bk_completion_suffix *suffix = &self->suffix;
    BK_ASSERT(suffix->is_on || !suffix->has_anchors);
    if (!suffix->is_on || !document->authorship.is_of_others) return;
    if (!suffix->has_anchors) {
        suffix->may_have_moved = true;
        return;
    }
    const bk_reader reader = bk_document_reader(document);
    const bk_completion_suffix_place place = bk_completion_suffix_at(self);
    const uint32_t start = change->start.of[BK_SUM_BYTES];
    const uint32_t end = change->end_old.of[BK_SUM_BYTES];
    BK_ASSERT(start <= end);
    if (start >= place.after.at) {
        const uint32_t units = change->start.of[BK_SUM_UNITS] -
                               bk_reader_place(&reader, place.after).of[BK_SUM_UNITS];
        if (units < suffix->units_kept) suffix->units_kept = units;
        return;
    }
    if (start >= place.asked.at || end > place.asked.at) suffix->has_others = true;
    suffix->may_have_moved = true;
    if (start >= place.asked.at) {
        // A cursor in what they replace, or at its end, stays before what they write.
        const bk_selection cursor = bk_editor_followed(self->editor, &reader, 0);
        const bool writes = change->end_new.of[BK_SUM_BYTES] > start;
        if (writes && end < bk_spot_byte(&reader, cursor.place)) suffix->has_among = true;
        return;
    }
    const uint32_t units = bk_reader_place(&reader, place.asked).of[BK_SUM_UNITS];
    const uint32_t units_end = change->end_old.of[BK_SUM_UNITS];
    const uint32_t before = units_end < units ? units - units_end : 0;
    if (before < suffix->units_before) suffix->units_before = before;
}

// Whether accepting some proposal would take out what another person changed before the place where
// they were asked. Until the answer comes, nobody knows what each one takes out.
static bool session_has_theirs(const bk_completion *self) {
    const uint32_t place = self->context.column;
    const uint32_t before = self->suffix.units_before;
    BK_ASSERT(self->has_context);
    BK_ASSERT(self->suffix.is_on);
    if (before >= place) return false;
    if (!self->has_model && self->seen < BK_COMPLETION_OPEN) return false;
    for (uint32_t index = 0; index < self->list.count; index += 1U) {
        if (self->list.items[index].start < place - before) return true;
    }
    return false;
}

// Whether another person moved the place where the proposals were asked, or changed the letters
// that they replace. Their ranges are of the line as it was, so they are of no use then.
static bool session_has_moved(bk_completion *self) {
    const bk_reader reader = bk_document_reader(self->editor->document);
    BK_ASSERT(self->has_context);
    if (!self->suffix.may_have_moved) return false;
    if (!self->suffix.has_anchors) return true; // Nobody knows where it is.
    self->suffix.may_have_moved = false;
    const bk_spot spot = bk_spot_at(&reader, bk_completion_suffix_at(self).asked.at);
    BK_ASSERT(self->suffix.is_on);
    if (spot.line.at != self->context.line.at) return true;
    if (bk_spot_in_units(&reader, spot).column != self->context.column) return true;
    const bool is_theirs = self->suffix.has_among || session_has_theirs(self);
    if (is_theirs) BK_SEEN(PROPOSALS_OF_OTHERS);
    return is_theirs;
}

int64_t bk_completion_suffix_units(const bk_completion *self, int64_t units) {
    const bk_completion_suffix *suffix = &self->suffix;
    const bk_reader reader = bk_document_reader(self->editor->document);
    const bk_spot spot = self->editor->cursors.cursors[0].place;
    if (!suffix->is_on || suffix->line.at != spot.line.at) return units;
    const bool is_kept = !suffix->has_others && units <= (int64_t)suffix->units_kept;
    if (!is_kept) BK_SEEN(ACCEPT_WITH_OTHERS);
    // Where another person wrote among the letters of this one, all of them stay.
    if (suffix->has_others) return 0;
    const bk_byte now = {(uint32_t)bk_spot_byte(&reader, spot)};
    bk_byte end = suffix->has_anchors ? bk_completion_suffix_at(self).after : now;
    if (suffix->is_end && suffix->units_kept > 0) end.at = bk_reader_line(&reader, spot.line).end;
    BK_ASSERT(end.at <= bk_reader_end(&reader).of[BK_SUM_BYTES]);
    BK_ASSERT(now.at <= bk_reader_end(&reader).of[BK_SUM_BYTES]);
    return (is_kept ? units : 0) + (int64_t)bk_reader_place(&reader, end).of[BK_SUM_UNITS] -
           (int64_t)bk_reader_place(&reader, now).of[BK_SUM_UNITS];
}

// How much is still as it was after the cursor, for the proposals of before.
static uint32_t session_suffix_kept(const bk_completion *self, bk_byte now) {
    const bk_completion_suffix *suffix = &self->suffix;
    const bk_reader reader = bk_document_reader(self->editor->document);
    BK_ASSERT(now.at <= bk_reader_end(&reader).of[BK_SUM_BYTES]);
    BK_ASSERT(suffix->is_on || !suffix->has_anchors);
    if (!suffix->is_on || (!suffix->has_others && suffix->units_kept == SUFFIX_ALL)) {
        return SUFFIX_ALL;
    }
    const bk_byte after = bk_completion_suffix_at(self).after;
    if (suffix->has_others || after.at < now.at) return 0;
    return suffix->units_kept + bk_reader_place(&reader, after).of[BK_SUM_UNITS] -
           bk_reader_place(&reader, now).of[BK_SUM_UNITS];
}

static void session_suffix_start(
    bk_completion *self, const bk_completion_place *place, bool has_older) {
    BK_ASSERT(place->column <= place->line_units);
    const bk_reader reader = bk_document_reader(self->editor->document);
    const bk_line_bytes line = bk_reader_line(&reader, place->line);
    const bk_byte at = {(uint32_t)(line.start + self->editor->cursors.cursors[0].place.column)};
    BK_ASSERT(at.at <= line.end);
    const uint32_t kept = has_older ? session_suffix_kept(self, at) : SUFFIX_ALL;
    bk_completion_suffix_end(self);
    self->suffix = (bk_completion_suffix){.is_on = true,
        .is_end = place->column == place->line_units,
        .line = place->line,
        .units_kept = kept,
        .units_before = SUFFIX_ALL};
    bk_completion_suffix_put(self, (bk_completion_suffix_place){.asked = at, .after = at});
}

// Opening and closing ----------------------------------------------------------------------------

// The key of `bk_completion_best` did not complete anything.
static void session_fall_back(bk_completion *self) {
    BK_ASSERT(self->best.is_on);
    BK_ASSERT(self->editor->cursors.count > 0);
    self->best.is_on = false;
    if (bk_spot_is_same(self->best.spot, session_spot(self))) {
        self->task = BK_COMPLETION_TASK_FALL_BACK;
    }
}

void bk_completion_end(bk_completion *self, bool is_again) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->mode != BK_COMPLETION_IDLE || !self->has_context);
    self->is_quick = false;
    self->has_closed = false;
    if (self->mode == BK_COMPLETION_IDLE) return;
    self->mode = BK_COMPLETION_IDLE;
    self->request.is_waiting = false;
    self->has_model = false;
    self->has_context = false;
    self->typed.is_locked = false;
    if (!is_again) {
        self->seen = BK_COMPLETION_HIDDEN;
        self->selected = BK_INDEX_NONE;
    }
    if (self->best.is_on) session_fall_back(self);
}

void bk_completion_cancel(bk_completion *self) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->seen <= BK_COMPLETION_FROZEN);
    self->task = BK_COMPLETION_TASK_NONE;
    bk_completion_end(self, false);
    self->seen = BK_COMPLETION_HIDDEN;
    self->selected = BK_INDEX_NONE;
}

// `trigger`.
static void session_ask_for(bk_completion *self, const session_ask *ask) {
    BK_ASSERT(ask->sources != 0);
    BK_ASSERT(ask->is_again || ask->kept == 0);
    bk_completion_place place = session_cursor_place(self);
    bk_completion_place_blanks(self->editor, &place);
    // The ones of before are seen until the next ones come, and some stay with them.
    const bool has_older = ask->is_again && self->mode != BK_COMPLETION_IDLE;
    bk_completion_end(self, ask->is_again);
    if (!ask->is_again) {
        self->requested = ask->sources;
        self->has_shown = false;
    }
    self->mode = ask->is_auto ? BK_COMPLETION_AUTO : BK_COMPLETION_MANUAL;
    self->typed.is_locked = true;
    session_suffix_start(self, &place, has_older);
    self->context = place;
    // Its texts are of the room, which changes.
    self->context.text = (bk_name){.text = NULL};
    self->context.word = (bk_name){.text = NULL};
    self->has_context = true;
    self->is_shy = ask->is_shy;
    self->is_ready = false;
    self->kept = ask->kept;
    // After 4,294,967,295 of them they start again, and zero is none.
    const uint32_t last = self->request.number;
    self->request = (bk_completion_request){
        .number = last == UINT32_MAX ? 1U : last + 1U,
        .is_waiting = true,
        .cause = ask->cause,
        .letter = ask->letter,
        .sources = ask->sources & session_sources(self) & ~ask->kept,
        .spot = session_spot(self),
    };
    if (ask->is_shy) self->best = (bk_completion_best){.is_on = true, .spot = session_spot(self)};
}

// Whether a letter may open the proposals now.
static bool session_has_openers(const bk_completion *self) {
    BK_ASSERT(self->letters_count <= self->letters_max);
    BK_ASSERT(self->editor != NULL);
    if (!self->settings.has_letters || self->editor->settings.is_read_only) return false;
    return self->letters_count > 0 && !session_has_choices(self);
}

// The sources that a letter opens.
static uint64_t session_openers(const bk_completion *self, uint32_t point) {
    uint64_t sources = 0;
    BK_ASSERT(self->letters_count <= self->letters_max);
    if (!session_has_openers(self)) return 0;
    for (uint32_t index = 0; index < self->letters_count; index += 1U) {
        if (self->letters[index].point == point) sources = self->letters[index].sources;
    }
    BK_ASSERT((sources & ~self->sources) == 0);
    return sources;
}

// `_triggerOnLastCharacter`. False if no source opens with that letter.
static bool session_ask_letter(bk_completion *self, uint32_t point) {
    const uint64_t sources = session_openers(self, point);
    BK_ASSERT(self->line != NULL);
    if (sources == 0) return false;
    session_ask ask = {.is_auto = true,
        .is_again = self->has_model,
        .cause = BK_COMPLETION_CAUSE_LETTER,
        .letter = point,
        .sources = sources};
    if (self->has_model) {
        ask.kept = session_loaded(self) & ~sources;
        self->requested |= sources;
    }
    session_ask_for(self, &ask);
    return true;
}

// The last letter of a text. A valid one never ends in half a letter.
uint32_t bk_completion_last_letter(bk_name text) {
    BK_ASSERT(text.size > 0);
    uint32_t at = text.size - 1U;
    while (at > 0 && bk_utf8_is_tail(text.text[at])) at -= 1U;
    BK_ASSERT(!bk_utf8_is_tail(text.text[at]));
    return bk_utf8_point(&text.text[at]);
}

// `_reopenOnTriggerCharacter`.
static bool session_reopen_letter(bk_completion *self, const bk_completion_place *place) {
    BK_ASSERT(place->text.size <= BK_COMPLETION_LINE_BYTES_MAX);
    BK_ASSERT(!session_has_letters(place));
    if (!self->settings.is_reopening || self->has_ghost || place->text.size == 0) return false;
    return session_ask_letter(self, bk_completion_last_letter(place->text));
}

// Which ones are seen ----------------------------------------------------------------------------

bk_completion_pick_place bk_completion_pick_place_read(bk_completion *self) {
    const bk_completion_place place = session_cursor_place(self);
    const uint32_t unit = bk_completion_picks_unit(place.column, place.line_units);
    BK_ASSERT(place.column <= place.line_units);
    bool is_after_blank = false;
    if (unit != BK_INDEX_NONE) {
        BK_ASSERT(unit < place.line_units);
        is_after_blank = bk_letter_is_space(
            bk_completion_place_unit(self->editor, place.line, unit));
    }
    return (bk_completion_pick_place){
        .language = self->language_name, .word = place.word, .is_after_blank = is_after_blank};
}

// The text from the start of an item to the cursor is the one that it would write.
static bool session_is_written(bk_completion *self, uint32_t item) {
    const bk_completion_item *one = &self->list.items[item];
    const bk_name insert = bk_completion_item_insert(&self->list, item);
    const bk_completion_place place = session_cursor_place(self);
    BK_ASSERT(item < self->list.count);
    if (place.column < one->start) return false;
    if (place.column - one->start != bk_name_units(insert)) return false;
    if (insert.size > place.text.size) return false;
    const bk_name before = {
        .text = &place.text.text[place.text.size - insert.size], .size = insert.size};
    BK_ASSERT(before.size == insert.size);
    return bk_completion_text_is_same(before, insert);
}

bool bk_completion_is_change(bk_completion *self, uint32_t at) {
    BK_ASSERT(at < self->model.shown_count);
    const uint32_t item = bk_completion_model_item(&self->model, at);
    const uint32_t flags = self->list.items[item].flags;
    BK_ASSERT(item < self->list.count);
    if ((flags & (BK_COMPLETION_IS_SNIPPET | BK_COMPLETION_HAS_EDITS)) != 0) return true;
    return !session_is_written(self, item);
}

void bk_completion_select_at(bk_completion *self, uint32_t at) {
    BK_ASSERT(at < self->model.shown_count);
    BK_ASSERT(self->seen >= BK_COMPLETION_OPEN);
    self->selected = at;
    self->is_ready = true;
    const bool is_smart = self->settings.enter == BK_COMPLETION_ENTER_SMART &&
                          self->mode == BK_COMPLETION_AUTO;
    self->is_edit = !is_smart || bk_completion_is_change(self, at);
}

void bk_completion_select(bk_completion *self, bk_completion_go go) {
    const uint32_t count = self->model.shown_count;
    const uint32_t now = self->selected;
    BK_ASSERT(go <= BK_COMPLETION_GO_LAST);
    if (self->seen < BK_COMPLETION_OPEN || count == 0) return;
    BK_ASSERT(now == BK_INDEX_NONE || now < count);
    uint32_t at = 0;
    if (go == BK_COMPLETION_GO_NEXT && now != BK_INDEX_NONE) at = (now + 1U) % count;
    if (go == BK_COMPLETION_GO_PREVIOUS && now != BK_INDEX_NONE) at = (now + count - 1U) % count;
    if (go == BK_COMPLETION_GO_LAST) at = count - 1U;
    bk_completion_select_at(self, at);
}

bool bk_completion_is_enter(const bk_completion *self) {
    BK_ASSERT(self->settings.enter <= BK_COMPLETION_ENTER_SMART);
    BK_ASSERT(self->selected == BK_INDEX_NONE || self->seen >= BK_COMPLETION_OPEN);
    return self->settings.enter != BK_COMPLETION_ENTER_OFF && self->selected != BK_INDEX_NONE &&
           self->is_edit;
}

// Whether the first one is left without being selected.
static bool session_is_unselected(const bk_completion *self, bool is_filter) {
    const bool is_letter = self->request.cause == BK_COMPLETION_CAUSE_LETTER;
    BK_ASSERT(self->mode != BK_COMPLETION_IDLE);
    BK_ASSERT(self->settings.focus <= BK_COMPLETION_FOCUS_QUICK);
    if (self->mode != BK_COMPLETION_AUTO) return false;
    switch (self->settings.focus) {
    case BK_COMPLETION_FOCUS_ALWAYS:
        return false;
    case BK_COMPLETION_FOCUS_NEVER:
        return true;
    case BK_COMPLETION_FOCUS_LETTER:
        return !is_letter;
    case BK_COMPLETION_FOCUS_QUICK:
        return is_letter && !is_filter;
    }
    return false;
}

// What `triggerSuggestAndAcceptBest` does with what matched.
static void session_best(bk_completion *self) {
    BK_ASSERT(self->best.is_on);
    BK_ASSERT(self->task == BK_COMPLETION_TASK_NONE);
    if (self->model.shown_count > 0) {
        const bk_completion_pick_place place = bk_completion_pick_place_read(self);
        const uint32_t at = bk_completion_picks_select(self->picks, &place, &self->model);
        if (bk_completion_is_change(self, at)) {
            self->best.is_on = false;
            self->best_at = at;
            self->task = BK_COMPLETION_TASK_ACCEPT;
            return;
        }
    }
    session_fall_back(self);
}

// `showSuggestions` of the widget.
static void session_put(bk_completion *self, bool is_filter, bool is_frozen) {
    BK_ASSERT(self->has_model);
    BK_ASSERT(!self->is_shy);
    if (is_frozen && self->seen >= BK_COMPLETION_OPEN) {
        self->seen = BK_COMPLETION_FROZEN;
        return;
    }
    self->selected = BK_INDEX_NONE;
    if (self->model.shown_count == 0) {
        const bool is_auto = self->mode == BK_COMPLETION_AUTO;
        self->seen = is_auto ? BK_COMPLETION_HIDDEN : BK_COMPLETION_EMPTY;
        return;
    }
    self->seen = is_frozen ? BK_COMPLETION_FROZEN : BK_COMPLETION_OPEN;
    if (session_is_unselected(self, is_filter)) return;
    const bk_completion_pick_place place = bk_completion_pick_place_read(self);
    bk_completion_select_at(self, bk_completion_picks_select(self->picks, &place, &self->model));
}

// `onDidSuggest`.
static void session_see(bk_completion *self, bool is_filter, bool is_frozen) {
    BK_ASSERT(self->has_model);
    BK_ASSERT(!is_frozen || self->mode == BK_COMPLETION_MANUAL);
    if (self->model.shown_count > 0) self->has_shown = true;
    if (self->best.is_on) session_best(self);
    if (!self->is_shy) session_put(self, is_filter, is_frozen);
}

// Filtering --------------------------------------------------------------------------------------

static void session_filter(bk_completion *self, bk_name text, uint32_t column) {
    const bk_completion_line line = {.text = text, .column = column};
    BK_ASSERT(self->has_model);
    BK_ASSERT(text.size <= BK_COMPLETION_LINE_BYTES_MAX);
    // The bonus is only for the place where they were asked.
    const bool is_there = bk_spot_is_same(self->request.spot, session_spot(self));
    self->model.distances = is_there ? self->distances : NULL;
    bk_completion_model_filter(&self->model, &line);
}

// The cursor went on from where the proposals were asked, on the same word.
static void session_filter_more(
    bk_completion *self, const bk_completion_place *place, bool is_filter) {
    bk_completion_model *model = &self->model;
    const bk_name old = {.text = self->old_line, .size = model->line_bytes};
    const uint32_t old_column = model->column;
    const bool is_auto = self->mode == BK_COMPLETION_AUTO;
    BK_ASSERT(old.size <= BK_COMPLETION_LINE_BYTES_MAX);
    BK_ASSERT(place->column >= self->context.column);
    bk_memory_copy(self->old_line, model->line, old.size);
    session_filter(self, place->text, place->column);
    if (model->shown_count > 0) {
        session_see(self, is_filter, false);
        return;
    }
    if (place->is_automatic && self->context.column < place->word_start) {
        const session_ask ask = {.is_auto = is_auto, .is_again = true, .sources = SESSION_ALL};
        session_ask_for(self, &ask);
        return;
    }
    if (is_auto) {
        const bool must_keep = self->has_shown && self->settings.is_reopening;
        bk_completion_end(self, false);
        if (!must_keep) return;
        self->has_closed = true;
        self->closed_line = place->line;
        self->closed_prefix = bk_completion_prefix_read(self->editor);
        return;
    }
    session_filter(self, old, old_column);
    const bool is_frozen = model->shown_count > 0;
    if (is_frozen && !session_has_letters(place)) {
        bk_completion_end(self, false);
        return;
    }
    session_see(self, is_filter, is_frozen);
}

// `_onNewContext`. `is_filter` when nothing was answered, and `has_changed` if the text did.
static void session_look(bk_completion *self, bool is_filter, bool has_changed) {
    if (!self->has_context) return;
    bk_completion_place place = session_cursor_place(self);
    bk_completion_place_blanks(self->editor, &place);
    const bk_completion_place *context = &self->context;
    const bool is_auto = self->mode == BK_COMPLETION_AUTO;
    const bool has_letters = session_has_letters(&place);
    BK_ASSERT(self->mode != BK_COMPLETION_IDLE);
    BK_ASSERT(has_changed || !is_filter || self->has_context);
    if (session_has_moved(self)) {
        // Alone, that change closes them too. Here a letter of this person may have come after it.
        BK_SEEN(PROPOSALS_MOVED);
        bk_completion_end(self, false);
        return;
    }
    if (place.line.at != context->line.at || place.blanks_bytes != context->blanks_bytes ||
        place.blanks_hash != context->blanks_hash) {
        bk_completion_end(self, false);
        return;
    }
    session_ask ask = {.is_auto = is_auto, .is_again = true, .sources = SESSION_ALL};
    if (place.column < context->column) {
        if (has_letters) {
            session_ask_for(self, &ask);
        } else if (!has_changed || !session_reopen_letter(self, &place)) {
            bk_completion_end(self, false);
        }
        return;
    }
    if (!self->has_model) return;
    if (has_letters && place.word_start > context->word_start) {
        if (!place.is_automatic) return;
        ask.kept = session_loaded(self);
        session_ask_for(self, &ask);
        return;
    }
    const uint64_t incomplete = bk_completion_model_incomplete(&self->model);
    if (place.column > context->column && incomplete != 0 && has_letters) {
        ask.cause = BK_COMPLETION_CAUSE_INCOMPLETE;
        ask.sources = incomplete;
        ask.kept = session_loaded(self) & ~incomplete;
        session_ask_for(self, &ask);
        return;
    }
    session_filter_more(self, &place, is_filter);
}

// The answer -------------------------------------------------------------------------------------

bool bk_completion_open(bk_completion *self, uint32_t number) {
    BK_ASSERT(self->list.count_max > 0);
    BK_ASSERT(self->editor != NULL);
    if (!self->request.is_waiting || number != self->request.number) return false;
    if (self->kept != 0) {
        bk_completion_model_keep(&self->model, self->kept);
    } else {
        bk_completion_list_keep(&self->list, 0, NULL, self->list.count);
    }
    self->kept = 0;
    self->model.shown_count = 0;
    self->selected = BK_INDEX_NONE;
    self->others.is_on = false;
    self->opened += 1U;
    self->late.item = BK_INDEX_NONE;
    return true;
}

uint32_t bk_completion_add_some(bk_completion *self, uint32_t source, bool is_incomplete,
    const bk_completion_proposal *proposals, uint32_t count) {
    BK_ASSERT(source < BK_COMPLETION_SOURCES_MAX);
    BK_ASSERT(self->request.is_waiting);
    BK_ASSERT(self->model.shown_count == 0);
    const bool is_choice = source == BK_COMPLETION_SOURCE_CHOICES;
    uint32_t hidden = self->settings.hidden_kinds;
    if (self->settings.snippets == BK_COMPLETION_SNIPPETS_NONE) {
        hidden |= 1U << (uint32_t)BK_COMPLETION_SNIPPET;
    }
    const bk_completion_add add = {.source = source,
        .is_incomplete = is_incomplete,
        .has_deprecated = self->settings.has_deprecated,
        .hidden_kinds = is_choice ? 0 : hidden,
        .line = self->context.line.at,
        .place = self->context.column,
        .word_start = self->context.word_start,
        .word_end = self->context.word_end};
    uint32_t missing = 0;
    for (uint32_t index = 0; index < count; index += 1U) {
        if (!bk_completion_list_add(&self->list, &add, &proposals[index])) missing += 1U;
    }
    return missing;
}

// The distances are of the text and the cursor as they were when the proposals were asked. If the
// cursor is at another place, they are of no use (`WordDistance`).
static const uint32_t *session_near(
    bk_completion *self, const bk_completion_block *blocks, uint32_t blocks_count) {
    bk_editor *editor = self->editor;
    BK_ASSERT(blocks != NULL || blocks_count == 0);
    BK_ASSERT(self->request.is_waiting);
    if (!self->settings.has_locality || blocks_count == 0) return NULL;
    if (!bk_spot_is_same(self->request.spot, session_spot(self))) return NULL;
    const bk_completion_place place = session_cursor_place(self);
    const bk_reader reader = bk_document_reader(editor->document);
    const bool has_language = editor->languages != NULL && editor->language != BK_INDEX_NONE;
    const bk_completion_near_ask ask = {.reader = &reader,
        .language = has_language ? &editor->languages->languages[editor->language] : NULL,
        .room = &editor->room,
        .line = editor->lines,
        .line_bytes_max = editor->line_bytes_max,
        .blocks = blocks,
        .blocks_count = blocks_count,
        .line_at = place.line.at,
        .word = place.word};
    return bk_completion_near_find(&self->near, &self->list, &ask);
}

static void session_show(
    bk_completion *self, const bk_completion_block *blocks, uint32_t blocks_count) {
    BK_ASSERT(self->request.is_waiting);
    BK_ASSERT(self->mode != BK_COMPLETION_IDLE);
    const bk_completion_model_options options = {.snippets = self->settings.snippets,
        .is_graceful = self->settings.is_graceful,
        .is_weak_allowed = self->settings.is_weak_allowed};
    bk_completion_list_sort(&self->list, self->settings.snippets);
    self->distances = session_near(self, blocks, blocks_count);
    bk_completion_model_open(&self->model, &options, self->distances);
    self->request.is_waiting = false;
    self->has_model = true;
    // These may start before a letter that another person changed while they came.
    if (self->suffix.units_before != SUFFIX_ALL) self->suffix.may_have_moved = true;
    const bk_completion_place place = session_cursor_place(self);
    session_filter(self, place.text, place.column);
    // If it asks again at once, these are seen until the others come.
    if (self->seen >= BK_COMPLETION_OPEN && !self->is_shy) session_put(self, false, false);
    session_look(self, false, false);
}

// The options of a snippet -----------------------------------------------------------------------

// The `sortText` of Monaco has one letter more for each option. Here, numbers with the same order.
static bk_name session_choice_sort(uint8_t *to, uint32_t index) {
    BK_ASSERT(to != NULL);
    BK_ASSERT(index < BK_INDEX_NONE);
    uint32_t rest = index;
    for (uint32_t digit = 8; digit > 0; digit -= 1U) {
        to[digit - 1U] = (uint8_t)('a' + (rest & 15U));
        rest >>= 4U;
    }
    return (bk_name){.text = to, .size = 8};
}

typedef struct session_choices {
    const bk_snippet_room *room;
    const bk_marker *choice;
    bk_name written; // What there is in the place now.
    bool is_option;  // And it is one of them.
} session_choices;

static bk_name session_choice(const session_choices *self, uint32_t cell) {
    const bk_marker *option = &self->room->markers[self->room->cells[cell].marker];
    BK_ASSERT(cell != BK_MARKER_NONE);
    BK_ASSERT(self->choice->kind == BK_MARKER_CHOICE);
    return bk_slice_name(self->room, option->text);
}

// `provideCompletionItems` of the choices. The room for the text to insert has the texts that are
// made here: what is written, `_`, and the option.
static void session_choices_add(
    bk_completion *self, const session_choices *choices, const bk_completion_range *range) {
    uint8_t *made = self->insert;
    const uint32_t made_max = self->insert_bytes_max * 2U;
    const uint32_t written = choices->written.size;
    BK_ASSERT(choices->choice->kind == BK_MARKER_CHOICE);
    BK_ASSERT(written <= made_max);
    uint32_t cell = choices->choice->first;
    for (uint32_t index = 0; index < choices->choice->count; index += 1U) {
        const bk_name option = session_choice(choices, cell);
        uint8_t digits[8];
        bk_completion_proposal proposal = {.label = option,
            .insert = option,
            .sort = session_choice_sort(digits, index),
            .kind = BK_COMPLETION_VALUE,
            .id = index,
            .has_range = true,
            .range_insert = *range,
            .range_replace = *range};
        cell = choices->room->cells[cell].next;
        const bool has_room = option.size < made_max - written;
        if (choices->is_option && has_room) {
            made[written] = '_';
            bk_memory_copy(&made[written + 1U], option.text, option.size);
            proposal.filter = (bk_name){.text = made, .size = written + 1U + option.size};
        }
        (void)bk_completion_add_some(self, BK_COMPLETION_SOURCE_CHOICES, false, &proposal, 1);
    }
}

static void session_choices_answer(bk_completion *self) {
    const bk_reader reader = bk_document_reader(self->editor->document);
    const bk_snippet_state state = bk_snippets_state(self->editor);
    BK_ASSERT(self->request.is_waiting);
    const bool is_open = bk_completion_open(self, self->request.number);
    BK_ASSERT(is_open);
    const uint32_t size = state.choice_range.end - state.choice_range.start;
    if (state.choice != BK_MARKER_NONE && size < self->insert_bytes_max) {
        const bk_byte start = {state.choice_range.start};
        const uint64_t copied = bk_reader_copy(&reader, start, self->insert, size);
        BK_ASSERT(copied == size);
        session_choices choices = {.room = &self->editor->snippets.room,
            .choice = &self->editor->snippets.room.markers[state.choice],
            .written = {.text = self->insert, .size = size}};
        uint32_t cell = choices.choice->first;
        for (uint32_t index = 0; index < choices.choice->count; index += 1U) {
            const bk_name option = session_choice(&choices, cell);
            choices.is_option = choices.is_option ||
                                bk_completion_text_is_same(option, choices.written);
            cell = choices.room->cells[cell].next;
        }
        const bk_tree_sums from = bk_reader_place(&reader, start);
        const bk_tree_sums to = bk_reader_place(&reader, (bk_byte){state.choice_range.end});
        const bk_line line = {from.of[BK_SUM_BREAKS]};
        const bk_tree_sums line_start = bk_reader_place(
            &reader, (bk_byte){bk_reader_line(&reader, line).start});
        const bk_completion_range range = {.line = line.at,
            .line_end = to.of[BK_SUM_BREAKS],
            .start = from.of[BK_SUM_UNITS] - line_start.of[BK_SUM_UNITS],
            .end = to.of[BK_SUM_UNITS] - line_start.of[BK_SUM_UNITS]};
        session_choices_add(self, &choices, &range);
    }
    session_show(self, NULL, 0);
}

// While there are options to choose, nobody else answers. And if all that is needed is what there
// was, nobody is asked.
static void session_settle(bk_completion *self) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(!self->request.is_waiting || self->mode != BK_COMPLETION_IDLE);
    if (!self->request.is_waiting) return;
    if ((self->request.sources & SESSION_CHOICES) != 0) {
        session_choices_answer(self);
    } else if (self->request.sources == 0) {
        const bool is_open = bk_completion_open(self, self->request.number);
        BK_ASSERT(is_open);
        session_show(self, NULL, 0);
    }
}

void bk_completion_show(
    bk_completion *self, const bk_completion_block *blocks, uint32_t blocks_count) {
    BK_ASSERT(self->request.is_waiting);
    BK_ASSERT(blocks != NULL || blocks_count == 0);
    self->task = BK_COMPLETION_TASK_NONE;
    session_show(self, blocks, blocks_count);
    session_settle(self);
}

void bk_completion_ask(bk_completion *self) {
    const session_ask ask = {.sources = SESSION_ALL};
    BK_ASSERT(self->editor != NULL);
    self->task = BK_COMPLETION_TASK_NONE;
    session_ask_for(self, &ask);
    session_settle(self);
    BK_ASSERT(self->mode == BK_COMPLETION_MANUAL);
}

void bk_completion_ask_again(bk_completion *self) {
    const session_ask ask = {.is_auto = true, .is_again = true, .sources = SESSION_ALL};
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->mode == BK_COMPLETION_IDLE);
    session_ask_for(self, &ask);
    session_settle(self);
}

void bk_completion_best_ask(bk_completion *self) {
    const session_ask ask = {.is_shy = true, .sources = SESSION_ALL};
    BK_ASSERT(self->editor != NULL);
    self->task = BK_COMPLETION_TASK_NONE;
    session_ask_for(self, &ask);
    session_settle(self);
    BK_ASSERT(self->mode == BK_COMPLETION_MANUAL);
}

// `_updateActiveSuggestSession`: other sources than before.
static void session_sources_changed(bk_completion *self) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->mode <= BK_COMPLETION_AUTO);
    if (self->mode == BK_COMPLETION_IDLE) return;
    if (session_sources(self) == 0) {
        bk_completion_end(self, false);
        return;
    }
    const session_ask ask = {
        .is_auto = self->mode == BK_COMPLETION_AUTO, .is_again = true, .sources = SESSION_ALL};
    session_ask_for(self, &ask);
}

// `_handleChoice` of the controller of snippets.
static void session_choice_look(bk_completion *self) {
    const bk_snippets *snippets = &self->editor->snippets;
    const bk_snippet_state state = bk_snippets_state(self->editor);
    // The same number may be of another choice, after a snippet went inside of this one.
    const uint64_t content = snippets->step.content;
    const uint32_t ones = snippets->ones_count;
    const bool had_choice = session_has_choices(self);
    const bool is_same = state.choice == self->choice && content == self->choice_content &&
                         ones == self->choice_ones;
    BK_ASSERT(state.is_open || state.choice == BK_MARKER_NONE);
    self->choice = state.choice;
    self->choice_content = content;
    self->choice_ones = ones;
    BK_ASSERT(session_has_choices(self) == (state.choice != BK_MARKER_NONE));
    if (had_choice != session_has_choices(self)) session_sources_changed(self);
    session_settle(self);
    if (!session_has_choices(self) || is_same) return;
    // Only they are asked, and after the snippet nobody opens them again.
    const session_ask ask = {.sources = SESSION_CHOICES};
    session_ask_for(self, &ask);
    session_settle(self);
}

bk_result bk_completion_sources_set(bk_completion *self, const bk_name *letters, uint32_t count) {
    uint32_t used = 0;
    BK_ASSERT(count <= BK_COMPLETION_SOURCE_CHOICES);
    BK_ASSERT(letters != NULL || count == 0);
    uint32_t wanted = 0;
    for (uint32_t source = 0; source < count; source += 1U) {
        const bk_name mine = letters[source];
        if (!bk_utf8_is_valid(mine.text, mine.size)) return BK_INVALID;
        wanted += bk_utf8_count(mine.text, mine.size).points;
    }
    // The ones that two sources share are counted twice.
    if (wanted > self->letters_max) return BK_LIMIT_REACHED;
    for (uint32_t source = 0; source < count; source += 1U) {
        const bk_name mine = letters[source];
        uint32_t at = 0;
        while (at < mine.size) {
            const uint32_t point = bk_utf8_point(&mine.text[at]);
            at += bk_utf8_letter_bytes(&mine.text[at], mine.size - at);
            uint32_t index = 0;
            while (index < used && self->letters[index].point != point) index += 1U;
            if (index == used) {
                self->letters[used] = (bk_completion_letter){.point = point};
                used += 1U;
            }
            self->letters[index].sources |= 1ULL << source;
        }
    }
    self->letters_count = used;
    self->sources = (1ULL << count) - 1U;
    if (!session_has_choices(self)) session_sources_changed(self);
    session_settle(self);
    return BK_OK;
}

// What the editor did ----------------------------------------------------------------------------

// `_reopenAfterDelete`.
static void session_reopen(bk_completion *self) {
    const bool had_closed = self->has_closed;
    BK_ASSERT(self->mode == BK_COMPLETION_IDLE);
    BK_ASSERT(self->requested != 0);
    self->has_closed = false;
    if (!had_closed || !self->settings.is_reopening) return;
    const bk_completion_place place = session_cursor_place(self);
    if (place.line.at != self->closed_line.at) return;
    if (!bk_completion_prefix_goes_on(self->editor, &self->closed_prefix)) return;
    if (!session_has_letters(&place)) {
        (void)session_reopen_letter(self, &place);
        return;
    }
    const session_ask ask = {.is_auto = true, .is_again = true, .sources = self->requested};
    if (!self->has_ghost) session_ask_for(self, &ask);
}

// `_doTriggerQuickSuggest`, up to the delay.
static void session_quick(bk_completion *self) {
    const bk_completion_settings *settings = &self->settings;
    BK_ASSERT(self->mode == BK_COMPLETION_IDLE);
    BK_ASSERT(settings->quick_plain <= BK_COMPLETION_QUICK_WITHOUT_GHOST);
    const bool is_off = settings->quick_plain == BK_COMPLETION_QUICK_OFF &&
                        settings->quick_comments == BK_COMPLETION_QUICK_OFF &&
                        settings->quick_strings == BK_COMPLETION_QUICK_OFF;
    if (is_off) return;
    if (settings->is_quiet_in_snippets && self->is_in_snippet) return;
    bk_completion_end(self, false);
    self->is_quick = true;
}

bk_result bk_completion_tick(bk_completion *self, bk_tokens_need *need) {
    const bk_completion_settings *settings = &self->settings;
    bk_editor *editor = self->editor;
    BK_ASSERT(need != NULL);
    BK_ASSERT(!self->is_quick || self->mode == BK_COMPLETION_IDLE);
    if (!self->is_quick) return BK_NOTHING_TO_DO;
    const bk_completion_place place = session_cursor_place(self);
    bk_completion_quick quick = settings->quick_plain;
    if (settings->quick_comments != quick || settings->quick_strings != quick) {
        const bk_token *tokens = NULL;
        uint32_t count = 0;
        bk_tokens_ask ask = {.tokens = &editor->tokens, .document = editor->document};
        ask.lines = 1;
        if (!bk_tokens_ask_line(&ask, place.line.at, &tokens, &count)) {
            *need = ask.need;
            return BK_NEEDS_TOKENS;
        }
        // The letter before the cursor.
        const int64_t before = (int64_t)editor->cursors.cursors[0].place.column - 1;
        const uint32_t kind = tokens[bk_tokens_at(tokens, count, before)].kind;
        if (kind == BK_CODE_COMMENT) quick = settings->quick_comments;
        if (kind == BK_CODE_STRING) quick = settings->quick_strings;
    }
    self->is_quick = false;
    if (!place.is_automatic || !editor->has_focus || self->has_ghost) return BK_NOTHING_TO_DO;
    if (quick == BK_COMPLETION_QUICK_OFF || quick == BK_COMPLETION_QUICK_INLINE) {
        return BK_NOTHING_TO_DO;
    }
    if (session_sources(self) == 0) return BK_NOTHING_TO_DO;
    const session_ask ask = {.is_auto = true, .sources = SESSION_ALL};
    self->task = BK_COMPLETION_TASK_NONE;
    session_ask_for(self, &ask);
    session_settle(self);
    return BK_OK;
}

static bool session_has_moved_on(const bk_completion *self, const bk_selection *now) {
    const bk_spot first = bk_selection_first(&self->last);
    const bk_spot last = bk_selection_last(&self->last);
    BK_ASSERT(bk_selection_is_empty(now));
    BK_ASSERT(bk_spot_compare(first, last) <= 0);
    if (bk_spot_compare(last, now->place) <= 0) return true;
    return bk_spot_compare(first, now->place) <= 0;
}

// `_onCursorChange`.
static void session_moved(bk_completion *self, bk_completion_event event) {
    const bk_reader reader = bk_document_reader(self->editor->document);
    const bk_selection now = session_cursor_selection(&reader, &self->editor->cursors.cursors[0]);
    const bk_selection before = self->last;
    BK_ASSERT(event <= BK_COMPLETION_EVENT_COMMIT);
    BK_ASSERT(!self->is_composing);
    const bool is_move = event == BK_COMPLETION_EVENT_MOVED;
    if (!bk_selection_is_empty(&now) || event >= BK_COMPLETION_EVENT_OTHER) {
        self->last = now;
        bk_completion_end(self, false);
        return;
    }
    if (self->mode == BK_COMPLETION_IDLE && !is_move) {
        const bool is_on = session_has_moved_on(self, &now);
        self->last = now;
        if (is_on) {
            session_quick(self);
        } else if (event == BK_COMPLETION_EVENT_DELETED_LEFT) {
            session_reopen(self);
        }
        return;
    }
    BK_ASSERT(bk_spot_is_same(before.place, self->last.place));
    self->last = now;
    if (!is_move) return;
    if (self->mode == BK_COMPLETION_IDLE) {
        self->has_closed = false;
    } else {
        session_look(self, true, false);
    }
}

// What `SingleCursorState` has besides the selection. After a command that edits, Monaco says that
// the cursors moved if this changed: one that would like to be further to the right no longer does.
static uint64_t session_state(const bk_editor *editor) {
    uint64_t hash = editor->cursors.count;
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->cursors.cursors != NULL);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1U) {
        const bk_cursor *one = &editor->cursors.cursors[index];
        hash = bk_spot_hash(hash,
            (bk_spot){.line = {(uint32_t)one->start_leftover}, .column = (uint32_t)one->leftover});
        hash = bk_spot_hash(hash, (bk_spot){.column = (uint32_t)one->start_kind});
    }
    return hash;
}

// `checkTriggerCharacter`, after a text was typed or a composition ended.
static void session_letter_check(bk_completion *self, bool is_composed) {
    BK_ASSERT(!self->is_composing);
    // Most letters open nothing, and then nobody reads the line. The last one of a composition is
    // only in the text.
    if (self->has_ghost || !session_has_openers(self)) return;
    if (!is_composed && session_openers(self, self->typed_point) == 0) return;
    const bk_completion_place place = session_cursor_place(self);
    BK_ASSERT(place.text.size <= BK_COMPLETION_LINE_BYTES_MAX);
    if (place.is_automatic) return;
    uint32_t point = self->typed_point;
    if (is_composed) point = place.text.size == 0 ? 0 : bk_completion_last_letter(place.text);
    if (point != 0) (void)session_ask_letter(self, point);
}

static uint64_t session_hash(const bk_editor *editor) {
    const bk_reader reader = bk_document_reader(editor->document);
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(editor->cursors.cursors != NULL);
    return bk_cursors_hash(&editor->cursors, &reader);
}

void bk_completion_start(bk_completion *self) {
    bk_editor *editor = self->editor;
    if (editor->version != editor->document->version) BK_SEEN(PROPOSALS_BEHIND);
    bk_editor_follow(editor); // Another one may have changed the text before this.
    const bk_reader reader = bk_document_reader(editor->document);
    BK_ASSERT(self->mode == BK_COMPLETION_IDLE);
    BK_ASSERT(editor->cursors.count > 0);
    self->last = session_cursor_selection(&reader, &editor->cursors.cursors[0]);
    self->last_hash = session_hash(editor);
    self->last_state = session_state(editor);
    self->last_version = editor->document->version;
}

void bk_completion_follow(bk_completion *self) {
    const bk_editor *editor = self->editor;
    const bk_reader reader = bk_document_reader(editor->document);
    BK_ASSERT(self->mode == BK_COMPLETION_IDLE);
    BK_ASSERT(editor->cursors.count > 0);
    const uint64_t hash = session_hash(editor);
    if (hash != self->last_hash) {
        self->last = session_cursor_selection(&reader, &editor->cursors.cursors[0]);
    }
    self->last_hash = hash;
    self->last_state = session_state(editor);
    self->last_version = editor->document->version;
}

void bk_completion_did(bk_completion *self, bk_completion_event event) {
    bk_editor *editor = self->editor;
    BK_ASSERT(event <= BK_COMPLETION_EVENT_COMMIT);
    self->task = BK_COMPLETION_TASK_NONE;
    bk_editor_follow(editor);
    const uint64_t hash = session_hash(editor);
    const bool has_changed = editor->document->version != self->last_version;
    const uint64_t state = session_state(editor);
    const bool is_edit = event != BK_COMPLETION_EVENT_MOVED && event != BK_COMPLETION_EVENT_OTHER &&
                         event != BK_COMPLETION_EVENT_COMMIT;
    const bool has_moved = hash != self->last_hash ||
                           (is_edit && has_changed && state != self->last_state);
    self->last_hash = hash;
    self->last_state = state;
    self->last_version = editor->document->version;
    if (event == BK_COMPLETION_EVENT_COMPOSE_START) self->is_composing = true;
    if (has_moved) self->others.is_on = false;
    if (!self->is_composing) {
        // Monaco tells first what changed, and then where the cursors are, if they moved.
        if (has_changed && self->mode != BK_COMPLETION_IDLE) session_look(self, true, true);
        if (has_moved) session_moved(self, event);
    }
    if (event == BK_COMPLETION_EVENT_COMPOSE_END) {
        self->is_composing = false;
        if (self->mode == BK_COMPLETION_IDLE) {
            session_quick(self);
        } else {
            session_look(self, true, false);
        }
    }
    const bool is_composed = event == BK_COMPLETION_EVENT_COMPOSE_END;
    const bool is_typed = event == BK_COMPLETION_EVENT_TYPED && !self->is_composing;
    if (is_typed || is_composed) session_letter_check(self, is_composed);
    self->typed_point = 0;
    self->is_in_snippet = bk_snippets_state(self->editor).is_open;
    // The options are asked after the letter that accepts is in the text.
    if (event != BK_COMPLETION_EVENT_COMMIT) session_choice_look(self);
    BK_ASSERT(self->last_version == editor->document->version);
}

bool bk_completion_is_word_end(bk_completion *self) {
    const bk_selection now = bk_cursor_selection(&self->editor->cursors.cursors[0]);
    const bk_spot first = bk_selection_first(&now);
    bk_word word = {.start = 0};
    BK_ASSERT(self->editor->cursors.count > 0);
    if (bk_word_at_spot(self->editor, first, &word) != BK_OK) return false;
    BK_ASSERT(word.start <= first.column);
    return word.end == first.column && first.line.at == bk_selection_last(&now).line.at;
}
