#include "edit/closing.h"

#include "base/arena.h"
#include "base/assert.h"
#include "base/result.h"
#include "base/sort.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/brackets.h"
#include "edit/brackets_kept.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/moves.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "text/anchors.h"
#include "text/document.h"
#include "text/reader.h"

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CLOSING_LINE 0U // The places of the copies of lines.
#define CLOSING_BEFORE 1U

// `CharacterPairSupport.DEFAULT_AUTOCLOSE_BEFORE_LANGUAGE_DEFINED_QUOTES` and `_BRACKETS`, and
// `USUAL_WORD_SEPARATORS`.
static const uint8_t closing_before_quotes[] = ";:.,=}])> \n\t";
static const uint8_t closing_before_brackets[] = "'\"`;:.,=}])> \n\t";
static const uint8_t closing_separators[] = "`~!@#$%^&*()-=+[{]}\\|;:'\",.<>/?";

#define CLOSING_TEXT(name) ((bk_name){.text = (name), .size = (uint32_t)sizeof(name) - 1U})

// Kinds of pair, for the setting that decides.
#define CLOSING_QUOTE 0U
#define CLOSING_COMMENT 1U
#define CLOSING_BRACKET 2U

bk_closed bk_closed_create(bk_arena *arena, uint32_t count_max) {
    BK_ASSERT(arena != NULL);
    BK_ASSERT(count_max > 0);
    BK_ASSERT(count_max < UINT32_MAX / 2U);
    return (bk_closed){
        .ones = bk_arena_take(arena, sizeof(bk_closed_one) * count_max, alignof(bk_closed_one)),
        .count = 0,
        .count_max = count_max,
        .group_next = 0,
    };
}

// Texts -------------------------------------------------------------------------------------------

static bk_name closing_text(const bk_editor *editor, uint32_t name) {
    BK_ASSERT(editor->languages != NULL);
    BK_ASSERT(name != BK_NAME_NONE);
    return bk_names_at(&editor->languages->names, name);
}

static const bk_language *closing_language(const bk_editor *editor) {
    BK_ASSERT(editor->languages != NULL);
    BK_ASSERT(editor->language < editor->languages->count);
    return &editor->languages->languages[editor->language];
}

static bool closing_starts_with(bk_name text, bk_name start) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(start.text != NULL || start.size == 0);
    if (start.size > text.size) return false;
    for (uint32_t at = 0; at < start.size; at += 1) {
        if (text.text[at] != start.text[at]) return false;
    }
    return true;
}

static bool closing_ends_with(bk_name text, bk_name end) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(end.text != NULL || end.size == 0);
    if (end.size > text.size) return false;
    const bk_name last = {.text = &text.text[text.size - end.size], .size = end.size};
    return closing_starts_with(last, end);
}

static bool closing_has(bk_name text, bk_name part) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(part.text != NULL || part.size == 0);
    if (part.size > text.size) return false;
    for (uint32_t at = 0; at + part.size <= text.size; at += 1) {
        const bk_name rest = {.text = &text.text[at], .size = text.size - at};
        if (closing_starts_with(rest, part)) return true;
    }
    return false;
}

static bool closing_is_same(bk_name one, bk_name other) {
    BK_ASSERT(one.text != NULL || one.size == 0);
    BK_ASSERT(other.text != NULL || other.size == 0);
    return one.size == other.size && closing_starts_with(one, other);
}

// `isQuote`.
static bool closing_is_quote(bk_name typed) {
    BK_ASSERT(typed.text != NULL);
    BK_ASSERT(typed.size > 0);
    return typed.size == 1 &&
           (typed.text[0] == '\'' || typed.text[0] == '"' || typed.text[0] == '`');
}

// A letter that is one unit of UTF-16, as the keys of the maps of pairs are.
static bool closing_is_one_unit(bk_name typed) {
    BK_ASSERT(typed.text != NULL || typed.size == 0);
    if (typed.size == 0 || typed.size > 3U) return false;
    return bk_utf8_letter_bytes(typed.text, typed.size) == typed.size;
}

// The first or the last unit of UTF-16 of a letter.
static uint32_t closing_unit_of(uint32_t point, bool is_last) {
    BK_ASSERT(point <= 0x10FFFFU);
    if (point < 0x10000U) return point;
    const uint32_t rest = point - 0x10000U;
    const uint32_t unit = is_last ? 0xDC00U + (rest & 0x3FFU) : 0xD800U + (rest >> 10U);
    BK_ASSERT(unit >= 0xD800U);
    BK_ASSERT(unit <= 0xDFFFU);
    return unit;
}

// `set.indexOf(unit) !== -1`, for a set written in UTF-8.
static bool closing_set_has(bk_name set, uint32_t unit) {
    BK_ASSERT(set.text != NULL || set.size == 0);
    BK_ASSERT(unit <= 0xFFFFU);
    for (uint32_t at = 0; at < set.size;) {
        const uint32_t bytes = bk_utf8_letter_bytes(&set.text[at], set.size - at);
        if (bytes == 0) return false;
        const uint32_t point = bk_utf8_point(&set.text[at]);
        if (closing_unit_of(point, false) == unit || closing_unit_of(point, true) == unit) {
            return true;
        }
        at += bytes;
    }
    return false;
}

// The letter that starts at a byte of a line, or U+FFFD if it is not valid.
static uint32_t closing_point_at(bk_name line, uint32_t at) {
    BK_ASSERT(line.text != NULL);
    BK_ASSERT(at < line.size);
    const uint32_t bytes = bk_utf8_letter_bytes(&line.text[at], line.size - at);
    return bytes == 0 ? 0xFFFDU : bk_utf8_point(&line.text[at]);
}

// The letter that ends at a byte of a line.
static uint32_t closing_point_before(bk_name line, uint32_t at) {
    BK_ASSERT(at > 0);
    BK_ASSERT(at <= line.size);
    uint32_t start = at - 1U;
    while (start > 0 && at - start < 4U && bk_utf8_is_tail(line.text[start])) start -= 1U;
    return closing_point_at((bk_name){.text = line.text, .size = at}, start);
}

// Some bytes of a line, in one of the places of the copies. Only what is looked at is copied: a
// line where many cursors typed is in thousands of pieces, and each of those cursors asks here.
static bk_name closing_copy(
    bk_editor *editor, const bk_moves *moves, bk_word part, uint32_t line_start, uint32_t place) {
    BK_ASSERT(place <= CLOSING_BEFORE);
    BK_ASSERT(part.start <= part.end);
    BK_ASSERT(part.end - part.start <= editor->line_bytes_max);
    const uint32_t bytes = part.end - part.start;
    uint8_t *to = &editor->lines[(uint64_t)place * editor->line_bytes_max];
    const uint64_t copied = bk_reader_copy(
        moves->reader, (bk_byte){line_start + part.start}, to, bytes);
    BK_ASSERT(copied == bytes);
    return (bk_name){.text = to, .size = bytes};
}

// Which pairs ------------------------------------------------------------------------------------

bool bk_closing_opens_with(const bk_editor *editor, bk_name typed) {
    BK_ASSERT(typed.text != NULL);
    BK_ASSERT(typed.size > 0);
    if (editor->language == BK_INDEX_NONE || !closing_is_one_unit(typed)) return false;
    const bk_language *language = closing_language(editor);
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        const bk_pair *pair = &language->pairs[index];
        if (pair->kind != BK_PAIR_CLOSING) continue;
        if (closing_ends_with(closing_text(editor, pair->open), typed)) return true;
    }
    return false;
}

// Whether a pair opens with the text before a cursor and the letter, and what is before them
// matches its `beforeText`. False if the line is too long.
static bool closing_opens_at(
    bk_editor *editor, const bk_moves *moves, const bk_pair *pair, bk_spot place, bk_name typed) {
    BK_ASSERT(pair->kind == BK_PAIR_CLOSING);
    BK_ASSERT(typed.size > 0);
    const bk_name open = closing_text(editor, pair->open);
    if (bk_moves_line_bytes(moves, place.line) > editor->line_bytes_max) return false;
    const uint32_t before = open.size - typed.size;
    if (before > place.column) return false;
    const uint32_t start = bk_moves_base(moves, place.line);
    const bk_word part = {.start = place.column - before, .end = place.column};
    if (!closing_starts_with(open, closing_copy(editor, moves, part, start, CLOSING_LINE))) {
        return false;
    }
    if (pair->before == 0) return true;
    if ((uint64_t)place.column + typed.size > editor->line_bytes_max) return false;
    const bk_word all = {.start = 0, .end = place.column};
    uint8_t *joined = &editor->lines[(uint64_t)CLOSING_BEFORE * editor->line_bytes_max];
    (void)closing_copy(editor, moves, all, start, CLOSING_BEFORE);
    for (uint32_t at = 0; at < typed.size; at += 1) joined[place.column + at] = typed.text[at];
    const bk_name text = {.text = joined, .size = place.column + typed.size};
    return bk_language_matches(closing_language(editor), &editor->room, pair->before, text);
}

// The bytes after a cursor that `closing_closes_at` may look at: a letter, or a text of a pair.
static uint32_t closing_after(const bk_editor *editor) {
    const bk_language *language = closing_language(editor);
    uint32_t most = BK_UTF8_LETTER_BYTES_MAX;
    BK_ASSERT(language->pairs_count > 0);
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        const bk_pair *pair = &language->pairs[index];
        if (pair->kind != BK_PAIR_CLOSING) continue;
        const uint32_t open = closing_text(editor, pair->open).size;
        const uint32_t close = closing_text(editor, pair->close).size;
        if (open > most) most = open;
        if (close > most) most = close;
    }
    BK_ASSERT(most >= BK_UTF8_LETTER_BYTES_MAX);
    return most;
}

// `_findAutoClosingPairOpen`: of the pairs whose open text ends with the letter and is before every
// cursor, the longest one, and the first of those.
static const bk_pair *closing_find_open(
    bk_editor *editor, const bk_moves *moves, bk_name typed, uint32_t back) {
    BK_ASSERT(closing_is_one_unit(typed));
    BK_ASSERT(editor->cursors.count > 0);
    const bk_language *language = closing_language(editor);
    const bk_pair *found = NULL;
    uint32_t found_units = 0;
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        const bk_pair *pair = &language->pairs[index];
        if (pair->kind != BK_PAIR_CLOSING) continue;
        const bk_name open = closing_text(editor, pair->open);
        if (!closing_ends_with(open, typed)) continue;
        const uint32_t units = bk_name_units(open);
        if (found != NULL && units <= found_units) continue;
        bool is_match = true;
        for (uint32_t cursor = 0; cursor < editor->cursors.count && is_match; cursor += 1) {
            const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[cursor]);
            BK_ASSERT(selection.place.column >= back);
            const bk_spot before = {selection.place.line, selection.place.column - back};
            is_match = closing_opens_at(editor, moves, pair, before, typed);
        }
        if (!is_match) continue;
        found = pair;
        found_units = units;
    }
    return found;
}

// `_findContainedAutoClosingPair`: of the pairs inside this one that close at its end, the one
// with the longest open text.
static const bk_pair *closing_contained(const bk_editor *editor, const bk_pair *pair) {
    BK_ASSERT(pair->kind == BK_PAIR_CLOSING);
    const bk_name open = closing_text(editor, pair->open);
    const bk_name close = closing_text(editor, pair->close);
    if (bk_name_units(open) <= 1U) return NULL;
    const bk_language *language = closing_language(editor);
    const bk_pair *found = NULL;
    uint32_t found_units = 0;
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        const bk_pair *other = &language->pairs[index];
        if (other->kind != BK_PAIR_CLOSING) continue;
        const bk_name other_open = closing_text(editor, other->open);
        const bk_name other_close = closing_text(editor, other->close);
        // `autoClosingPairsCloseByEnd` keeps the empty ones apart.
        if ((other_close.size == 0) != (close.size == 0)) continue;
        if (closing_is_same(other_open, open) || !closing_has(open, other_open)) continue;
        if (!closing_ends_with(close, other_close)) continue;
        const uint32_t units = bk_name_units(other_open);
        if (found != NULL && units <= found_units) continue;
        found = other;
        found_units = units;
    }
    return found;
}

// The kind of a pair, for the settings: quotes by the typed letter, comments by the text that
// opens a block comment.
static uint32_t closing_kind(const bk_editor *editor, const bk_pair *pair, bk_name typed) {
    BK_ASSERT(pair->kind == BK_PAIR_CLOSING);
    BK_ASSERT(typed.size > 0);
    if (closing_is_quote(typed)) return CLOSING_QUOTE;
    const bk_name comment = closing_text(editor, closing_language(editor)->own.comment_open);
    if (comment.size > 0 && closing_has(closing_text(editor, pair->open), comment)) {
        return CLOSING_COMMENT;
    }
    return CLOSING_BRACKET;
}

static bk_auto_close closing_setting(const bk_editor *editor, uint32_t kind) {
    BK_ASSERT(kind <= CLOSING_BRACKET);
    const bk_editor_settings *settings = &editor->settings;
    BK_ASSERT(settings->close_quotes <= BK_CLOSE_NEVER);
    if (kind == CLOSING_QUOTE) return settings->close_quotes;
    return kind == CLOSING_COMMENT ? settings->close_comments : settings->close_brackets;
}

// `shouldAutoCloseBefore`: whether a pair may close before a unit of UTF-16.
static bool closing_may_close_before(
    const bk_editor *editor, bk_auto_close when, uint32_t kind, uint32_t unit) {
    BK_ASSERT(when <= BK_CLOSE_NEVER);
    BK_ASSERT(kind <= CLOSING_BRACKET);
    if (when == BK_CLOSE_ALWAYS) return true;
    if (when == BK_CLOSE_NEVER) return false;
    if (when == BK_CLOSE_BEFORE_WHITESPACE) return unit == ' ' || unit == '\t';
    const bk_own_rules *own = &closing_language(editor)->own;
    bk_name set = kind == CLOSING_QUOTE ? CLOSING_TEXT(closing_before_quotes)
                                        : CLOSING_TEXT(closing_before_brackets);
    if ((own->flags & BK_OWN_CLOSE_BEFORE) != 0) set = closing_text(editor, own->close_before);
    return closing_set_has(set, unit);
}

// `_isBeforeClosingBrace`: the text after the cursor starts with a text that closes a pair, and
// with none that opens one.
static bool closing_is_before_close(const bk_editor *editor, bk_name after) {
    BK_ASSERT(after.size > 0);
    const bk_language *language = closing_language(editor);
    bool is_before_close = false;
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        const bk_pair *pair = &language->pairs[index];
        if (pair->kind != BK_PAIR_CLOSING) continue;
        const bk_name open = closing_text(editor, pair->open);
        const bk_name close = closing_text(editor, pair->close);
        if (open.size > 0 && closing_starts_with(after, open)) return false;
        if (close.size > 0 && closing_starts_with(after, close)) is_before_close = true;
    }
    return is_before_close;
}

// `wordSeparators` of the settings, or the usual ones.
static bk_name closing_separators_of(const bk_editor *editor) {
    const bk_name separators = editor->settings.word_separators;
    BK_ASSERT(separators.text != NULL || separators.size == 0);
    return separators.text == NULL ? CLOSING_TEXT(closing_separators) : separators;
}

// `WordCharacterClass.Regular`: neither a separator nor a space or a tab.
static bool closing_is_word_unit(const bk_editor *editor, uint32_t unit) {
    BK_ASSERT(unit <= 0xFFFFU);
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    if (unit == ' ' || unit == '\t') return false;
    return !closing_set_has(closing_separators_of(editor), unit);
}

// What `getAutoClosingPair` asks of each cursor. False if the pair does not close there.
typedef struct closing_ask {
    const bk_pair *pair;
    bk_name typed;
    uint32_t back;        // The letter is already there, so many bytes before each cursor.
    uint32_t after_bytes; // What is looked at after a cursor, at most.
    bk_name contained;    // The close text of the pair inside, or empty.
    bk_auto_close when;
    uint32_t kind;
    bool is_contained_present; // At every cursor, the close text of the pair inside is after it.
    bk_brackets_last last;     // Of the brackets that nothing opens.
} closing_ask;

// `isOK`: whether a pair closes in a kind of code.
static bool closing_is_ok(const bk_pair *pair, uint32_t kind) {
    BK_ASSERT(kind <= BK_CODE_REGEX);
    BK_ASSERT(pair->kind == BK_PAIR_CLOSING);
    if (kind == BK_CODE_COMMENT) return (pair->not_in & BK_PAIR_NOT_IN_COMMENT) == 0;
    if (kind == BK_CODE_STRING) return (pair->not_in & BK_PAIR_NOT_IN_STRING) == 0;
    if (kind == BK_CODE_REGEX) return (pair->not_in & BK_PAIR_NOT_IN_REGEX) == 0;
    return true;
}

static bool closing_text_has(bk_name text, uint8_t byte) {
    BK_ASSERT(text.text != NULL || text.size == 0);
    BK_ASSERT(byte < 0x80U);
    for (uint32_t at = 0; at < text.size; at += 1) {
        if (text.text[at] == byte) return true;
    }
    return false;
}

// `findNeutralCharacter`: the first of `0-9`, `a-z` and `A-Z` that is in neither text of the
// pair, or 0.
static uint32_t closing_neutral(const bk_editor *editor, const bk_pair *pair) {
    static const uint8_t ranges[3][2] = {{'0', '9'}, {'a', 'z'}, {'A', 'Z'}};
    const bk_name open = closing_text(editor, pair->open);
    const bk_name close = closing_text(editor, pair->close);
    BK_ASSERT(open.size > 0);
    for (uint32_t range = 0; range < 3U; range += 1) {
        for (uint32_t letter = ranges[range][0]; letter <= ranges[range][1]; letter += 1) {
            const uint8_t byte = (uint8_t)letter;
            if (!closing_text_has(open, byte) && !closing_text_has(close, byte)) return letter;
        }
    }
    return 0;
}

// The tokens of `shouldAutoClose`, at the letter before the place where the pair opens, and the
// kind of code that a neutral letter would have there. False also when they are not ready: then
// the editor says what it needs, unless the command goes without tokens.
static bool closing_tokens_allow(bk_editor *editor, const bk_pair *pair, bk_spot before) {
    BK_ASSERT(pair->not_in != 0);
    const bk_token *first = NULL;
    uint32_t count = 0;
    if (!bk_tokens_ask_line(&editor->ask, before.line.at, &first, &count)) return false;
    const uint32_t token = bk_tokens_at(first, count, (int64_t)before.column - 1);
    if (!closing_is_ok(pair, first[token].kind)) return false;
    const uint32_t neutral = closing_neutral(editor, pair);
    if (neutral == 0) return true;
    const bk_tokens_need need = {
        .line = before.line.at, .column = before.column, .letter = neutral};
    uint32_t kind = BK_CODE_PLAIN;
    if (!bk_tokens_ask_inserting(&editor->ask, need, &kind)) return false;
    return closing_is_ok(pair, kind);
}

// Whether the letters around a cursor let the pair close there. Nothing here waits for tokens.
static bool closing_letters_allow(
    bk_editor *editor, const bk_moves *moves, closing_ask *ask, bk_spot place) {
    BK_ASSERT(ask->when != BK_CLOSE_NEVER);
    const uint32_t bytes = bk_moves_line_bytes(moves, place.line);
    if (bytes > editor->line_bytes_max) return false;
    BK_ASSERT(place.column <= bytes);
    BK_ASSERT(place.column >= ask->back);
    // The letter before the pair, the ones of it that are already there, and what is after.
    const uint32_t before = place.column - ask->back;
    const uint32_t rest = bytes - place.column;
    const bk_word part = {
        .start = before < BK_UTF8_LETTER_BYTES_MAX ? 0 : before - BK_UTF8_LETTER_BYTES_MAX,
        .end = place.column + (rest < ask->after_bytes ? rest : ask->after_bytes)};
    const bk_name line = closing_copy(
        editor, moves, part, bk_moves_base(moves, place.line), CLOSING_LINE);
    const uint32_t at = place.column - part.start;
    const bk_name after = {.text = &line.text[at], .size = line.size - at};
    if (!closing_starts_with(after, ask->contained)) ask->is_contained_present = false;
    if (after.size > 0) {
        const uint32_t unit = closing_unit_of(closing_point_at(line, at), false);
        const bool may = closing_may_close_before(editor, ask->when, ask->kind, unit);
        if (!may && !closing_is_before_close(editor, after)) return false;
    }
    const bool is_single = bk_name_units(closing_text(editor, ask->pair->open)) == 1U;
    const bool is_word_quote = ask->typed.text[0] == '\'' || ask->typed.text[0] == '"';
    if (is_single && ask->typed.size == 1 && is_word_quote && ask->when != BK_CLOSE_ALWAYS &&
        before > 0) {
        const uint32_t unit = closing_unit_of(
            closing_point_before(line, before - part.start), true);
        if (closing_is_word_unit(editor, unit)) return false;
    }
    return true;
}

// The same for the kind of code there, and for the brackets around it.
static bool closing_code_allows(
    bk_editor *editor, const bk_moves *moves, closing_ask *ask, bk_spot place) {
    BK_ASSERT(ask->when != BK_CLOSE_NEVER);
    BK_ASSERT(place.column >= ask->back);
    // A letter that is already there leaves the brackets as they are: they are not checked.
    if (ask->kind == CLOSING_BRACKET && ask->when != BK_CLOSE_ALWAYS && ask->back == 0) {
        const uint64_t byte = bk_spot_byte(moves->reader, place);
        bk_brackets *brackets = &editor->brackets;
        const uint32_t open = ask->pair->open;
        bk_brackets_kept_follow(&brackets->kept, editor->document);
        if (bk_brackets_unmatched_after(
                brackets, moves->reader, &editor->ask, open, byte, &ask->last)) {
            return false;
        }
        if (editor->ask.has_need) return false;
    }
    // `isCheapToTokenize`: a line that Monaco would not colour closes no pair. Plain tokens let
    // every pair close, so only a pair kept out of some code reads them.
    if (!bk_tokens_ask_ready(&editor->ask, place.line.at)) return false;
    if (ask->pair->not_in == 0) return true;
    const uint32_t before = place.column - ask->back;
    return closing_tokens_allow(editor, ask->pair, (bk_spot){place.line, before});
}

// Whether the pair closes at every cursor. Monaco goes over them as they were made, and stops at
// the first one where it does not close, so nobody waits for tokens that change nothing: first the
// letters around all of them, then the code of the first cursor, and then the one of the others.
// Those go as they are in the text, so that the tokens of a line are there for the next one in it.
static bool closing_closes(bk_editor *editor, const bk_moves *moves, closing_ask *ask) {
    const bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(cursors->count > 0);
    BK_ASSERT(!editor->ask.has_need);
    bk_cursors_order(&editor->cursors);
    for (uint32_t at = 0; at < cursors->count; at += 1) {
        const bk_selection own = bk_cursor_selection(&cursors->cursors[cursors->order[at]]);
        if (!closing_letters_allow(editor, moves, ask, own.place)) return false;
    }
    const bk_selection primary = bk_cursor_selection(&cursors->cursors[0]);
    if (!closing_code_allows(editor, moves, ask, primary.place)) return false;
    for (uint32_t at = 0; at < cursors->count; at += 1) {
        const uint32_t index = cursors->order[at];
        if (index == 0) continue;
        const bk_selection own = bk_cursor_selection(&cursors->cursors[index]);
        if (!closing_code_allows(editor, moves, ask, own.place)) return false;
    }
    return true;
}

// Whether the editor can remember that it closed a pair at every cursor. If not, it does not close
// it: typing what closes it would write it again.
static bool closing_has_room(const bk_editor *editor) {
    const bk_anchors *anchors = &editor->document->anchors;
    const uint32_t cursors = editor->cursors.count;
    BK_ASSERT(anchors->count_used >= editor->anchors_count);
    const uint32_t others = anchors->count_used - editor->anchors_count;
    const uint32_t each = 5U; // Two of the cursor and three of the pair.
    return cursors <= editor->closed.count_max && cursors <= (anchors->count_max - others) / each;
}

bool bk_closing_pair(
    bk_editor *editor, const bk_moves *moves, bk_name typed, bool is_typed, bk_closing *closing) {
    BK_ASSERT(typed.text != NULL);
    BK_ASSERT(editor->cursors.count > 0);
    if (editor->language == BK_INDEX_NONE || !closing_is_one_unit(typed)) return false;
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        if (!bk_selection_is_empty(&selection)) return false;
    }
    const uint32_t back = is_typed ? typed.size : 0U;
    for (uint32_t index = 0; index < editor->cursors.count && is_typed; index += 1) {
        if (bk_cursor_selection(&editor->cursors.cursors[index]).place.column < back) return false;
    }
    const bk_pair *pair = closing_find_open(editor, moves, typed, back);
    if (pair == NULL) return false;
    closing_ask ask = {.pair = pair,
        .typed = typed,
        .back = back,
        .after_bytes = closing_after(editor),
        .is_contained_present = true};
    ask.kind = closing_kind(editor, pair, typed);
    ask.when = closing_setting(editor, ask.kind);
    if (ask.when == BK_CLOSE_NEVER || !closing_has_room(editor)) return false;
    const bk_pair *contained = closing_contained(editor, pair);
    ask.contained = contained == NULL ? (bk_name){.text = typed.text, .size = 0}
                                      : closing_text(editor, contained->close);
    if (!closing_closes(editor, moves, &ask)) return false;
    const uint32_t close = closing_text(editor, pair->close).size;
    BK_ASSERT(!ask.is_contained_present || ask.contained.size <= close);
    *closing = (bk_closing){
        .pair = pair,
        .close_bytes = ask.is_contained_present ? close - ask.contained.size : close,
    };
    return true;
}

// Typing over and surrounding --------------------------------------------------------------------

// `autoClosingPairsCloseSingleChar`: a pair of one letter on each side closes with it.
static bool closing_closes_with(const bk_editor *editor, bk_name typed) {
    BK_ASSERT(closing_is_one_unit(typed));
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    const bk_language *language = closing_language(editor);
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        const bk_pair *pair = &language->pairs[index];
        if (pair->kind != BK_PAIR_CLOSING) continue;
        const bk_name close = closing_text(editor, pair->close);
        if (bk_name_units(closing_text(editor, pair->open)) != 1U) continue;
        if (bk_name_units(close) == 1U && closing_is_same(close, typed)) return true;
    }
    return false;
}

bool bk_closing_open_of(const bk_editor *editor, bk_name typed, bk_name *open) {
    BK_ASSERT(closing_is_one_unit(typed));
    BK_ASSERT(open != NULL);
    if (editor->language == BK_INDEX_NONE) return false;
    const bk_language *language = closing_language(editor);
    uint32_t count = 0;
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        const bk_pair *pair = &language->pairs[index];
        if (pair->kind != BK_PAIR_CLOSING) continue;
        const bk_name close = closing_text(editor, pair->close);
        const bk_name text = closing_text(editor, pair->open);
        if (bk_name_units(text) != 1U || !closing_is_same(close, typed)) continue;
        *open = text;
        count += 1U;
    }
    return count == 1U;
}

// The letter after a cursor is the typed one, without a backslash before a quote, and it was
// closed by the editor if the setting asks.
static bool closing_overtypes_at(
    const bk_editor *editor, const bk_moves *moves, bk_selection selection, bk_name typed) {
    BK_ASSERT(typed.size > 0);
    if (!bk_selection_is_empty(&selection)) return false;
    const bk_spot place = selection.place;
    const uint32_t bytes = bk_moves_line_bytes(moves, place.line);
    if (typed.size > bytes - place.column) return false;
    const uint64_t byte = bk_spot_byte(moves->reader, place);
    uint8_t around[4] = {0};
    const bool has_before = place.column >= 2U;
    BK_ASSERT(byte <= UINT32_MAX);
    const uint32_t from = (uint32_t)byte - (has_before ? 1U : 0U);
    const uint64_t copied = bk_reader_copy(
        moves->reader, (bk_byte){from}, around, (has_before ? 1U : 0U) + (uint64_t)typed.size);
    BK_ASSERT(copied == (has_before ? 1U : 0U) + (uint64_t)typed.size);
    const uint8_t *after = has_before ? &around[1] : around;
    if (!closing_is_same((bk_name){.text = after, .size = typed.size}, typed)) return false;
    // `column > 2` in Monaco: a backslash at the start of the line does not count.
    if (has_before && around[0] == '\\' && closing_is_quote(typed)) return false;
    if (editor->settings.overtype_closed != BK_CLOSED_AUTO) return true;
    return bk_closed_starts_at(editor, byte);
}

bool bk_closing_overtypes(const bk_editor *editor, const bk_moves *moves, bk_name typed) {
    BK_ASSERT(typed.text != NULL);
    BK_ASSERT(editor->cursors.count > 0);
    if (editor->settings.overtype_closed == BK_CLOSED_NEVER) return false;
    if (editor->language == BK_INDEX_NONE || !closing_is_one_unit(typed)) return false;
    if (!closing_closes_with(editor, typed)) return false;
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        if (!closing_overtypes_at(editor, moves, selection, typed)) return false;
    }
    return true;
}

// Deleting a pair ---------------------------------------------------------------------------------

// The pair of one unit on each side with its open just before `place` and its close just after,
// or NULL. Up to three bytes on each side are enough for one letter of UTF-8.
static const bk_pair *closing_pair_around(
    const bk_editor *editor, const bk_moves *moves, bk_spot place) {
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    const uint32_t bytes = bk_moves_line_bytes(moves, place.line);
    BK_ASSERT(place.column <= bytes);
    if (place.column == 0 || place.column >= bytes) return NULL;
    const uint64_t byte = bk_spot_byte(moves->reader, place);
    BK_ASSERT(byte <= UINT32_MAX);
    const uint32_t before = place.column < 3U ? place.column : 3U;
    const uint32_t after = bytes - place.column < 3U ? bytes - place.column : 3U;
    uint8_t around[6] = {0};
    const uint64_t copied = bk_reader_copy(
        moves->reader, (bk_byte){(uint32_t)byte - before}, around, (uint64_t)before + after);
    BK_ASSERT(copied == (uint64_t)before + after);
    const bk_name left = {.text = around, .size = before};
    const bk_name right = {.text = &around[before], .size = after};
    const bk_language *language = closing_language(editor);
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        const bk_pair *pair = &language->pairs[index];
        if (pair->kind != BK_PAIR_CLOSING) continue;
        const bk_name open = closing_text(editor, pair->open);
        const bk_name close = closing_text(editor, pair->close);
        if (bk_name_units(open) != 1U || bk_name_units(close) != 1U) continue;
        if (closing_ends_with(left, open) && closing_starts_with(right, close)) return pair;
    }
    return NULL;
}

static bool closing_deletes_at(
    const bk_editor *editor, const bk_moves *moves, bk_selection selection) {
    BK_ASSERT(editor->settings.delete_closed != BK_CLOSED_NEVER);
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    if (!bk_selection_is_empty(&selection)) return false;
    const bk_pair *pair = closing_pair_around(editor, moves, selection.place);
    if (pair == NULL) return false;
    const bool is_quote = closing_is_quote(closing_text(editor, pair->open));
    const bk_auto_close when = is_quote ? editor->settings.close_quotes
                                        : editor->settings.close_brackets;
    if (when == BK_CLOSE_NEVER) return false;
    if (editor->settings.delete_closed != BK_CLOSED_AUTO) return true;
    return bk_closed_starts_at(editor, bk_spot_byte(moves->reader, selection.place));
}

// What `isAutoClosingPairDelete` asks before it looks at a selection.
static bool closing_may_delete(const bk_editor *editor) {
    const bk_editor_settings *settings = &editor->settings;
    BK_ASSERT(settings->delete_closed <= BK_CLOSED_NEVER);
    if (editor->language == BK_INDEX_NONE) return false;
    if (settings->close_brackets == BK_CLOSE_NEVER && settings->close_quotes == BK_CLOSE_NEVER) {
        return false;
    }
    return settings->delete_closed != BK_CLOSED_NEVER;
}

bool bk_closing_deletes_one(
    const bk_editor *editor, const bk_moves *moves, bk_selection selection) {
    BK_ASSERT(moves->reader != NULL);
    BK_ASSERT(editor->cursors.count > 0);
    return closing_may_delete(editor) && closing_deletes_at(editor, moves, selection);
}

bool bk_closing_deletes(const bk_editor *editor, const bk_moves *moves) {
    BK_ASSERT(editor->cursors.count > 0);
    if (!closing_may_delete(editor)) return false;
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        if (!closing_deletes_at(editor, moves, selection)) return false;
    }
    return true;
}

bk_selection bk_closing_delete_range(
    const bk_editor *editor, const bk_moves *moves, bk_spot place) {
    const bk_pair *pair = closing_pair_around(editor, moves, place);
    BK_ASSERT(pair != NULL);
    const uint32_t open = closing_text(editor, pair->open).size;
    const uint32_t close = closing_text(editor, pair->close).size;
    BK_ASSERT(open <= place.column);
    const bk_spot start = {place.line, place.column - open};
    const bk_spot end = {place.line, place.column + close};
    return (bk_selection){.anchor = start, .place = end};
}

// Whether a selection has more than spaces and tabs, on any of its lines.
static bool closing_has_text(const bk_moves *moves, bk_selection selection) {
    const uint64_t start = bk_spot_byte(moves->reader, bk_selection_first(&selection));
    const uint64_t end = bk_spot_byte(moves->reader, bk_selection_last(&selection));
    BK_ASSERT(start <= end);
    BK_ASSERT(end <= UINT32_MAX);
    uint8_t piece[64];
    for (uint32_t at = (uint32_t)start; at < (uint32_t)end;) {
        const uint32_t left = (uint32_t)end - at;
        const uint32_t bytes = left < (uint32_t)sizeof(piece) ? left : (uint32_t)sizeof(piece);
        const uint64_t copied = bk_reader_copy(moves->reader, (bk_byte){at}, piece, bytes);
        BK_ASSERT(copied == bytes);
        for (uint32_t index = 0; index < bytes; index += 1) {
            const uint8_t byte = piece[index];
            if (byte != ' ' && byte != '\t' && byte != '\n' && byte != '\r') return true;
        }
        at += bytes;
    }
    return false;
}

uint32_t bk_closing_surround_close(const bk_editor *editor, bk_name typed) {
    BK_ASSERT(typed.text != NULL);
    BK_ASSERT(editor->settings.surround <= BK_SURROUND_NEVER);
    if (editor->language == BK_INDEX_NONE) return BK_NAME_NONE;
    const bool is_quote = closing_is_quote(typed);
    const bk_auto_surround surround = editor->settings.surround;
    if (surround == BK_SURROUND_NEVER) return BK_NAME_NONE;
    if (surround == (is_quote ? BK_SURROUND_BRACKETS : BK_SURROUND_QUOTES)) return BK_NAME_NONE;
    const bk_language *language = closing_language(editor);
    uint32_t close = BK_NAME_NONE; // The last pair with that text says, as in an object.
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        const bk_pair *pair = &language->pairs[index];
        if (pair->kind != BK_PAIR_SURROUNDING) continue;
        if (closing_is_same(closing_text(editor, pair->open), typed)) close = pair->close;
    }
    return close;
}

uint32_t bk_closing_surround(const bk_editor *editor, const bk_moves *moves, bk_name typed) {
    BK_ASSERT(typed.text != NULL);
    BK_ASSERT(editor->cursors.count > 0);
    const bool is_quote = closing_is_quote(typed);
    const uint32_t close = bk_closing_surround_close(editor, typed);
    if (close == BK_NAME_NONE) return BK_NAME_NONE;
    for (uint32_t index = 0; index < editor->cursors.count; index += 1) {
        const bk_selection selection = bk_cursor_selection(&editor->cursors.cursors[index]);
        if (bk_selection_is_empty(&selection) || !closing_has_text(moves, selection)) {
            return BK_NAME_NONE;
        }
        const bk_spot first = bk_selection_first(&selection);
        const bk_spot last = bk_selection_last(&selection);
        const bool is_one = first.line.at == last.line.at && last.column == first.column + 1U;
        if (!is_quote || !is_one) continue;
        uint8_t selected = 0;
        const uint64_t byte = bk_spot_byte(moves->reader, first);
        BK_ASSERT(byte <= UINT32_MAX);
        (void)bk_reader_copy(moves->reader, (bk_byte){(uint32_t)byte}, &selected, 1);
        if (closing_is_quote((bk_name){.text = &selected, .size = 1})) return BK_NAME_NONE;
    }
    return close;
}

// What the editor closed -------------------------------------------------------------------------

typedef struct closing_range {
    uint64_t start;
    uint64_t end;
} closing_range;

// A range as Monaco has it after edits: its end is never before its start.
static closing_range closing_range_of(const bk_editor *editor, bk_anchor start, bk_anchor end) {
    const uint64_t from = bk_anchor_place(editor->document, start).at;
    const uint64_t to = bk_anchor_place(editor->document, end).at;
    BK_ASSERT(from <= UINT32_MAX);
    BK_ASSERT(to <= UINT32_MAX);
    return (closing_range){.start = from, .end = to < from ? from : to};
}

static void closing_remove(bk_editor *editor, const bk_closed_one *one) {
    BK_ASSERT(one != NULL);
    BK_ASSERT(editor->document != NULL);
    bk_anchor_remove(editor->document, one->end);
    bk_anchor_remove(editor->document, one->character);
    bk_anchor_remove(editor->document, one->enclosing);
}

// Removes the ones from `from` to `to`, and the ones after them move back.
static void closing_drop(bk_editor *editor, uint32_t from, uint32_t to) {
    bk_closed *closed = &editor->closed;
    BK_ASSERT(from <= to);
    BK_ASSERT(to <= closed->count);
    // The last one that goes is the first one that comes again, so the next group is in order too.
    for (uint32_t left = to; left > from; left -= 1)
        closing_remove(editor, &closed->ones[left - 1U]);
    const uint32_t gone = to - from;
    for (uint32_t index = to; index < closed->count; index += 1) {
        closed->ones[index - gone] = closed->ones[index];
    }
    closed->count -= gone;
}

// The end of the group that starts at `from`.
static uint32_t closing_group_end(const bk_closed *closed, uint32_t from) {
    BK_ASSERT(from < closed->count);
    // The numbers of the groups only go up. Most groups have one, or are the last one.
    const uint32_t group = closed->ones[from].group;
    if (closed->ones[closed->count - 1U].group == group) return closed->count;
    uint32_t low = from; // One of the group, and `high` is not.
    uint32_t high = closed->count - 1U;
    if (closed->ones[from + 1U].group != group) high = from + 1U;
    while (high - low > 1U) {
        const uint32_t middle = low + ((high - low) / 2U);
        if (closed->ones[middle].group == group) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return high;
}

void bk_closed_clear(bk_editor *editor) {
    BK_ASSERT(editor->closed.count <= editor->closed.count_max);
    BK_ASSERT(editor->document != NULL);
    closing_drop(editor, 0, editor->closed.count);
}

// Where the pairs of a new group end, and how many bytes each one opens with.
typedef struct closing_new {
    bk_spot *ends;
    uint32_t *opens;
    uint32_t count;
} closing_new;

static bool closing_is_after(const void *context, uint32_t one, uint32_t other) {
    const closing_new *pairs = context;
    BK_ASSERT(one < pairs->count);
    BK_ASSERT(other < pairs->count);
    bk_spot a = pairs->ends[one];
    bk_spot b = pairs->ends[other];
    if (a.line.at == b.line.at) {
        a.column -= pairs->opens[one];
        b.column -= pairs->opens[other];
    }
    const int32_t order = bk_spot_compare(a, b);
    return order != 0 ? order > 0 : bk_spot_compare(pairs->ends[one], pairs->ends[other]) > 0;
}

static void closing_swap(void *context, uint32_t one, uint32_t other) {
    const closing_new *pairs = context;
    BK_ASSERT(one < pairs->count);
    BK_ASSERT(other < pairs->count);
    const bk_spot end = pairs->ends[one];
    pairs->ends[one] = pairs->ends[other];
    pairs->ends[other] = end;
    const uint32_t open = pairs->opens[one];
    pairs->opens[one] = pairs->opens[other];
    pairs->opens[other] = open;
}

// Three anchors, or none if the document has no room.
static bool closing_add_one(bk_editor *editor, const bk_reader *reader, bk_spot end,
    uint32_t open_bytes, uint32_t close_bytes, bk_closed_one *one) {
    BK_ASSERT(end.column >= open_bytes + close_bytes);
    BK_ASSERT(open_bytes > 0);
    const uint64_t byte = bk_spot_byte(reader, end);
    bk_anchor anchors[3];
    const uint64_t places[3] = {byte - open_bytes - close_bytes, byte - close_bytes, byte};
    for (uint32_t index = 0; index < 3U; index += 1) {
        const bk_side side = index == 2U ? BK_SIDE_BEFORE : BK_SIDE_AFTER;
        if (bk_anchor_add(editor->document, places[index], side, &anchors[index]) == BK_OK)
            continue;
        for (uint32_t added = 0; added < index; added += 1) {
            bk_anchor_remove(editor->document, anchors[added]);
        }
        return false;
    }
    one->enclosing = anchors[0];
    one->character = anchors[1];
    one->end = anchors[2];
    return true;
}

void bk_closed_add(bk_editor *editor, const bk_reader *reader, bk_spot *ends, uint32_t count,
    uint32_t *opens, uint32_t close_bytes) {
    bk_closed *closed = &editor->closed;
    BK_ASSERT(count > 0);
    BK_ASSERT(closed->count <= closed->count_max);
    if (count > closed->count_max) return;
    while (closed->count + count > closed->count_max) {
        closing_drop(editor, 0, closing_group_end(closed, 0));
    }
    // The new group goes from the first range to the last, as `isValid` sorts them, and its anchors
    // are taken in that order. The cursors may be in any other one, as after a selection of columns
    // that goes up.
    closing_new pairs = {.ends = ends, .opens = opens, .count = count};
    const bk_sort_by by = {.is_after = closing_is_after, .swap = closing_swap, .context = &pairs};
    bk_sort(&by, count);
    const uint32_t from = closed->count;
    const uint32_t group = closed->group_next;
    closed->group_next += 1;
    for (uint32_t index = 0; index < count; index += 1) {
        bk_closed_one *one = &closed->ones[closed->count];
        if (!closing_add_one(editor, reader, ends[index], opens[index], close_bytes, one)) {
            closing_drop(editor, from, closed->count);
            return;
        }
        one->group = group;
        closed->count += 1;
    }
}

// `AutoClosedAction.isValid`: each selection, from the first to the last, is inside the range of
// the pair with the same number, and no range has more than a line.
static bool closing_is_valid(
    bk_editor *editor, const bk_reader *reader, uint32_t from, uint32_t to) {
    const bk_cursors *cursors = &editor->cursors;
    BK_ASSERT(from < to);
    BK_ASSERT(to <= editor->closed.count);
    for (uint32_t index = from; index < to; index += 1) {
        const bk_closed_one *one = &editor->closed.ones[index];
        const closing_range range = closing_range_of(editor, one->enclosing, one->end);
        const bk_spot start = bk_spot_at(reader, range.start);
        if (bk_spot_at(reader, range.end).line.at != start.line.at) return false;
    }
    if (cursors->count > to - from) return false;
    for (uint32_t index = 0; index < cursors->count; index += 1) {
        const bk_selection selection = bk_cursor_selection(
            &cursors->cursors[cursors->order[index]]);
        const bk_closed_one *one = &editor->closed.ones[from + index];
        const closing_range range = closing_range_of(editor, one->enclosing, one->end);
        const uint64_t first = bk_spot_byte(reader, bk_selection_first(&selection));
        const uint64_t last = bk_spot_byte(reader, bk_selection_last(&selection));
        if (first <= range.start || last >= range.end) return false;
    }
    return true;
}

void bk_closed_check(bk_editor *editor) {
    bk_closed *closed = &editor->closed;
    BK_ASSERT(closed->count <= closed->count_max);
    BK_ASSERT(editor->cursors.count > 0);
    if (closed->count == 0) return;
    const bk_reader reader = bk_document_reader(editor->document);
    bk_cursors_order(&editor->cursors);
    uint32_t from = 0;
    while (from < closed->count) {
        const uint32_t to = closing_group_end(closed, from);
        const bool is_new = closed->is_last_new && to == closed->count;
        if (is_new || closing_is_valid(editor, &reader, from, to)) {
            from = to;
        } else {
            closing_drop(editor, from, to);
        }
    }
    closed->is_last_new = false;
}

bool bk_closed_starts_at(const bk_editor *editor, uint64_t byte) {
    const bk_closed *closed = &editor->closed;
    BK_ASSERT(closed->count <= closed->count_max);
    BK_ASSERT(byte <= UINT32_MAX);
    for (uint32_t from = 0; from < closed->count;) {
        const uint32_t to = closing_group_end(closed, from);
        // The pairs of a group do not overlap, and their anchors stay in the order of the text.
        uint32_t low = from; // The first one that does not start before the byte.
        uint32_t high = to;
        while (low < high) {
            const uint32_t middle = low + ((high - low) / 2U);
            const bk_anchor character = closed->ones[middle].character;
            if (bk_anchor_place(editor->document, character).at < byte) {
                low = middle + 1U;
            } else {
                high = middle;
            }
        }
        BK_ASSERT(low <= to);
        if (low < to && bk_anchor_place(editor->document, closed->ones[low].character).at == byte) {
            return true;
        }
        from = to;
    }
    return false;
}
