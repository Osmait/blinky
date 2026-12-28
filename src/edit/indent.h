// What Enter writes at a cursor, as `EnterOperation._enter` of Monaco: a line break, and the
// indentation that the line above or the rules of the language give the new line.

#pragma once

#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/executor.h"
#include "edit/moves.h"
#include "rules/language.h"
#include "rules/names.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct bk_indent_plan {
    bk_selection range; // What it replaces: the selection, and maybe whitespace after it.
    uint32_t width;     // Of the indentation of the new line, with a stop every `indent_size`.
    bk_name rest;       // What a rule of the language writes after that indentation.
    uint32_t second;    // `BK_INDEX_NONE`, or the width of a third line that closes a block.
    bk_after after;     // `BK_AFTER_END`, or `BK_AFTER_MOVED` by `lines` and `bytes`.
    int32_t lines;
    int32_t bytes;
} bk_indent_plan;

/// For one cursor. It may copy lines into the editor, and match the rules of its language there.
/// A line whose tokens are not ready keeps its indentation, as one that Monaco would not colour:
/// the ask has the need, unless the command goes without them.
/// With `is_plain` all of them do.
bk_indent_plan bk_indent_enter(
    bk_editor *editor, const bk_moves *moves, bk_selection range, bool is_plain);

/// Whether Enter would read the same lines too many times, as with thousands of cursors in a line
/// of kilobytes: each one matches the rules with all that there is before it. Then no cursor asks
/// them, so that all of them get the same.
bool bk_indent_is_costly(bk_editor *editor, const bk_moves *moves);

/// How the one that asks for an indentation writes it, which the settings do not have to know.
typedef struct bk_indent_asked {
    uint32_t tab_size;
    uint32_t indent_size;
    bool is_without_tokens;
} bk_indent_asked;

/// The width of the indentation that Enter gives to the line that would start at a spot, for who
/// writes it without a command. It is the one that is seen, with tabs of `tab_size`. Between two
/// brackets it is the one of the bracket that closes, as there is one line break, and `*inside` is
/// the one of the line that Enter writes between them. If it writes one line, `BK_INDEX_NONE`.
/// `BK_NOTHING_TO_DO` if the language says nothing, or a line is too long.
bk_result bk_indent_new_line(bk_editor *editor, bk_spot spot, const bk_indent_asked *asked,
    uint32_t *width, uint32_t *inside);

/// What typing a letter does to the indentation of its line, as `AutoIndentOperation`.
typedef struct bk_indent_typing {
    bk_selection range; // From the start of the line to the end of the selection.
    uint32_t width;     // Of its new indentation.
    uint32_t keep_from; // The bytes of the line that stay after it.
    uint32_t keep_to;
} bk_indent_typing;

/// False if the indentation stays. `has_pair` says whether a closing pair opens with that letter,
/// which `getIndentActionForType` asks.
bool bk_indent_typed(bk_editor *editor, const bk_moves *moves, bk_selection selection,
    bk_name typed, bool has_pair, bk_indent_typing *typing);

/// The same, for who knows its `width`: finding it may read all the lines above.
bk_indent_typing bk_indent_typed_with(
    const bk_editor *editor, const bk_moves *moves, bk_selection selection, uint32_t width);

/// `InterceptorElectricCharOperation`: a closing bracket typed at `place`, with only whitespace
/// before it, gives its line the indentation of the line of its open bracket. False if not.
bool bk_indent_electric(bk_editor *editor, const bk_moves *moves, bk_spot place, bk_name typed,
    bk_indent_typing *typing);

/// A white space, as a regular expression of JavaScript matches it with s after a backslash.
bool bk_indent_is_space(uint32_t point);

/// `getEnterAction` at the end of a line. False if the language says nothing.
bool bk_indent_enter_after(bk_editor *editor, const bk_moves *moves, bk_line line, bk_enter *enter);

/// The first `line` lines, without the last ones of them that only have spaces and tabs: how many
/// they are. The cursors of a command remember the way in `climbs`.
uint32_t bk_indent_text_above(const bk_editor *editor, const bk_moves *moves, uint32_t line);

/// `_goodIndentForLine` of Tab, normalized: the width of the indentation that the rules give a
/// line, and a text of a rule of Enter after it. False if they give none.
bool bk_indent_good(
    bk_editor *editor, const bk_moves *moves, bk_line line, uint32_t *width, bk_name *rest);

/// `getGoodIndentForLine` of `MoveLinesCommand`, on the lines of `view`: `getSpaceCnt` of the
/// indentation that the rules give line `line`. False if they give none. What the line itself and
/// the rules of Enter say is of `language`, and without one there is nothing.
bool bk_indent_good_moved(bk_editor *editor, const bk_moves *moves, const bk_indent_view *view,
    uint32_t language, uint32_t line, uint32_t *count);

/// `getLanguageIdAtPosition` of the start of a line, which may be one inside of the language of the
/// editor. `BK_INDEX_NONE` if it has no `indentationRules`, or the tokens are not ready.
uint32_t bk_indent_line_language(bk_editor *editor, const bk_moves *moves, uint32_t line);

/// `parseEnterResult` of `MoveLinesCommand`: how much the rules of Enter at the end of line
/// `enter_line` change `getSpaceCnt` of the indentation of line `line`. False if they say nothing,
/// or line `moved` does not have what they would write.
bool bk_indent_enter_change(
    bk_editor *editor, const bk_moves *moves, uint32_t line, uint32_t enter_line, int32_t *change);

/// `generateIndent`: so many columns as tabs and spaces, as the settings want, none if `count` is
/// below zero. Writes them to `to` if it is not NULL. Answers how many bytes.
uint32_t bk_indent_generate(const bk_editor_settings *settings, int64_t count, uint8_t *to);

/// `getIndentMetadata`: what the rules say of the text of a line as it is, `BK_LINE_INDENTS_*`.
/// False if it is longer than `line_bytes_max`.
bool bk_indent_metadata(bk_editor *editor, const bk_moves *moves, uint32_t line, uint32_t *indents);

/// `getProcessedTokens`: the brackets of the language go from the parts of a copy of a line that
/// are strings, comments or regular expressions. The copy is in `lines` of the editor, and has the
/// bytes of the line from `from`. Its tokens are read only when it has a bracket of a language that
/// it may be of. False if they are not ready: then the ask has the need, unless the command goes
/// without them, and then the copy stays as it is.
bool bk_indent_process(bk_editor *editor, bk_line line, uint32_t from, bk_name *copy);

/// A line that is not cut, for `bk_indent_rules_at`.
#define BK_INDENT_NO_CUT ((bk_spot){.line = {UINT32_MAX}, .column = 0})

/// `ProcessedIndentRulesSupport`: `BK_LINE_INDENTS_*` of a line, which ends at `cut` if that is in
/// it, without the brackets of its strings, comments and regular expressions. False if it is too
/// long, or its tokens are not ready.
bool bk_indent_rules_at(
    bk_editor *editor, const bk_moves *moves, bk_spot cut, uint32_t line, uint32_t *indents);

/// Whether the language of the editor has `indentationRules`.
bool bk_indent_has_rules(const bk_editor *editor);

/// `getSpaceCnt` of the indentation of a line: a tab counts `tab_size`.
uint32_t bk_indent_count(const bk_editor *editor, const bk_moves *moves, uint32_t line);

/// `getReindentEditOperations` from line `first` to line `last`: the edits of the last command of
/// the executor, which move the anchors at their ends. A line longer than `line_bytes_max` says
/// nothing to the rules. False if the tokens of a line are not ready: the ask has the need.
bool bk_indent_reindent(bk_editor *editor, const bk_moves *moves, uint32_t first, uint32_t last);

/// `normalizeIndentation`: so many columns of whitespace as tabs and spaces, as the settings want.
/// Writes them to `to` if it is not NULL. Answers how many bytes.
uint32_t bk_indent_text(const bk_editor_settings *settings, uint32_t width, uint8_t *to);
