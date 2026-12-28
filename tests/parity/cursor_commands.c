// The names of the commands of Monaco, and which steps are known here.
#include "parity/cursor_play.h"

#include "blinky.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/editor.h"
#include "edit/reveals.h"
#include "json.h"
#include "rules/language.h"
#include "test.h"
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct command_name {
    const char *name;
    bk_do_kind kind;
    bool is_selecting;
} command_name;

// The commands with no arguments, or with only a position.
static const command_name command_names[] = {
    {"editor.action.setSelectionAnchor", BK_DO_MARK_SET, false},
    {"editor.action.goToSelectionAnchor", BK_DO_MARK_GO, false},
    {"editor.action.selectFromAnchorToCursor", BK_DO_MARK_SELECT, false},
    {"editor.action.cancelSelectionAnchor", BK_DO_MARK_CANCEL, false},
    {"editor.action.insertFinalNewLine", BK_DO_FINAL_BREAK, false},
    {"blinky.unusualBreaks", BK_DO_UNUSUAL_BREAKS, false},
    {"deleteLeft", BK_DO_DELETE_LEFT, false},
    {"deleteRight", BK_DO_DELETE_RIGHT, false},
    {"tab", BK_DO_TAB, false},
    {"outdent", BK_DO_OUTDENT, false},
    {"Undo", BK_DO_UNDO, false},
    {"Redo", BK_DO_REDO, false},
    {"cursorUndo", BK_DO_CURSOR_UNDO, false},
    {"cursorRedo", BK_DO_CURSOR_REDO, false},
    {"_moveTo", BK_DO_MOVE_TO, false},
    {"_moveToSelect", BK_DO_MOVE_TO, true},
    {"_lastCursorMoveToSelect", BK_DO_LAST_MOVE_TO, true},
    {"cursorLeft", BK_DO_LEFT, false},
    {"cursorLeftSelect", BK_DO_LEFT, true},
    {"cursorRight", BK_DO_RIGHT, false},
    {"cursorRightSelect", BK_DO_RIGHT, true},
    {"cursorUp", BK_DO_UP, false},
    {"cursorUpSelect", BK_DO_UP, true},
    {"cursorDown", BK_DO_DOWN, false},
    {"cursorDownSelect", BK_DO_DOWN, true},
    {"cursorHome", BK_DO_HOME, false},
    {"cursorHomeSelect", BK_DO_HOME, true},
    {"cursorEnd", BK_DO_END, false},
    {"cursorEndSelect", BK_DO_END, true},
    {"cursorLineStart", BK_DO_LINE_START, false},
    {"cursorLineStartSelect", BK_DO_LINE_START, true},
    {"cursorLineEnd", BK_DO_LINE_END, false},
    {"cursorLineEndSelect", BK_DO_LINE_END, true},
    {"cursorTop", BK_DO_TOP, false},
    {"cursorTopSelect", BK_DO_TOP, true},
    {"cursorBottom", BK_DO_BOTTOM, false},
    {"cursorBottomSelect", BK_DO_BOTTOM, true},
    {"SelectAll", BK_DO_SELECT_ALL, false},
    {"_lineSelect", BK_DO_LINE_SELECT, false},
    {"_lineSelectDrag", BK_DO_LINE_SELECT, true},
    {"lastCursorLineSelect", BK_DO_LAST_LINE_SELECT, false},
    {"lastCursorLineSelectDrag", BK_DO_LAST_LINE_SELECT, true},
    {"expandLineSelection", BK_DO_EXPAND_LINE, false},
    {"cursorColumnSelectLeft", BK_DO_COLUMN_LEFT, false},
    {"cursorColumnSelectRight", BK_DO_COLUMN_RIGHT, false},
    {"cursorColumnSelectUp", BK_DO_COLUMN_UP, false},
    {"cursorColumnSelectDown", BK_DO_COLUMN_DOWN, false},
    {"cancelSelection", BK_DO_CANCEL, false},
    {"removeSecondaryCursors", BK_DO_ONE_CURSOR, false},
    {"editor.action.insertCursorAbove", BK_DO_ADD_UP, false},
    {"editor.action.insertCursorBelow", BK_DO_ADD_DOWN, false},
    {"createCursor", BK_DO_CREATE_CURSOR, false},
    {"_wordSelect", BK_DO_WORD_SELECT, false},
    {"_wordSelectDrag", BK_DO_WORD_SELECT, true},
    {"lastCursorWordSelect", BK_DO_LAST_WORD_SELECT, false},
};

typedef struct line_command {
    const char *name;
    bk_do_kind kind;
    bool is_down;
} line_command;

// The actions of `linesOperations.ts`, `caretOperations.ts` and `transpose.ts`.
static const line_command line_commands[] = {
    {"editor.action.copyLinesUpAction", BK_DO_COPY_LINES, false},
    {"editor.action.copyLinesDownAction", BK_DO_COPY_LINES, true},
    {"editor.action.duplicateSelection", BK_DO_DUPLICATE, false},
    {"editor.action.moveLinesUpAction", BK_DO_MOVE_LINES, false},
    {"editor.action.moveLinesDownAction", BK_DO_MOVE_LINES, true},
    {"editor.action.sortLinesAscending", BK_DO_SORT_LINES, false},
    {"editor.action.sortLinesDescending", BK_DO_SORT_LINES, true},
    {"editor.action.removeDuplicateLines", BK_DO_DELETE_DUPLICATES, false},
    {"editor.action.reverseLines", BK_DO_REVERSE_LINES, false},
    {"editor.action.deleteLines", BK_DO_DELETE_LINES, false},
    {"editor.action.indentLines", BK_DO_INDENT, false},
    {"editor.action.outdentLines", BK_DO_OUTDENT, false},
    {"editor.action.insertLineBefore", BK_DO_LINE_BEFORE, false},
    {"editor.action.insertLineAfter", BK_DO_LINE_AFTER, false},
    {"deleteAllLeft", BK_DO_DELETE_ALL_LEFT, false},
    {"deleteAllRight", BK_DO_DELETE_ALL_RIGHT, false},
    {"editor.action.joinLines", BK_DO_JOIN_LINES, false},
    {"editor.action.reindentlines", BK_DO_REINDENT, false},
    {"editor.action.reindentselectedlines", BK_DO_REINDENT_SELECTED, false},
    {"editor.action.transpose", BK_DO_TRANSPOSE, false},
    {"editor.action.moveCarretLeftAction", BK_DO_CARET_LEFT, false},
    {"editor.action.moveCarretRightAction", BK_DO_CARET_RIGHT, false},
    {"editor.action.transposeLetters", BK_DO_TRANSPOSE_LETTERS, false},
    {"editor.action.addSelectionToNextFindMatch", BK_DO_ADD_NEXT_MATCH, false},
    {"editor.action.addSelectionToPreviousFindMatch", BK_DO_ADD_PREVIOUS_MATCH, false},
    {"editor.action.moveSelectionToNextFindMatch", BK_DO_MOVE_NEXT_MATCH, false},
    {"editor.action.moveSelectionToPreviousFindMatch", BK_DO_MOVE_PREVIOUS_MATCH, false},
    {"editor.action.selectHighlights", BK_DO_SELECT_MATCHES, false},
    {"editor.action.insertCursorAtEndOfEachLineSelected", BK_DO_ADD_LINE_ENDS, false},
    {"editor.action.addCursorsToBottom", BK_DO_ADD_TO_BOTTOM, false},
    {"editor.action.addCursorsToTop", BK_DO_ADD_TO_TOP, false},
    {"editor.action.focusNextCursor", BK_DO_NEXT_CURSOR, false},
    {"editor.action.focusPreviousCursor", BK_DO_PREVIOUS_CURSOR, false},
    {"lineBreakInsert", BK_DO_LINE_BREAK, false},
};

// The actions of `linesOperations.ts` that write in another case.
static const char *const case_commands[] = {
    [BK_CASE_UPPER] = "editor.action.transformToUppercase",
    [BK_CASE_LOWER] = "editor.action.transformToLowercase",
    [BK_CASE_TITLE] = "editor.action.transformToTitlecase",
    [BK_CASE_SNAKE] = "editor.action.transformToSnakecase",
    [BK_CASE_CAMEL] = "editor.action.transformToCamelcase",
    [BK_CASE_PASCAL] = "editor.action.transformToPascalcase",
    [BK_CASE_KEBAB] = "editor.action.transformToKebabcase",
};

// The actions of `comment.ts`.
static const char *const line_comment_commands[] = {
    [BK_COMMENT_TOGGLE] = "editor.action.commentLine",
    [BK_COMMENT_ADD] = "editor.action.addCommentLine",
    [BK_COMMENT_REMOVE] = "editor.action.removeCommentLine",
};

typedef struct word_command {
    const char *name;
    bk_do_kind kind;
    bk_word_way word;
    bool is_selecting;
    bool is_spacing;
} word_command;

// The commands of `wordOperations.ts` and `wordPartOperations.ts`.
static const word_command word_commands[] = {
    {"cursorWordStartLeft", BK_DO_WORD_LEFT, BK_WORD_START, false, false},
    {"cursorWordEndLeft", BK_DO_WORD_LEFT, BK_WORD_END, false, false},
    {"cursorWordLeft", BK_DO_WORD_LEFT, BK_WORD_START_FAST, false, false},
    {"cursorWordStartLeftSelect", BK_DO_WORD_LEFT, BK_WORD_START, true, false},
    {"cursorWordEndLeftSelect", BK_DO_WORD_LEFT, BK_WORD_END, true, false},
    {"cursorWordLeftSelect", BK_DO_WORD_LEFT, BK_WORD_START_FAST, true, false},
    {"cursorWordAccessibilityLeft", BK_DO_WORD_LEFT, BK_WORD_ACCESSIBLE, false, false},
    {"cursorWordAccessibilityLeftSelect", BK_DO_WORD_LEFT, BK_WORD_ACCESSIBLE, true, false},
    {"cursorWordStartRight", BK_DO_WORD_RIGHT, BK_WORD_START, false, false},
    {"cursorWordEndRight", BK_DO_WORD_RIGHT, BK_WORD_END, false, false},
    {"cursorWordRight", BK_DO_WORD_RIGHT, BK_WORD_END, false, false},
    {"cursorWordStartRightSelect", BK_DO_WORD_RIGHT, BK_WORD_START, true, false},
    {"cursorWordEndRightSelect", BK_DO_WORD_RIGHT, BK_WORD_END, true, false},
    {"cursorWordRightSelect", BK_DO_WORD_RIGHT, BK_WORD_END, true, false},
    {"cursorWordAccessibilityRight", BK_DO_WORD_RIGHT, BK_WORD_ACCESSIBLE, false, false},
    {"cursorWordAccessibilityRightSelect", BK_DO_WORD_RIGHT, BK_WORD_ACCESSIBLE, true, false},
    {"cursorWordPartLeft", BK_DO_WORD_LEFT, BK_WORD_PART, false, false},
    {"cursorWordPartLeftSelect", BK_DO_WORD_LEFT, BK_WORD_PART, true, false},
    {"cursorWordPartRight", BK_DO_WORD_RIGHT, BK_WORD_PART, false, false},
    {"cursorWordPartRightSelect", BK_DO_WORD_RIGHT, BK_WORD_PART, true, false},
    {"deleteWordStartLeft", BK_DO_WORD_DELETE_LEFT, BK_WORD_START, false, false},
    {"deleteWordEndLeft", BK_DO_WORD_DELETE_LEFT, BK_WORD_END, false, false},
    {"deleteWordLeft", BK_DO_WORD_DELETE_LEFT, BK_WORD_START, false, true},
    {"deleteWordStartRight", BK_DO_WORD_DELETE_RIGHT, BK_WORD_START, false, false},
    {"deleteWordEndRight", BK_DO_WORD_DELETE_RIGHT, BK_WORD_END, false, false},
    {"deleteWordRight", BK_DO_WORD_DELETE_RIGHT, BK_WORD_END, false, true},
    {"deleteWordPartLeft", BK_DO_WORD_DELETE_LEFT, BK_WORD_PART, false, true},
    {"deleteWordPartRight", BK_DO_WORD_DELETE_RIGHT, BK_WORD_PART, false, true},
    {"deleteInsideWord", BK_DO_DELETE_WORD, BK_WORD_START, false, false},
};

typedef struct cursor_move {
    const char *to;
    bk_do_kind kind;
} cursor_move;

static const cursor_move cursor_moves[] = {
    {"left", BK_DO_LEFT},
    {"right", BK_DO_RIGHT},
    {"up", BK_DO_UP},
    {"down", BK_DO_DOWN},
    {"prevBlankLine", BK_DO_BLANK_BEFORE},
    {"nextBlankLine", BK_DO_BLANK_AFTER},
    {"wrappedLineStart", BK_DO_ROW_START},
    {"wrappedLineFirstNonWhitespaceCharacter", BK_DO_ROW_FIRST_TEXT},
    {"wrappedLineColumnCenter", BK_DO_ROW_CENTER},
    {"wrappedLineEnd", BK_DO_ROW_END},
    {"wrappedLineLastNonWhitespaceCharacter", BK_DO_ROW_LAST_TEXT},
    {"viewPortTop", BK_DO_SCREEN_TOP},
    {"viewPortCenter", BK_DO_SCREEN_CENTER},
    {"viewPortBottom", BK_DO_SCREEN_BOTTOM},
    {"viewPortIfOutside", BK_DO_SCREEN_INSIDE},
};

bool play_flag_of(const json *record, uint32_t object, const char *key) {
    const uint32_t node = object == JSON_NONE ? JSON_NONE : json_member(record, object, key);
    return node != JSON_NONE && record->nodes[node].kind == JSON_TRUE;
}

bool play_flag_at(const json *record, uint32_t step, uint32_t index) {
    return record->nodes[play_at(record, step, index)].kind == JSON_TRUE;
}

// Monaco: `CursorMove.parse`. False if it is not here yet.
static bool cursor_move_read(const json *record, uint32_t args, bk_do *command) {
    char to[48] = "";
    const uint32_t size = json_text(record, json_member(record, args, "to"), to, sizeof(to) - 1U);
    to[size] = '\0';
    const uint32_t by = json_member(record, args, "by");
    const uint32_t value = json_member(record, args, "value");
    command->count = play_is_null(record, value) ? 1U : (uint32_t)play_number(record, value);
    if (command->count == 0) command->count = 1;
    command->is_selecting = play_flag_of(record, args, "select");
    command->by = BK_BY_LINE;
    if (!play_is_null(record, by) && json_is_text(record, by, "wrappedLine"))
        command->by = BK_BY_ROW;
    if (!play_is_null(record, by) && json_is_text(record, by, "foldedLine"))
        command->by = BK_BY_FOLD;
    for (uint32_t index = 0; index < sizeof(cursor_moves) / sizeof(cursor_moves[0]); index += 1) {
        if (strcmp(cursor_moves[index].to, to) != 0) continue;
        command->kind = cursor_moves[index].kind;
        if (!play_is_null(record, by) && json_is_text(record, by, "halfLine")) {
            if (command->kind == BK_DO_LEFT) command->kind = BK_DO_LEFT_HALF;
            if (command->kind == BK_DO_RIGHT) command->kind = BK_DO_RIGHT_HALF;
        }
        return true;
    }
    return false;
}

bk_selection play_selection_read(const json *record, const bk_editor *editor, uint32_t node) {
    return (bk_selection){
        .anchor = play_spot_of(editor, play_number(record, play_at(record, node, 0)),
            play_number(record, play_at(record, node, 1))),
        .place = play_spot_of(editor, play_number(record, play_at(record, node, 2)),
            play_number(record, play_at(record, node, 3))),
    };
}

// `trigger` of `AutoIndentOnPaste`, on a range that lives until the next step.
static void pasted_read(
    const json *record, const bk_editor *editor, uint32_t args, bk_do *command) {
    static bk_selection pasted;
    command->kind = BK_DO_INDENT_PASTED;
    if (editor != NULL) pasted = play_selection_read(record, editor, args);
    command->selections = &pasted;
    command->selections_count = 1;
}

// The commands of `small-own.test.js`, which Monaco has only behind the mouse, a worker or an
// event.
static bool small_read(
    const json *record, uint32_t name, uint32_t args, const bk_editor *editor, bk_do *command) {
    const bool is_nothing = json_is_text(record, name, "blinky.dropNothing");
    if (is_nothing || json_is_text(record, name, "blinky.drop")) {
        command->kind = is_nothing ? BK_DO_DROP_NOTHING : BK_DO_DROP;
        if (editor != NULL) {
            command->spot = play_spot_read(record, editor, json_member(record, args, "to"));
            if (!is_nothing)
                command->from = play_spot_read(record, editor, json_member(record, args, "from"));
        }
        command->is_selecting = is_nothing && play_flag_of(record, args, "isSelecting");
        command->is_copying = !is_nothing && play_flag_of(record, args, "isCopying");
        return true;
    }
    if (json_is_text(record, name, "blinky.value")) {
        const bool is_next = play_flag_of(record, args, "isNext");
        command->kind = is_next ? BK_DO_VALUE_NEXT : BK_DO_VALUE_PREVIOUS;
        return true;
    }
    return false;
}

// The commands that have only a name, and perhaps a place.
static bool command_named(
    const json *record, uint32_t name, uint32_t args, const bk_editor *editor, bk_do *command) {
    const bool has_args = !play_is_null(record, args);
    for (uint32_t index = 0; index < sizeof(command_names) / sizeof(command_names[0]); index += 1) {
        if (!json_is_text(record, name, command_names[index].name)) continue;
        command->kind = command_names[index].kind;
        command->is_selecting = command_names[index].is_selecting;
        const uint32_t position = has_args ? json_member(record, args, "position") : JSON_NONE;
        if (editor != NULL && position != JSON_NONE) {
            command->spot = play_spot_read(record, editor, position);
        }
        command->is_sticky = play_flag_of(record, args, "sticky");
        command->is_whole_line = play_flag_of(record, args, "wholeLine");
        if (command->kind == BK_DO_ADD_UP || command->kind == BK_DO_ADD_DOWN) {
            // `logicalLine` is true unless it says false.
            const uint32_t logical = has_args ? json_member(record, args, "logicalLine")
                                              : JSON_NONE;
            const bool is_line = logical == JSON_NONE || record->nodes[logical].kind == JSON_TRUE;
            command->by = is_line ? BK_BY_LINE : BK_BY_ROW;
        }
        return true;
    }
    return false;
}

bool play_command_read(const json *record, uint32_t step, const bk_editor *editor, bk_do *command) {
    const uint32_t name = play_at(record, step, 2);
    const uint32_t args = json_item(record, step, 3);
    const bool has_args = !play_is_null(record, args);
    *command = (bk_do){.count = 1};
    if (json_is_text(record, name, "cursorMove")) return cursor_move_read(record, args, command);
    if (json_is_text(record, name, "autoIndentOnPaste")) {
        pasted_read(record, editor, args, command);
        return true;
    }
    if (small_read(record, name, args, editor, command)) return true;
    if (json_is_text(record, name, "columnSelect")) {
        command->kind = BK_DO_COLUMN_SELECT;
        if (editor != NULL)
            command->spot = play_spot_read(record, editor, json_member(record, args, "position"));
        command->visible =
            (uint32_t)(play_number(record, json_member(record, args, "mouseColumn")) - 1);
        command->is_continuing = play_flag_of(record, args, "doColumnSelect");
        return true;
    }
    for (uint32_t index = 0; index < sizeof(word_commands) / sizeof(word_commands[0]); index += 1) {
        const word_command *word = &word_commands[index];
        if (!json_is_text(record, name, word->name)) continue;
        command->kind = word->kind;
        command->word = word->word;
        command->is_selecting = word->is_selecting;
        command->is_spacing = word->is_spacing;
        command->is_word_only = has_args && play_flag_of(record, args, "onlyWord");
        return true;
    }
    for (uint32_t index = 0; index < sizeof(line_commands) / sizeof(line_commands[0]); index += 1) {
        if (!json_is_text(record, name, line_commands[index].name)) continue;
        command->kind = line_commands[index].kind;
        command->is_down = line_commands[index].is_down;
        return true;
    }
    if (json_is_text(record, name, "editor.action.trimTrailingWhitespace")) {
        command->kind = BK_DO_TRIM_WHITESPACE;
        const uint32_t why = has_args ? json_member(record, args, "reason") : JSON_NONE;
        command->is_auto_save = why != JSON_NONE && json_is_text(record, why, "auto-save");
        return true;
    }
    if (json_is_text(record, name, "editor.action.blockComment")) {
        command->kind = BK_DO_BLOCK_COMMENT;
        return true;
    }
    for (uint32_t way = 0; way < 3U; way += 1) {
        if (!json_is_text(record, name, line_comment_commands[way])) continue;
        command->kind = BK_DO_LINE_COMMENT;
        command->comment_way = (bk_comment_way)way;
        return true;
    }
    for (uint32_t way = 0; way < sizeof(case_commands) / sizeof(case_commands[0]); way += 1) {
        if (!json_is_text(record, name, case_commands[way])) continue;
        command->kind = BK_DO_CASE;
        command->case_way = (bk_case_way)way;
        return true;
    }
    return command_named(record, name, args, editor, command);
}

char play_reason_last[64];

static void reason_add(const char *kind, const json *record, uint32_t name) {
    char text[64] = "";
    uint32_t size = (uint32_t)snprintf(text, sizeof(text), "%s ", kind);
    if (name != JSON_NONE && record->nodes[name].kind == JSON_STRING) {
        size += json_text(record, name, text + size, (uint32_t)sizeof(text) - size - 1U);
    }
    text[size < sizeof(text) ? size : sizeof(text) - 1U] = '\0';
    (void)memcpy(play_reason_last, text, sizeof(text));
    for (uint32_t index = 0; index < play_reasons_count; index += 1) {
        if (strcmp(play_reasons[index].text, text) != 0) continue;
        play_reasons[index].tests += 1;
        return;
    }
    TEST_CHECK(play_reasons_count < REASONS_MAX);
    (void)memcpy(play_reasons[play_reasons_count].text, text, sizeof(text));
    play_reasons[play_reasons_count].tests = 1;
    play_reasons_count += 1;
}

static const char *const editor_options[] = {"stickyTabStops", "multiCursorMergeOverlapping",
    "multiCursorLimit", "useTabStops", "autoIndent", "autoClosingBrackets", "autoClosingQuotes",
    "autoClosingComments", "autoClosingOvertype", "autoClosingDelete", "autoSurround",
    "multiCursorPaste", "emptySelectionClipboard", "overtypeOnPaste", "wordSeparators", "comments",
    "readOnly", "autoIndentOnPaste", "autoIndentOnPasteWithinString", "selectedTextMatchMode",
    "hasTextFocus", "trimWhitespaceOnDelete", "wordWrap", "wordWrapColumn", "wrappingIndent"};

static bool editor_options_known(const json *record, uint32_t options) {
    if (play_is_null(record, options)) return true;
    const json_node *object = &record->nodes[options];
    uint32_t key = options + 1U;
    for (uint32_t index = 0; index < object->count; index += 1) {
        bool is_known = false;
        for (uint32_t known = 0; known < sizeof(editor_options) / sizeof(editor_options[0]);
            known += 1) {
            is_known = is_known || json_is_text(record, key, editor_options[known]);
        }
        if (!is_known) {
            reason_add("editor option", record, key);
            return false;
        }
        key = record->nodes[key + 1U].next; // After the value.
    }
    return true;
}

static const char *const model_options[] = {
    "tabSize", "indentSize", "insertSpaces", "trimAutoWhitespace"};

// `updateOptions` of a model with the options that the step `indentation` carries, or of an
// editor with the ones it knows.
static bool options_known(const json *record, uint32_t step) {
    char name[8];
    play_name_read(record, play_at(record, step, 1), name);
    const uint32_t options = play_at(record, step, 2);
    if (name[0] != 'm') return editor_options_known(record, options);
    const json_node *object = &record->nodes[options];
    uint32_t key = options + 1U;
    for (uint32_t index = 0; index < object->count; index += 1) {
        bool is_known = false;
        for (uint32_t known = 0; known < 4U; known += 1) {
            is_known = is_known || json_is_text(record, key, model_options[known]);
        }
        // A number: `indentSize: "tabSize"` follows the tab, which the step does not say.
        const uint32_t value = key + 1U;
        if (json_is_text(record, key, "indentSize") && record->nodes[value].kind != JSON_NUMBER)
            is_known = false;
        if (!is_known) {
            reason_add("model option", record, key);
            return false;
        }
        key = record->nodes[key + 1U].next; // After the value.
    }
    return true;
}

static const char *const outcomes[] = {"text", "newline_is", "indentation", "language_is",
    "language", "cursors", "model", "dispose", "select", "type", "undo", "redo", "input_mode",
    "paste", "cut", "shift", "composing", "compose", "model_edits", "set", "newline", "edits",
    "threw", "find", "text_focus", "focus", "contribute", "snippet", "session", "hide", "screen",
    "hints", "reveals"};

const bk_indent_level play_level_of[] = {
    BK_LEVEL_NONE, BK_LEVEL_KEEP, BK_LEVEL_BRACKETS, BK_LEVEL_ADVANCED, BK_LEVEL_FULL};

bool play_made_read(
    const json *record, uint32_t step, bk_editor_settings *settings, bk_do *command) {
    const uint32_t name = play_at(record, step, 2);
    const uint32_t fields = play_at(record, step, 3);
    bk_do made = {.count = 1};
    if (json_is_text(record, name, "CopyLinesCommand")) {
        if (play_flag_of(record, fields, "noop")) return false;
        made.kind = BK_DO_COPY_LINES;
        made.is_down = play_flag_of(record, fields, "isCopyingDown");
    } else if (json_is_text(record, name, "MoveLinesCommand")) {
        made.kind = BK_DO_MOVE_LINES;
        made.is_down = play_flag_of(record, fields, "isMovingDown");
        const int64_t level = play_number(record, json_member(record, fields, "autoIndent"));
        if (settings != NULL) settings->auto_indent = play_level_of[level];
    } else if (json_is_text(record, name, "SortLinesCommand")) {
        made.kind = BK_DO_SORT_LINES;
        made.is_down = play_flag_of(record, fields, "descending");
    } else if (json_is_text(record, name, "LineCommentCommand")) {
        // The commands of one selection; `ignoreFirstLine` only comes with more.
        if (play_flag_of(record, fields, "ignoreFirstLine")) return false;
        made.kind = BK_DO_LINE_COMMENT;
        const int64_t way = play_number(record, json_member(record, fields, "type"));
        made.comment_way = (bk_comment_way)way;
        if (settings != NULL) {
            settings->indent_size = (uint32_t)play_number(
                record, json_member(record, fields, "indentSize"));
            settings->is_comment_spaced = play_flag_of(record, fields, "insertSpace");
            settings->is_comment_skipping_blank = play_flag_of(record, fields, "ignoreEmptyLines");
        }
    } else if (json_is_text(record, name, "BlockCommentCommand")) {
        made.kind = BK_DO_BLOCK_COMMENT;
        if (settings != NULL)
            settings->is_comment_spaced = play_flag_of(record, fields, "insertSpace");
    } else if (json_is_text(record, name, "MoveCaretCommand")) {
        made.kind = play_flag_of(record, fields, "isMovingLeft") ? BK_DO_CARET_LEFT
                                                                 : BK_DO_CARET_RIGHT;
    } else if (json_is_text(record, name, "IndentationToSpacesCommand") ||
               json_is_text(record, name, "IndentationToTabsCommand")) {
        const bool to_spaces = json_is_text(record, name, "IndentationToSpacesCommand");
        made.kind = to_spaces ? BK_DO_INDENTATION_TO_SPACES : BK_DO_INDENTATION_TO_TABS;
        if (settings != NULL) {
            settings->tab_size = (uint32_t)play_number(
                record, json_member(record, fields, "tabSize"));
        }
    } else {
        return false;
    }
    if (command != NULL) *command = made;
    return true;
}

bool play_step_is_state(const json *record, uint32_t kind) {
    static const char *const states[] = {"text", "tokens", "line_tokens", "complete", "far",
        "inserted", "cursors", "newline_is", "indentation", "language_is", "colours", "find_is",
        "snippet_is", "session_is", "reveals"};
    for (uint32_t index = 0; index < sizeof(states) / sizeof(states[0]); index += 1) {
        if (json_is_text(record, kind, states[index])) return true;
    }
    return false;
}

bool play_test_known(const json *record, uint32_t steps) {
    items each = play_items_of(record, steps);
    for (uint32_t step = play_items_next(record, &each); step != JSON_NONE;
        step = play_items_next(record, &each)) {
        const uint32_t kind = play_at(record, step, 0);
        if (json_is_text(record, kind, "command")) {
            bk_do command;
            if (play_command_read(record, step, NULL, &command)) continue;
            const uint32_t name = play_at(record, step, 2);
            if (json_is_text(record, name, "cursorMove")) {
                reason_add(
                    "cursorMove to", record, json_member(record, play_at(record, step, 3), "to"));
                return false;
            }
            reason_add("command", record, name);
            return false;
        }
        if (json_is_text(record, kind, "editor")) {
            if (editor_options_known(record, json_item(record, step, 3))) continue;
            return false;
        }
        if (json_is_text(record, kind, "made")) {
            if (play_made_read(record, step, NULL, NULL)) continue;
            reason_add("made", record, play_at(record, step, 2));
            return false;
        }
        if (json_is_text(record, kind, "options")) {
            if (options_known(record, step)) continue;
            return false;
        }
        // A tokenizer of the test: what it gives comes in the steps `tokens` and `inserted`.
        if (play_step_is_state(record, kind)) continue;
        bool is_known = false;
        for (uint32_t index = 0; index < sizeof(outcomes) / sizeof(outcomes[0]); index += 1) {
            is_known = is_known || json_is_text(record, kind, outcomes[index]);
        }
        if (is_known) continue;
        if (json_is_text(record, kind, "skip")) {
            reason_add("skip", record, play_at(record, step, 1));
            return false;
        }
        reason_add("step", record, kind);
        return false;
    }
    return true;
}
