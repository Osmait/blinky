#include "edit/occurrences.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/memory.h"
#include "base/result.h"
#include "base/tree_nodes.h"
#include "base/units.h"
#include "edit/cases.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/moves.h"
#include "edit/reveals.h"
#include "edit/spots.h"
#include "edit/words.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/positions.h"
#include "text/reader.h"
#include "text/search.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stdint.h>

// The most lines that a search back looks at together.
#define UP_LINES_MAX 1024U

void bk_occurrences_create(bk_arena *arena, uint32_t cursors_max, uint32_t bytes_max, bk_find *find,
    bk_occurrences *occurrences) {
    BK_ASSERT(find != NULL);
    BK_ASSERT(occurrences != NULL);
    *find = (bk_find){.text = NULL};
    *occurrences = (bk_occurrences){.bytes_max = bytes_max};
    // Without room for a text there is nothing to keep: the arena takes no empty room.
    if (bytes_max == 0) return;
    find->text = bk_arena_take(arena, bytes_max, 1);
    occurrences->text = bk_arena_take(arena, bytes_max, 1);
    occurrences->room = bk_arena_take(arena, 2U * (uint64_t)bytes_max, 1);
    occurrences->set = bk_arena_take(
        arena, sizeof(bk_selection) * (uint64_t)cursors_max, alignof(bk_selection));
}

// The state of find ------------------------------------------------------------------------------

// `effectiveOptionValue`.
static bool find_option(uint8_t override, bool value) {
    BK_ASSERT(override <= BK_OVERRIDE_FALSE);
    if (override == BK_OVERRIDE_TRUE) return true;
    if (override == BK_OVERRIDE_FALSE) return false;
    return value;
}

bool bk_find_is_regex(const bk_find *find) {
    BK_ASSERT(find != NULL);
    BK_ASSERT(find->text != NULL || find->text_bytes == 0);
    return find_option(find->regex_override, find->is_regex);
}

bool bk_find_is_whole_word(const bk_find *find) {
    BK_ASSERT(find != NULL);
    BK_ASSERT(find->text != NULL || find->text_bytes == 0);
    return find_option(find->word_override, find->is_whole_word);
}

bool bk_find_is_matching_case(const bk_find *find) {
    BK_ASSERT(find != NULL);
    BK_ASSERT(find->text != NULL || find->text_bytes == 0);
    return find_option(find->case_override, find->is_matching_case);
}

// A text for find, which fits.
static void find_text_set(bk_find *find, const uint8_t *text, uint32_t bytes) {
    BK_ASSERT(find->text != NULL || bytes == 0);
    BK_ASSERT(text != NULL || bytes == 0);
    if (bytes > 0) bk_memory_copy(find->text, text, bytes);
    find->text_bytes = bytes;
}

// `isFindWidgetSearch`: find has what is searched for.
static bool occurrences_is_find(const bk_editor *editor) {
    BK_ASSERT(editor->find.text_bytes <= editor->occurrences.bytes_max);
    BK_ASSERT(editor->find.text != NULL || editor->find.text_bytes == 0);
    return !editor->has_text_focus && editor->find.is_revealed && editor->find.text_bytes > 0;
}

// Whether find has a regular expression that is not the same as its text. Its box searches them,
// and here the text would be found and not what the person asked for.
static bool occurrences_is_find_pattern(const bk_editor *editor) {
    static const char special[] = {
        '\\', '^', '$', '.', '*', '+', '?', '(', ')', '[', ']', '{', '}', '|'};
    const bk_find *find = &editor->find;
    if (!occurrences_is_find(editor) || !bk_find_is_regex(find)) return false;
    BK_ASSERT(find->text != NULL);
    BK_ASSERT(find->text_bytes > 0);
    for (uint32_t at = 0; at < find->text_bytes; at += 1) {
        for (uint32_t index = 0; index < sizeof(special); index += 1) {
            if (find->text[at] == (uint8_t)special[index]) return true;
        }
    }
    return false;
}

// Whether find, as it is now, searches something else than the session. Monaco goes on with what
// find had before. A session of a selection goes on while find has not the focus.
static bool occurrences_are_old(const bk_editor *editor) {
    const bk_occurrences *self = &editor->occurrences;
    const bk_find *find = &editor->find;
    BK_ASSERT(self->is_open);
    BK_ASSERT(find->text != NULL || find->text_bytes == 0);
    const bool is_find = occurrences_is_find(editor);
    if (!is_find) return self->is_of_find;
    if (self->is_of_find && occurrences_is_find_pattern(editor)) return true;
    return self->text_bytes != find->text_bytes ||
           !bk_memory_is_equal(self->text, find->text, self->text_bytes);
}

bk_result bk_editor_find(bk_editor *editor, const bk_find_change *change) {
    BK_ASSERT(change->fields <= BK_FIND_ALL);
    BK_ASSERT(change->text.text != NULL || change->text.size == 0);
    bk_find *find = &editor->find;
    const bool has_text = (change->fields & BK_FIND_TEXT) != 0;
    if (has_text && change->text.size > editor->occurrences.bytes_max) return BK_LIMIT_REACHED;
    const bool was_whole_word = bk_find_is_whole_word(find);
    const bool was_matching_case = bk_find_is_matching_case(find);
    if (has_text) find_text_set(find, change->text.text, change->text.size);
    if ((change->fields & BK_FIND_REVEALED) != 0) find->is_revealed = change->is_revealed;
    if ((change->fields & BK_FIND_REGEX) != 0) find->is_regex = change->is_regex;
    if ((change->fields & BK_FIND_WHOLE_WORD) != 0) find->is_whole_word = change->is_whole_word;
    if ((change->fields & BK_FIND_MATCHING_CASE) != 0) {
        find->is_matching_case = change->is_matching_case;
    }
    // Overrides come only with the change that sets them, and any other one takes them away.
    find->regex_override = BK_OVERRIDE_NONE;
    find->word_override = BK_OVERRIDE_NONE;
    find->case_override = BK_OVERRIDE_NONE;
    const bool has_changed = was_whole_word != bk_find_is_whole_word(find) ||
                             was_matching_case != bk_find_is_matching_case(find);
    if (editor->occurrences.is_open && editor->occurrences.uses_find && has_changed) {
        bk_occurrences_end(editor);
    }
    if (editor->occurrences.is_open && occurrences_are_old(editor)) bk_occurrences_end(editor);
    return BK_OK;
}

// The session ------------------------------------------------------------------------------------

void bk_occurrences_end(bk_editor *editor) {
    BK_ASSERT(editor != NULL);
    bk_occurrences *self = &editor->occurrences;
    BK_ASSERT(self->is_open || !self->has_first);
    if (self->is_open && self->is_apart) {
        editor->find.regex_override = BK_OVERRIDE_NONE;
        editor->find.word_override = BK_OVERRIDE_NONE;
        editor->find.case_override = BK_OVERRIDE_NONE;
    }
    self->is_open = false;
    self->has_first = false;
}

void bk_occurrences_focus(bk_editor *editor, bool has_focus) {
    BK_ASSERT(editor != NULL);
    const bk_occurrences *self = &editor->occurrences;
    BK_ASSERT(self->is_open || !self->has_first);
    if (self->is_open && (!has_focus || self->ends_on_focus)) bk_occurrences_end(editor);
}

static bool occurrences_are_set(const bk_editor *editor) {
    const bk_occurrences *self = &editor->occurrences;
    BK_ASSERT(self->is_open);
    BK_ASSERT(self->set_count <= editor->cursors.count_max);
    if (editor->cursors.count != self->set_count) return false;
    for (uint32_t index = 0; index < self->set_count; index += 1) {
        const bk_selection now = bk_cursor_selection(&editor->cursors.cursors[index]);
        const bool is_same = bk_spot_is_same(now.anchor, self->set[index].anchor) &&
                             bk_spot_is_same(now.place, self->set[index].place);
        if (!is_same) return false;
    }
    return true;
}

void bk_occurrences_check(bk_editor *editor) {
    BK_ASSERT(editor->cursors.count > 0);
    if (!editor->occurrences.is_open) return;
    BK_ASSERT(editor->occurrences.set_count > 0);
    if (!occurrences_are_set(editor)) bk_occurrences_end(editor);
}

// The selections now are the ones that the session set.
static void occurrences_keep(bk_editor *editor) {
    bk_occurrences *self = &editor->occurrences;
    BK_ASSERT(self->is_open);
    BK_ASSERT(editor->cursors.count <= editor->cursors.count_max);
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        self->set[index] = bk_cursor_selection(&editor->cursors.cursors[index]);
    }
    self->set_count = editor->cursors.count;
}

// Reading the text -------------------------------------------------------------------------------

typedef struct occurrences_text {
    bk_editor *editor;
    bk_reader reader;
    bk_moves moves;
    bk_word_classes words;
    bk_word_seen seen; // The cursors are often in the same word, or between the same blanks.
} occurrences_text;

// In place, as the moves point to the reader and the words to the moves.
static void occurrences_text_open(occurrences_text *text, bk_editor *editor) {
    BK_ASSERT(editor->document != NULL);
    BK_ASSERT(editor->settings.tab_size > 0);
    text->editor = editor;
    text->reader = bk_document_reader(editor->document);
    text->moves = (bk_moves){.reader = &text->reader,
        .tab_size = editor->settings.tab_size,
        .is_sticky_tab_stops = editor->settings.is_sticky_tab_stops};
    text->words = bk_words_of(&text->moves, editor->settings.word_separators);
    text->seen = (bk_word_seen){.next = {0}};
    text->words.seen = &text->seen;
}

static uint32_t occurrences_byte(const occurrences_text *text, bk_spot spot) {
    BK_ASSERT(spot.line.at < bk_line_count(&text->reader));
    const uint64_t byte = (uint64_t)bk_line_start(&text->reader, spot.line).of[BK_SUM_BYTES] +
                          spot.column;
    BK_ASSERT(byte <= UINT32_MAX);
    return (uint32_t)byte;
}

static bk_selection occurrences_selection(const occurrences_text *text, bk_match match) {
    BK_ASSERT(match.start.at <= match.end.at);
    const bk_selection selection = {.anchor = bk_spot_at(&text->reader, match.start.at),
        .place = bk_spot_at(&text->reader, match.end.at)};
    BK_ASSERT(bk_spot_compare(selection.anchor, selection.place) <= 0);
    return selection;
}

// The text of a selection, at `to`, or false if it is longer than `bytes_max`.
static bool occurrences_copy(
    const occurrences_text *text, bk_selection selection, uint8_t *to, uint32_t *bytes) {
    BK_ASSERT(bytes != NULL);
    const uint32_t start = occurrences_byte(text, bk_selection_first(&selection));
    const uint32_t end = occurrences_byte(text, bk_selection_last(&selection));
    BK_ASSERT(start <= end);
    if (end - start > text->editor->occurrences.bytes_max) {
        text->editor->limit = BK_LIMIT_FIND;
        return false;
    }
    *bytes = (uint32_t)bk_reader_copy(&text->reader, (bk_byte){start}, to, end - start);
    BK_ASSERT(*bytes == end - start);
    return true;
}

// `getConfiguredWordAtPosition`.
static bool occurrences_word(const occurrences_text *text, bk_spot spot, bk_selection *word) {
    BK_ASSERT(spot.line.at < bk_line_count(&text->reader));
    BK_ASSERT(text->words.moves == &text->moves);
    return bk_words_at(&text->words, spot, word);
}

// `modelRangesContainSameText`: the text of each selection, in lower case unless
// `is_matching_case`. BK_LIMIT_REACHED if one is too long.
static bk_result occurrences_same(
    const occurrences_text *text, bool is_matching_case, bool *is_same) {
    const bk_editor *editor = text->editor;
    BK_ASSERT(editor->cursors.count > 1);
    BK_ASSERT(!editor->occurrences.is_open);
    const uint32_t max = editor->occurrences.bytes_max;
    BK_ASSERT(max > 0);
    uint8_t *first = editor->occurrences.room;
    uint8_t *other = editor->occurrences.room + max;
    uint32_t first_bytes = 0;
    const bk_selection primary = bk_cursor_selection(&editor->cursors.cursors[0]);
    if (!occurrences_copy(text, primary, first, &first_bytes)) return BK_LIMIT_REACHED;
    *is_same = true;
    for (uint32_t index = 1; index < editor->cursors.count && *is_same; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        uint32_t other_bytes = 0;
        if (bk_spot_is_same(selection.anchor, selection.place)) {
            *is_same = false;
        } else if (!occurrences_copy(text, selection, other, &other_bytes)) {
            return BK_LIMIT_REACHED;
        } else if (is_matching_case) {
            *is_same = first_bytes == other_bytes && bk_memory_is_equal(first, other, first_bytes);
        } else {
            *is_same = bk_case_is_same_lower((bk_name){.text = first, .size = first_bytes},
                (bk_name){.text = other, .size = other_bytes});
        }
    }
    return BK_OK;
}

// Searching --------------------------------------------------------------------------------------

typedef struct occurrences_search {
    bk_search prepared; // Its range is set for each part of the text.
    bool is_lines;      // The text has a line break, so Monaco searches all the text at once.
} occurrences_search;

static occurrences_search occurrences_search_of(const occurrences_text *text) {
    const bk_occurrences *self = &text->editor->occurrences;
    BK_ASSERT(self->is_open);
    BK_ASSERT(self->text_bytes > 0);
    bk_search_options options = {.pattern = self->text,
        .pattern_bytes = self->text_bytes,
        .ignores_case = !self->is_matching_case};
    if (self->is_whole_word) {
        options.separators = text->words.separators.text;
        options.separators_bytes = text->words.separators.size;
    }
    occurrences_search search = {.is_lines = false};
    const bk_result result = bk_search_open(&text->reader, &options, &search.prepared);
    BK_ASSERT(result == BK_OK);
    for (uint32_t at = 0; at < self->text_bytes && !search.is_lines; at += 1) {
        search.is_lines = self->text[at] == '\n';
    }
    return search;
}

// Where a search looks. A word does not end at its ends, if it goes on in the text.
typedef struct occurrences_span {
    bk_byte start;
    bk_byte end;
} occurrences_span;

// The first match in `span`, or the last one with `is_last`.
static bool occurrences_find(
    const occurrences_search *search, occurrences_span span, bool is_last, bk_match *found) {
    const bk_byte start = span.start;
    const bk_byte end = span.end;
    BK_ASSERT(start.at <= end.at);
    BK_ASSERT(found != NULL);
    bk_search opened = search->prepared;
    bk_search_range_set(&opened, start, end, false);
    bool has = false;
    // Each call that finds or goes on looks at one place at least.
    const uint64_t calls = (uint64_t)(end.at - start.at) + 2U;
    for (uint64_t call = 0; call < calls; call += 1) {
        bk_match match;
        const bk_search_state state = bk_search_next(&opened, UINT32_MAX, &match);
        if (state == BK_SEARCH_END) return has;
        if (state == BK_SEARCH_FOUND) {
            *found = match;
            has = true;
            if (!is_last) return true;
        }
    }
    BK_ASSERT(false);
    return has;
}

static bk_byte occurrences_line_start(const occurrences_text *text, bk_line line) {
    BK_ASSERT(line.at < bk_line_count(&text->reader));
    const bk_byte start = {bk_line_start(&text->reader, line).of[BK_SUM_BYTES]};
    BK_ASSERT(start.at <= bk_line_end(&text->reader, line).of[BK_SUM_BYTES]);
    return start;
}

static bk_byte occurrences_line_end(const occurrences_text *text, bk_line line) {
    BK_ASSERT(line.at < bk_line_count(&text->reader));
    const bk_byte end = {bk_line_end(&text->reader, line).of[BK_SUM_BYTES]};
    BK_ASSERT(end.at >= bk_line_start(&text->reader, line).of[BK_SUM_BYTES]);
    return end;
}

static bk_byte occurrences_text_end(const occurrences_text *text) {
    const uint32_t count = bk_line_count(&text->reader);
    BK_ASSERT(count > 0);
    BK_ASSERT(text->moves.reader == &text->reader); // It was opened in place.
    return occurrences_line_end(text, (bk_line){count - 1U});
}

// `findNextMatch`: from `from` to the end, and then from the start, up to the end of the line of
// `from` for a text of one line, as Monaco goes line by line.
static bool occurrences_next(
    const occurrences_text *text, const occurrences_search *search, bk_spot from, bk_match *found) {
    BK_ASSERT(search->prepared.options.pattern_bytes > 0);
    const bk_byte start = {occurrences_byte(text, from)};
    const bk_byte end = occurrences_text_end(text);
    BK_ASSERT(start.at <= end.at);
    if (occurrences_find(search, (occurrences_span){start, end}, false, found)) return true;
    const bk_byte last = search->is_lines ? end : occurrences_line_end(text, from.line);
    return occurrences_find(search, (occurrences_span){(bk_byte){0}, last}, false, found);
}

// The last match of some lines, up to `end`. No match has a line break here, so the ones of several
// lines looked at together are the ones of each line. The first blocks are small, as a match is
// often near.
static bool occurrences_find_up(const occurrences_text *text, const occurrences_search *search,
    uint32_t first, uint32_t end, bk_match *found) {
    BK_ASSERT(!search->is_lines);
    BK_ASSERT(first <= end);
    uint32_t lines = 1;
    uint32_t next = end;
    while (next > first) {
        const uint32_t start = next - first > lines ? next - lines : first;
        const occurrences_span span = {.start = occurrences_line_start(text, (bk_line){start}),
            .end = occurrences_line_end(text, (bk_line){next - 1U})};
        if (occurrences_find(search, span, true, found)) return true;
        next = start;
        if (lines < UP_LINES_MAX) lines *= 2U;
    }
    return false;
}

// `findPreviousMatch`: the last match before `before`, in its line and then in each line up, from
// the end after the first one. A text of more than one line looks before `before`, and then in all.
static bool occurrences_previous(const occurrences_text *text, const occurrences_search *search,
    bk_spot before, bk_match *found) {
    BK_ASSERT(search->prepared.options.pattern_bytes > 0);
    const bk_byte end = {occurrences_byte(text, before)};
    BK_ASSERT(end.at <= occurrences_text_end(text).at);
    if (search->is_lines) {
        if (occurrences_find(search, (occurrences_span){(bk_byte){0}, end}, true, found))
            return true;
        const bk_byte all = occurrences_text_end(text);
        return occurrences_find(search, (occurrences_span){(bk_byte){0}, all}, true, found);
    }
    // Monaco cuts the line there, and a part of a word is a word then.
    const bk_byte start = occurrences_line_start(text, before.line);
    if (occurrences_find(search, (occurrences_span){start, end}, true, found)) return true;
    if (occurrences_find_up(text, search, 0, before.line.at, found)) return true;
    return occurrences_find_up(text, search, before.line.at, bk_line_count(&text->reader), found);
}

// Starting
// -----------------------------------------------------------------------------------------

// `getSelectionSearchOptions`, its case.
static bool occurrences_is_matching_case(const bk_editor *editor) {
    BK_ASSERT(editor->settings.match_mode <= BK_MATCH_ANY_CASE);
    BK_ASSERT(editor->occurrences.bytes_max > 0);
    if (occurrences_is_find(editor) || editor->settings.match_mode == BK_MATCH_FIND) {
        return bk_find_is_matching_case(&editor->find);
    }
    return editor->settings.match_mode == BK_MATCH_CASE;
}

// What find searches now is the text of the session. A session from a caret overrides its options.
static void occurrences_tell_find(bk_editor *editor) {
    const bk_occurrences *self = &editor->occurrences;
    BK_ASSERT(self->is_open);
    find_text_set(&editor->find, self->text, self->text_bytes);
    const bool is_apart = self->is_apart;
    editor->find.regex_override = is_apart ? BK_OVERRIDE_FALSE : BK_OVERRIDE_NONE;
    editor->find.word_override = is_apart ? BK_OVERRIDE_TRUE : BK_OVERRIDE_NONE;
    editor->find.case_override = is_apart ? BK_OVERRIDE_TRUE : BK_OVERRIDE_NONE;
    BK_ASSERT(!is_apart || bk_find_is_whole_word(&editor->find));
}

// `MultiCursorSession.create` from the primary selection, or from its word if it is empty.
static bk_result occurrences_start_selection(const occurrences_text *text) {
    bk_editor *editor = text->editor;
    bk_occurrences *self = &editor->occurrences;
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(!self->is_open);
    const bk_selection primary = bk_cursor_selection(&editor->cursors.cursors[0]);
    const bool is_empty = bk_spot_is_same(primary.anchor, primary.place);
    self->is_apart = editor->cursors.count == 1 && is_empty;
    self->is_of_find = false;
    self->uses_find = self->is_apart || editor->settings.match_mode == BK_MATCH_FIND;
    self->is_whole_word = self->is_apart || (editor->settings.match_mode == BK_MATCH_FIND &&
                                                bk_find_is_whole_word(&editor->find));
    self->is_matching_case = self->is_apart || occurrences_is_matching_case(editor);
    bk_selection searched = primary;
    if (is_empty) {
        bk_selection word;
        if (!occurrences_word(text, bk_selection_first(&primary), &word)) return BK_NOTHING_TO_DO;
        searched = word;
    }
    if (!occurrences_copy(text, searched, self->text, &self->text_bytes)) return BK_LIMIT_REACHED;
    BK_ASSERT(self->text_bytes > 0); // A selection or a word is never empty.
    self->has_first = is_empty;
    self->first = searched;
    return BK_OK;
}

// `MultiCursorSession.create`. BK_NOTHING_TO_DO if there is no word at the caret.
static bk_result occurrences_make(const occurrences_text *text) {
    bk_editor *editor = text->editor;
    bk_occurrences *self = &editor->occurrences;
    BK_ASSERT(!self->is_open);
    BK_ASSERT(!self->has_first);
    if (occurrences_is_find(editor)) {
        bk_memory_copy(self->text, editor->find.text, editor->find.text_bytes);
        self->text_bytes = editor->find.text_bytes;
        self->is_apart = false;
        self->is_of_find = true;
        self->uses_find = true;
        self->is_whole_word = bk_find_is_whole_word(&editor->find);
        self->is_matching_case = bk_find_is_matching_case(&editor->find);
    } else {
        const bk_result result = occurrences_start_selection(text);
        if (result != BK_OK) {
            self->has_first = false;
            return result;
        }
    }
    BK_ASSERT(self->text_bytes > 0);
    return BK_OK;
}

// `_beginSessionIfNeeded`.
static bk_result occurrences_start(const occurrences_text *text) {
    bk_editor *editor = text->editor;
    bk_occurrences *self = &editor->occurrences;
    if (self->is_open) return BK_OK;
    const bk_result result = occurrences_make(text);
    if (result != BK_OK) return result;
    BK_ASSERT(self->text_bytes > 0);
    self->is_open = true;
    self->ends_on_focus = editor->settings.match_mode != BK_MATCH_FIND;
    occurrences_tell_find(editor);
    return BK_OK;
}

// The commands
// -------------------------------------------------------------------------------------

// `_getNextMatch` and `_getPreviousMatch`: the word at the caret first, and then a search from the
// last selection.
static bool occurrences_get(
    const occurrences_text *text, bool is_next, bk_done *done, bk_selection *found) {
    bk_occurrences *self = &text->editor->occurrences;
    BK_ASSERT(self->is_open);
    if (self->has_first) {
        self->has_first = false;
        *found = self->first;
        return true;
    }
    // `_highlightFindOptions`.
    if (self->uses_find) done->is_showing_find_options = true;
    const bk_cursors *cursors = &text->editor->cursors;
    BK_ASSERT(cursors->count > 0);
    const bk_selection last = bk_cursor_selection(&cursors->cursors[cursors->count - 1U]);
    const occurrences_search search = occurrences_search_of(text);
    bk_match match;
    const bool has = is_next
                         ? occurrences_next(text, &search, bk_selection_last(&last), &match)
                         : occurrences_previous(text, &search, bk_selection_first(&last), &match);
    if (has) *found = occurrences_selection(text, match);
    return has;
}

// What `setSelections` leaves of a cursor: it forgets the word or the line that it started with,
// and the column that it wanted.
static bk_cursor occurrences_usual(const bk_cursor *cursor) {
    return bk_cursor_of(bk_cursor_selection(cursor));
}

// The selections now, but the last one with `is_moving`, and then `added`.
static bk_done occurrences_add(bk_editor *editor, bk_selection added, bool is_moving) {
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(bk_spot_compare(added.anchor, added.place) <= 0);
    const uint32_t kept = is_moving ? editor->cursors.count - 1U : editor->cursors.count;
    bk_cursors_next_start(&editor->cursors);
    for (uint32_t index = 0; index < kept; index += 1) {
        const bk_cursor *cursor = &editor->cursors.cursors[index];
        bk_cursors_next_add(&editor->cursors, occurrences_usual(cursor));
    }
    bk_cursors_next_add(&editor->cursors, bk_cursor_of(added));
    return bk_editor_take(editor);
}

// `addSelectionToNextFindMatch` with cursors that do not all select the same text: each empty one
// selects its word.
static bk_done occurrences_words(const occurrences_text *text) {
    bk_editor *editor = text->editor;
    BK_ASSERT(editor->cursors.count > 1);
    BK_ASSERT(!editor->occurrences.is_open);
    bk_cursors_order(&editor->cursors);
    bk_cursors_next_each(&editor->cursors, 1);
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        const uint32_t index = editor->cursors.order[at];
        const bk_cursor *cursor = &editor->cursors.cursors[index];
        const bk_selection selection = bk_cursor_selection(cursor);
        bk_selection word;
        const bool is_empty = bk_spot_is_same(selection.anchor, selection.place);
        if (is_empty && occurrences_word(text, selection.anchor, &word)) {
            bk_cursors_next_put(&editor->cursors, index, bk_cursor_of(word));
        } else {
            bk_cursors_next_put(&editor->cursors, index, occurrences_usual(cursor));
        }
    }
    return bk_editor_take(editor);
}

// `Range.intersectRanges` is not null: they overlap or touch.
static bool occurrences_touch(bk_selection one, bk_selection other) {
    const bk_spot one_first = bk_selection_first(&one);
    const bk_spot other_first = bk_selection_first(&other);
    const bk_spot start = bk_spot_compare(one_first, other_first) >= 0 ? one_first : other_first;
    const bk_spot one_last = bk_selection_last(&one);
    const bk_spot other_last = bk_selection_last(&other);
    const bk_spot end = bk_spot_compare(one_last, other_last) <= 0 ? one_last : other_last;
    BK_ASSERT(bk_spot_compare(one_first, one_last) <= 0);
    BK_ASSERT(bk_spot_compare(other_first, other_last) <= 0);
    return bk_spot_compare(start, end) <= 0;
}

// Every match of the session, one after the other.
typedef struct occurrences_all_search {
    bk_search search;
    uint64_t calls_left;
} occurrences_all_search;

static void occurrences_all_open(const occurrences_text *text, occurrences_all_search *all) {
    BK_ASSERT(text->editor->occurrences.is_open);
    occurrences_search search = occurrences_search_of(text);
    const bk_byte end = occurrences_text_end(text);
    bk_search_range_set(&search.prepared, (bk_byte){0}, end, false);
    all->search = search.prepared;
    all->calls_left = (uint64_t)end.at + 2U;
}

static bool occurrences_all_next(
    const occurrences_text *text, occurrences_all_search *all, bk_selection *found) {
    BK_ASSERT(all->calls_left > 0);
    // Each call that finds or goes on looks at one place at least.
    for (; all->calls_left > 0; all->calls_left -= 1U) {
        bk_match match;
        const bk_search_state state = bk_search_next(&all->search, UINT32_MAX, &match);
        if (state == BK_SEARCH_END) return false;
        if (state == BK_SEARCH_FOUND) {
            *found = occurrences_selection(text, match);
            return true;
        }
    }
    BK_ASSERT(false);
    return false;
}

// `selectAll` of the session: every match, and the first one that touches the primary selection
// takes the place of the first match.
static bk_done occurrences_all(const occurrences_text *text, bk_done done) {
    bk_editor *editor = text->editor;
    BK_ASSERT(editor->occurrences.is_open);
    const bk_selection primary = bk_cursor_selection(&editor->cursors.cursors[0]);
    // Two passes, so nothing is kept: the one that touches, and then all of them in order.
    uint64_t touching = UINT64_MAX;
    uint64_t count = 0;
    bk_selection first = {0};
    bk_selection touched = {0};
    bk_selection found;
    occurrences_all_search all;
    occurrences_all_open(text, &all);
    while (occurrences_all_next(text, &all, &found)) {
        if (count == 0) first = found;
        if (touching == UINT64_MAX && occurrences_touch(found, primary)) {
            touching = count;
            touched = found;
        }
        count += 1U;
    }
    BK_ASSERT(touching == UINT64_MAX || touching < count);
    if (count == 0) return done;
    bk_cursors_next_start(&editor->cursors);
    occurrences_all_open(text, &all);
    for (uint64_t index = 0; occurrences_all_next(text, &all, &found); index += 1U) {
        bk_selection placed = found;
        if (index == 0 && touching != UINT64_MAX) placed = touched;
        if (index == touching && touching != 0) placed = first;
        bk_cursors_next_add(&editor->cursors, bk_cursor_of(placed));
    }
    const bk_done taken = bk_editor_take(editor);
    done.cursors_left_out = taken.cursors_left_out;
    return done;
}

// Whether select all is for the regular expression of find, which its box does.
static bool occurrences_is_find_regex(const bk_editor *editor) {
    BK_ASSERT(editor->find.text_bytes <= editor->occurrences.bytes_max);
    BK_ASSERT(editor->settings.match_mode <= BK_MATCH_ANY_CASE);
    const bool may_use_find = editor->settings.match_mode == BK_MATCH_FIND ||
                              !editor->has_text_focus;
    return may_use_find && editor->find.is_revealed && editor->find.text_bytes > 0 &&
           bk_find_is_regex(&editor->find);
}

static bk_done occurrences_run(const occurrences_text *text, bk_do_kind kind) {
    bk_editor *editor = text->editor;
    BK_ASSERT(kind >= BK_DO_ADD_NEXT_MATCH);
    BK_ASSERT(kind <= BK_DO_SELECT_MATCHES);
    bk_done done = {.result = BK_OK};
    const bool is_select_all = kind == BK_DO_SELECT_MATCHES;
    if (is_select_all && occurrences_is_find_regex(editor)) {
        done.result = BK_UNSUPPORTED;
        return done;
    }
    bool is_same = true;
    if (kind == BK_DO_ADD_NEXT_MATCH && !editor->occurrences.is_open && editor->cursors.count > 1) {
        done.result = occurrences_same(text, occurrences_is_matching_case(editor), &is_same);
    }
    if (done.result != BK_OK) return done;
    if (!is_same) {
        done = occurrences_words(text);
        return done;
    }
    if (!editor->occurrences.is_open && occurrences_is_find_pattern(editor)) {
        done.result = BK_UNSUPPORTED;
        return done;
    }
    const bk_result started = occurrences_start(text);
    // No word at the caret: nothing to do, which is no error.
    if (started != BK_OK) done.result = started == BK_NOTHING_TO_DO ? BK_OK : started;
    if (started != BK_OK) return done;
    if (is_select_all) {
        done.is_showing_find_options = editor->occurrences.uses_find;
        done = occurrences_all(text, done);
        return done;
    }
    const bool is_next = kind == BK_DO_ADD_NEXT_MATCH || kind == BK_DO_MOVE_NEXT_MATCH;
    const bool is_moving = kind == BK_DO_MOVE_NEXT_MATCH || kind == BK_DO_MOVE_PREVIOUS_MATCH;
    bk_selection found;
    if (occurrences_get(text, is_next, &done, &found)) {
        done.cursors_left_out = occurrences_add(editor, found, is_moving).cursors_left_out;
        done.reveal = (bk_reveal){.what = BK_REVEAL_RANGE, .range = found, .is_centered = true};
    }
    return done;
}

// Whether the box of find marks the same matches already.
static bool occurrences_are_shown(const bk_editor *editor) {
    const bk_occurrences *self = &editor->occurrences;
    const bk_find *find = &editor->find;
    BK_ASSERT(self->text_bytes > 0);
    BK_ASSERT(find->text != NULL);
    if (!find->is_revealed || bk_find_is_regex(find)) return false;
    if (self->is_matching_case != bk_find_is_matching_case(find)) return false;
    if (self->is_whole_word != bk_find_is_whole_word(find)) return false;
    if (self->is_matching_case) {
        return self->text_bytes == find->text_bytes &&
               bk_memory_is_equal(self->text, find->text, self->text_bytes);
    }
    return bk_case_is_same_lower((bk_name){.text = self->text, .size = self->text_bytes},
        (bk_name){.text = find->text, .size = find->text_bytes});
}

static bool occurrences_are_blanks(const bk_occurrences *self) {
    BK_ASSERT(self->text_bytes > 0);
    BK_ASSERT(self->text_bytes <= self->bytes_max);
    for (uint32_t at = 0; at < self->text_bytes; at += 1) {
        if (self->text[at] != ' ' && self->text[at] != '\t') return false;
    }
    return true;
}

bk_result bk_occurrences_seek(bk_editor *editor, bk_occurrences_sought *sought) {
    BK_ASSERT(sought != NULL);
    bk_occurrences *self = &editor->occurrences;
    if (self->bytes_max == 0) return BK_LIMIT_REACHED;
    bk_occurrences_check(editor);
    bool has_first = self->has_first;
    if (!self->is_open) {
        occurrences_text text;
        occurrences_text_open(&text, editor);
        bool is_same = true;
        if (editor->cursors.count > 1) {
            const bk_result compared = occurrences_same(
                &text, bk_find_is_matching_case(&editor->find), &is_same);
            if (compared != BK_OK) return compared;
        }
        if (!is_same) return BK_NOTHING_TO_DO;
        const bk_result made = occurrences_make(&text);
        if (made != BK_OK) return made;
        // Nothing has started.
        has_first = self->has_first;
        self->has_first = false;
    }
    BK_ASSERT(self->text_bytes > 0);
    // With an empty selection, the words of the language are marked and not these.
    if (has_first || occurrences_are_blanks(self)) return BK_NOTHING_TO_DO;
    if (occurrences_are_shown(editor)) return BK_NOTHING_TO_DO;
    *sought = (bk_occurrences_sought){.text = {.text = self->text, .size = self->text_bytes},
        .is_whole_word = self->is_whole_word,
        .is_matching_case = self->is_matching_case};
    return BK_OK;
}

bk_done bk_occurrences_do(bk_editor *editor, const bk_do *command) {
    BK_ASSERT(command->kind >= BK_DO_ADD_NEXT_MATCH);
    BK_ASSERT(command->kind <= BK_DO_SELECT_MATCHES);
    if (editor->occurrences.bytes_max == 0) {
        return (bk_done){.result = BK_LIMIT_REACHED, .answer = {.limit = BK_LIMIT_FIND}};
    }
    // The cursors may have followed the edit of another editor since the last call.
    bk_occurrences_check(editor);
    occurrences_text text;
    occurrences_text_open(&text, editor);
    const bk_done done = occurrences_run(&text, command->kind);
    if (editor->occurrences.is_open) occurrences_keep(editor);
    return done;
}
