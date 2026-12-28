#include "edit/indent.h"

#include "base/assert.h"
#include "base/bytes.h"
#include "base/result.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/brackets.h"
#include "edit/colours.h"
#include "edit/columns.h"
#include "edit/cursor.h"
#include "edit/cursors.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/moves.h"
#include "edit/spots.h"
#include "edit/tokens.h"
#include "rules/bracket_kinds.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/document.h"
#include "text/letters.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define INDENT_PREVIOUS 0U // The places of the copies of lines.
#define INDENT_START 1U
#define INDENT_END 2U
#define LINES_AGAIN_MAX 128U // Each one of `line_bytes_max`: some tens of milliseconds.

// Whitespace, by how wide it is: with a stop every `tab_size`, as `visibleColumnFromColumn` counts
// it, and with a stop every `indent_size`, as `normalizeIndentation` does. The rest says whether it
// is written as `normalizeIndentation` writes it, so that it can be compared as Monaco compares
// strings.
typedef struct indent_space {
    uint32_t shown;
    uint32_t indent;
    uint32_t tabs;
    uint32_t trailing; // Spaces after the last tab.
    uint32_t spaces;   // All of them, as `getSpaceCnt` counts them with the tabs.
    bool is_mixed;     // A tab after a space.
} indent_space;

// What `getInheritIndentForLine` answers.
typedef struct indent_inherit {
    bool has_one;
    bool is_more; // `IndentAction.Indent`.
    indent_space space;
    uint32_t line; // The line that it comes from, or `BK_INDEX_NONE`.
} indent_inherit;

uint32_t bk_indent_text(const bk_editor_settings *settings, uint32_t width, uint8_t *to) {
    BK_ASSERT(settings->indent_size > 0);
    BK_ASSERT(settings->tab_size > 0);
    uint32_t tabs = 0;
    uint32_t spaces = width;
    if (!settings->is_inserting_spaces) {
        tabs = width / settings->indent_size;
        spaces = width % settings->indent_size;
    }
    if (to != NULL) {
        for (uint32_t at = 0; at < tabs; at += 1) to[at] = '\t';
        for (uint32_t at = 0; at < spaces; at += 1) to[tabs + at] = ' ';
    }
    BK_ASSERT(tabs + spaces <= width);
    return tabs + spaces;
}

static indent_space indent_space_add(
    const bk_editor_settings *settings, indent_space space, uint32_t point) {
    BK_ASSERT(point == ' ' || point == '\t');
    BK_ASSERT(settings->indent_size > 0);
    indent_space added = space;
    if (point == ' ') {
        added.shown += 1;
        added.indent += 1;
        added.trailing += 1;
        added.spaces += 1;
    } else {
        added.shown = bk_columns_tab_after(space.shown, settings->tab_size);
        added.indent = bk_columns_tab_after(
            space.indent, settings->is_indent_shown ? settings->tab_size : settings->indent_size);
        added.tabs += 1;
        added.trailing = 0;
        added.is_mixed = space.is_mixed || space.trailing > 0;
    }
    return added;
}

// Whether whitespace is the text that `normalizeIndentation` writes for so many columns.
static bool indent_is_written_as(
    const bk_editor_settings *settings, indent_space space, uint32_t width) {
    BK_ASSERT(settings->indent_size > 0);
    BK_ASSERT(space.trailing <= space.indent);
    const bool is_normal = settings->is_inserting_spaces
                               ? space.tabs == 0
                               : !space.is_mixed && space.trailing < settings->indent_size;
    return is_normal && space.indent == width;
}

// The line of the text that line `line` of the view of the editor reads.
static bk_line indent_source(const bk_editor *editor, bk_line line) {
    const bk_indent_view *view = editor->indent_view;
    if (view == NULL) return line;
    BK_ASSERT(view->shifted_first > 0 || view->shifted_first > view->shifted_last);
    if (line.at == view->line) return (bk_line){view->source};
    if (line.at >= view->shifted_first && line.at <= view->shifted_last)
        return (bk_line){line.at - 1U};
    return line;
}

// Whether the view gives line `line` a text of its own.
static bool indent_is_given(const bk_editor *editor, bk_line line) {
    const bk_indent_view *view = editor->indent_view;
    BK_ASSERT(view == NULL || view->text.text != NULL || view->text.size == 0);
    return view != NULL && view->has_text && line.at == view->line;
}

// The spaces and tabs at the start of a line.
static uint32_t indent_blank(const bk_editor *editor, const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->reader != NULL);
    if (indent_is_given(editor, line)) return bk_name_blanks(editor->indent_view->text);
    const bk_line source = indent_source(editor, line);
    const uint32_t first = bk_moves_first_text(moves, source);
    const uint32_t blank = first == UINT32_MAX ? bk_moves_line_bytes(moves, source) : first;
    BK_ASSERT(blank <= bk_moves_line_bytes(moves, source));
    return blank;
}

// The first `bytes` of a line, which are spaces and tabs.
static indent_space indent_space_of(
    const bk_editor *editor, const bk_moves *moves, bk_line line, uint32_t bytes) {
    BK_ASSERT(bytes <= indent_blank(editor, moves, line));
    if (indent_is_given(editor, line)) {
        indent_space given = {.shown = 0};
        const bk_name text = editor->indent_view->text;
        for (uint32_t at = 0; at < bytes; at += 1) {
            given = indent_space_add(&editor->settings, given, text.text[at]);
        }
        return given;
    }
    line = indent_source(editor, line);
    const bk_byte start = {bk_line_start(moves->reader, line).of[BK_SUM_BYTES]};
    bk_letters letters = bk_letters_open(moves->reader, start);
    indent_space space = {.shown = 0};
    for (uint32_t at = 0; at < bytes; at += 1) {
        uint32_t point = 0;
        const bool has_letter = bk_letters_next(&letters, &point);
        BK_ASSERT(has_letter);
        space = indent_space_add(&editor->settings, space, point);
    }
    return space;
}

// `ShiftCommand.shiftIndent` and `unshiftIndent`, by one: all spaces, or all tabs.
static indent_space indent_shift(
    const bk_editor_settings *settings, indent_space space, bool is_less) {
    BK_ASSERT(settings->tab_size > 0);
    BK_ASSERT(settings->indent_size > 0);
    if (settings->is_inserting_spaces) {
        const uint32_t size = settings->indent_size;
        const uint32_t stop = is_less ? bk_columns_tab_before(space.shown, size)
                                      : bk_columns_tab_after(space.shown, size);
        return (indent_space){.shown = stop, .indent = stop, .trailing = stop, .spaces = stop};
    }
    const uint32_t size = settings->tab_size;
    const uint32_t stop = is_less ? bk_columns_tab_before(space.shown, size)
                                  : bk_columns_tab_after(space.shown, size);
    const uint32_t tabs = stop / size;
    return (indent_space){.shown = stop, .indent = tabs * settings->indent_size, .tabs = tabs};
}

// `normalizeIndentation` of whitespace, maybe a tab, and a text: how wide the whitespace at its
// start is, and what follows it.
static uint32_t indent_normalize(const bk_editor_settings *settings, indent_space space,
    bool has_tab, bk_name append, bk_name *rest) {
    BK_ASSERT(append.text != NULL || append.size == 0);
    BK_ASSERT(settings->indent_size > 0);
    indent_space width = space;
    if (has_tab) width.indent = bk_columns_tab_after(width.indent, settings->indent_size);
    uint32_t at = 0;
    while (at < append.size && (append.text[at] == ' ' || append.text[at] == '\t')) {
        width = indent_space_add(settings, width, append.text[at]);
        at += 1;
    }
    *rest = (bk_name){.text = append.size == 0 ? NULL : &append.text[at], .size = append.size - at};
    return width.indent;
}

// A copy of a line in one of the three places for them. False if it is too long.
static bool indent_line(
    bk_editor *editor, const bk_moves *moves, bk_line line, uint32_t place, bk_name *copy) {
    BK_ASSERT(place <= INDENT_END);
    BK_ASSERT(line.at < bk_line_count(moves->reader));
    uint8_t *to = &editor->lines[(uint64_t)place * editor->line_bytes_max];
    if (indent_is_given(editor, line)) {
        const bk_name text = editor->indent_view->text;
        if (text.size > editor->line_bytes_max) return false;
        for (uint32_t at = 0; at < text.size; at += 1) to[at] = text.text[at];
        *copy = (bk_name){.text = to, .size = text.size};
        return true;
    }
    line = indent_source(editor, line);
    const uint32_t bytes = bk_moves_line_bytes(moves, line);
    if (bytes > editor->line_bytes_max) return false;
    const bk_byte start = {bk_line_start(moves->reader, line).of[BK_SUM_BYTES]};
    const uint64_t copied = bk_reader_copy(moves->reader, start, to, bytes);
    BK_ASSERT(copied == bytes);
    *copy = (bk_name){.text = to, .size = bytes};
    return true;
}

// `\b` between `at - 1` and `at` of a text.
static bool indent_is_boundary(bk_name text, uint32_t at) {
    BK_ASSERT(at <= text.size);
    BK_ASSERT(text.text != NULL);
    const bool is_word_before = at > 0 && bk_byte_is_word(text.text[at - 1U]);
    const bool is_word_after = at < text.size && bk_byte_is_word(text.text[at]);
    return is_word_before != is_word_after;
}

// Whether a text of a bracket is at `at` of a piece, as an alternative of `createBracketOrRegExp`
// matches it: without looking at capitals, and between word boundaries if it is all words.
static bool indent_is_bracket_at(bk_name piece, uint32_t at, bk_name bracket) {
    BK_ASSERT(at < piece.size);
    BK_ASSERT(bracket.size > 0);
    if (bracket.size > piece.size - at) return false;
    const bk_name there = {.text = &piece.text[at], .size = bracket.size};
    if (!bk_brackets_is_same_text(there, bracket)) return false;
    bool is_word = true;
    for (uint32_t index = 0; index < bracket.size; index += 1) {
        const uint8_t byte = bracket.text[index];
        is_word = is_word && (byte == ' ' || bk_byte_is_word(byte));
    }
    if (!is_word) return true;
    return indent_is_boundary(piece, at) && indent_is_boundary(piece, at + bracket.size);
}

// The bytes that may start a bracket of a language, so that most of a line costs one look.
typedef struct indent_firsts {
    uint64_t bits[4];
} indent_firsts;

static void indent_firsts_add(indent_firsts *firsts, uint8_t byte) {
    BK_ASSERT(firsts != NULL);
    firsts->bits[byte / 64U] |= UINT64_C(1) << (byte % 64U);
    BK_ASSERT(firsts->bits[byte / 64U] != 0);
}

static bool indent_firsts_has(const indent_firsts *firsts, uint8_t byte) {
    BK_ASSERT(firsts != NULL);
    return (firsts->bits[byte / 64U] >> (byte % 64U) & 1U) != 0;
}

// Of the pairs that `indent_bracket_at` looks at. Others start with a space, as ` */`.
static indent_firsts indent_firsts_of(const bk_editor *editor, const bk_language *language) {
    indent_firsts firsts = {.bits = {0}};
    BK_ASSERT(language->pairs != NULL || language->pairs_count == 0);
    for (uint32_t index = 0; index < 2U * language->pairs_count; index += 1) {
        const bk_pair *pair = &language->pairs[index / 2U];
        if (pair->kind != BK_PAIR_BRACKET && pair->kind != BK_PAIR_COLORED) continue;
        const bk_name text = bk_names_at(
            &editor->languages->names, index % 2U == 0 ? pair->open : pair->close);
        if (text.size == 0) continue;
        const uint8_t small = bk_byte_lower(text.text[0]);
        const bool is_letter = small >= 'a' && small <= 'z';
        indent_firsts_add(&firsts, small);
        if (is_letter) indent_firsts_add(&firsts, small - ('a' - 'A'));
    }
    return firsts;
}

// The size of the bracket at `at` of a piece, as the first alternative of `getBracketRegExp`
// that is there: the texts that open, of `brackets` and then of `colorizedBracketPairs`, and then
// those that close. 0 if there is none.
static uint32_t indent_bracket_at(
    const bk_editor *editor, const bk_language *language, bk_name piece, uint32_t at) {
    BK_ASSERT(at < piece.size);
    BK_ASSERT(language->pairs != NULL || language->pairs_count == 0);
    static const uint32_t kinds[2] = {BK_PAIR_BRACKET, BK_PAIR_COLORED};
    for (uint32_t turn = 0; turn < 4U; turn += 1) {
        const bool is_close = turn >= 2U;
        for (uint32_t index = 0; index < language->pairs_count; index += 1) {
            const bk_pair *pair = &language->pairs[index];
            if (pair->kind != kinds[turn % 2U]) continue;
            const bk_name open = bk_names_at(&editor->languages->names, pair->open);
            const bk_name close = bk_names_at(&editor->languages->names, pair->close);
            if (open.size == 0 || close.size == 0) continue; // `filterValidBrackets`.
            const bk_name text = is_close ? close : open;
            if (indent_is_bracket_at(piece, at, text)) return text.size;
        }
    }
    return 0;
}

// Takes the brackets out of a piece of a copy, which ends up at `write`: the new end.
static uint32_t indent_strip(const bk_editor *editor, const bk_language *language, uint8_t *to,
    uint32_t start, uint32_t end, uint32_t write) {
    BK_ASSERT(write <= start);
    BK_ASSERT(start <= end);
    // What is written is never after what is read: a byte before `at` is the one read.
    const bk_name piece = {.text = &to[start], .size = end - start};
    const indent_firsts firsts = indent_firsts_of(editor, language);
    uint32_t at = 0;
    while (at < piece.size) {
        const bool may_start = indent_firsts_has(&firsts, piece.text[at]);
        const uint32_t bracket = may_start ? indent_bracket_at(editor, language, piece, at) : 0;
        if (bracket > 0) {
            at += bracket;
            continue;
        }
        to[write] = piece.text[at];
        write += 1;
        at += 1;
    }
    BK_ASSERT(write <= end);
    return write;
}

// Whether a copy has a bracket of a language anywhere.
static bool indent_has_bracket_of(
    const bk_editor *editor, const bk_language *language, bk_name copy) {
    BK_ASSERT(copy.text != NULL || copy.size == 0);
    const indent_firsts firsts = indent_firsts_of(editor, language);
    for (uint32_t at = 0; at < copy.size; at += 1) {
        if (!indent_firsts_has(&firsts, copy.text[at])) continue;
        if (indent_bracket_at(editor, language, copy, at) > 0) return true;
    }
    return false;
}

// The same, of any language that the line may be of: without one, no token can change it.
static bool indent_has_bracket(const bk_editor *editor, bk_name copy) {
    const bk_languages *languages = editor->languages;
    BK_ASSERT(editor->language < languages->count);
    const bk_language *own = &languages->languages[editor->language];
    if (indent_has_bracket_of(editor, own, copy)) return true;
    // The app may give a line any language.
    if (!own->has_others && editor->tokens.source != BK_TOKENS_GIVEN) return false;
    for (uint32_t index = 0; index < languages->count; index += 1) {
        const bk_language *language = &languages->languages[index];
        if (language != own && indent_has_bracket_of(editor, language, copy)) return true;
    }
    return false;
}

// A line that the view gives a text of its own: the tokens of the virtual model of Monaco are the
// ones of the line that it comes from, and the rules read the text of those. The copy gets it.
// False if it is too long.
static bool indent_given_source(
    const bk_editor *editor, bk_line line, uint32_t from, bk_name *copy) {
    BK_ASSERT(from == 0); // The view is only for whole lines.
    BK_ASSERT(copy->text >= editor->lines);
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_moves moves = {.reader = &reader, .tab_size = editor->settings.tab_size};
    const bk_line source = indent_source(editor, line);
    const uint32_t bytes = bk_moves_line_bytes(&moves, source);
    if (bytes > editor->line_bytes_max) return false;
    const bk_byte start = {bk_line_start(&reader, source).of[BK_SUM_BYTES]};
    uint8_t *to = &editor->lines[copy->text - editor->lines];
    const uint64_t copied = bk_reader_copy(&reader, start, to, bytes);
    BK_ASSERT(copied == bytes);
    copy->size = bytes;
    return true;
}

bool bk_indent_process(bk_editor *editor, bk_line line, uint32_t from, bk_name *copy) {
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    BK_ASSERT(copy->text >= editor->lines);
    BK_ASSERT(copy->text + copy->size <= editor->lines + (3ULL * editor->line_bytes_max));
    if (indent_is_given(editor, line) && !indent_given_source(editor, line, from, copy))
        return false;
    if (!indent_has_bracket(editor, *copy)) return true;
    const bk_token *tokens = NULL;
    uint32_t count = 0;
    if (!bk_tokens_ask_line(&editor->ask, indent_source(editor, line).at, &tokens, &count)) {
        return editor->ask.is_without_tokens;
    }
    uint8_t *to = &editor->lines[copy->text - editor->lines];
    const uint32_t first = bk_tokens_at(tokens, count, from);
    const uint32_t language = bk_token_language(&tokens[first], editor->language);
    if (language == BK_INDEX_NONE) return true; // It has no brackets.
    BK_ASSERT(language < editor->languages->count);
    const bk_language *about = &editor->languages->languages[language];
    uint32_t write = 0;
    for (uint32_t index = first; index < count; index += 1) {
        const uint32_t start = tokens[index].start > from ? tokens[index].start - from : 0;
        if (start >= copy->size) break;
        uint32_t end = copy->size;
        if (index + 1U < count && tokens[index + 1U].start - from < end) {
            end = tokens[index + 1U].start - from;
        }
        const uint32_t kind = tokens[index].kind;
        if (kind == BK_CODE_STRING || kind == BK_CODE_COMMENT || kind == BK_CODE_REGEX) {
            write = indent_strip(editor, about, to, start, end, write);
            continue;
        }
        if (write == start) { // Nothing went out yet, as in most lines.
            write = end;
            continue;
        }
        for (uint32_t at = start; at < end; at += 1) {
            to[write] = to[at];
            write += 1;
        }
    }
    copy->size = write;
    return true;
}

// The rest of `_enter` once the language said what to do, as `getEnterAction` builds it. Only
// Enter takes a level away for `IndentAction.Outdent`: `is_enter`.
static void indent_by_action(const bk_editor *editor, const bk_moves *moves, bk_spot first,
    const bk_enter *enter, bool is_enter, bk_indent_plan *plan) {
    BK_ASSERT(editor->languages != NULL);
    BK_ASSERT(enter->action <= BK_INDENT_LESS);
    const bk_editor_settings *settings = &editor->settings;
    const bk_name append = bk_names_at(&editor->languages->names, enter->append);
    const bool is_more = enter->action == BK_INDENT_MORE;
    const bool has_tab = is_more || (append.size == 0 && enter->action == BK_INDENT_BLOCK);
    const uint32_t blank = indent_blank(editor, moves, first.line);
    uint32_t bytes = blank < first.column ? blank : first.column;
    bytes -= enter->remove < bytes ? enter->remove : bytes;
    indent_space space = indent_space_of(editor, moves, first.line, bytes);
    if (is_enter && enter->action == BK_INDENT_LESS) space = indent_shift(settings, space, true);
    plan->width = indent_normalize(settings, space, has_tab, append, &plan->rest);
    if (enter->action != BK_INDENT_BLOCK) return;
    const bk_name nothing = {.text = NULL, .size = 0};
    bk_name none;
    plan->second = indent_normalize(settings, space, false, nothing, &none);
    const uint32_t middle = bk_indent_text(settings, plan->width, NULL) + plan->rest.size;
    const uint32_t last = bk_indent_text(settings, plan->second, NULL);
    BK_ASSERT(middle <= INT32_MAX);
    plan->after = BK_AFTER_MOVED;
    plan->lines = -1;
    plan->bytes = (int32_t)middle - (int32_t)last;
}

// The language of a place, and the part of its line that is of it: `createScopedLineTokens`.
typedef struct indent_scope {
    uint32_t language; // Or `BK_INDEX_NONE` for one that has no rules.
    uint32_t start;
    uint32_t end;
    bool is_apart; // `isLanguageDifferentFromLineStart`.
} indent_scope;

static uint32_t indent_token_language(const bk_editor *editor, const bk_token *token) {
    BK_ASSERT(editor->language < editor->languages->count);
    const uint32_t language = bk_token_language(token, editor->language);
    BK_ASSERT(language == BK_INDEX_NONE || language < editor->languages->count);
    return language;
}

// A language with no other inside does not ask for the tokens, and neither does one that is alone.
// False if they are not ready, as
// `bk_indent_process`. The line is the one of the text, also while the editor has a view: Monaco
// asks its model for the languages.
static bool indent_scope_at(bk_editor *editor, bk_spot place, uint32_t bytes, indent_scope *scope) {
    BK_ASSERT(editor->language < editor->languages->count);
    BK_ASSERT(place.column <= bytes);
    *scope = (indent_scope){.language = editor->language, .end = bytes};
    const bk_language *own = &editor->languages->languages[editor->language];
    const bool may_have_others = own->has_others || editor->tokens.source == BK_TOKENS_GIVEN;
    if (!may_have_others || editor->languages->count == 1U) return true;
    const bk_token *tokens = NULL;
    uint32_t count = 0;
    if (!bk_tokens_ask_line(&editor->ask, place.line.at, &tokens, &count)) {
        return editor->ask.is_without_tokens;
    }
    uint32_t first = bk_tokens_at(tokens, count, place.column);
    uint32_t last = first;
    scope->language = indent_token_language(editor, &tokens[first]);
    while (first > 0 && indent_token_language(editor, &tokens[first - 1U]) == scope->language) {
        first -= 1;
    }
    while (
        last + 1U < count && indent_token_language(editor, &tokens[last + 1U]) == scope->language) {
        last += 1;
    }
    if (first > 0) scope->start = tokens[first].start;
    if (last + 1U < count && tokens[last + 1U].start < bytes) scope->end = tokens[last + 1U].start;
    scope->is_apart = first > 0 && indent_token_language(editor, &tokens[0]) != scope->language;
    BK_ASSERT(scope->start <= place.column);
    BK_ASSERT(scope->end >= place.column);
    return true;
}

// `_getProcessedPreviousLineTokens`: the line above, if the language goes on from it. Without the
// brackets of strings and comments, as the other two.
static bool indent_enter_above(bk_editor *editor, const bk_moves *moves, bk_line line,
    const indent_scope *scope, bk_name *previous) {
    BK_ASSERT(line.at < bk_line_count(moves->reader));
    BK_ASSERT(previous->size == 0);
    if (line.at == 0 || scope->start > 0) return true;
    const bk_line above = {line.at - 1U};
    bk_name text;
    if (!indent_line(editor, moves, above, INDENT_PREVIOUS, &text)) return false;
    indent_scope end;
    if (!indent_scope_at(editor, (bk_spot){above, text.size}, text.size, &end)) return false;
    if (end.language != scope->language) return true;
    *previous = (bk_name){.text = &text.text[end.start], .size = text.size - end.start};
    return bk_indent_process(editor, above, end.start, previous);
}

// `getEnterAction`: what the rules of Enter and the pairs of brackets say. False if they say
// nothing, or a line is too long to ask them.
static bool indent_enter_of(
    bk_editor *editor, const bk_moves *moves, bk_spot first, bk_spot last, bk_enter *enter) {
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    BK_ASSERT(first.line.at <= last.line.at);
    bk_name start;
    bk_name end;
    if (!indent_line(editor, moves, first.line, INDENT_START, &start)) return false;
    if (!indent_line(editor, moves, last.line, INDENT_END, &end)) return false;
    indent_scope scope;
    indent_scope after;
    if (!indent_scope_at(editor, first, start.size, &scope)) return false;
    if (!indent_scope_at(editor, last, end.size, &after)) return false;
    if (scope.language == BK_INDEX_NONE) return false;
    // `IndentationContextProcessor`: the three texts without the brackets of strings and comments,
    // and each one only up to where another language starts.
    const uint32_t from = scope.is_apart ? scope.start : 0U;
    bk_enter_text text = {
        .previous = {.text = NULL, .size = 0},
        .before = {.text = &start.text[from], .size = first.column - from},
        .after = {.text = &end.text[last.column], .size = after.end - last.column},
    };
    if (!indent_enter_above(editor, moves, first.line, &scope, &text.previous)) return false;
    if (!bk_indent_process(editor, first.line, from, &text.before)) return false;
    if (!bk_indent_process(editor, last.line, last.column, &text.after)) return false;
    return bk_language_enter(editor->languages, scope.language, &editor->room, &text,
        editor->settings.auto_indent, enter);
}

static bool indent_by_rules(
    bk_editor *editor, const bk_moves *moves, bk_spot first, bk_spot last, bk_indent_plan *plan) {
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    BK_ASSERT(first.line.at <= last.line.at);
    bk_enter enter;
    const bool has_enter = indent_enter_of(editor, moves, first, last, &enter);
    if (has_enter) indent_by_action(editor, moves, first, &enter, true, plan);
    return has_enter;
}

// `/^\s+$/` of JavaScript, a letter at a time.
static bool indent_is_space(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    const bool is_ascii = point == ' ' || (point >= 0x09U && point <= 0x0DU);
    const bool is_wide = (point >= 0x2000U && point <= 0x200AU) || point == 0x00A0U ||
                         point == 0x1680U || point == 0x2028U || point == 0x2029U ||
                         point == 0x202FU || point == 0x205FU || point == 0x3000U ||
                         point == 0xFEFFU;
    return is_ascii || is_wide;
}

static bool indent_is_blank(bk_name line) {
    BK_ASSERT(line.text != NULL || line.size == 0);
    uint32_t at = 0;
    while (at < line.size) {
        const uint32_t bytes = bk_utf8_letter_bytes(&line.text[at], line.size - at);
        if (bytes == 0) return false;     // Not valid UTF-8, so not a space either.
        BK_ASSERT(line.text[at] != '\n'); // A line has no line break.
        if (!indent_is_space(bk_utf8_point(&line.text[at]))) return false;
        at += bytes;
    }
    BK_ASSERT(at == line.size);
    return true;
}

static uint32_t indent_rules_of(bk_editor *editor, bk_name text) {
    BK_ASSERT(editor->language < editor->languages->count);
    BK_ASSERT(text.text != NULL || text.size == 0);
    const bk_language *language = &editor->languages->languages[editor->language];
    return bk_language_indent(language, &editor->room, text);
}

// One of them alone. The rules for more read the whole line in some languages, as Ruby, and the
// ones for less only its start.
static bool indent_rule_of(bk_editor *editor, uint32_t language, bk_name text, uint32_t which) {
    BK_ASSERT(language < editor->languages->count);
    BK_ASSERT(text.text != NULL || text.size == 0);
    return bk_language_indents(&editor->languages->languages[language], &editor->room, text, which);
}

static bool indent_rule_is(bk_editor *editor, bk_name text, uint32_t which) {
    BK_ASSERT(editor->language < editor->languages->count);
    BK_ASSERT(which != 0);
    return indent_rule_of(editor, editor->language, text, which);
}

// Whether the language has `indentationRules`.
static bool indent_has_rules_of(const bk_editor *editor, uint32_t language) {
    BK_ASSERT(editor->languages != NULL);
    if (language == BK_INDEX_NONE) return false;
    BK_ASSERT(language < editor->languages->count);
    const bk_own_rules *own = &editor->languages->languages[language].own;
    return own->indent_more != 0 || own->indent_less != 0 || own->indent_next != 0 ||
           own->indent_never != 0;
}

static bool indent_has_rules(const bk_editor *editor) {
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    BK_ASSERT(editor->languages != NULL);
    return indent_has_rules_of(editor, editor->language);
}

// A line as the rules see it: the line of `cut` ends at its column, as the virtual model of
// `getIndentForEnter` has it. False if it is too long.
static bool indent_text_of(
    bk_editor *editor, const bk_moves *moves, bk_spot cut, uint32_t line, bk_name *text) {
    BK_ASSERT(line < bk_line_count(moves->reader));
    BK_ASSERT(moves->reader != NULL);
    const bool is_cut = line == cut.line.at;
    if (!indent_line(
            editor, moves, (bk_line){line}, is_cut ? INDENT_START : INDENT_PREVIOUS, text)) {
        return false;
    }
    BK_ASSERT(!is_cut || cut.column <= text->size);
    if (is_cut) text->size = cut.column;
    return true;
}

bool bk_indent_rules_at(
    bk_editor *editor, const bk_moves *moves, bk_spot cut, uint32_t line, uint32_t *indents) {
    BK_ASSERT(line < bk_line_count(moves->reader));
    BK_ASSERT(indents != NULL);
    bk_name text;
    if (!indent_text_of(editor, moves, cut, line, &text)) return false;
    if (!bk_indent_process(editor, (bk_line){line}, 0, &text)) return false;
    *indents = indent_rules_of(editor, text);
    return true;
}

// The whitespace at the start of a line, as the rules see the line. The virtual model of Monaco has
// the line that is cut without the brackets of its comments: in `{  a` of one, what follows the
// bracket is whitespace of the start too.
static indent_space indent_lead(
    bk_editor *editor, const bk_moves *moves, bk_spot cut, uint32_t line) {
    BK_ASSERT(line < bk_line_count(moves->reader));
    const uint32_t blank = indent_blank(editor, moves, (bk_line){line});
    if (line != cut.line.at) return indent_space_of(editor, moves, (bk_line){line}, blank);
    bk_name text;
    const bool has_text = indent_text_of(editor, moves, cut, line, &text) &&
                          bk_indent_process(editor, (bk_line){line}, 0, &text);
    if (!has_text) {
        const uint32_t bytes = cut.column < blank ? cut.column : blank;
        return indent_space_of(editor, moves, (bk_line){line}, bytes);
    }
    BK_ASSERT(text.size <= cut.column);
    indent_space space = {.shown = 0};
    for (uint32_t at = 0; at < text.size; at += 1) {
        if (text.text[at] != ' ' && text.text[at] != '\t') break;
        space = indent_space_add(&editor->settings, space, text.text[at]);
    }
    return space;
}

// What the rules look for when they go up from a line. Each one passes over other lines.
typedef enum indent_climb {
    INDENT_CLIMB_EMPTY,  // A line that has any byte: `indent_inherit_of`.
    INDENT_CLIMB_VALID,  // Neither blank nor ignored: `indent_valid_above`.
    INDENT_CLIMB_NEXT,   // One that does not only indent the next one: `indent_next_stop`.
    INDENT_CLIMB_CHANGE, // One that changes the indentation: `indent_up_from`.
    INDENT_CLIMB_TEXT,   // One with more than spaces and tabs: `bk_indent_text_above`.
} indent_climb;

// The lines that the rules read as they are in the text: the ones above the line of `cut`, and
// above the ones that the view of the editor changes.
static uint32_t indent_climb_end(const bk_editor *editor, bk_spot cut) {
    const bk_indent_view *view = editor->indent_view;
    uint32_t end = cut.line.at;
    if (view == NULL) return end;
    BK_ASSERT(view->shifted_first > 0 || view->shifted_first > view->shifted_last);
    if (view->line < end) end = view->line;
    const bool has_shifted = view->shifted_first <= view->shifted_last;
    if (has_shifted && view->shifted_first < end) end = view->shifted_first;
    BK_ASSERT(end <= view->line);
    return end;
}

// Going up, `line` lines are left to look at. How many are left without the ones that another
// cursor of the command passed over, and which end at the line that decided.
static uint32_t indent_climb_skip(const bk_editor *editor, const bk_moves *moves, bk_spot cut,
    indent_climb climb, uint32_t line) {
    BK_ASSERT(climb < BK_MOVES_CLIMBS);
    BK_ASSERT(line <= bk_line_count(moves->reader));
    if (moves->climbs == NULL || line > indent_climb_end(editor, cut)) return line;
    const bk_moves_climb known = moves->climbs->of[climb];
    return line > known.stop && line <= known.from ? known.stop : line;
}

// Remembers that nothing was in the way from `from` up to `stop`, both as in `indent_climb_skip`.
static void indent_climb_keep(const bk_editor *editor, const bk_moves *moves, bk_spot cut,
    indent_climb climb, uint32_t from, uint32_t stop) {
    BK_ASSERT(climb < BK_MOVES_CLIMBS);
    BK_ASSERT(stop <= from);
    const uint32_t end = indent_climb_end(editor, cut);
    if (from > end) from = end;
    if (moves->climbs == NULL || stop >= from) return;
    moves->climbs->of[climb] = (bk_moves_climb){.from = from, .stop = stop};
}

// The language that a line starts in. After the last line it is the one that the text ends in.
static bool indent_start_language(
    bk_editor *editor, const bk_moves *moves, uint32_t line, uint32_t *language) {
    const uint32_t count = bk_line_count(moves->reader);
    BK_ASSERT(count > 0);
    BK_ASSERT(line <= count);
    bk_spot place = {.line = {line < count ? line : count - 1U}, .column = 0};
    const uint32_t bytes = bk_moves_line_bytes(moves, place.line);
    if (line == count) place.column = bytes;
    indent_scope scope;
    if (!indent_scope_at(editor, place, bytes, &scope)) return false;
    *language = scope.language;
    return true;
}

// `getPrecedingValidLine`: the first line above `below` that is neither blank nor ignored, or the
// last one before a line that starts in another language. False if a line is too long.
// `BK_INDEX_NONE` if there is none.
static bool indent_valid_above(
    bk_editor *editor, const bk_moves *moves, bk_spot cut, uint32_t below, uint32_t *found) {
    BK_ASSERT(below <= bk_line_count(moves->reader));
    BK_ASSERT(found != NULL);
    *found = BK_INDEX_NONE;
    uint32_t own = BK_INDEX_NONE;
    if (!indent_start_language(editor, moves, below, &own)) return false;
    uint32_t line = below;
    for (; line > 0; line -= 1) {
        line = indent_climb_skip(editor, moves, cut, INDENT_CLIMB_VALID, line);
        if (line == 0) break;
        uint32_t language = own;
        if (!indent_start_language(editor, moves, line - 1U, &language)) return false;
        if (language != own) {
            if (line < below) *found = line;
            break;
        }
        bk_name text;
        if (!indent_text_of(editor, moves, cut, line - 1U, &text)) return false;
        // Monaco reads the text of a line as it is, but the one that is cut as it is processed.
        bool is_blank = indent_is_blank(text);
        if (!bk_indent_process(editor, (bk_line){line - 1U}, 0, &text)) return false;
        if (line - 1U == cut.line.at) is_blank = indent_is_blank(text);
        const bool is_ignored = indent_rule_is(editor, text, BK_LINE_INDENTS_NEVER);
        if (is_ignored || is_blank) continue;
        *found = line - 1U;
        break;
    }
    indent_climb_keep(editor, moves, cut, INDENT_CLIMB_VALID, below, line);
    return true;
}

// From line `from` up, counted from 1 as in Monaco, the first that does not only indent the next
// one, or 0. The line after it, counted from 1, is that number counted from 0. False if a line is
// too long.
static bool indent_next_stop(
    bk_editor *editor, const bk_moves *moves, bk_spot cut, uint32_t from, uint32_t *stop) {
    BK_ASSERT(from <= bk_line_count(moves->reader));
    BK_ASSERT(stop != NULL);
    uint32_t line = from;
    for (; line > 0; line -= 1) {
        line = indent_climb_skip(editor, moves, cut, INDENT_CLIMB_NEXT, line);
        if (line == 0) break;
        uint32_t indents = 0;
        if (!bk_indent_rules_at(editor, moves, cut, line - 1U, &indents)) return false;
        if ((indents & BK_LINE_INDENTS_NEXT) == 0) break;
    }
    *stop = line;
    indent_climb_keep(editor, moves, cut, INDENT_CLIMB_NEXT, from, line);
    return true;
}

// The line above `found` only indents the next one: the indentation is the one of the first line
// of those. `BK_INDEX_NONE` if it is not so. False if a line is too long.
static bool indent_after_next(
    bk_editor *editor, const bk_moves *moves, bk_spot cut, uint32_t found, uint32_t *taken) {
    BK_ASSERT(found > 0);
    BK_ASSERT(found < bk_line_count(moves->reader));
    *taken = BK_INDEX_NONE;
    // Only here Monaco reads the text of a line as it is, with the brackets of its strings.
    bk_name text;
    if (!indent_text_of(editor, moves, cut, found - 1U, &text)) return false;
    const uint32_t indents = indent_rules_of(editor, text);
    const uint32_t more_or_less = BK_LINE_INDENTS_MORE | BK_LINE_INDENTS_LESS;
    if ((indents & more_or_less) != 0 || (indents & BK_LINE_INDENTS_NEXT) == 0) return true;
    return indent_next_stop(editor, moves, cut, found - 1U, taken);
}

// When the indentation that someone typed is not honored: the first line from `found` up that
// changes the indentation decides it, or else the first line of the text.
static bool indent_up_from(bk_editor *editor, const bk_moves *moves, bk_spot cut, uint32_t found,
    indent_inherit *inherit) {
    BK_ASSERT(found < bk_line_count(moves->reader));
    BK_ASSERT(inherit != NULL);
    const uint32_t changes = BK_LINE_INDENTS_MORE | BK_LINE_INDENTS_NEXT | BK_LINE_INDENTS_LESS;
    for (uint32_t line = found + 1U; line > 0; line -= 1) {
        line = indent_climb_skip(editor, moves, cut, INDENT_CLIMB_CHANGE, line);
        if (line == 0) break;
        uint32_t indents = 0;
        if (!bk_indent_rules_at(editor, moves, cut, line - 1U, &indents)) return false;
        if ((indents & changes) == 0) continue;
        indent_climb_keep(editor, moves, cut, INDENT_CLIMB_CHANGE, found + 1U, line);
        if ((indents & BK_LINE_INDENTS_MORE) != 0) {
            *inherit = (indent_inherit){.has_one = true,
                .is_more = true,
                .space = indent_lead(editor, moves, cut, line - 1U),
                .line = line - 1U};
            return true;
        }
        if ((indents & BK_LINE_INDENTS_NEXT) != 0) {
            uint32_t stop = 0;
            if (!indent_next_stop(editor, moves, cut, line - 1U, &stop)) return false;
            *inherit = (indent_inherit){
                .has_one = true, .space = indent_lead(editor, moves, cut, stop), .line = stop};
            return true;
        }
        *inherit = (indent_inherit){.has_one = true,
            .space = indent_lead(editor, moves, cut, line - 1U),
            .line = line - 1U};
        return true;
    }
    indent_climb_keep(editor, moves, cut, INDENT_CLIMB_CHANGE, found + 1U, 0);
    *inherit = (indent_inherit){
        .has_one = true, .space = indent_lead(editor, moves, cut, 0), .line = 0};
    return true;
}

// The part of `getInheritIndentForLine` after the line that decides was found.
static bool indent_inherit_found(bk_editor *editor, const bk_moves *moves, bk_spot cut,
    uint32_t found, bool honors, indent_inherit *inherit) {
    BK_ASSERT(found < bk_line_count(moves->reader));
    BK_ASSERT(inherit != NULL);
    uint32_t indents = 0;
    if (!bk_indent_rules_at(editor, moves, cut, found, &indents)) return false;
    const indent_space lead = indent_lead(editor, moves, cut, found);
    if ((indents & (BK_LINE_INDENTS_MORE | BK_LINE_INDENTS_NEXT)) != 0) {
        *inherit = (indent_inherit){.has_one = true, .is_more = true, .space = lead, .line = found};
        return true;
    }
    if ((indents & BK_LINE_INDENTS_LESS) != 0 || found == 0) {
        *inherit = (indent_inherit){.has_one = true, .space = lead, .line = found};
        return true;
    }
    uint32_t taken = BK_INDEX_NONE;
    if (!indent_after_next(editor, moves, cut, found, &taken)) return false;
    if (taken != BK_INDEX_NONE) {
        *inherit = (indent_inherit){
            .has_one = true, .space = indent_lead(editor, moves, cut, taken), .line = taken};
        return true;
    }
    if (honors) {
        *inherit = (indent_inherit){.has_one = true, .space = lead, .line = found};
        return true;
    }
    return indent_up_from(editor, moves, cut, found, inherit);
}

// `getInheritIndentForLine` of a line, from 0. `honors` is `honorIntentialIndent`. False if a line
// is too long.
static bool indent_inherit_of(bk_editor *editor, const bk_moves *moves, bk_spot cut, uint32_t line,
    bool honors, indent_inherit *inherit) {
    BK_ASSERT(line <= bk_line_count(moves->reader));
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    *inherit = (indent_inherit){.has_one = true, .space = {.shown = 0}, .line = BK_INDEX_NONE};
    if (line == 0) return true;
    uint32_t above = line;
    for (; above > 0; above -= 1) {
        above = indent_climb_skip(editor, moves, cut, INDENT_CLIMB_EMPTY, above);
        if (above == 0) break;
        uint32_t bytes = above - 1U == cut.line.at
                             ? cut.column
                             : bk_moves_line_bytes(
                                   moves, indent_source(editor, (bk_line){above - 1U}));
        if (indent_is_given(editor, (bk_line){above - 1U})) bytes = editor->indent_view->text.size;
        if (bytes != 0) break;
    }
    indent_climb_keep(editor, moves, cut, INDENT_CLIMB_EMPTY, line, above);
    if (above == 0) return true;
    uint32_t found = BK_INDEX_NONE;
    if (!indent_valid_above(editor, moves, cut, line, &found)) return false;
    if (found == BK_INDEX_NONE) {
        inherit->has_one = false;
        return true;
    }
    return indent_inherit_found(editor, moves, cut, found, honors, inherit);
}

// `getIndentForEnter`, and what `_enter` does with it: the whitespace after the cursor goes, and
// the new line has the indentation of the rules. False if they say nothing. The rules are the ones
// of the language of the cursor, but the lines above go by the ones of the text: if it has none,
// the line keeps the indentation that it has.
static bool indent_by_indents(
    bk_editor *editor, const bk_moves *moves, bk_spot first, bk_spot last, bk_indent_plan *plan) {
    BK_ASSERT(editor->language < editor->languages->count);
    BK_ASSERT(first.line.at <= last.line.at);
    indent_scope scope;
    indent_scope rest_scope;
    const uint32_t first_bytes = bk_moves_line_bytes(moves, first.line);
    const uint32_t last_bytes = bk_moves_line_bytes(moves, last.line);
    if (!indent_scope_at(editor, first, first_bytes, &scope)) return false;
    if (!indent_has_rules_of(editor, scope.language)) return false;
    if (!indent_scope_at(editor, last, last_bytes, &rest_scope)) return false;
    indent_inherit inherit = {.has_one = false};
    if (indent_has_rules(editor) &&
        !indent_inherit_of(editor, moves, first, first.line.at + 1U, true, &inherit)) {
        return false;
    }
    const indent_space own = indent_space_of(
        editor, moves, first.line, indent_blank(editor, moves, first.line));
    indent_space after = scope.is_apart ? own : indent_lead(editor, moves, first, first.line.at);
    if (inherit.has_one) {
        if (!scope.is_apart) after = inherit.space;
        if (inherit.is_more) after = indent_shift(&editor->settings, after, false);
        bk_name end;
        if (!indent_line(editor, moves, last.line, INDENT_END, &end)) return false;
        bk_name rest = {.text = &end.text[last.column], .size = rest_scope.end - last.column};
        if (!bk_indent_process(editor, last.line, last.column, &rest)) return false;
        if (indent_rule_of(editor, scope.language, rest, BK_LINE_INDENTS_LESS)) {
            after = indent_shift(&editor->settings, after, true);
        }
    }
    const uint32_t text = bk_moves_first_text(moves, last.line);
    const uint32_t end = text == UINT32_MAX ? bk_moves_line_bytes(moves, last.line)
                                            : (text > last.column ? text : last.column);
    BK_ASSERT(end >= last.column);
    plan->range = (bk_selection){.anchor = first, .place = {.line = last.line, .column = end}};
    plan->width = after.indent;
    plan->rest = (bk_name){.text = NULL, .size = 0};
    plan->after = BK_AFTER_MOVED;
    plan->lines = 0;
    plan->bytes = 0;
    if (text == UINT32_MAX || last.column > text) return true;
    uint32_t shown = indent_space_of(editor, moves, last.line, last.column).shown;
    const uint32_t size = editor->settings.indent_size;
    if (!editor->settings.is_inserting_spaces) shown = (shown + size - 1U) / size;
    const int64_t offset = (int64_t)shown -
                           (int64_t)bk_indent_text(&editor->settings, after.indent, NULL);
    plan->bytes = offset < 0 ? (int32_t)offset : 0;
    return true;
}

static bool indent_plan_is_same(const bk_indent_plan *one, const bk_indent_plan *other) {
    BK_ASSERT(one->rest.text != NULL || one->rest.size == 0);
    BK_ASSERT(other->rest.text != NULL || other->rest.size == 0);
    if (!bk_spot_is_same(one->range.anchor, other->range.anchor)) return false;
    if (!bk_spot_is_same(one->range.place, other->range.place)) return false;
    if (one->rest.size != other->rest.size) return false;
    for (uint32_t at = 0; at < one->rest.size; at += 1) {
        if (one->rest.text[at] != other->rest.text[at]) return false;
    }
    return one->width == other->width && one->second == other->second &&
           one->after == other->after && one->lines == other->lines && one->bytes == other->bytes;
}

// False if the language says nothing: the indentation is the one of the line.
static bool indent_enter_into(bk_editor *editor, const bk_moves *moves, bk_selection range,
    bool is_plain, bk_indent_plan *plan) {
    BK_ASSERT(editor->settings.auto_indent <= BK_LEVEL_FULL);
    BK_ASSERT(moves->reader != NULL);
    const bk_spot first = bk_selection_first(&range);
    const bk_spot last = bk_selection_last(&range);
    *plan = (bk_indent_plan){
        .range = {.anchor = first, .place = last},
        .width = 0,
        .rest = {.text = NULL, .size = 0},
        .second = BK_INDEX_NONE,
        .after = BK_AFTER_END,
    };
    const bk_indent_level level = editor->settings.auto_indent;
    if (level == BK_LEVEL_NONE) return false;
    const uint32_t blank = indent_blank(editor, moves, first.line);
    plan->width = indent_space_of(
        editor, moves, first.line, blank < first.column ? blank : first.column)
                      .indent;
    if (is_plain || level == BK_LEVEL_KEEP || editor->language == BK_INDEX_NONE) return false;
    bk_indent_plan ruled = *plan;
    bool is_ruled = indent_by_rules(editor, moves, first, last, &ruled);
    if (!is_ruled && level == BK_LEVEL_FULL) {
        is_ruled = indent_by_indents(editor, moves, first, last, &ruled);
    }
    // `isCheapToTokenize`: a line that Monaco would not colour keeps its indentation. Its tokens
    // are asked for only when the rules say something else.
    if (indent_plan_is_same(&ruled, plan)) return is_ruled;
    if (!bk_tokens_ask_ready(&editor->ask, first.line.at)) return false;
    *plan = ruled;
    return true;
}

bk_indent_plan bk_indent_enter(
    bk_editor *editor, const bk_moves *moves, bk_selection range, bool is_plain) {
    BK_ASSERT(editor->settings.auto_indent <= BK_LEVEL_FULL);
    BK_ASSERT(moves->reader != NULL);
    bk_indent_plan plan;
    (void)indent_enter_into(editor, moves, range, is_plain, &plan);
    return plan;
}

bool bk_indent_is_costly(bk_editor *editor, const bk_moves *moves) {
    const uint64_t max = LINES_AGAIN_MAX * (uint64_t)editor->line_bytes_max;
    BK_ASSERT(editor->cursors.count > 0);
    BK_ASSERT(moves->reader != NULL);
    uint32_t seen = BK_INDEX_NONE;
    uint32_t seen_bytes = 0;
    uint64_t again = 0;
    bk_cursors_order(&editor->cursors);
    for (uint32_t at = 0; at < editor->cursors.count; at += 1) {
        const uint32_t index = editor->cursors.order[at];
        const bk_selection range = bk_cursor_selection(&editor->cursors.cursors[index]);
        const bk_line line = bk_selection_first(&range).line;
        if (line.at == seen) {
            again += seen_bytes;
            continue;
        }
        // Enter reads the one above too. A line that is too long is not read.
        const uint32_t own = bk_moves_line_bytes(moves, line);
        const uint32_t above = line.at == 0 ? 0
                                            : bk_moves_line_bytes(moves, (bk_line){line.at - 1U});
        seen = line.at;
        seen_bytes = own <= editor->line_bytes_max ? own : 0;
        seen_bytes += above <= editor->line_bytes_max ? above : 0;
    }
    return again > max;
}

bk_result bk_indent_new_line(bk_editor *editor, bk_spot spot, const bk_indent_asked *asked,
    uint32_t *width, uint32_t *inside) {
    const bk_reader reader = bk_document_reader(editor->document);
    const bk_editor_settings settings = editor->settings;
    BK_ASSERT(asked->tab_size > 0);
    BK_ASSERT(asked->indent_size > 0);
    // Who asks writes the columns in its own way, so a tab takes the ones that are seen.
    editor->settings.tab_size = asked->tab_size;
    editor->settings.indent_size = asked->indent_size;
    editor->settings.is_inserting_spaces = true;
    editor->settings.is_indent_shown = true;
    const bk_moves moves = {.reader = &reader, .tab_size = asked->tab_size};
    BK_ASSERT(spot.column <= bk_moves_line_bytes(&moves, spot.line));
    BK_ASSERT(width != NULL);
    const bool has_colours = editor->tokens.source == BK_TOKENS_COLOURS;
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens,
        .document = editor->document,
        .is_without_tokens = asked->is_without_tokens,
        .lines = has_colours ? editor->tokens.colours->limits.command_lines : 0};
    bk_indent_plan plan;
    const bk_selection range = {.anchor = spot, .place = spot};
    const bool is_ruled = indent_enter_into(editor, &moves, range, false, &plan);
    editor->settings = settings;
    const bk_tokens_ask done = editor->ask;
    editor->ask = (bk_tokens_ask){.tokens = &editor->tokens, .document = editor->document};
    if (done.has_need) {
        editor->need = done.need;
        editor->need_version = editor->document->version;
        return BK_NEEDS_TOKENS;
    }
    if (!is_ruled) return BK_NOTHING_TO_DO;
    const bool is_block = plan.second != BK_INDEX_NONE;
    *width = is_block ? plan.second : plan.width;
    *inside = is_block ? plan.width : BK_INDEX_NONE;
    return BK_OK;
}

// The texts around a typed letter, as `getIndentActionForType` matches them.
typedef struct indent_around {
    bk_name with;    // The line with the letter, in the place of INDENT_PREVIOUS.
    uint32_t before; // How much of it is before the letter.
    uint32_t typed;
    bool is_blank; // The line without it is only whitespace.
} indent_around;

// Takes the letter out of the line.
static bk_name indent_without(bk_editor *editor, const indent_around *around) {
    uint8_t *joined = &editor->lines[(uint64_t)INDENT_PREVIOUS * editor->line_bytes_max];
    BK_ASSERT(around->with.text == joined);
    BK_ASSERT(around->before + around->typed <= around->with.size);
    const uint32_t size = around->with.size - around->typed;
    for (uint32_t at = around->before; at < size; at += 1) joined[at] = joined[at + around->typed];
    return (bk_name){.text = joined, .size = size};
}

// False if a line is too long.
static bool indent_around_of(bk_editor *editor, const bk_moves *moves, bk_spot first, bk_spot last,
    bk_name typed, indent_around *around) {
    BK_ASSERT(first.line.at <= last.line.at);
    BK_ASSERT(typed.text != NULL);
    bk_name start;
    bk_name end;
    if (!indent_line(editor, moves, first.line, INDENT_START, &start)) return false;
    if (!indent_line(editor, moves, last.line, INDENT_END, &end)) return false;
    // `IndentationContextProcessor`: the texts before and after without the brackets of strings
    // and comments.
    indent_scope scope;
    if (!indent_scope_at(editor, last, end.size, &scope)) return false;
    bk_name before = {.text = start.text, .size = first.column};
    bk_name after = {.text = &end.text[last.column], .size = scope.end - last.column};
    if (!bk_indent_process(editor, first.line, 0, &before)) return false;
    if (!bk_indent_process(editor, last.line, last.column, &after)) return false;
    if ((uint64_t)before.size + typed.size + after.size > editor->line_bytes_max) return false;
    uint8_t *joined = &editor->lines[(uint64_t)INDENT_PREVIOUS * editor->line_bytes_max];
    for (uint32_t at = 0; at < before.size; at += 1) joined[at] = before.text[at];
    const uint32_t written = before.size + typed.size;
    for (uint32_t at = 0; at < typed.size; at += 1) joined[before.size + at] = typed.text[at];
    for (uint32_t at = 0; at < after.size; at += 1) joined[written + at] = after.text[at];
    *around = (indent_around){.with = {.text = joined, .size = written + after.size},
        .before = before.size,
        .typed = typed.size,
        .is_blank = indent_is_blank(before) && indent_is_blank(after)};
    return true;
}

// `getIndentActionForType`: the indentation that the line gets when the letter is typed. False if
// it keeps the one it has, or a line is too long.
static bool indent_for_type(bk_editor *editor, const bk_moves *moves, bk_selection selection,
    bk_name typed, bool has_pair, indent_space *chosen) {
    const bk_spot first = bk_selection_first(&selection);
    const bk_spot last = bk_selection_last(&selection);
    // The rules are the ones of the language of the cursor, if the line starts in it.
    indent_scope scope;
    if (!indent_scope_at(editor, first, bk_moves_line_bytes(moves, first.line), &scope))
        return false;
    if (scope.is_apart || !indent_has_rules_of(editor, scope.language)) return false;
    const uint32_t language = scope.language;
    indent_around around;
    if (!indent_around_of(editor, moves, first, last, typed, &around)) return false;
    // Most letters end here, so nothing else is looked at before: `with` is lost after `without`.
    const bool is_less = indent_rule_of(editor, language, around.with, BK_LINE_INDENTS_LESS);
    const bool has_next = editor->languages->languages[language].own.indent_next != 0;
    const bool is_more = has_next &&
                         indent_rule_of(editor, language, around.with, BK_LINE_INDENTS_MORE);
    indent_inherit inherit;
    if (is_less &&
        !indent_rule_of(editor, language, indent_without(editor, &around), BK_LINE_INDENTS_LESS)) {
        if (!indent_inherit_of(editor, moves, BK_INDENT_NO_CUT, first.line.at, false, &inherit)) {
            return false;
        }
        *chosen = inherit.is_more ? inherit.space
                                  : indent_shift(&editor->settings, inherit.space, true);
        return inherit.has_one;
    }
    if (!is_more || !bk_spot_is_same(first, last) || first.line.at == 0) return false;
    bk_name previous;
    if (!indent_text_of(editor, moves, BK_INDENT_NO_CUT, first.line.at - 1U, &previous))
        return false;
    if (!indent_rule_of(editor, language, previous, BK_LINE_INDENTS_NEXT)) return false;
    if (!indent_inherit_of(editor, moves, BK_INDENT_NO_CUT, first.line.at, false, &inherit)) {
        return false;
    }
    if (!inherit.has_one || !has_pair || !around.is_blank) return false;
    const indent_space inferred = indent_shift(&editor->settings, inherit.space, false);
    const indent_space actual = indent_lead(editor, moves, BK_INDENT_NO_CUT, first.line.at);
    *chosen = inherit.space;
    return indent_is_written_as(&editor->settings, actual, inferred.indent);
}

bk_indent_typing bk_indent_typed_with(
    const bk_editor *editor, const bk_moves *moves, bk_selection selection, uint32_t width) {
    BK_ASSERT(editor->settings.auto_indent == BK_LEVEL_FULL);
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    // `_getEditFromIndentationAndSelection` keeps the text from the first letter of the line to
    // the cursor, which `substring` swaps when the cursor is before that letter.
    const bk_spot first = bk_selection_first(&selection);
    const uint32_t text = bk_moves_first_text(moves, first.line);
    const bool is_blank = text == UINT32_MAX;
    return (bk_indent_typing){
        .range = {.anchor = {.line = first.line, .column = 0},
            .place = bk_selection_last(&selection)},
        .width = width,
        .keep_from = is_blank ? 0 : (text < first.column ? text : first.column),
        .keep_to = is_blank ? 0 : (text < first.column ? first.column : text),
    };
}

bool bk_indent_typed(bk_editor *editor, const bk_moves *moves, bk_selection selection,
    bk_name typed, bool has_pair, bk_indent_typing *typing) {
    BK_ASSERT(editor->settings.auto_indent <= BK_LEVEL_FULL);
    BK_ASSERT(typed.size > 0);
    if (editor->settings.auto_indent != BK_LEVEL_FULL || editor->language == BK_INDEX_NONE) {
        return false;
    }
    if (!indent_has_rules(editor)) return false;
    indent_space chosen;
    if (!indent_for_type(editor, moves, selection, typed, has_pair, &chosen)) return false;
    const bk_spot first = bk_selection_first(&selection);
    const uint32_t blank = indent_blank(editor, moves, first.line);
    const indent_space current = indent_space_of(
        editor, moves, first.line, blank < first.column ? blank : first.column);
    if (indent_is_written_as(&editor->settings, chosen, current.indent)) return false;
    *typing = bk_indent_typed_with(editor, moves, selection, chosen.indent);
    return true;
}

// `findPrevBracketInRange` with the reversed pattern of `RichEditBrackets`: the bracket that ends
// last in a text, the first of the list if more than one end there. `BK_INDEX_NONE` if none.
static uint32_t indent_last_bracket(const bk_editor *editor, bk_name text, uint32_t *start) {
    const bk_brackets *brackets = &editor->brackets;
    BK_ASSERT(brackets->rich_count <= BK_BRACKETS_TEXTS_MAX);
    for (uint32_t end = text.size; end > 0; end -= 1) {
        for (uint32_t index = 0; index < brackets->rich_count; index += 1) {
            const bk_bracket_text *rich = &brackets->rich[index];
            const bk_name bracket = bk_names_at(&editor->languages->names, rich->name);
            if (bracket.size > end) continue;
            const bk_name there = {.text = &text.text[end - bracket.size], .size = bracket.size};
            if (!bk_brackets_is_same_text(there, bracket)) continue;
            const bool has_bounds = indent_is_boundary(text, end - bracket.size) &&
                                    indent_is_boundary(text, end);
            if (rich->is_word && !has_bounds) continue;
            *start = end - bracket.size;
            return index;
        }
    }
    return BK_INDEX_NONE;
}

// `electricChars`: whether a letter is the last one of a closing text of `brackets`, as
// `toLowerCase` leaves it. A letter outside the first plane of Unicode never is.
static bool indent_is_electric(const bk_editor *editor, bk_name typed) {
    BK_ASSERT(editor->language < editor->languages->count);
    BK_ASSERT(typed.size > 0);
    if (typed.size > 3U || bk_utf8_letter_bytes(typed.text, typed.size) != typed.size) return false;
    const bk_language *language = &editor->languages->languages[editor->language];
    for (uint32_t index = 0; index < language->pairs_count; index += 1) {
        const bk_pair *pair = &language->pairs[index];
        if (pair->kind != BK_PAIR_BRACKET) continue;
        const bk_name close = bk_names_at(&editor->languages->names, pair->close);
        if (close.size < typed.size) continue;
        const bk_name last = {.text = &close.text[close.size - typed.size], .size = typed.size};
        if (bk_utf8_letter_bytes(last.text, last.size) != last.size) continue;
        bool is_same = true;
        for (uint32_t at = 0; at < typed.size; at += 1) {
            const uint8_t byte = last.text[at];
            const uint8_t lower = bk_byte_lower(byte);
            is_same = is_same && lower == typed.text[at];
        }
        if (is_same) return true;
    }
    return false;
}

// `lastIndexOf` of a text in the line with the typed letter after its end, or `UINT32_MAX`.
static uint32_t indent_last_index(bk_name line, bk_name typed, bk_name text) {
    BK_ASSERT(text.size > 0);
    BK_ASSERT(typed.text != NULL);
    const uint32_t size = line.size + typed.size;
    if (size < text.size) return UINT32_MAX;
    for (uint32_t start = size - text.size + 1U; start > 0; start -= 1) {
        bool is_same = true;
        for (uint32_t at = 0; at < text.size && is_same; at += 1) {
            const uint32_t place = start - 1U + at;
            const uint8_t byte = place < line.size ? line.text[place]
                                                   : typed.text[place - line.size];
            is_same = byte == text.text[at];
        }
        if (is_same) return start - 1U;
    }
    return UINT32_MAX;
}

// `onElectricCharacter`: the closing bracket that a typed letter ends, with only whitespace before
// it, written as `toLowerCase` leaves it in the slot `INDENT_PREVIOUS`. False if there is none. The
// brackets are the ones of the language of the place, and only its part of the line is looked at.
static bool indent_electric_text(bk_editor *editor, bk_name line, bk_spot place,
    const indent_scope *scope, bk_name typed, bk_name *bracket) {
    BK_ASSERT(place.column <= line.size);
    BK_ASSERT(scope->start <= place.column);
    BK_ASSERT(typed.size > 0);
    if ((uint64_t)place.column + typed.size > editor->line_bytes_max) return false;
    uint8_t *joined = &editor->lines[(uint64_t)INDENT_END * editor->line_bytes_max];
    for (uint32_t at = 0; at < place.column; at += 1) joined[at] = line.text[at];
    for (uint32_t at = 0; at < typed.size; at += 1) joined[place.column + at] = typed.text[at];
    const bk_name text = {
        .text = &joined[scope->start], .size = place.column + typed.size - scope->start};
    uint32_t start = 0;
    bk_brackets_rich_of(&editor->brackets, scope->language);
    const uint32_t found = indent_last_bracket(editor, text, &start);
    start += scope->start;
    if (found == BK_INDEX_NONE || !editor->brackets.rich[found].is_close) return false;
    if (!indent_is_blank((bk_name){.text = joined, .size = start})) return false;
    const uint32_t size =
        bk_names_at(&editor->languages->names, editor->brackets.rich[found].name).size;
    uint8_t *lower = &editor->lines[(uint64_t)INDENT_PREVIOUS * editor->line_bytes_max];
    for (uint32_t at = 0; at < size; at += 1) {
        lower[at] = bk_byte_lower(joined[start + at]);
    }
    *bracket = (bk_name){.text = lower, .size = size};
    return true;
}

bool bk_indent_electric(bk_editor *editor, const bk_moves *moves, bk_spot place, bk_name typed,
    bk_indent_typing *typing) {
    BK_ASSERT(typed.size > 0);
    BK_ASSERT(editor->settings.auto_indent <= BK_LEVEL_FULL);
    if (editor->settings.auto_indent < BK_LEVEL_BRACKETS || editor->language == BK_INDEX_NONE) {
        return false;
    }
    if (!indent_is_electric(editor, typed)) return false;
    bk_name line;
    if (!indent_line(editor, moves, place.line, INDENT_START, &line)) return false;
    indent_scope scope;
    if (!indent_scope_at(editor, place, line.size, &scope)) return false;
    if (scope.language == BK_INDEX_NONE) return false;
    bk_name bracket;
    if (!indent_electric_text(editor, line, place, &scope, typed, &bracket)) return false;
    // `getClosingBracketInfo` knows the texts as they were written.
    const uint32_t close = bk_names_find(&editor->languages->names, bracket);
    if (close == BK_NAME_NONE) return false;
    const uint32_t index = indent_last_index(line, typed, bracket);
    const uint32_t column = index == UINT32_MAX ? 0 : (index < line.size ? index : line.size);
    const uint64_t start = bk_line_start(moves->reader, place.line).of[BK_SUM_BYTES];
    uint64_t open = 0;
    bk_brackets *brackets = &editor->brackets;
    if (!bk_brackets_open_of(brackets, moves->reader, &editor->ask, close, start + column, &open)) {
        return false;
    }
    const bk_spot opened = bk_spot_at(moves->reader, open);
    if (opened.line.at == place.line.at) return false;
    // `ignoreBracketsInToken`: the place is in a string, a comment or a regular expression.
    // A line that Monaco would not colour gets no electric bracket either.
    const bk_token *tokens = NULL;
    uint32_t count = 0;
    if (!bk_tokens_ask_line(&editor->ask, place.line.at, &tokens, &count)) return false;
    const uint32_t kind = tokens[bk_tokens_at(tokens, count, place.column)].kind;
    if (kind == BK_CODE_STRING || kind == BK_CODE_COMMENT || kind == BK_CODE_REGEX) return false;
    const uint32_t text = bk_moves_first_text(moves, place.line);
    const uint32_t from = text == UINT32_MAX ? place.column : text;
    *typing = (bk_indent_typing){
        .range = {.anchor = {.line = place.line, .column = 0}, .place = place},
        .width = indent_lead(editor, moves, BK_INDENT_NO_CUT, opened.line.at).indent,
        .keep_from = from < place.column ? from : place.column,
        .keep_to = from < place.column ? place.column : from,
    };
    return true;
}

// Tab -------------------------------------------------------------------------------------------

bool bk_indent_is_space(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    const bool is_space = indent_is_space(point);
    if (point == ' ') BK_ASSERT(is_space);
    return is_space;
}

bool bk_indent_enter_after(
    bk_editor *editor, const bk_moves *moves, bk_line line, bk_enter *enter) {
    BK_ASSERT(line.at < bk_line_count(moves->reader));
    BK_ASSERT(enter != NULL);
    if (editor->language == BK_INDEX_NONE) return false;
    const bk_spot end = {line, bk_moves_line_bytes(moves, line)};
    return indent_enter_of(editor, moves, end, end, enter);
}

uint32_t bk_indent_text_above(const bk_editor *editor, const bk_moves *moves, uint32_t line) {
    BK_ASSERT(line <= bk_line_count(moves->reader));
    BK_ASSERT(editor->indent_view == NULL); // It reads the text.
    uint32_t above = line;
    for (; above > 0; above -= 1) {
        above = indent_climb_skip(editor, moves, BK_INDENT_NO_CUT, INDENT_CLIMB_TEXT, above);
        if (above == 0) break;
        if (bk_moves_first_text(moves, (bk_line){above - 1U}) != UINT32_MAX) break;
    }
    indent_climb_keep(editor, moves, BK_INDENT_NO_CUT, INDENT_CLIMB_TEXT, line, above);
    return above;
}

// The second half of `_goodIndentForLine`: Enter at the end of the last line above with text.
static bool indent_good_by_enter(
    bk_editor *editor, const bk_moves *moves, bk_line line, uint32_t *width, bk_name *rest) {
    BK_ASSERT(line.at < bk_line_count(moves->reader));
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    const uint32_t above = bk_indent_text_above(editor, moves, line.at);
    if (above == 0) return false;
    const bk_line last = {above - 1U};
    const bk_spot end = {last, bk_moves_line_bytes(moves, last)};
    bk_enter enter;
    if (!indent_enter_of(editor, moves, end, end, &enter)) return false;
    bk_indent_plan plan = {.second = BK_INDEX_NONE};
    indent_by_action(editor, moves, end, &enter, false, &plan);
    *width = plan.width;
    *rest = plan.rest;
    // The indentation and the text of the rule are both empty: `!indentation`.
    return plan.width > 0 || plan.rest.size > 0;
}

bool bk_indent_good(
    bk_editor *editor, const bk_moves *moves, bk_line line, uint32_t *width, bk_name *rest) {
    BK_ASSERT(line.at < bk_line_count(moves->reader));
    BK_ASSERT(editor->settings.auto_indent <= BK_LEVEL_FULL);
    *width = 0;
    *rest = (bk_name){.text = NULL, .size = 0};
    if (editor->language == BK_INDEX_NONE) return false;
    indent_inherit inherit = {.has_one = false, .line = BK_INDEX_NONE};
    if (editor->settings.auto_indent == BK_LEVEL_FULL && indent_has_rules(editor) &&
        !indent_inherit_of(editor, moves, BK_INDENT_NO_CUT, line.at, false, &inherit)) {
        return false;
    }
    if (!inherit.has_one) return indent_good_by_enter(editor, moves, line, width, rest);
    indent_space space = inherit.space;
    if (inherit.is_more) space = indent_shift(&editor->settings, space, false);
    *width = space.indent;
    // Whitespace that has no width is no whitespace: `!indentation`.
    return space.shown > 0;
}

// Moving lines -----------------------------------------------------------------------------------

static uint32_t indent_count_of(const bk_editor_settings *settings, indent_space space) {
    BK_ASSERT(settings->tab_size > 0);
    BK_ASSERT(space.spaces <= space.shown);
    return space.spaces + (space.tabs * settings->tab_size);
}

uint32_t bk_indent_generate(const bk_editor_settings *settings, int64_t count, uint8_t *to) {
    const uint32_t tab_size = settings->tab_size;
    BK_ASSERT(tab_size > 0);
    const uint32_t columns = count < 0 ? 0U : (uint32_t)count;
    const uint32_t tabs = settings->is_inserting_spaces ? 0U : columns / tab_size;
    const uint32_t spaces = columns - (tabs * tab_size);
    if (to != NULL) {
        for (uint32_t at = 0; at < tabs; at += 1) to[at] = '\t';
        for (uint32_t at = 0; at < spaces; at += 1) to[tabs + at] = ' ';
    }
    BK_ASSERT(tabs + spaces <= columns);
    return tabs + spaces;
}

bool bk_indent_metadata(
    bk_editor *editor, const bk_moves *moves, uint32_t line, uint32_t *indents) {
    BK_ASSERT(editor->indent_view == NULL);
    BK_ASSERT(line < bk_line_count(moves->reader));
    BK_ASSERT(bk_indent_has_rules(editor));
    *indents = 0;
    bk_name text;
    if (!indent_line(editor, moves, (bk_line){line}, INDENT_START, &text)) return false;
    *indents = indent_rules_of(editor, text);
    return true;
}

bool bk_indent_has_rules(const bk_editor *editor) {
    BK_ASSERT(editor->language == BK_INDEX_NONE || editor->languages != NULL);
    BK_ASSERT(editor->settings.tab_size > 0);
    return editor->language != BK_INDEX_NONE && indent_has_rules(editor);
}

uint32_t bk_indent_count(const bk_editor *editor, const bk_moves *moves, uint32_t line) {
    BK_ASSERT(editor->indent_view == NULL);
    BK_ASSERT(line < bk_line_count(moves->reader));
    const uint32_t blank = indent_blank(editor, moves, (bk_line){line});
    return indent_count_of(
        &editor->settings, indent_space_of(editor, moves, (bk_line){line}, blank));
}

uint32_t bk_indent_line_language(bk_editor *editor, const bk_moves *moves, uint32_t line) {
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    BK_ASSERT(line < bk_line_count(moves->reader));
    uint32_t language = BK_INDEX_NONE;
    if (!indent_start_language(editor, moves, line, &language)) return BK_INDEX_NONE;
    return indent_has_rules_of(editor, language) ? language : BK_INDEX_NONE;
}

// `onEnter` with the text of a line alone, as `getGoodIndentForLine` asks it.
static bool indent_enter_alone(
    bk_editor *editor, const bk_moves *moves, uint32_t language, uint32_t line, bk_enter *enter) {
    BK_ASSERT(language < editor->languages->count);
    BK_ASSERT(line < bk_line_count(moves->reader));
    bk_name text;
    if (!indent_line(editor, moves, (bk_line){line}, INDENT_START, &text)) return false;
    const bk_name nothing = {.text = NULL, .size = 0};
    const bk_enter_text asked = {.previous = nothing, .before = text, .after = nothing};
    return bk_language_enter(
        editor->languages, language, &editor->room, &asked, editor->settings.auto_indent, enter);
}

// The whitespace at the start of `append` after `space`, as `getLeadingWhitespace` of both.
static indent_space indent_with_append(
    const bk_editor_settings *settings, indent_space space, bk_name append) {
    BK_ASSERT(append.text != NULL || append.size == 0);
    BK_ASSERT(settings->tab_size > 0);
    for (uint32_t at = 0; at < append.size; at += 1) {
        if (append.text[at] != ' ' && append.text[at] != '\t') break;
        space = indent_space_add(settings, space, append.text[at]);
    }
    return space;
}

// Whether only blank lines are between a line that has text and the one before the line above
// `line`, as Monaco looks: with that one in between, the rules of Enter never apply.
static bool indent_is_near(bk_editor *editor, const bk_moves *moves, uint32_t from, uint32_t line) {
    BK_ASSERT(from < line);
    BK_ASSERT(line <= bk_line_count(moves->reader));
    for (uint32_t between = from; between + 1U < line; between += 1) {
        bk_name text;
        if (!indent_text_of(editor, moves, BK_INDENT_NO_CUT, between, &text)) return false;
        if (!indent_is_blank(text)) return false;
    }
    return true;
}

// The part of `getGoodIndentForLine` that follows a rule of Enter on the line that the
// indentation comes from. False if there is none.
static bool indent_good_by_enter_of(bk_editor *editor, const bk_moves *moves, uint32_t language,
    uint32_t from, bool is_less, indent_space *space) {
    BK_ASSERT(from < bk_line_count(moves->reader));
    BK_ASSERT(editor->languages != NULL);
    bk_enter enter;
    if (!indent_enter_alone(editor, moves, language, from, &enter)) return false;
    const bk_editor_settings *settings = &editor->settings;
    uint32_t bytes = indent_blank(editor, moves, (bk_line){from});
    bytes -= enter.remove < bytes ? enter.remove : bytes;
    indent_space found = indent_space_of(editor, moves, (bk_line){from}, bytes);
    if (enter.action == BK_INDENT_MORE || enter.action == BK_INDENT_BLOCK) {
        found = indent_shift(settings, found, false);
    } else if (enter.action == BK_INDENT_LESS) {
        found = indent_shift(settings, found, true);
    }
    if (is_less) found = indent_shift(settings, found, true);
    *space = indent_with_append(
        settings, found, bk_names_at(&editor->languages->names, enter.append));
    return true;
}

// `getGoodIndentForLine`, with `honorIntentialIndent`. The lines above go by the rules of the text.
static bool indent_good_moved(bk_editor *editor, const bk_moves *moves, uint32_t language,
    uint32_t line, indent_space *space) {
    BK_ASSERT(line < bk_line_count(moves->reader));
    BK_ASSERT(editor->indent_view != NULL);
    indent_inherit inherit;
    if (!indent_inherit_of(editor, moves, BK_INDENT_NO_CUT, line, true, &inherit)) return false;
    if (!inherit.has_one) return false;
    bk_name text;
    if (!indent_text_of(editor, moves, BK_INDENT_NO_CUT, line, &text)) return false;
    if (!bk_indent_process(editor, (bk_line){line}, 0, &text)) return false;
    const bool is_less = indent_rule_of(editor, language, text, BK_LINE_INDENTS_LESS);
    const bool has_line = inherit.line != BK_INDEX_NONE;
    if (has_line && indent_is_near(editor, moves, inherit.line, line) &&
        indent_good_by_enter_of(editor, moves, language, inherit.line, is_less, space)) {
        return true;
    }
    *space = inherit.space;
    if (is_less && !inherit.is_more) *space = indent_shift(&editor->settings, *space, true);
    if (!is_less && inherit.is_more) *space = indent_shift(&editor->settings, *space, false);
    return true;
}

bool bk_indent_good_moved(bk_editor *editor, const bk_moves *moves, const bk_indent_view *view,
    uint32_t language, uint32_t line, uint32_t *count) {
    BK_ASSERT(editor->indent_view == NULL);
    BK_ASSERT(line < bk_line_count(moves->reader));
    if (editor->settings.auto_indent != BK_LEVEL_FULL) return false;
    if (editor->language == BK_INDEX_NONE || !indent_has_rules(editor)) return false;
    if (language == BK_INDEX_NONE) return false;
    editor->indent_view = view;
    indent_space space = {.shown = 0};
    const bool has = indent_good_moved(editor, moves, language, line, &space);
    editor->indent_view = NULL;
    *count = indent_count_of(&editor->settings, space);
    return has;
}

// Whether `needle`, after its leading whitespace, is inside of `line` after its own, as
// `trimStart(line).indexOf(trimStart(needle)) >= 0`.
static bool indent_has_inside(bk_name line, bk_name needle) {
    uint32_t from = 0;
    while (from < needle.size && indent_is_space(bk_utf8_point(&needle.text[from]))) {
        from += bk_utf8_letter_bytes(&needle.text[from], needle.size - from);
    }
    uint32_t start = 0;
    while (start < line.size && indent_is_space(bk_utf8_point(&line.text[start]))) {
        start += bk_utf8_letter_bytes(&line.text[start], line.size - start);
    }
    const uint32_t size = needle.size - from;
    BK_ASSERT(from <= needle.size);
    for (uint32_t at = start; at + size <= line.size; at += 1) {
        uint32_t same = 0;
        while (same < size && line.text[at + same] == needle.text[from + same]) same += 1;
        if (same == size) return true;
    }
    return false;
}

bool bk_indent_enter_change(
    bk_editor *editor, const bk_moves *moves, uint32_t line, uint32_t enter_line, int32_t *change) {
    BK_ASSERT(line < bk_line_count(moves->reader));
    BK_ASSERT(enter_line < bk_line_count(moves->reader));
    bk_enter enter;
    if (!bk_indent_enter_after(editor, moves, (bk_line){enter_line}, &enter)) return false;
    const bk_editor_settings *settings = &editor->settings;
    const bk_name append = bk_names_at(&editor->languages->names, enter.append);
    uint32_t blank = indent_blank(editor, moves, (bk_line){enter_line});
    blank -= enter.remove < blank ? enter.remove : blank;
    indent_space prefix = indent_space_of(editor, moves, (bk_line){enter_line}, blank);
    if (enter.action == BK_INDENT_LESS) prefix = indent_shift(settings, prefix, true);
    if (enter.action == BK_INDENT_MORE) prefix = indent_space_add(settings, prefix, '\t');
    const bk_name nothing = {.text = NULL, .size = 0};
    const bk_name written = enter.action == BK_INDENT_BLOCK ? nothing : append;
    bk_name moved;
    if (!indent_line(editor, moves, (bk_line){line}, INDENT_END, &moved)) return false;
    if (!indent_has_inside(moved, written)) return false;
    indent_space wanted = indent_with_append(settings, prefix, written);
    if (indent_rule_is(editor, moved, BK_LINE_INDENTS_LESS)) {
        wanted = indent_shift(settings, wanted, true);
    }
    const int64_t difference = (int64_t)indent_count_of(settings, wanted) -
                               (int64_t)bk_indent_count(editor, moves, line);
    BK_ASSERT(difference >= INT32_MIN);
    BK_ASSERT(difference <= INT32_MAX);
    *change = (int32_t)difference;
    return true;
}

// Reindent ---------------------------------------------------------------------------------------

// An indentation of `getReindentEditOperations`: the one of a line as it is, or one that
// `shiftIndent` wrote, all spaces or all tabs.
typedef struct indent_ideal {
    indent_space space;
    uint32_t line; // Whose indentation it is, or `BK_INDEX_NONE` when it was shifted.
} indent_ideal;

static indent_ideal indent_ideal_shift(
    const bk_editor_settings *settings, indent_ideal ideal, bool is_less) {
    BK_ASSERT(settings->tab_size > 0);
    const indent_ideal shifted = {
        .space = indent_shift(settings, ideal.space, is_less), .line = BK_INDEX_NONE};
    BK_ASSERT(shifted.space.tabs == 0 || shifted.space.spaces == 0);
    return shifted;
}

// The bytes of an ideal indentation, in `to`. `UINT32_MAX` if more than `bytes_max`.
static uint32_t indent_ideal_write(const bk_editor *editor, const bk_moves *moves,
    indent_ideal ideal, uint8_t *to, uint32_t bytes_max) {
    BK_ASSERT(to != NULL);
    if (ideal.line != BK_INDEX_NONE) {
        const uint32_t blank = indent_blank(editor, moves, (bk_line){ideal.line});
        if (blank > bytes_max) return UINT32_MAX;
        const bk_byte start = {
            bk_line_start(moves->reader, (bk_line){ideal.line}).of[BK_SUM_BYTES]};
        const uint64_t copied = bk_reader_copy(moves->reader, start, to, blank);
        BK_ASSERT(copied == blank);
        return blank;
    }
    const bool is_tabs = !editor->settings.is_inserting_spaces;
    const uint32_t bytes = is_tabs ? ideal.space.tabs : ideal.space.shown;
    if (bytes > bytes_max) return UINT32_MAX;
    for (uint32_t at = 0; at < bytes; at += 1) to[at] = is_tabs ? '\t' : ' ';
    BK_ASSERT(bytes <= bytes_max);
    return bytes;
}

// What the rules say of a line without the brackets of its strings and comments, maybe with
// another indentation, as `ProcessedIndentRulesSupport` with `newIndentation`. A line longer than
// `line_bytes_max` says nothing. False if its tokens are not ready.
static bool indent_rules_with(bk_editor *editor, const bk_moves *moves, uint32_t line,
    const indent_ideal *ideal, uint32_t *indents) {
    BK_ASSERT(line < bk_line_count(moves->reader));
    BK_ASSERT(indents != NULL);
    *indents = 0;
    bk_name text;
    if (!indent_text_of(editor, moves, BK_INDENT_NO_CUT, line, &text)) return true;
    if (!bk_indent_process(editor, (bk_line){line}, 0, &text)) return false;
    if (ideal != NULL) {
        uint8_t *to = &editor->lines[(uint64_t)INDENT_END * editor->line_bytes_max];
        const uint32_t max = editor->line_bytes_max;
        const uint32_t lead = indent_ideal_write(editor, moves, *ideal, to, max);
        const uint32_t blank = bk_name_blanks(text);
        const uint32_t rest = text.size - blank;
        if (lead == UINT32_MAX || rest > max - lead) return true;
        for (uint32_t at = 0; at < rest; at += 1) to[lead + at] = text.text[blank + at];
        text = (bk_name){.text = to, .size = lead + rest};
    }
    *indents = indent_rules_of(editor, text);
    return true;
}

// Whether the indentation of a line is, as a text, an ideal one.
static bool indent_is_ideal(
    const bk_editor *editor, const bk_moves *moves, uint32_t line, indent_ideal ideal) {
    BK_ASSERT(line < bk_line_count(moves->reader));
    BK_ASSERT(ideal.line == BK_INDEX_NONE || ideal.line < line);
    const uint32_t blank = indent_blank(editor, moves, (bk_line){line});
    if (ideal.line == BK_INDEX_NONE) {
        const indent_space old = indent_space_of(editor, moves, (bk_line){line}, blank);
        if (editor->settings.is_inserting_spaces)
            return old.tabs == 0 && blank == ideal.space.shown;
        return old.tabs == blank && blank == ideal.space.tabs;
    }
    if (indent_blank(editor, moves, (bk_line){ideal.line}) != blank) return false;
    const uint32_t start = bk_line_start(moves->reader, (bk_line){line}).of[BK_SUM_BYTES];
    const uint32_t other = bk_line_start(moves->reader, (bk_line){ideal.line}).of[BK_SUM_BYTES];
    uint8_t mine[64];
    uint8_t theirs[64];
    for (uint32_t at = 0; at < blank; at += sizeof(mine)) {
        const uint32_t size = blank - at < sizeof(mine) ? blank - at : (uint32_t)sizeof(mine);
        const uint64_t one = bk_reader_copy(moves->reader, (bk_byte){start + at}, mine, size);
        const uint64_t two = bk_reader_copy(moves->reader, (bk_byte){other + at}, theirs, size);
        BK_ASSERT(one == size);
        BK_ASSERT(two == size);
        for (uint32_t index = 0; index < size; index += 1) {
            if (mine[index] != theirs[index]) return false;
        }
    }
    return true;
}

// `isLineStartInsideString`: the line starts inside a string that an earlier line opened. False if
// its tokens are not ready.
static bool indent_starts_in_string(bk_editor *editor, const bk_moves *moves, uint32_t line) {
    BK_ASSERT(line < bk_line_count(moves->reader));
    const bk_token *tokens = NULL;
    uint32_t count = 0;
    if (!bk_tokens_ask_line(&editor->ask, line, &tokens, &count)) return false;
    BK_ASSERT(count > 0);
    BK_ASSERT(tokens[0].start == 0);
    const bool is_string = tokens[0].kind == BK_CODE_STRING;
    const uint32_t bytes = bk_moves_line_bytes(moves, (bk_line){line});
    if (bytes > 0 && !is_string) return false;
    if (is_string && indent_blank(editor, moves, (bk_line){line}) > 0) return true;
    // A space before it tells a string that goes on from one that starts there.
    uint32_t kind = BK_CODE_PLAIN;
    const bk_tokens_need need = {.line = line, .column = 0, .letter = ' '};
    if (!bk_tokens_ask_inserting(&editor->ask, need, &kind)) return false;
    return kind == BK_CODE_STRING;
}

// The edit of a line whose indentation is not the ideal one: `normalizeIndentation` of it, which
// moves the anchors at its ends, as `replaceMove`.
static void indent_reindent_line(
    bk_editor *editor, const bk_moves *moves, uint32_t line, indent_ideal ideal) {
    BK_ASSERT(line > 0);
    BK_ASSERT(ideal.line == BK_INDEX_NONE || ideal.line < line);
    const uint32_t blank = indent_blank(editor, moves, (bk_line){line});
    const uint32_t bytes = bk_indent_text(&editor->settings, ideal.space.indent, NULL);
    // An empty edit would be left out, and the anchors moved by the one before it.
    if (blank == 0 && bytes == 0) return;
    uint8_t *text = bk_executor_text(&editor->executor, bytes);
    if (text == NULL) return;
    const uint32_t written = bk_indent_text(&editor->settings, ideal.space.indent, text);
    BK_ASSERT(written == bytes);
    const bk_selection range = {
        .anchor = {.line = {line}, .column = 0}, .place = {.line = {line}, .column = blank}};
    bk_executor_add(&editor->executor, moves->reader, range, text, bytes, false);
    bk_executor_moves_anchors(&editor->executor);
}

// The state of `getReindentEditOperations` after a line: the indentation of the lines after it
// that the block has, and the one of the next line.
typedef struct indent_reindent {
    indent_ideal global;
    indent_ideal ideal;
} indent_reindent;

// `indents` with the indentation that the line had before the rules of its own text: whether it
// is ignored asks the line as it is.
static bool indent_reindent_next(bk_editor *editor, const bk_moves *moves, uint32_t line,
    uint32_t indents, indent_reindent *state) {
    BK_ASSERT(line > 0);
    BK_ASSERT(state->ideal.line == BK_INDEX_NONE || state->ideal.line < line);
    uint32_t own = 0;
    if (!indent_rules_with(editor, moves, line, NULL, &own)) return false;
    const bk_editor_settings *settings = &editor->settings;
    if ((own & BK_LINE_INDENTS_NEVER) != 0) return true;
    if ((indents & BK_LINE_INDENTS_MORE) != 0) {
        state->global = indent_ideal_shift(settings, state->global, false);
        state->ideal = state->global;
    } else if ((indents & BK_LINE_INDENTS_NEXT) != 0) {
        state->ideal = indent_ideal_shift(settings, state->ideal, false);
    } else {
        state->ideal = state->global;
    }
    return true;
}

bool bk_indent_reindent(bk_editor *editor, const bk_moves *moves, uint32_t first, uint32_t last) {
    BK_ASSERT(first <= last);
    const uint32_t count = bk_line_count(moves->reader);
    if (count == 1U && bk_moves_line_bytes(moves, (bk_line){0}) == 0) return true;
    if (!bk_indent_has_rules(editor)) return true;
    last = last < count - 1U ? last : count - 1U;
    uint32_t indents = 0;
    while (first <= last) {
        if (!indent_rules_with(editor, moves, first, NULL, &indents)) return false;
        if ((indents & BK_LINE_INDENTS_NEVER) == 0) break;
        first += 1;
    }
    if (first >= last) return true;
    BK_ASSERT(last < count);
    const uint32_t blank = indent_blank(editor, moves, (bk_line){first});
    const indent_ideal lead = {
        .space = indent_space_of(editor, moves, (bk_line){first}, blank), .line = first};
    indent_reindent state = {.global = lead, .ideal = lead};
    if ((indents & BK_LINE_INDENTS_MORE) != 0) {
        state.global = indent_ideal_shift(&editor->settings, state.global, false);
        state.ideal = indent_ideal_shift(&editor->settings, state.ideal, false);
    } else if ((indents & BK_LINE_INDENTS_NEXT) != 0) {
        state.ideal = indent_ideal_shift(&editor->settings, state.ideal, false);
    }
    for (uint32_t line = first + 1U; line <= last && !editor->executor.is_over; line += 1) {
        const bool is_in_string = indent_starts_in_string(editor, moves, line);
        if (editor->ask.has_need) return false;
        if (is_in_string) continue;
        const indent_ideal current = state.ideal;
        if (!indent_rules_with(editor, moves, line, &current, &indents)) return false;
        if ((indents & BK_LINE_INDENTS_LESS) != 0) {
            state.ideal = indent_ideal_shift(&editor->settings, state.ideal, true);
            state.global = indent_ideal_shift(&editor->settings, state.global, true);
        }
        if (!indent_is_ideal(editor, moves, line, state.ideal)) {
            indent_reindent_line(editor, moves, line, state.ideal);
        }
        if (!indent_reindent_next(editor, moves, line, indents, &state)) return false;
    }
    return true;
}
