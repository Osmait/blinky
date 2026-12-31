#include "features/finding.h"

#include "blinky.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/seen.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/spots.h"
#include "edit/undo.h"
#include "edit/words.h"
#include "features/find.h"
#include "features/matches.h"
#include "features/query.h"
#include "features/replace.h"
#include "rules/names.h"
#include "rules/pattern.h"
#include "rules/pattern_match.h"
#include "rules/pattern_parse.h"
#include "text/author.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/letters.h"
#include "text/marks.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/room.h"
#include "text/search.h"
#include "text/snapshot.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// What it costs to keep a match, besides finding it.
#define SHOWN_STEPS 8U
#define SELECTED_STEPS 32U
#define REPLACED_STEPS 16U
#define WRITTEN_BYTES_PER_STEP 64U

bk_finding bk_finding_create(bk_arena *arena, const bk_finding_options *options) {
    BK_ASSERT(options->matches_max > 0);
    BK_ASSERT(options->shown_max >= options->matches_max);
    BK_ASSERT(options->scopes_max > 0);
    BK_ASSERT(options->edits_max > 0);
    BK_ASSERT(options->selections_max > 0);
    bk_finding self = {.options = *options, .is_moving = true, .current = BK_MATCHES_NONE};
    const uint32_t bytes_max = options->text_bytes_max;
    self.text = bk_arena_take(arena, bytes_max, 1);
    self.replacement_text = bk_arena_take(arena, bytes_max, 1);
    self.shop = bk_pattern_workshop_create(arena, &options->pattern);
    self.room = bk_pattern_room_create(arena, options->ways_max, options->marks_words);
    self.replacement = bk_replacement_create(arena, bytes_max);
    self.matches = bk_matches_create(arena, options->shown_max);
    self.scopes = bk_marks_create(arena, options->scopes_max);
    self.areas = bk_arena_take(
        arena, (uint64_t)options->scopes_max * sizeof(bk_match), alignof(bk_match));
    self.edits = bk_arena_take(
        arena, (uint64_t)options->edits_max * sizeof(blk_edit), alignof(blk_edit));
    self.written = bk_arena_take(arena, options->written_bytes_max, 1);
    self.selections = bk_arena_take(arena,
        ((uint64_t)options->selections_max + 1U) * sizeof(bk_selection), alignof(bk_selection));
    return self;
}

// The first selection, from its first place to its last one.
static bk_match finding_selection(const bk_finding *self, const bk_reader *reader) {
    BK_ASSERT(self->editor->cursors.count > 0);
    const bk_selection selection = bk_cursor_selection(&self->editor->cursors.cursors[0]);
    const uint64_t first = bk_spot_byte(reader, bk_selection_first(&selection));
    const uint64_t last = bk_spot_byte(reader, bk_selection_last(&selection));
    BK_ASSERT(first <= last);
    return (bk_match){.start = {(uint32_t)first}, .end = {(uint32_t)last}};
}

static bk_position finding_position(const bk_reader *reader, uint32_t byte) {
    BK_ASSERT(bk_reader_is_place(reader, byte));
    const bk_tree_sums place = bk_reader_place(reader, (bk_byte){byte});
    return bk_position_of(reader, &place, BK_ENCODING_UTF16);
}

// `_nextSearchPosition`: one letter further, or the next line. Monaco goes to the next line for any
// pattern with a `^` or a `$`, which skips what the line has after them, and only one unit further
// in a letter of two, from where it finds that letter again (#627).
static bk_match_place finding_place_next(const bk_reader *reader, uint32_t byte) {
    BK_ASSERT(bk_reader_is_place(reader, byte));
    const uint32_t line = bk_reader_place(reader, (bk_byte){byte}).of[BK_SUM_BREAKS];
    if (byte == bk_reader_line(reader, (bk_line){line}).end) {
        const uint32_t next = line + 1U == bk_line_count(reader) ? 0 : line + 1U;
        return (bk_match_place){.byte = bk_reader_line(reader, (bk_line){next}).start};
    }
    bk_letters letters = bk_letters_open(reader, (bk_byte){byte});
    uint32_t point = 0;
    const bool has_letter = bk_letters_next(&letters, &point);
    BK_ASSERT(has_letter);
    return (bk_match_place){.byte = letters.place.at};
}

// `_prevSearchPosition`.
static bk_match_place finding_place_before(const bk_reader *reader, uint32_t byte) {
    BK_ASSERT(bk_reader_is_place(reader, byte));
    const uint32_t line = bk_reader_place(reader, (bk_byte){byte}).of[BK_SUM_BREAKS];
    if (byte == bk_reader_line(reader, (bk_line){line}).start) {
        const uint32_t before = line == 0 ? bk_line_count(reader) - 1U : line - 1U;
        return (bk_match_place){.byte = bk_reader_line(reader, (bk_line){before}).end};
    }
    bk_letters letters = bk_letters_open(reader, (bk_byte){byte});
    uint32_t point = 0;
    const bool has_letter = bk_letters_back(&letters, &point);
    BK_ASSERT(has_letter);
    return (bk_match_place){.byte = letters.place.at};
}

// The match where Next or Previous goes from a place, going around the text. False if it had to go
// around: Monaco asks the number that the box shows, which stays when the cursor moves (#628).
static bool finding_beside(const bk_finding *self, const bk_reader *reader, bk_match_place place,
    bool is_back, uint32_t *index) {
    const bk_matches *all = &self->matches;
    BK_ASSERT(bk_matches_count(all) > 0);
    *index = is_back ? bk_matches_before(all, place) : bk_matches_after(all, place);
    bk_match match = bk_matches_at(all, *index);
    const bool is_empty = match.start.at == match.end.at;
    const bool is_stuck = is_empty && !place.is_past && match.start.at == place.byte;
    if (is_stuck) {
        const bk_match_place next = is_back ? finding_place_before(reader, place.byte)
                                            : finding_place_next(reader, place.byte);
        *index = is_back ? bk_matches_before(all, next) : bk_matches_after(all, next);
        match = bk_matches_at(all, *index);
    }
    BK_ASSERT(match.start.at <= match.end.at);
    if (is_back) return is_stuck ? match.end.at < place.byte : match.end.at <= place.byte;
    const bool is_after = is_stuck || place.is_past;
    return is_after ? match.start.at > place.byte : match.start.at >= place.byte;
}

// Whether there is a match at each side of the selection.
static void finding_look_around(bk_finding *self, const bk_reader *reader) {
    BK_ASSERT(self->editor != NULL);
    uint32_t index = 0;
    self->has_before = false;
    self->has_after = false;
    if (bk_matches_count(&self->matches) == 0) return;
    const bk_match now = finding_selection(self, reader);
    BK_ASSERT(now.start.at <= now.end.at);
    const bk_match_place start = {.byte = now.start.at};
    const bk_match_place end = {.byte = now.end.at};
    self->has_before = finding_beside(self, reader, start, true, &index);
    self->has_after = finding_beside(self, reader, end, false, &index);
}

void bk_finding_moved(bk_finding *self) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->job != BK_FINDING_REPLACING);
    bk_editor_follow(self->editor);
    const bk_reader reader = bk_document_reader(self->editor->document);
    const bk_selection selection = bk_cursor_selection(&self->editor->cursors.cursors[0]);
    self->start = finding_position(&reader, (uint32_t)bk_spot_byte(&reader, selection.place));
    self->current = BK_MATCHES_NONE;
    self->is_moving_after = false; // The person is in the text now, and stays there.
    finding_look_around(self, &reader);
}

// `changeMatchInfo`.
static void finding_info(bk_finding *self, uint32_t at) {
    self->count = bk_matches_count(&self->matches);
    self->at = at < self->count ? at : self->count;
    BK_ASSERT(self->at <= self->count);
    BK_ASSERT(self->count <= self->options.shown_max);
}

// `_setCurrentFindMatch`: the editor selects it.
static void finding_take(bk_finding *self, const bk_match *match) {
    BK_ASSERT(match->start.at <= match->end.at);
    self->current = bk_matches_find(&self->matches, match);
    finding_info(self, self->current == BK_MATCHES_NONE ? 0 : self->current + 1U);
    const bk_reader reader = bk_document_reader(self->editor->document);
    const bk_selection selection = {.anchor = bk_spot_at(&reader, match->start.at),
        .place = bk_spot_at(&reader, match->end.at)};
    self->result = bk_editor_select(self->editor, &selection, 1).result;
    finding_look_around(self, &reader);
    self->reveal = *match;
    self->is_revealing = true;
    BK_ASSERT(self->current == BK_MATCHES_NONE || self->current < self->count);
}

static void finding_take_at(bk_finding *self, uint32_t index) {
    if (index == BK_MATCHES_NONE) return;
    BK_ASSERT(index < bk_matches_count(&self->matches));
    BK_ASSERT(self->editor != NULL);
    const bk_match match = bk_matches_at(&self->matches, index);
    finding_take(self, &match);
}

// The parts of the text where it searches, in order and joined if they share some letters.
static void finding_areas(bk_finding *self) {
    self->areas_count = 0;
    self->area = 0;
    self->is_open = false;
    self->has_last = false;
    if (self->query.text_bytes == 0 && self->query.pattern == NULL) return;
    if (self->scopes.count == 0) {
        const uint32_t end = bk_reader_end(&self->reader).of[BK_SUM_BYTES];
        self->areas[0] = (bk_match){.start = {0}, .end = {end}};
        self->areas_count = 1;
        return;
    }
    const bk_mark_range all = {.start = 0, .end = UINT32_MAX};
    bk_marks_walk walk = bk_marks_search(&self->scopes, all);
    bk_mark_found found;
    for (uint32_t index = 0; index < self->scopes.count; index += 1) {
        const bool has_next = bk_marks_next(&self->scopes, &walk, &found);
        BK_ASSERT(has_next);
        bk_match *last = &self->areas[self->areas_count == 0 ? 0 : self->areas_count - 1U];
        // An empty one inside of another one is part of it, but not at its ends.
        if (self->areas_count > 0 && found.range.start < last->end.at &&
            found.range.end > last->start.at) {
            BK_SEEN(SCOPES_TOUCH);
            if (found.range.end > last->end.at) last->end.at = found.range.end;
            continue;
        }
        self->areas[self->areas_count] = (bk_match){
            .start = {found.range.start}, .end = {found.range.end}};
        self->areas_count += 1;
    }
    BK_ASSERT(self->areas_count > 0);
}

// Where the last match of the list ends that is before a place, or zero.
static uint32_t finding_known(const bk_finding *self, bk_match_place place) {
    BK_ASSERT(self->editor != NULL);
    if (bk_matches_count(&self->matches) == 0) return 0;
    const uint32_t index = bk_matches_before(&self->matches, place);
    BK_ASSERT(index != BK_MATCHES_NONE);
    const uint32_t end = bk_matches_at(&self->matches, index).end.at;
    return end <= place.byte ? end : 0;
}

// Starts to look for the next match, or the one before, over the same parts as a search. Monaco
// looks for it in the first one, and may go out of all of them.
static void finding_hunt(bk_finding *self, bk_match_place place, bool is_stuck) {
    BK_ASSERT(self->count > 0);
    finding_areas(self);
    BK_ASSERT(self->areas_count > 0);
    const bk_query_places places = {.areas = self->areas,
        .areas_count = self->areas_count,
        .from = place.byte,
        .known = finding_known(self, place),
        .is_past = place.is_past,
        .is_back = self->command == BK_FINDING_PREVIOUS};
    bk_query_hunt_open(&self->hunt, &self->query, &self->reader, &places);
    // Where the person is, and not where the hunt starts, which may be the start of the next part:
    // a match without letters there is not where the cursor already was (#671).
    self->place = place;
    self->job = BK_FINDING_HUNTING;
    self->is_stuck = is_stuck;
}

bool bk_finding_can_go(const bk_finding *self, bool is_back) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->at <= self->count);
    if (self->count == 0) return false;
    if (self->asked.is_looping || self->is_cut) return true;
    return is_back ? self->has_before : self->has_after;
}

// `_moveToNextMatch` and `_moveToPrevMatch`. With all the matches in the list, they are there.
static void finding_go(bk_finding *self, bk_match_place place) {
    const bool is_back = self->command == BK_FINDING_PREVIOUS;
    BK_ASSERT(self->count == bk_matches_count(&self->matches));
    BK_ASSERT(self->job == BK_FINDING_IDLE);
    if (self->count == 0) return;
    if (self->is_cut) {
        finding_hunt(self, place, false);
        return;
    }
    uint32_t index = 0;
    const bool is_there = finding_beside(self, &self->reader, place, is_back, &index);
    // If there is nowhere to go, the first one is taken again, or the last one.
    if (!is_there && !self->asked.is_looping) index = is_back ? 0 : self->count - 1U;
    finding_take_at(self, index);
}

// A part of several lines takes them whole, and not the last one if it only has its start.
static void finding_widen(bk_finding *self) {
    BK_ASSERT(self->scopes.count <= self->options.scopes_max);
    BK_ASSERT(self->job != BK_FINDING_REPLACING);
    for (uint32_t index = 0; index < self->scopes.count; index += 1) {
        const bk_mark mark = bk_marks_at(&self->scopes, index);
        const bk_mark_range range = bk_marks_range(&self->scopes, mark);
        const bk_tree_sums start = bk_reader_place(&self->reader, (bk_byte){range.start});
        const bk_tree_sums end = bk_reader_place(&self->reader, (bk_byte){range.end});
        const uint32_t first = start.of[BK_SUM_BREAKS];
        uint32_t last = end.of[BK_SUM_BREAKS];
        if (first == last) continue;
        if (bk_reader_line(&self->reader, (bk_line){last}).start == range.end) last -= 1;
        const bk_mark_options options = {
            .range = {.start = bk_reader_line(&self->reader, (bk_line){first}).start,
                .end = bk_reader_line(&self->reader, (bk_line){last}).end},
            .flags = BK_MARK_END_AFTER,
            .value = index};
        bk_marks_change(&self->scopes, mark, &options);
    }
}

// Takes the letters that end a word from the settings of now, and says whether they are others. The
// text of the ones before may not exist any more, so it is not looked at.
static bool finding_separators(bk_finding *self) {
    BK_ASSERT(self->editor != NULL);
    const uint64_t before = self->separators_version;
    self->separators_version = self->editor->separators_version;
    self->query.ends = (bk_word_ends){.separators = NULL};
    if (!self->asked.is_whole_word) return false;
    const bk_name now = bk_words_separators(self->editor->settings.word_separators);
    BK_ASSERT(now.text != NULL);
    self->query.ends = bk_word_ends_of(now.text, now.size);
    return self->separators_version != before;
}

static void finding_begin(bk_finding *self, bk_finding_job job) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(job != BK_FINDING_IDLE);
    (void)finding_separators(self);
    self->job = job;
    self->lines_left = 0;
    self->version = self->editor->document->version;
    self->reader = bk_document_reader(self->editor->document);
}

// `research`.
static void finding_search(bk_finding *self, bool is_moving) {
    BK_ASSERT(self->job != BK_FINDING_REPLACING);
    finding_begin(self, BK_FINDING_SEARCHING);
    self->is_moving_after = is_moving && self->is_moving;
    finding_widen(self);
    finding_areas(self);
    self->is_filled = false;
    bk_matches_start(&self->matches);
    BK_ASSERT(self->areas_count <= self->options.scopes_max);
}

// Leaves the part where it is, which may have more matches.
static void finding_area_end(bk_finding *self) {
    BK_ASSERT(self->is_open);
    BK_ASSERT(self->area < self->areas_count);
    if (!self->run.is_literal) self->lines_left += self->run.find.lines_left;
    self->is_open = false;
    self->area += 1;
}

// The next match of the parts. When there are no more parts, `BK_SEARCH_END`.
static bk_search_state finding_next(
    bk_finding *self, const bk_reader *reader, uint32_t *work, bk_match *match) {
    BK_ASSERT(self->area <= self->areas_count);
    if (self->area == self->areas_count) return BK_SEARCH_END;
    if (!self->is_open) {
        bk_query_open(&self->run, &self->query, reader, self->areas[self->area]);
        self->is_open = true;
        self->area_matches = 0;
    }
    const bk_search_state state = bk_query_next(&self->run, work, match);
    if (state == BK_SEARCH_FOUND) {
        // Two parts that touch have both the place between them, and one without letters there is
        // the same one (#670).
        const bool is_empty = match->start.at == match->end.at;
        const bool is_same = self->has_last && is_empty && self->last.start.at == match->start.at &&
                             self->last.end.at == match->end.at;
        self->last = *match;
        self->has_last = true;
        return is_same ? BK_SEARCH_MORE : BK_SEARCH_FOUND;
    }
    if (state != BK_SEARCH_END) return state;
    finding_area_end(self);
    return self->area == self->areas_count ? BK_SEARCH_END : BK_SEARCH_MORE;
}

static void finding_search_end(bk_finding *self) {
    bk_matches_show(&self->matches);
    self->is_cut = self->is_filled;
    self->job = BK_FINDING_IDLE;
    self->current = BK_MATCHES_NONE;
    const bk_match selection = finding_selection(self, &self->reader);
    const uint32_t touching = bk_matches_touching(&self->matches, &selection);
    // On none of them, it is the number of the last one before.
    finding_info(self,
        touching != BK_MATCHES_NONE ? touching + 1U : bk_matches_rank(&self->matches, &selection));
    finding_look_around(self, &self->reader);
    if (!self->is_moving_after) return;
    const bk_tree_sums place = bk_position_find(&self->reader, self->start, BK_ENCODING_UTF16);
    const bk_position valid = bk_position_of(&self->reader, &place, BK_ENCODING_UTF16);
    const bool is_same = valid.line.at == self->start.line.at && valid.column == self->start.column;
    BK_ASSERT(valid.line.at <= self->start.line.at);
    BK_ASSERT(self->count <= self->options.shown_max);
    self->command = BK_FINDING_NEXT;
    finding_go(self, (bk_match_place){.byte = place.of[BK_SUM_BYTES], .is_past = !is_same});
}

static void finding_search_step(bk_finding *self, uint32_t *work) {
    bk_match match;
    const bk_search_state state = finding_next(self, &self->reader, work, &match);
    BK_ASSERT(self->job == BK_FINDING_SEARCHING);
    if (state == BK_SEARCH_MORE) return;
    if (state == BK_SEARCH_FOUND) {
        bk_query_spend(work, SHOWN_STEPS);
        const bool has_room = self->area_matches < self->options.matches_max;
        if (has_room && bk_matches_add(&self->matches, &match)) {
            self->area_matches += 1;
            return;
        }
        // One more than the ones that fit is enough to know that there are more.
        self->is_filled = true;
        self->has_last = false; // It is not in the list, so the next part may have it.
        finding_area_end(self);
        if (!has_room && self->area < self->areas_count) return;
    }
    finding_search_end(self);
    BK_ASSERT(self->job != BK_FINDING_SEARCHING);
}

// Units of UTF-16.
static uint32_t finding_units(const uint8_t *text, uint32_t text_bytes) {
    BK_ASSERT(text != NULL);
    const uint32_t units = bk_utf8_count(text, text_bytes).units;
    BK_ASSERT(units <= text_bytes);
    return units;
}

static bk_result finding_edit(bk_finding *self, const bk_do *command) {
    const bk_done done = bk_editor_do(self->editor, command);
    // Of a paste that waits: it goes on, and the text cannot change until it ends.
    BK_ASSERT(!done.is_open || done.result == BK_BUSY);
    self->answer.missing_bytes = done.answer.missing_bytes;
    self->answer.forgotten_records += done.answer.forgotten_records;
    BK_ASSERT(done.result != BK_OK || done.answer.missing_bytes == 0);
    return done.result;
}

// Each line break of what a match writes is a `\n` before it goes next to anything else. A `\r` and
// the `\n` of the next match would be one, and the document takes some as half of its `\r\n`
// (#625).
static uint32_t finding_breaks(uint8_t *text, uint32_t size) {
    BK_ASSERT(text != NULL || size == 0);
    if (size == 0) return 0;
    uint32_t to = (uint32_t)bk_utf8_find_byte(text, size, '\r');
    for (uint32_t at = to; at < size; at += 1) {
        const bool is_return = text[at] == '\r';
        if (is_return && at + 1U < size && text[at + 1U] == '\n') continue;
        text[to] = is_return ? (uint8_t)'\n' : text[at];
        to += 1;
    }
    BK_ASSERT(to <= size);
    return to;
}

// `replace`, now that the match of the selection is known, or the next one.
static void finding_replace(bk_finding *self, const bk_match *match) {
    BK_ASSERT(self->job == BK_FINDING_IDLE);
    const bk_match selection = finding_selection(self, &self->reader);
    if (selection.start.at != match->start.at || selection.end.at != match->end.at) {
        bk_finding_moved(self);
        finding_take(self, match);
        return;
    }
    bk_match groups[BK_PATTERN_GROUPS_MAX];
    const uint32_t count = bk_query_groups(
        &self->hunt.run, &self->query, match, groups, BK_PATTERN_GROUPS_MAX);
    const uint32_t size = bk_replacement_write(&self->replacement, &self->reader, groups, count,
        self->written, self->options.written_bytes_max);
    if (size == BK_REPLACE_FULL) {
        self->result = BK_LIMIT_REACHED;
        return;
    }
    bk_position start = finding_position(&self->reader, match->start.at);
    // Even if what it wrote has line breaks, as Monaco counts it.
    start.column += finding_units(self->written, size);
    const blk_edit edit = {.start = match->start.at,
        .end = match->end.at,
        .text = self->written,
        .text_bytes = finding_breaks(self->written, size)};
    const bk_do command = {.kind = BK_DO_REPLACE_MATCH, .edits = &edit, .edits_count = 1};
    const bk_result result = finding_edit(self, &command);
    if (result != BK_OK && result != BK_NOTHING_TO_DO) {
        self->result = result;
        return;
    }
    self->start = start;
    self->current = BK_MATCHES_NONE;
    finding_search(self, true);
    BK_ASSERT(self->job == BK_FINDING_SEARCHING);
}

static void finding_hunt_step(bk_finding *self, uint32_t *work) {
    BK_ASSERT(self->job == BK_FINDING_HUNTING);
    bk_match match;
    const bk_search_state state = bk_query_hunt_next(&self->hunt, work, &match);
    if (state == BK_SEARCH_MORE) return;
    self->job = BK_FINDING_IDLE;
    if (state == BK_SEARCH_END) return;
    const bool is_back = self->command == BK_FINDING_PREVIOUS;
    const bool is_replacing = self->command == BK_FINDING_REPLACE;
    const bool is_empty = match.start.at == match.end.at;
    const bool is_here = !self->place.is_past && match.start.at == self->place.byte;
    if (!is_replacing && !self->is_stuck && is_empty && is_here) {
        const bk_match_place place = is_back ? finding_place_before(&self->reader, self->place.byte)
                                             : finding_place_next(&self->reader, self->place.byte);
        finding_hunt(self, place, true);
        return;
    }
    // What is out of the parts is never selected nor replaced.
    BK_ASSERT(match.start.at >= self->areas[self->hunt.area].start.at);
    BK_ASSERT(match.end.at <= self->areas[self->hunt.area].end.at);
    if (is_replacing) {
        finding_replace(self, &match);
    } else {
        finding_take(self, &match);
    }
    BK_ASSERT(self->job != BK_FINDING_HUNTING);
}

static uint64_t finding_bytes(const bk_document *document) {
    const bk_reader reader = bk_document_reader(document);
    return bk_reader_sum(&reader, BK_SUM_BYTES);
}

// Only looks at what a round would write. False if it is too much for any document.
static bool finding_round_count(bk_finding *self) {
    bk_room *all = &self->counted;
    BK_ASSERT(self->is_counting);
    BK_ASSERT(self->shift == 0);
    bk_document_edits_count(self->editor->document, self->edits, self->edits_count, all);
    const bool fits = all->text_bytes <= (UINT32_MAX / 2U) - self->written_bytes;
    if (fits) all->text_bytes += self->written_bytes;
    all->more = self->rounds;
    self->rounds += 1;
    self->edits_count = 0;
    self->written_bytes = 0;
    return fits;
}

// All of them are counted: asks for their room, and starts again to write them.
static bk_result finding_counted(bk_finding *self) {
    bk_document *document = self->editor->document;
    BK_ASSERT(self->is_counting);
    BK_ASSERT(document->content == self->content);
    bk_document_unlock(document);
    bk_answer answer = {.missing_bytes = 0};
    const bk_result result = bk_document_edits_room(document, &self->counted, &answer);
    bk_document_lock(document);
    self->answer.missing_bytes = answer.missing_bytes;
    self->answer.forgotten_records += answer.forgotten_records;
    if (result != BK_OK) return result;
    self->answer.missing_bytes = 0;
    self->is_counting = false;
    self->rounds = 0;
    finding_begin(self, BK_FINDING_REPLACING);
    finding_areas(self);
    return BK_OK;
}

// Does the edits that it has, which are undone with the ones of the rounds before.
static bk_result finding_round(bk_finding *self, bool is_last) {
    // Without edits, the first round still takes the other cursors away.
    if (self->edits_count == 0 && self->rounds > 0) return BK_OK;
    BK_ASSERT(self->job == BK_FINDING_REPLACING);
    BK_ASSERT(self->editor->document->is_locked);
    BK_ASSERT(self->edits != NULL);
    if (self->is_counting) return finding_round_count(self) ? BK_OK : BK_LIMIT_REACHED;
    for (uint32_t index = 0; index < self->edits_count; index += 1) {
        blk_edit *edit = &self->edits[index];
        edit->start = (uint64_t)((int64_t)edit->start + self->shift);
        edit->end = (uint64_t)((int64_t)edit->end + self->shift);
    }
    const bk_do command = {.kind = BK_DO_REPLACE_MATCHES,
        .is_continuing = self->rounds > 0,
        .is_in_rounds = self->rounds > 0 || !is_last,
        .edits = self->edits,
        .edits_count = self->edits_count};
    bk_document *document = self->editor->document;
    const uint64_t bytes = finding_bytes(document);
    bk_document_unlock(document);
    // A round may not make room by forgetting the ones before it: all of them are undone together.
    const bool is_kept = document->content != self->content;
    // Any command in between closes their group, also one that was refused. Nobody wrote meanwhile,
    // so the last one is theirs.
    if (is_kept && !document->is_group_open) BK_SEEN(REPLACE_SPLIT);
    if (is_kept) bk_document_group_open(document);
    if (self->rounds == 0 && !is_last) self->cursors = bk_editor_cursors_keep(self->editor);
    if (is_kept) bk_document_keep(document, true);
    const bk_result result = finding_edit(self, &command);
    if (is_kept) bk_document_keep(document, false);
    bk_document_lock(document);
    if (result != BK_OK && result != BK_NOTHING_TO_DO) return result;
    // And not what was given: the document may also take out the blanks that Enter left.
    self->shift += (int64_t)finding_bytes(document) - (int64_t)bytes;
    self->rounds += 1;
    self->edits_count = 0;
    self->written_bytes = 0;
    return BK_OK;
}

static void finding_replace_leave(bk_finding *self) {
    BK_ASSERT(self->job == BK_FINDING_REPLACING);
    BK_ASSERT(self->snapshot != NULL);
    bk_snapshot_release(self->snapshot);
    self->snapshot = NULL;
    bk_document_unlock(self->editor->document);
    bk_document_group_close(self->editor->document);
    self->job = BK_FINDING_IDLE;
}

// Undo of the rounds. They went in when the editor could be edited, so they go back also if it is
// read only now: nobody could take them out later.
static bk_result finding_undo(bk_finding *self) {
    BK_SEEN(REPLACE_UNDONE);
    bk_editor_settings *settings = &self->editor->settings;
    BK_ASSERT(self->snapshot == NULL);
    const bool is_read_only = settings->is_read_only;
    settings->is_read_only = false;
    const bk_done undone = bk_editor_do(self->editor, &(bk_do){.kind = BK_DO_UNDO});
    settings->is_read_only = is_read_only;
    BK_ASSERT(!undone.is_open);
    return undone.result;
}

// Replacing all is all or nothing: the rounds that went in go back.
static bk_result finding_replace_back(bk_finding *self, bk_result result) {
    bk_document *document = self->editor->document;
    BK_ASSERT(!document->is_locked);
    BK_ASSERT(self->snapshot == NULL);
    const uint64_t replaced = document->content;
    bk_result undone = BK_OK;
    if (replaced != self->content) {
        undone = finding_undo(self);
        const bool is_same = document->content == self->content;
        // Without nodes even for that, they stay, and the person may still undo them. If they went
        // back, the text may have another number: `bk_author_others_unseen`.
        BK_ASSERT(undone == BK_OK || !is_same);
        BK_ASSERT(undone != BK_OK || is_same || bk_author_forgets(document, self->content));
        if (undone == BK_OK) {
            bk_document_redo_forget(document);
            self->group.content = document->content;
            bk_editor_group_undone(self->editor, replaced);
        }
    }
    // Also if what the rounds wrote was the same text. One that was refused took nothing away.
    if (undone == BK_OK && self->rounds > 0) bk_editor_cursors_back(self->editor, &self->cursors);
    bk_editor_group_back(self->editor, &self->group);
    // The snapshot was the one of the box, if there is no other one.
    (void)bk_snapshots_collect(document);
    const bool is_own = bk_snapshots_oldest(document) == BK_SNAPSHOTS_NONE;
    return result == BK_SNAPSHOT_HOLDS_MEMORY && is_own ? BK_LIMIT_REACHED : result;
}

static void finding_replace_end(bk_finding *self, bk_result result) {
    if (self->rounds == 0) self->is_counting = false; // The only one is all or nothing by itself.
    if (self->is_counting && result == BK_OK) {
        result = finding_round(self, true);
        if (result == BK_OK) result = finding_counted(self);
        if (result == BK_OK) return;
    }
    if (result == BK_OK) result = finding_round(self, true);
    finding_replace_leave(self);
    if (result != BK_OK) result = finding_replace_back(self, result);
    finding_search(self, false);
    BK_ASSERT(self->job == BK_FINDING_SEARCHING);
    self->result = result;
}

// Adds what goes in the place of a match. One that touches the one before is the same edit, as
// `ReplaceAllCommand` joins them.
static bk_result finding_replace_add(bk_finding *self, const bk_match *match) {
    bk_match groups[BK_PATTERN_GROUPS_MAX];
    const uint32_t count = bk_query_groups(
        &self->run, &self->query, match, groups, BK_PATTERN_GROUPS_MAX);
    const bk_reader *reader = bk_snapshot_reader(self->snapshot);
    for (uint32_t turn = 0; turn < 2; turn += 1) {
        blk_edit *last = self->edits_count == 0 ? NULL : &self->edits[self->edits_count - 1U];
        const bool is_joined = last != NULL && last->end == match->start.at;
        const bool has_room = is_joined || self->edits_count < self->options.edits_max;
        BK_ASSERT(last == NULL || last->end <= match->start.at);
        BK_ASSERT(self->edits != NULL);
        BK_ASSERT(self->written_bytes <= self->options.written_bytes_max);
        uint8_t *to = &self->written[self->written_bytes];
        uint32_t size = !has_room ? BK_REPLACE_FULL
                                  : bk_replacement_write(&self->replacement, reader, groups, count,
                                        to, self->options.written_bytes_max - self->written_bytes);
        if (size == BK_REPLACE_FULL) {
            if (self->edits_count == 0) return BK_LIMIT_REACHED;
            const bk_result result = finding_round(self, false);
            if (result != BK_OK) return result;
            continue;
        }
        size = finding_breaks(to, size);
        self->written_bytes += size;
        if (is_joined) {
            last->end = match->end.at;
            last->text_bytes += size;
            return BK_OK;
        }
        self->edits[self->edits_count] = (blk_edit){
            .start = match->start.at, .end = match->end.at, .text = to, .text_bytes = size};
        self->edits_count += 1;
        return BK_OK;
    }
    return BK_LIMIT_REACHED;
}

static void finding_replace_step(bk_finding *self, uint32_t *work) {
    BK_ASSERT(self->job == BK_FINDING_REPLACING);
    BK_ASSERT(self->snapshot != NULL);
    bk_match match;
    const bk_reader *reader = bk_snapshot_reader(self->snapshot);
    const bk_search_state state = finding_next(self, reader, work, &match);
    if (state == BK_SEARCH_MORE) return;
    if (state == BK_SEARCH_END) {
        finding_replace_end(self, BK_OK);
        // Making room for all of them is enough for one call.
        if (self->job == BK_FINDING_REPLACING) bk_query_spend(work, UINT32_MAX);
        return;
    }
    const uint32_t rounds = self->rounds;
    const uint32_t before = self->written_bytes;
    const bk_result result = finding_replace_add(self, &match);
    if (result != BK_OK) {
        finding_replace_end(self, result);
        return;
    }
    // A round is one edit of the document with many changes, and it is enough for one call.
    const bool has_round = self->rounds != rounds;
    const uint32_t written = has_round ? 0 : self->written_bytes - before;
    const bool is_edit = has_round && !self->is_counting;
    bk_query_spend(
        work, is_edit ? UINT32_MAX : REPLACED_STEPS + (written / WRITTEN_BYTES_PER_STEP));
}

static void finding_select_end(bk_finding *self) {
    BK_ASSERT(self->job == BK_FINDING_SELECTING);
    self->job = BK_FINDING_IDLE;
    const bk_selection *first = self->has_primary ? &self->selections[0] : &self->selections[1];
    const uint32_t count = self->selections_count + (self->has_primary ? 1U : 0U);
    if (count == 0) return;
    BK_ASSERT(count <= self->options.selections_max);
    const bk_done done = bk_editor_select(self->editor, first, count);
    self->result = done.result;
    self->left_out += done.cursors_left_out;
    const bk_reader reader = bk_document_reader(self->editor->document);
    finding_look_around(self, &reader);
}

static void finding_select_step(bk_finding *self, uint32_t *work) {
    BK_ASSERT(self->job == BK_FINDING_SELECTING);
    BK_ASSERT(self->selections_count <= self->options.selections_max);
    bk_match match;
    const bk_search_state state = finding_next(self, &self->reader, work, &match);
    if (state == BK_SEARCH_MORE) return;
    if (state == BK_SEARCH_END) {
        finding_select_end(self);
        return;
    }
    bk_query_spend(work, SELECTED_STEPS);
    const bk_match now = finding_selection(self, &self->reader);
    if (!self->has_primary && now.start.at == match.start.at && now.end.at == match.end.at) {
        // It stays the first one, and in its direction. Without room, the last one goes out.
        if (self->selections_count == self->options.selections_max) {
            self->selections_count -= 1;
            self->left_out += 1;
        }
        self->has_primary = true;
        self->selections[0] = bk_cursor_selection(&self->editor->cursors.cursors[0]);
        return;
    }
    if (self->selections_count + (self->has_primary ? 1U : 0U) == self->options.selections_max) {
        self->left_out += 1;
        return;
    }
    self->selections_count += 1;
    self->selections[self->selections_count] = (bk_selection){
        .anchor = bk_spot_at(&self->reader, match.start.at),
        .place = bk_spot_at(&self->reader, match.end.at)};
}

// Whether somebody made the editor read only before what it does was written.
static bool finding_is_refused(const bk_finding *self) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->job != BK_FINDING_IDLE);
    const bool is_one = self->job == BK_FINDING_HUNTING && self->command == BK_FINDING_REPLACE;
    return self->editor->settings.is_read_only && (is_one || self->job == BK_FINDING_REPLACING);
}

// The document may have moved its letters since the last step, and its version is the same: it does
// so when somebody asks it for room (#509). Replacing all reads a snapshot, which stays.
static void finding_reader(bk_finding *self) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->job == BK_FINDING_REPLACING || self->snapshot == NULL);
    if (self->job == BK_FINDING_REPLACING || self->job == BK_FINDING_IDLE) return;
    self->reader = bk_document_reader(self->editor->document);
    if (self->job == BK_FINDING_HUNTING) {
        bk_query_hunt_reader_set(&self->hunt, &self->reader);
    } else if (self->is_open) {
        bk_query_reader_set(&self->run, &self->reader);
    }
}

bool bk_finding_step(bk_finding *self, uint32_t work) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(work > 0);
    if (self->job == BK_FINDING_IDLE) return false;
    const bool is_refused = finding_is_refused(self);
    bool is_other = finding_separators(self) || is_refused;
    if (self->job == BK_FINDING_REPLACING) {
        // Half of the matches would be of other words, or stay as they were.
        if (is_other) finding_replace_end(self, BK_BUSY);
        is_other = false;
    } else {
        is_other = is_other || self->version != self->editor->document->version;
    }
    if (is_other) {
        // Somebody edited, or changed the settings: what it found is of something else.
        const bool is_searching = self->job == BK_FINDING_SEARCHING;
        if (self->job == BK_FINDING_SELECTING) self->left_out = 0;
        self->job = BK_FINDING_IDLE;
        bk_editor_follow(self->editor);
        if (!is_searching) {
            self->result = BK_BUSY;
            return false;
        }
        finding_search(self, false); // `research(false)`.
    }
    finding_reader(self);
    while (work > 0 && self->job != BK_FINDING_IDLE) {
        if (self->job == BK_FINDING_SEARCHING) {
            finding_search_step(self, &work);
        } else if (self->job == BK_FINDING_HUNTING) {
            finding_hunt_step(self, &work);
        } else if (self->job == BK_FINDING_REPLACING) {
            finding_replace_step(self, &work);
        } else {
            finding_select_step(self, &work);
        }
    }
    return self->job != BK_FINDING_IDLE;
}

// Leaves what it was doing without its end.
static void finding_stop(bk_finding *self) {
    BK_ASSERT(self->editor != NULL);
    if (self->job == BK_FINDING_REPLACING) {
        finding_replace_leave(self);
        bk_editor_group_back(self->editor, &self->group); // If no round went in.
    }
    self->job = BK_FINDING_IDLE;
    BK_ASSERT(self->snapshot == NULL);
}

static bk_result finding_replace_all(bk_finding *self) {
    bk_document *document = self->editor->document;
    BK_ASSERT(self->snapshot == NULL);
    BK_ASSERT(self->job == BK_FINDING_IDLE);
    if (document->is_locked) return BK_BUSY;
    self->snapshot = bk_snapshot_take(document);
    if (self->snapshot == NULL) return BK_LIMIT_REACHED;
    finding_begin(self, BK_FINDING_REPLACING);
    finding_areas(self);
    bk_document_lock(document);
    self->edits_count = 0;
    self->written_bytes = 0;
    self->rounds = 0;
    self->is_counting = true;
    self->counted = (bk_room){.forgets = true};
    self->content = document->content;
    self->group = bk_editor_group_before(self->editor);
    self->cursors = (bk_undo_kept){.count = 0};
    self->shift = 0;
    return BK_OK;
}

// The commands that go to a match, or that need to know which one is the next.
static void finding_move(bk_finding *self, uint32_t index) {
    (void)finding_separators(self);
    self->version = self->editor->document->version;
    self->reader = bk_document_reader(self->editor->document);
    const bk_match selection = finding_selection(self, &self->reader);
    BK_ASSERT(self->job == BK_FINDING_IDLE);
    BK_ASSERT(selection.start.at <= selection.end.at);
    if (self->command == BK_FINDING_GO) {
        if (index < bk_matches_count(&self->matches)) finding_take_at(self, index);
    } else if (self->command == BK_FINDING_NEXT) {
        finding_go(self, (bk_match_place){.byte = selection.end.at});
    } else if (self->command == BK_FINDING_PREVIOUS) {
        finding_go(self, (bk_match_place){.byte = selection.start.at});
    } else if (self->count > 0) {
        finding_hunt(self, (bk_match_place){.byte = selection.start.at}, false);
    }
}

bk_result bk_finding_do(bk_finding *self, bk_finding_command command, uint32_t index) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(command <= BK_FINDING_SELECT_ALL);
    const bool is_search = command == BK_FINDING_SEARCH;
    // A search can start again, but whoever asks for a match has to wait for the ones of now.
    if (self->job != BK_FINDING_IDLE && !(is_search && self->job == BK_FINDING_SEARCHING)) {
        return BK_BUSY;
    }
    const bool is_edit = command == BK_FINDING_REPLACE || command == BK_FINDING_REPLACE_ALL;
    if (is_edit && self->editor->settings.is_read_only) return BK_NOTHING_TO_DO;
    bk_editor_follow(self->editor);
    self->result = BK_OK;
    self->answer = (bk_answer){.missing_bytes = 0};
    if (is_search) {
        const bool is_moving = self->job == BK_FINDING_SEARCHING && self->is_moving_after;
        finding_search(self, is_moving);
        return BK_OK;
    }
    self->command = command;
    if (command == BK_FINDING_REPLACE_ALL) {
        return self->count == 0 ? BK_OK : finding_replace_all(self);
    }
    if (command == BK_FINDING_SELECT_ALL) {
        self->left_out = 0;
        if (self->count == 0) return BK_OK;
        finding_begin(self, BK_FINDING_SELECTING);
        finding_areas(self);
        self->selections_count = 0;
        self->has_primary = false;
        return BK_OK;
    }
    finding_move(self, index);
    return self->result;
}

static bool finding_is_same(
    const uint8_t *a, uint32_t a_bytes, const uint8_t *b, uint32_t b_bytes) {
    BK_ASSERT(a != NULL || a_bytes == 0);
    BK_ASSERT(b != NULL || b_bytes == 0);
    if (a_bytes != b_bytes) return false;
    return a_bytes == 0 || bk_memory_is_equal(a, b, a_bytes);
}

// What the search needs, from what is written.
static void finding_compile(bk_finding *self) {
    const bk_finding_asked *asked = &self->asked;
    BK_ASSERT(asked->text_bytes <= self->options.text_bytes_max);
    BK_ASSERT(self->job == BK_FINDING_IDLE);
    self->query = (bk_query){.text = asked->text,
        .text_bytes = asked->text_bytes,
        .ignores_case = !asked->is_matching_case,
        .room = &self->room};
    self->error = BK_PATTERN_GOOD;
    if (!asked->is_regex || asked->text_bytes == 0) return;
    self->error = bk_find_compile(
        &self->shop, asked->text, asked->text_bytes, !asked->is_matching_case, &self->pattern);
    self->query.text_bytes = 0;
    if (self->error == BK_PATTERN_GOOD) self->query.pattern = &self->pattern;
}

bk_result bk_finding_change(bk_finding *self, const bk_finding_asked *asked, bool is_moving) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(asked->text != NULL || asked->text_bytes == 0);
    BK_ASSERT(asked->replacement != NULL || asked->replacement_bytes == 0);
    const uint32_t bytes_max = self->options.text_bytes_max;
    if (asked->text_bytes > bytes_max) return BK_LIMIT_REACHED;
    if (asked->replacement_bytes > bytes_max) return BK_LIMIT_REACHED;
    if (self->job == BK_FINDING_REPLACING) return BK_BUSY;
    if (!bk_utf8_is_valid(asked->text, asked->text_bytes)) return BK_INVALID;
    if (!bk_utf8_is_valid(asked->replacement, asked->replacement_bytes)) return BK_INVALID;
    const bk_finding_asked old = self->asked;
    const bool is_same = finding_is_same(
                             old.text, old.text_bytes, asked->text, asked->text_bytes) &&
                         old.is_regex == asked->is_regex &&
                         old.is_whole_word == asked->is_whole_word &&
                         old.is_matching_case == asked->is_matching_case;
    self->asked = *asked;
    self->asked.text = self->text;
    self->asked.replacement = self->replacement_text;
    if (asked->replacement_bytes > 0) {
        bk_memory_move(self->replacement_text, asked->replacement, asked->replacement_bytes);
    }
    bk_replacement_set(&self->replacement, self->replacement_text, asked->replacement_bytes,
        asked->is_regex, asked->is_keeping_case);
    if (is_same) return BK_OK;
    if (asked->text_bytes > 0) bk_memory_move(self->text, asked->text, asked->text_bytes);
    finding_stop(self);
    bk_editor_follow(self->editor);
    finding_compile(self);
    finding_search(self, is_moving);
    return BK_OK;
}

bk_result bk_finding_scopes_set(
    bk_finding *self, const bk_match *scopes, uint32_t count, bool is_moving) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(scopes != NULL || count == 0);
    if (count > self->options.scopes_max) return BK_LIMIT_REACHED;
    if (self->job == BK_FINDING_REPLACING) return BK_BUSY;
    const bk_reader reader = bk_document_reader(self->editor->document);
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_match *scope = &scopes[index];
        const bool is_good = scope->start.at <= scope->end.at &&
                             bk_reader_is_place(&reader, scope->start.at) &&
                             bk_reader_is_place(&reader, scope->end.at);
        if (!is_good) return BK_INVALID;
    }
    finding_stop(self);
    bk_editor_follow(self->editor);
    bk_marks_clear(&self->scopes);
    for (uint32_t index = 0; index < count; index += 1) {
        // What is written at its ends is inside: `AlwaysGrowsWhenTypingAtEdges`.
        const bk_mark_options options = {
            .range = {.start = scopes[index].start.at, .end = scopes[index].end.at},
            .flags = BK_MARK_END_AFTER,
            .value = index};
        bk_mark added;
        const bk_result result = bk_marks_add(&self->scopes, &options, &added);
        BK_ASSERT(result == BK_OK);
        BK_ASSERT(added.index == index);
    }
    finding_search(self, is_moving);
    return BK_OK;
}

bk_result bk_finding_open(bk_finding *self, bk_editor *editor) {
    BK_ASSERT(self->editor == NULL);
    BK_ASSERT(editor != NULL);
    BK_ASSERT(self->options.edits_max <= editor->executor.operations_max);
    bk_result result = bk_matches_attach(&self->matches, editor->document);
    if (result != BK_OK) return result;
    result = bk_marks_attach(&self->scopes, editor->document);
    if (result != BK_OK) {
        bk_matches_detach(&self->matches, editor->document);
        return result;
    }
    self->editor = editor;
    self->asked = (bk_finding_asked){.text = self->text, .is_looping = true};
    self->job = BK_FINDING_IDLE;
    self->result = BK_OK;
    self->answer = (bk_answer){.missing_bytes = 0};
    self->is_cut = false;
    self->lines_left = 0;
    self->left_out = 0;
    self->snapshot = NULL;
    self->is_revealing = false;
    self->at = 0;
    self->count = 0;
    finding_compile(self);
    bk_finding_moved(self);
    return BK_OK;
}

void bk_finding_close(bk_finding *self) {
    BK_ASSERT(self->editor != NULL);
    finding_stop(self);
    bk_marks_clear(&self->scopes);
    bk_matches_start(&self->matches);
    bk_matches_show(&self->matches);
    bk_matches_detach(&self->matches, self->editor->document);
    bk_marks_detach(&self->scopes, self->editor->document);
    self->editor = NULL;
    BK_ASSERT(bk_matches_count(&self->matches) == 0);
}
