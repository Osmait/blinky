#include "features/echoes.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/occurrences.h"
#include "edit/reveals.h"
#include "edit/spots.h"
#include "edit/word_at.h"
#include "edit/words.h"
#include "features/matches.h"
#include "features/query.h"
#include "rules/language.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MARK_STEPS 8U // What it costs to keep a mark, besides finding it.

bk_echoes bk_echoes_create(bk_arena *arena, const bk_echoes_limits *limits) {
    BK_ASSERT(limits->text_bytes_max > 0);
    BK_ASSERT(limits->matches_max > 0);
    return (bk_echoes){
        .limits = *limits,
        .text = bk_arena_take(arena, limits->text_bytes_max, 1),
        .kinds = bk_arena_take(arena, limits->matches_max, 1),
        .matches = bk_matches_create(arena, limits->matches_max),
    };
}

bk_result bk_echoes_open(bk_echoes *self, bk_editor *editor) {
    BK_ASSERT(self->editor == NULL);
    BK_ASSERT(!self->is_asked);
    const bk_result result = bk_matches_attach(&self->matches, editor->document);
    if (result == BK_OK) self->editor = editor;
    return result;
}

void bk_echoes_clear(bk_echoes *self) {
    BK_ASSERT(self->editor != NULL);
    bk_matches_start(&self->matches);
    bk_matches_show(&self->matches);
    self->is_asked = false;
    self->is_running = false;
    self->is_given = false;
    BK_ASSERT(bk_matches_count(&self->matches) == 0);
}

void bk_echoes_close(bk_echoes *self) {
    BK_ASSERT(self->editor != NULL);
    bk_echoes_clear(self);
    BK_ASSERT(!self->is_running);
    bk_matches_detach(&self->matches, self->editor->document);
    self->editor = NULL;
}

static bk_match echo_range(const bk_reader *reader, const bk_cursor *cursor) {
    const bk_selection selection = bk_cursor_selection(cursor);
    const bk_match range = {
        .start = {(uint32_t)bk_spot_byte(reader, bk_selection_first(&selection))},
        .end = {(uint32_t)bk_spot_byte(reader, bk_selection_last(&selection))}};
    BK_ASSERT(range.start.at <= range.end.at);
    BK_ASSERT(range.end.at <= bk_reader_end(reader).of[BK_SUM_BYTES]);
    return range;
}

// Starts the search again, from the start of the text.
static void echoes_run(bk_echoes *self) {
    BK_ASSERT(self->is_asked);
    BK_ASSERT(self->query.text_bytes > 0);
    self->version = self->editor->document->version;
    self->separators_version = self->editor->separators_version;
    self->reader = bk_document_reader(self->editor->document);
    const bk_match all = {.end = {bk_reader_end(&self->reader).of[BK_SUM_BYTES]}};
    bk_matches_start(&self->matches);
    bk_query_open(&self->run, &self->query, &self->reader, all);
    self->is_running = true;
}

static bool echoes_are_of(const bk_echoes *self, const bk_query *query) {
    const bk_query *asked = &self->query;
    BK_ASSERT(query->text_bytes > 0);
    BK_ASSERT(query->pattern == NULL);
    if (!self->is_asked || self->is_given) return false;
    if (asked->text_bytes != query->text_bytes) return false;
    if (asked->ignores_case != query->ignores_case) return false;
    // The text of the ones before may not exist any more, or be another one in the same place.
    const bool is_word = query->ends.separators != NULL;
    if (is_word && self->separators_version != self->editor->separators_version) return false;
    if (asked->ends.separators != query->ends.separators) return false;
    if (asked->ends.separators_bytes != query->ends.separators_bytes) return false;
    return bk_memory_is_equal(asked->text, query->text, query->text_bytes);
}

static bk_result echoes_ask(bk_echoes *self, bk_query query) {
    BK_ASSERT(query.text_bytes > 0);
    if (echoes_are_of(self, &query)) {
        if (self->version != self->editor->document->version) echoes_run(self);
        return BK_OK;
    }
    bk_echoes_clear(self);
    if (query.text_bytes > self->limits.text_bytes_max) return BK_LIMIT_REACHED;
    bk_memory_copy(self->text, query.text, query.text_bytes);
    query.text = self->text;
    self->query = query;
    self->is_asked = true;
    echoes_run(self);
    BK_ASSERT(self->is_running);
    return BK_OK;
}

bk_result bk_echoes_of_selection(bk_echoes *self, const bk_echoes_options *options) {
    bk_editor *editor = self->editor;
    BK_ASSERT(editor != NULL);
    BK_ASSERT(editor->cursors.count > 0);
    bk_editor_follow(editor);
    const bk_selection primary = bk_cursor_selection(&editor->cursors.cursors[0]);
    bk_occurrences_sought sought;
    bk_result result = BK_NOTHING_TO_DO;
    if (options->has_lines || primary.anchor.line.at == primary.place.line.at) {
        result = bk_occurrences_seek(editor, &sought);
    }
    if (result == BK_OK && options->units_max > 0 &&
        bk_utf8_count(sought.text.text, sought.text.size).units > options->units_max) {
        result = BK_NOTHING_TO_DO;
    }
    if (result != BK_OK) {
        bk_echoes_clear(self);
        return result == BK_NOTHING_TO_DO ? BK_OK : result;
    }
    bk_query query = {.text = sought.text.text,
        .text_bytes = sought.text.size,
        .ignores_case = !sought.is_matching_case};
    if (sought.is_whole_word) {
        const bk_name separators = bk_words_separators(editor->settings.word_separators);
        query.ends = bk_word_ends_of(separators.text, separators.size);
    }
    self->is_apart = true;
    return echoes_ask(self, query);
}

// Whether the cursor is on one of the marks, or at one of its ends.
static bool echoes_have(const bk_echoes *self, uint32_t byte) {
    const bk_match place = {.start = {byte}, .end = {byte}};
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->matches.shown < 2);
    return bk_matches_touching(&self->matches, &place) != BK_MATCHES_NONE;
}

bk_result bk_echoes_of_word(bk_echoes *self) {
    bk_editor *editor = self->editor;
    BK_ASSERT(editor != NULL);
    BK_ASSERT(editor->cursors.count > 0);
    bk_editor_follow(editor);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_selection primary = bk_cursor_selection(&editor->cursors.cursors[0]);
    const bk_spot first = bk_selection_first(&primary);
    const bk_spot last = bk_selection_last(&primary);
    bk_word word = {0};
    bk_result result = BK_NOTHING_TO_DO;
    if (first.line.at == last.line.at) result = bk_word_at_spot(editor, first, &word);
    // The selection is inside of the word, or it is the word.
    if (result == BK_OK && (word.start > first.column || word.end < last.column)) {
        result = BK_NOTHING_TO_DO;
    }
    if (result != BK_OK) {
        bk_echoes_clear(self);
        return result == BK_NOTHING_TO_DO ? BK_OK : result;
    }
    if (echoes_have(self, (uint32_t)bk_spot_byte(&reader, primary.place))) return BK_OK;
    // The line is still there, where the word was looked for.
    const bk_name separators = bk_words_separators((bk_name){.text = NULL});
    self->is_apart = false;
    return echoes_ask(self, (bk_query){.text = editor->lines + word.start,
                                .text_bytes = word.end - word.start,
                                .ends = bk_word_ends_of(separators.text, separators.size)});
}

bk_result bk_echoes_give(bk_echoes *self, const bk_echo *echoes, uint32_t count) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(echoes != NULL || count == 0);
    if (count > self->limits.matches_max) return BK_LIMIT_REACHED;
    const bk_reader reader = bk_document_reader(self->editor->document);
    bk_match last = {0};
    for (uint32_t index = 0; index < count; index += 1) {
        const bk_match match = echoes[index].match;
        if (match.start.at > match.end.at || echoes[index].kind > BK_ECHO_WRITE) return BK_INVALID;
        if (match.start.at < last.start.at || match.end.at < last.end.at) return BK_INVALID;
        if (match.end.at > bk_reader_end(&reader).of[BK_SUM_BYTES]) return BK_INVALID;
        if (!bk_reader_is_place(&reader, match.start.at)) return BK_INVALID;
        if (!bk_reader_is_place(&reader, match.end.at)) return BK_INVALID;
        last = match;
    }
    bk_echoes_clear(self);
    bk_matches_start(&self->matches);
    for (uint32_t index = 0; index < count; index += 1) {
        const bool has_room = bk_matches_add(&self->matches, &echoes[index].match);
        BK_ASSERT(has_room);
        self->kinds[index] = (uint8_t)echoes[index].kind;
    }
    bk_matches_show(&self->matches);
    self->is_given = true;
    self->is_apart = false;
    return BK_OK;
}

// Takes the letters that end a word from the settings of now, if they come from there, and says
// whether they are others.
static bool echoes_separators(bk_echoes *self) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->is_asked);
    if (!self->is_apart || self->query.ends.separators == NULL) return false;
    const bk_name now = bk_words_separators(self->editor->settings.word_separators);
    const bool is_other = self->separators_version != self->editor->separators_version;
    self->separators_version = self->editor->separators_version;
    self->query.ends = bk_word_ends_of(now.text, now.size);
    return is_other;
}

bool bk_echoes_step(bk_echoes *self, uint32_t work) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(work > 0);
    if (!self->is_running) return false;
    // Somebody edited, or changed the settings: what it found is of something else.
    const bool is_other = echoes_separators(self);
    if (is_other || self->version != self->editor->document->version) echoes_run(self);
    // With the same version, the letters may still be in another place (#509).
    self->reader = bk_document_reader(self->editor->document);
    bk_query_reader_set(&self->run, &self->reader);
    while (work > 0) {
        bk_match match;
        const bk_search_state state = bk_query_next(&self->run, &work, &match);
        if (state == BK_SEARCH_MORE) break;
        if (state == BK_SEARCH_FOUND && bk_matches_add(&self->matches, &match)) {
            bk_query_spend(&work, MARK_STEPS);
            continue;
        }
        bk_matches_show(&self->matches);
        self->is_running = false;
        return false;
    }
    return true;
}

// Below zero if a mark is before a selection, as `Range.compareRangesUsingStarts`.
static int32_t echo_compare(const bk_match *match, const bk_match *selected) {
    BK_ASSERT(match->start.at <= match->end.at);
    BK_ASSERT(selected->start.at <= selected->end.at);
    if (match->start.at != selected->start.at) {
        return match->start.at < selected->start.at ? -1 : 1;
    }
    if (match->end.at == selected->end.at) return 0;
    return match->end.at < selected->end.at ? -1 : 1;
}

static bk_match echo_selected(const bk_echoes *self, const bk_reader *reader, uint32_t order) {
    const bk_cursors *cursors = &self->editor->cursors;
    BK_ASSERT(order < cursors->count);
    BK_ASSERT(cursors->order[order] < cursors->count);
    return echo_range(reader, &cursors->cursors[cursors->order[order]]);
}

void bk_echoes_look(bk_echoes *self) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(self->editor->cursors.count > 0);
    if (!self->is_apart || bk_matches_count(&self->matches) == 0) return;
    bk_editor_follow(self->editor);
    bk_cursors_order(&self->editor->cursors);
}

// A mark is not seen if it is a selection, or if it goes into the one that comes after it (issues
// #64 and #512).
bool bk_echoes_shows(const bk_echoes *self, bk_match match) {
    BK_ASSERT(self->editor != NULL);
    if (!self->is_apart) return true;
    const bk_reader reader = bk_document_reader(self->editor->document);
    const uint32_t count = self->editor->cursors.count;
    uint32_t first = 0;
    uint32_t last = count;
    while (first < last) {
        const uint32_t middle = first + ((last - first) / 2U);
        const bk_match selected = echo_selected(self, &reader, middle);
        if (echo_compare(&match, &selected) > 0) {
            first = middle + 1U;
        } else {
            last = middle;
        }
    }
    BK_ASSERT(first <= count);
    if (first == count) return true;
    const bk_match selected = echo_selected(self, &reader, first);
    if (echo_compare(&match, &selected) == 0) return false;
    return selected.start.at == selected.end.at || match.end.at <= selected.start.at;
}

bk_echo_kind bk_echoes_kind(const bk_echoes *self, uint32_t index) {
    BK_ASSERT(index < bk_matches_count(&self->matches));
    BK_ASSERT(index < self->limits.matches_max);
    return self->is_given ? (bk_echo_kind)self->kinds[index] : BK_ECHO_TEXT;
}

bk_echoes_walk bk_echoes_walk_open(bk_echoes *self, bk_match part) {
    BK_ASSERT(self->editor != NULL);
    BK_ASSERT(part.start.at <= part.end.at);
    bk_echoes_look(self);
    const uint32_t index = bk_matches_touching(&self->matches, &part);
    return (bk_echoes_walk){
        .echoes = self, .index = index, .end = part.end.at, .is_done = index == BK_MATCHES_NONE};
}

bool bk_echoes_walk_next(bk_echoes_walk *walk, bk_echo *echo) {
    const bk_echoes *self = walk->echoes;
    BK_ASSERT(self != NULL);
    BK_ASSERT(echo != NULL);
    if (walk->is_done) return false;
    const uint32_t count = bk_matches_count(&self->matches);
    while (walk->index < count) {
        const uint32_t index = walk->index;
        const bk_match match = bk_matches_at(&self->matches, index);
        if (match.start.at > walk->end) break;
        walk->index += 1;
        if (!bk_echoes_shows(self, match)) continue;
        *echo = (bk_echo){.match = match, .kind = bk_echoes_kind(self, index)};
        return true;
    }
    walk->is_done = true;
    return false;
}

// The one where the cursor is, or `BK_MATCHES_NONE`: one that starts there before another that ends
// there or is over it. Monaco takes the first one that touches it, and then the next one of that is
// the same again and again. With the same start, the last one in the direction of the way.
static uint32_t echoes_current(const bk_echoes *self, uint32_t byte, bool is_back) {
    const bk_match place = {.start = {byte}, .end = {byte}};
    const uint32_t count = bk_matches_count(&self->matches);
    const uint32_t first = bk_matches_rank(&self->matches, &place);
    BK_ASSERT(count > 0);
    BK_ASSERT(first <= count);
    const bool is_start = first < count && bk_matches_at(&self->matches, first).start.at == byte;
    if (!is_start) return bk_matches_touching(&self->matches, &place);
    if (is_back) return first;
    const bk_match_place past = {.byte = byte, .is_past = true};
    return (bk_matches_after(&self->matches, past) + count - 1U) % count;
}

bk_result bk_echoes_go(bk_echoes *self, bool is_back, bk_reveal *reveal) {
    bk_editor *editor = self->editor;
    BK_ASSERT(editor != NULL);
    BK_ASSERT(reveal != NULL);
    const uint32_t count = bk_matches_count(&self->matches);
    if (count == 0) return BK_NOTHING_TO_DO;
    bk_editor_follow(editor);
    const bk_reader reader = bk_document_reader(editor->document);
    const uint32_t byte = (uint32_t)bk_spot_byte(&reader, editor->cursors.cursors[0].place);
    const uint32_t at = echoes_current(self, byte, is_back);
    uint32_t next = 0;
    if (is_back) {
        // As in Monaco, from outside of all of them it goes to the one before the last.
        const uint32_t from = at == BK_MATCHES_NONE ? count - 1U : at;
        next = (from + count - 1U) % count;
    } else if (at != BK_MATCHES_NONE) {
        next = (at + 1U) % count;
    }
    const bk_match match = bk_matches_at(&self->matches, next);
    const bk_spot start = bk_spot_at(&reader, match.start.at);
    const bk_selection selection = {.anchor = start, .place = start};
    const bk_result result = bk_editor_select(editor, &selection, 1).result;
    *reveal = (bk_reveal){.what = BK_REVEAL_RANGE,
        .range = {.anchor = start, .place = bk_spot_at(&reader, match.end.at)},
        .is_centered = true};
    return result;
}
