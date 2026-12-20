#include "edit/enter.h"

#include "base/assert.h"
#include "base/units.h"
#include "base/utf8.h"
#include "edit/columns.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/moves.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/names.h"
#include "text/blocks.h"
#include "text/letters.h"
#include "text/positions.h"
#include "text/reader.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ENTER_PREVIOUS 0U // The places of the copies of lines.
#define ENTER_START 1U
#define ENTER_END 2U

// Whitespace, by how wide it is: with a stop every `tab_size`, as `visibleColumnFromColumn` counts
// it, and with a stop every `indent_size`, as `normalizeIndentation` does.
typedef struct enter_space {
    uint32_t shown;
    uint32_t indent;
} enter_space;

// What `getInheritIndentForLine` answers.
typedef struct enter_inherit {
    bool has_one;
    bool is_more; // `IndentAction.Indent`.
    enter_space space;
} enter_inherit;

uint32_t bk_enter_indentation(const bk_editor_settings *settings, uint32_t width, uint8_t *to) {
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

static enter_space enter_space_add(
    const bk_editor_settings *settings, enter_space space, uint32_t point) {
    BK_ASSERT(point == ' ' || point == '\t');
    BK_ASSERT(settings->indent_size > 0);
    if (point == ' ') return (enter_space){.shown = space.shown + 1U, .indent = space.indent + 1U};
    return (enter_space){
        .shown = bk_columns_tab_after(space.shown, settings->tab_size),
        .indent = bk_columns_tab_after(space.indent, settings->indent_size),
    };
}

// The spaces and tabs at the start of a line.
static uint32_t enter_blank(const bk_moves *moves, bk_line line) {
    BK_ASSERT(moves->reader != NULL);
    const uint32_t first = bk_moves_first_text(moves, line);
    const uint32_t blank = first == UINT32_MAX ? bk_moves_line_bytes(moves, line) : first;
    BK_ASSERT(blank <= bk_moves_line_bytes(moves, line));
    return blank;
}

// The first `bytes` of a line, which are spaces and tabs.
static enter_space enter_space_of(
    const bk_editor *editor, const bk_moves *moves, bk_line line, uint32_t bytes) {
    BK_ASSERT(bytes <= enter_blank(moves, line));
    const bk_byte start = {bk_line_start(moves->reader, line).of[BK_SUM_BYTES]};
    bk_letters letters = bk_letters_open(moves->reader, start);
    enter_space space = {.shown = 0, .indent = 0};
    for (uint32_t at = 0; at < bytes; at += 1) {
        uint32_t point = 0;
        const bool has_letter = bk_letters_next(&letters, &point);
        BK_ASSERT(has_letter);
        space = enter_space_add(&editor->settings, space, point);
    }
    return space;
}

// `ShiftCommand.shiftIndent` and `unshiftIndent`, by one: all spaces, or all tabs.
static enter_space enter_shift(
    const bk_editor_settings *settings, enter_space space, bool is_less) {
    BK_ASSERT(settings->tab_size > 0);
    BK_ASSERT(settings->indent_size > 0);
    if (settings->is_inserting_spaces) {
        const uint32_t size = settings->indent_size;
        const uint32_t stop = is_less ? bk_columns_tab_before(space.shown, size)
                                      : bk_columns_tab_after(space.shown, size);
        return (enter_space){.shown = stop, .indent = stop};
    }
    const uint32_t size = settings->tab_size;
    const uint32_t stop = is_less ? bk_columns_tab_before(space.shown, size)
                                  : bk_columns_tab_after(space.shown, size);
    const uint32_t tabs = stop / size;
    return (enter_space){.shown = stop, .indent = tabs * settings->indent_size};
}

// `normalizeIndentation` of whitespace, maybe a tab, and a text: how wide the whitespace at its
// start is, and what follows it.
static uint32_t enter_normalize(const bk_editor_settings *settings, enter_space space, bool has_tab,
    bk_name append, bk_name *rest) {
    BK_ASSERT(append.text != NULL || append.size == 0);
    BK_ASSERT(settings->indent_size > 0);
    enter_space width = space;
    if (has_tab) width = enter_space_add(settings, width, '\t');
    uint32_t at = 0;
    while (at < append.size && (append.text[at] == ' ' || append.text[at] == '\t')) {
        width = enter_space_add(settings, width, append.text[at]);
        at += 1;
    }
    *rest = (bk_name){.text = append.size == 0 ? NULL : &append.text[at], .size = append.size - at};
    return width.indent;
}

// A copy of a line in one of the three places for them. False if it is too long.
static bool enter_line(
    bk_editor *editor, const bk_moves *moves, bk_line line, uint32_t place, bk_name *copy) {
    BK_ASSERT(place <= ENTER_END);
    BK_ASSERT(line.at < bk_line_count(moves->reader));
    const uint32_t bytes = bk_moves_line_bytes(moves, line);
    if (bytes > editor->line_bytes_max) return false;
    uint8_t *to = &editor->lines[(uint64_t)place * editor->line_bytes_max];
    const bk_byte start = {bk_line_start(moves->reader, line).of[BK_SUM_BYTES]};
    const uint64_t copied = bk_reader_copy(moves->reader, start, to, bytes);
    BK_ASSERT(copied == bytes);
    *copy = (bk_name){.text = to, .size = bytes};
    return true;
}

// The rest of `_enter` once the language said what to do, as `getEnterAction` builds it.
static void enter_by_action(const bk_editor *editor, const bk_moves *moves, bk_spot first,
    const bk_enter *enter, bk_enter_plan *plan) {
    BK_ASSERT(editor->languages != NULL);
    BK_ASSERT(enter->action <= BK_INDENT_LESS);
    const bk_editor_settings *settings = &editor->settings;
    const bk_name append = bk_names_at(&editor->languages->names, enter->append);
    const bool is_more = enter->action == BK_INDENT_MORE;
    const bool has_tab = is_more || (append.size == 0 && enter->action == BK_INDENT_BLOCK);
    const uint32_t blank = enter_blank(moves, first.line);
    uint32_t bytes = blank < first.column ? blank : first.column;
    bytes -= enter->remove < bytes ? enter->remove : bytes;
    enter_space space = enter_space_of(editor, moves, first.line, bytes);
    if (enter->action == BK_INDENT_LESS) space = enter_shift(settings, space, true);
    plan->width = enter_normalize(settings, space, has_tab, append, &plan->rest);
    if (enter->action != BK_INDENT_BLOCK) return;
    const bk_name nothing = {.text = NULL, .size = 0};
    bk_name none;
    plan->second = enter_normalize(settings, space, false, nothing, &none);
    const uint32_t middle = bk_enter_indentation(settings, plan->width, NULL) + plan->rest.size;
    const uint32_t last = bk_enter_indentation(settings, plan->second, NULL);
    BK_ASSERT(middle <= INT32_MAX);
    plan->after = BK_AFTER_MOVED;
    plan->lines = -1;
    plan->bytes = (int32_t)middle - (int32_t)last;
}

// `getEnterAction`: what the rules of Enter and the pairs of brackets say. False if they say
// nothing, or a line is too long to ask them.
static bool enter_by_rules(
    bk_editor *editor, const bk_moves *moves, bk_spot first, bk_spot last, bk_enter_plan *plan) {
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    BK_ASSERT(first.line.at <= last.line.at);
    bk_name previous = {.text = NULL, .size = 0};
    bk_name start;
    bk_name end;
    const bk_line above = {first.line.at - 1U};
    if (first.line.at > 0 && !enter_line(editor, moves, above, ENTER_PREVIOUS, &previous)) {
        return false;
    }
    if (!enter_line(editor, moves, first.line, ENTER_START, &start)) return false;
    if (!enter_line(editor, moves, last.line, ENTER_END, &end)) return false;
    const bk_enter_text text = {
        .previous = previous,
        .before = {.text = start.text, .size = first.column},
        .after = {.text = &end.text[last.column], .size = end.size - last.column},
    };
    bk_enter enter;
    const bool has_enter = bk_language_enter(editor->languages, editor->language, &editor->room,
        &text, editor->settings.auto_indent, &enter);
    if (has_enter) enter_by_action(editor, moves, first, &enter, plan);
    return has_enter;
}

// `/^\s+$/` of JavaScript, a letter at a time.
static bool enter_is_space(uint32_t point) {
    BK_ASSERT(point <= 0x10FFFFU);
    const bool is_ascii = point == ' ' || (point >= 0x09U && point <= 0x0DU);
    const bool is_wide = (point >= 0x2000U && point <= 0x200AU) || point == 0x00A0U ||
                         point == 0x1680U || point == 0x2028U || point == 0x2029U ||
                         point == 0x202FU || point == 0x205FU || point == 0x3000U ||
                         point == 0xFEFFU;
    return is_ascii || is_wide;
}

static bool enter_is_blank(bk_name line) {
    BK_ASSERT(line.text != NULL || line.size == 0);
    uint32_t at = 0;
    while (at < line.size) {
        const uint32_t bytes = bk_utf8_letter_bytes(&line.text[at], line.size - at);
        if (bytes == 0) return false;     // Not valid UTF-8, so not a space either.
        BK_ASSERT(line.text[at] != '\n'); // A line has no line break.
        if (!enter_is_space(bk_utf8_point(&line.text[at]))) return false;
        at += bytes;
    }
    BK_ASSERT(at == line.size);
    return true;
}

// A line of the text as `getIndentForEnter` sees it: the one of the cursor ends there.
static bool enter_text_of(
    bk_editor *editor, const bk_moves *moves, bk_spot first, bk_line line, bk_name *text) {
    BK_ASSERT(line.at <= first.line.at);
    BK_ASSERT(moves->reader != NULL);
    const uint32_t place = line.at == first.line.at ? ENTER_START : ENTER_PREVIOUS;
    if (!enter_line(editor, moves, line, place, text)) return false;
    if (line.at == first.line.at) text->size = first.column;
    return true;
}

static uint32_t enter_indents(bk_editor *editor, bk_name text) {
    BK_ASSERT(editor->language < editor->languages->count);
    BK_ASSERT(text.text != NULL || text.size == 0);
    const bk_language *language = &editor->languages->languages[editor->language];
    return bk_language_indent(language, &editor->room, text);
}

// `getPrecedingValidLine`: the first line above `below` that is neither blank nor ignored. False if
// a line is too long. `BK_INDEX_NONE` if there is none.
static bool enter_valid_above(
    bk_editor *editor, const bk_moves *moves, bk_spot first, uint32_t below, uint32_t *found) {
    BK_ASSERT(below <= first.line.at + 1U);
    BK_ASSERT(found != NULL);
    *found = BK_INDEX_NONE;
    for (uint32_t line = below; line > 0; line -= 1) {
        bk_name text;
        if (!enter_text_of(editor, moves, first, (bk_line){line - 1U}, &text)) return false;
        const bool is_ignored = (enter_indents(editor, text) & BK_LINE_INDENTS_NEVER) != 0;
        if (is_ignored || enter_is_blank(text)) continue;
        *found = line - 1U;
        return true;
    }
    return true;
}

// The whitespace at the start of a line, as `getIndentForEnter` sees it.
static enter_space enter_lead(
    const bk_editor *editor, const bk_moves *moves, bk_spot first, uint32_t line) {
    BK_ASSERT(line <= first.line.at);
    const uint32_t blank = enter_blank(moves, (bk_line){line});
    const uint32_t bytes = line == first.line.at && first.column < blank ? first.column : blank;
    BK_ASSERT(bytes <= blank);
    return enter_space_of(editor, moves, (bk_line){line}, bytes);
}

// The line whose indentation the new line takes, when the one above `found` indents only the
// next one: the first line of those. False if a line is too long.
static bool enter_after_next(
    bk_editor *editor, const bk_moves *moves, bk_spot first, uint32_t found, uint32_t *taken) {
    BK_ASSERT(found > 0);
    BK_ASSERT(found <= first.line.at);
    *taken = found;
    bk_name text;
    if (!enter_text_of(editor, moves, first, (bk_line){found - 1U}, &text)) return false;
    const uint32_t indents = enter_indents(editor, text);
    const uint32_t more_or_less = BK_LINE_INDENTS_MORE | BK_LINE_INDENTS_LESS;
    if ((indents & more_or_less) != 0 || (indents & BK_LINE_INDENTS_NEXT) == 0) return true;
    // Lines from 1 here, as in Monaco, so `stop` is none at 0, and the line after it is `stop`
    // from 0.
    uint32_t stop = 0;
    for (uint32_t line = found - 1U; line > 0; line -= 1) {
        if (!enter_text_of(editor, moves, first, (bk_line){line - 1U}, &text)) return false;
        if ((enter_indents(editor, text) & BK_LINE_INDENTS_NEXT) != 0) continue;
        stop = line;
        break;
    }
    *taken = stop;
    return true;
}

// `getInheritIndentForLine` of the new line, which honors the indentation that someone typed.
// False if a line is too long.
static bool enter_inherit_of(
    bk_editor *editor, const bk_moves *moves, bk_spot first, enter_inherit *inherit) {
    BK_ASSERT(first.line.at < UINT32_MAX - 1U);
    BK_ASSERT(editor->language != BK_INDEX_NONE);
    const uint32_t below = first.line.at + 1U;
    *inherit = (enter_inherit){.has_one = true, .space = {.shown = 0, .indent = 0}};
    for (uint32_t line = below; line > 0; line -= 1) {
        const uint32_t bytes = line - 1U == first.line.at
                                   ? first.column
                                   : bk_moves_line_bytes(moves, (bk_line){line - 1U});
        if (bytes != 0) break;
        if (line == 1) return true;
    }
    uint32_t found = BK_INDEX_NONE;
    if (!enter_valid_above(editor, moves, first, below, &found)) return false;
    if (found == BK_INDEX_NONE) {
        inherit->has_one = false;
        return true;
    }
    bk_name text;
    if (!enter_text_of(editor, moves, first, (bk_line){found}, &text)) return false;
    const uint32_t indents = enter_indents(editor, text);
    const enter_space lead = enter_lead(editor, moves, first, found);
    const uint32_t more = BK_LINE_INDENTS_MORE | BK_LINE_INDENTS_NEXT;
    if ((indents & more) != 0) {
        *inherit = (enter_inherit){.has_one = true, .is_more = true, .space = lead};
    } else if ((indents & BK_LINE_INDENTS_LESS) != 0 || found == 0) {
        *inherit = (enter_inherit){.has_one = true, .space = lead};
    } else {
        uint32_t taken = found;
        if (!enter_after_next(editor, moves, first, found, &taken)) return false;
        *inherit = (enter_inherit){
            .has_one = true, .space = enter_lead(editor, moves, first, taken)};
    }
    return true;
}

// `getIndentForEnter`, and what `_enter` does with it: the whitespace after the cursor goes, and
// the new line has the indentation of the rules. False if they say nothing.
static bool enter_by_indents(
    bk_editor *editor, const bk_moves *moves, bk_spot first, bk_spot last, bk_enter_plan *plan) {
    BK_ASSERT(editor->language < editor->languages->count);
    BK_ASSERT(first.line.at <= last.line.at);
    const bk_language *language = &editor->languages->languages[editor->language];
    if (language->own.indent_more == 0 && language->own.indent_less == 0) return false;
    enter_inherit inherit;
    if (!enter_inherit_of(editor, moves, first, &inherit)) return false;
    enter_space after = enter_lead(editor, moves, first, first.line.at);
    if (inherit.has_one) {
        after = inherit.is_more ? enter_shift(&editor->settings, inherit.space, false)
                                : inherit.space;
        bk_name end;
        if (!enter_line(editor, moves, last.line, ENTER_END, &end)) return false;
        const bk_name rest = {.text = &end.text[last.column], .size = end.size - last.column};
        if ((enter_indents(editor, rest) & BK_LINE_INDENTS_LESS) != 0) {
            after = enter_shift(&editor->settings, after, true);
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
    uint32_t shown = enter_space_of(editor, moves, last.line, last.column).shown;
    const uint32_t size = editor->settings.indent_size;
    if (!editor->settings.is_inserting_spaces) shown = (shown + size - 1U) / size;
    const int64_t offset = (int64_t)shown -
                           (int64_t)bk_enter_indentation(&editor->settings, after.indent, NULL);
    plan->bytes = offset < 0 ? (int32_t)offset : 0;
    return true;
}

bk_enter_plan bk_enter_plan_of(bk_editor *editor, const bk_moves *moves, bk_selection range) {
    BK_ASSERT(editor->settings.auto_indent <= BK_LEVEL_FULL);
    BK_ASSERT(moves->reader != NULL);
    const bk_spot first = bk_selection_first(&range);
    const bk_spot last = bk_selection_last(&range);
    bk_enter_plan plan = {
        .range = {.anchor = first, .place = last},
        .width = 0,
        .rest = {.text = NULL, .size = 0},
        .second = BK_INDEX_NONE,
        .after = BK_AFTER_END,
    };
    const bk_indent_level level = editor->settings.auto_indent;
    if (level == BK_LEVEL_NONE) return plan;
    const uint32_t blank = enter_blank(moves, first.line);
    plan.width = enter_space_of(
        editor, moves, first.line, blank < first.column ? blank : first.column)
                     .indent;
    if (level == BK_LEVEL_KEEP || editor->language == BK_INDEX_NONE) return plan;
    if (enter_by_rules(editor, moves, first, last, &plan)) return plan;
    if (level == BK_LEVEL_FULL) (void)enter_by_indents(editor, moves, first, last, &plan);
    return plan;
}
