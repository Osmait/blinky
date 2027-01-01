// An editor: the cursors of one person over one document, with the settings of that person. It
// receives commands (D21), as the cursor of Monaco does. `docs/budgets/edit.md` has its memory.
#pragma once

#include "base/arena.h"
#include "base/units.h"
#include "edit/brackets.h"
#include "edit/closing.h"
#include "edit/cursor.h"
#include "edit/cursor_undo.h"
#include "edit/cursors.h"
#include "edit/executor.h"
#include "edit/links.h"
#include "edit/moves.h"
#include "edit/reveals.h"
#include "edit/rows.h"
#include "edit/snippet.h"
#include "edit/tokens.h"
#include "edit/undo.h"
#include "rules/grammar.h"
#include "rules/language.h"
#include "rules/pattern_match.h"
#include "text/anchors.h"
#include "text/document.h"
#include "text/edit.h"
#include "text/room.h"

#include <stdbool.h>
#include <stdint.h>

/// `selectedTextMatchMode`: how the occurrences of a selection compare their letters.
typedef enum bk_match_mode {
    BK_MATCH_FIND,     // `findOptions`: with the case and whole words of find.
    BK_MATCH_CASE,     // `caseSensitive`.
    BK_MATCH_ANY_CASE, // `caseInsensitive`.
} bk_match_mode;

/// `FindOptionOverride`: an option of find that a session of occurrences changes while it lasts.
typedef enum bk_override {
    BK_OVERRIDE_NONE,
    BK_OVERRIDE_TRUE,
    BK_OVERRIDE_FALSE,
} bk_override;

/// `FindReplaceState`, as far as the occurrences read and change it. The app changes it with
/// `bk_editor_find`, as the find widget does.
typedef struct bk_find {
    uint8_t *text; // `find_bytes_max` of room.
    uint32_t text_bytes;
    bool is_revealed;
    bool is_regex; // The options as they are; the overrides change how they look.
    bool is_whole_word;
    bool is_matching_case;
    uint8_t regex_override; // A `bk_override`.
    uint8_t word_override;
    uint8_t case_override;
} bk_find;

/// `MultiCursorSession`: what the occurrences of a selection search, from one command to the next.
typedef struct bk_occurrences {
    uint8_t *text;     // `find_bytes_max` of room.
    uint8_t *room;     // Two of `find_bytes_max`: the texts of two selections, to compare them.
    bk_selection *set; // One for each cursor: the selections that the session set last.
    uint32_t set_count;
    uint32_t text_bytes;
    uint32_t bytes_max;
    bk_selection first; // `currentMatch`: the word at the caret, which the next command takes.
    bool is_open;
    bool is_apart;   // `isDisconnectedFromFindController`: it started at a caret.
    bool uses_find;  // `usesFindOptions`.
    bool is_of_find; // Its text is the one of find, which had the focus.
    bool is_whole_word;
    bool is_matching_case;
    bool has_first;
    bool ends_on_focus; // The setting was not `findOptions` when it started.
} bk_occurrences;

/// A placeholder that a snippet follows. When it is not the active one it never grows, and if it
/// is empty its end may stay before its start: it is then at its start.
typedef struct bk_snippet_stop {
    bk_anchor first;
    bk_anchor last;
    uint32_t marker;
    uint32_t snippet; // Its number in `ones`.
    // Where it is in the tree, among all of them. Of a hidden one, the last cell of what took its
    // place, or `BK_MARKER_NONE` if it was inside of another one that went.
    uint32_t order;
    bool is_growing;   // What is typed at its ends goes inside.
    bool is_marked;    // Of a change that goes on.
    uint8_t made_by;   // The snippet that went inside and has it. Zero is the first one.
    uint8_t hidden_by; // The one that took its place, or zero. Its undo shows it again.
} bk_snippet_stop;

/// How many snippets that went inside undo may take back one by one. With more, the undo of the
/// ones before ends the session.
#define BK_SNIPPETS_INSIDE_MAX 32U

/// `OneSnippet`: the one of a cursor.
typedef struct bk_snippet_one {
    uint32_t root;
    uint32_t places;     // Placeholders in its tree.
    bk_slice text;       // All that it writes.
    bk_slice leading;    // The whitespace of the line where it went.
    uint32_t stops_from; // Its stops: by number, the final one last.
    uint32_t stops_to;
    uint32_t active_from; // The ones of the active number, or none before the first move.
    uint32_t active_to;
} bk_snippet_one;

/// `SnippetController2` and its `SnippetSession`. `docs/budgets/snippets.md` has its rules.
typedef struct bk_snippets {
    bk_snippet_room room;   // Without markers, this editor has no snippets.
    bk_snippet_stop *stops; // The hidden ones are after the others.
    bk_snippet_one *ones;
    uint64_t *ranges;  // One for each cursor.
    bk_selection *set; // One for each cursor: the selections that it saw last.
    uint32_t stops_count;
    uint32_t ones_count;
    uint32_t ones_max;
    uint32_t set_count;
    // The one that wrote the first of them, or the last one that is not in `inside` any more: its
    // undo ends the session.
    bk_step step;
    bk_step inside[BK_SNIPPETS_INSIDE_MAX]; // The ones that went inside, in their order.
    uint32_t inside_count;
    bool is_open;
    bool must_look; // Although the selections did not change.
} bk_snippets;

/// `multiCursorPaste`: a text with a line for each cursor gives each one its line, or all of it.
typedef enum bk_multi_paste {
    BK_PASTE_SPREAD,
    BK_PASTE_FULL,
} bk_multi_paste;

/// The ones of `CursorConfiguration` that the commands use. The defaults are the ones of Monaco.
/// Compares two lines for sorting, as a collator does: below zero if `a` goes first.
typedef int32_t (*bk_line_compare)(void *context, bk_name a, bk_name b);

typedef struct bk_editor_settings {
    uint32_t tab_size;      // 4
    uint32_t indent_size;   // 4
    uint32_t cursors_limit; // 10,000, as `multiCursorLimit`.
    uint32_t page_size;     // Lines that a page moves.
    bool is_inserting_spaces;
    bool is_indent_shown; // While somebody else asks: a tab at the start is as wide as it is seen.
    bool is_sticky_tab_stops;
    bool is_merging_overlaps; // As `multiCursorMergeOverlapping`. True.
    bool is_using_tab_stops;  // As `useTabStops`: deleting in the indentation goes to a stop. True.
    bool is_overtyping; // As the input mode `overtype`: a typed letter takes the place of one.
    bool is_trimming; // As `trimAutoWhitespace` of the model: the indentation that the editor added
                      // goes when the cursor leaves its line. True.
    bk_indent_level auto_indent; // As `autoIndent`. BK_LEVEL_FULL.
    // As `autoIndentOnPasteWithinString`: a paste that starts or ends in a string is indented too.
    // True.
    bool is_indenting_pasted_strings;
    // As `autoIndentOnPaste`: a paste from the keyboard is a sequence, the paste and then the
    // indentation of what it wrote, each one a group of undo. False.
    bool is_indenting_pastes;
    // Zero is the usual value of Monaco for each of these.
    bk_auto_close close_brackets;   // As `autoClosingBrackets`.
    bk_auto_close close_quotes;     // As `autoClosingQuotes`.
    bk_auto_close close_comments;   // As `autoClosingComments`.
    bk_closed_edit overtype_closed; // As `autoClosingOvertype`.
    bk_closed_edit delete_closed;   // As `autoClosingDelete`.
    bk_auto_surround surround;      // As `autoSurround`.
    bk_name word_separators;    // As `wordSeparators`, of the app. NULL text for the usual ones.
    bk_multi_paste multi_paste; // As `multiCursorPaste`.
    bool is_overtyping_paste;   // As `overtypeOnPaste`: paste in overtype takes the place of text.
                                // True.
    bool is_cutting_lines;  // As `emptySelectionClipboard`: an empty selection cuts its line. True.
    bool is_comment_spaced; // As `comments.insertSpace`: a space after the mark of a comment. True.
    bool is_comment_skipping_blank; // As `comments.ignoreEmptyLines`. True.
    // As `trimWhitespaceOnDelete`: deleting a line break to the right takes the indentation of the
    // next line. False.
    bool is_trimming_on_delete;
    bool is_read_only; // As `readOnly`: commands that edit do nothing, and cursors still move.
    bk_match_mode match_mode; // As `selectedTextMatchMode`. BK_MATCH_FIND.
    // Of the app, for sorting lines, as `Intl.Collator`. NULL compares code points.
    bk_line_compare compare;
    void *compare_context;
} bk_editor_settings;

typedef struct bk_editor_options {
    bk_document *document;
    uint32_t cursors_max;
    uint32_t edits_max;      // Of one command.
    uint32_t text_bytes_max; // That one command writes, besides what the app gives it.
    uint32_t undo_groups_max;
    uint32_t undo_selections_max; // Before and after each group of undo.
    uint32_t line_bytes_max;      // Of a line that the rules of the language look at.
    uint32_t pattern_ways_max;    // Of the room where those rules match, as the lexer has.
    uint32_t pattern_marks_words;
    uint32_t closed_max;        // Characters that the editor closed and remembers.
    uint32_t compose_bytes_max; // The lines of the cursors when a composition starts.
    uint32_t sort_lines_max;    // That sorting lines or deleting the duplicates looks at.
    // Of each of the two stacks of `cursorUndo` and `cursorRedo`. Zero leaves them out.
    uint32_t cursor_undo_selections_max;
    // Of the text that find or the occurrences of a selection search. Zero leaves them out.
    uint32_t find_bytes_max;
    bk_snippet_limits snippets; // Zero markers leave the snippets out.
    uint32_t links_max;         // Ranges that change together.
    bk_editor_settings settings;
} bk_editor_options;

/// The kind of the last edit, as `EditOperationType` of Monaco. A group of undo ends when it
/// changes.
typedef enum bk_edit_kind {
    BK_EDIT_OTHER,
    BK_EDIT_DELETING_LEFT,
    BK_EDIT_DELETING_RIGHT,
    BK_EDIT_TYPING_OTHER,
    BK_EDIT_TYPING_FIRST_SPACE,
    BK_EDIT_TYPING_MORE_SPACE,
} bk_edit_kind;

/// What column selection remembers between two of its commands, in visible columns.
typedef struct bk_column_select {
    bk_spot from; // The start of the row where it starts, which may be inside of a hint.
    bk_spot to;
    uint32_t from_aside;
    uint32_t to_aside;
    uint32_t from_visible;
    uint32_t to_visible;
} bk_column_select;

/// A line of a cursor before a composition wrote, as `CompositionLineState`, what each step wrote,
/// and at its end what changed in it, as `CompositionOutcome`. In bytes.
typedef struct bk_compose_line {
    uint32_t start; // Of the selection.
    uint32_t end;
    uint32_t from; // Where its copy is.
    uint32_t size;
    uint32_t origin;     // The number of the line, when it was copied.
    uint32_t taken_from; // What the steps took the place of, in the copy.
    uint32_t taken_to;
    uint32_t written;      // How much there is now in that place.
    uint32_t column;       // Of the cursor after the last step.
    int32_t before;        // How far after the start of what was written the cursor is.
    uint32_t after;        // At the end: the text after it, up to what the next cursor wrote.
    uint32_t deleted_from; // At the end: the text that went, in the copy.
    uint32_t deleted_to;
    bk_line line; // The line of the text that came, at the end.
    uint32_t inserted_from;
    uint32_t inserted_to;
    bool has_written; // Without it, what was selected is no text of the composition.
} bk_compose_line;

/// `CompositionState`: the line of each cursor while a composition goes on.
typedef struct bk_compose {
    bk_compose_line *lines; // One for each cursor.
    uint8_t *bytes;
    uint32_t bytes_max;
    uint32_t count;
    uint64_t refused_version; // Of the text, when its end was refused.
    bool is_on;               // A composition goes on.
    bool is_refused;          // Its end did not fit. It may end again while the text is the same.
    bool is_read;             // It wrote or moved, so the lines were copied.
    bool has_lines;           // Each selection was on one line, and the copies had room.
    bool is_lost;  // Something else moved the cursors, so nobody knows what each one wrote.
    bool has_gap;  // It wrote in two places, with text between them that it did not write.
    bool is_plain; // At its end: each cursor has a line, and changed what Monaco finds in it.
} bk_compose;

/// The lines that the rules of indentation read while `MoveLinesCommand` moves lines, as its
/// virtual models: line `line` reads line `source` of the text, or `text` if `has_text`, and the
/// lines from `shifted_first` to `shifted_last` read the line above them.
typedef struct bk_indent_view {
    uint32_t line;
    uint32_t source;
    bk_name text;
    bool has_text;
    uint32_t shifted_first; // Past `shifted_last` for none.
    uint32_t shifted_last;
} bk_indent_view;

typedef struct bk_editor {
    bk_document *document;
    const bk_rows *rows; // Of its view, or NULL if a line is a row.
    bk_find find;
    bk_occurrences occurrences;
    bk_snippets snippets;
    bk_editor_settings settings;
    uint64_t separators_version; // How many times `settings.word_separators` were others.
    bk_cursors cursors;
    bk_column_select column_select;
    uint64_t column_version; // Of the rows, when it was made. With other rows it is of no use.
    bk_executor executor;
    // Both ends of each selection, as the tracked ranges of Monaco. After the main one they are in
    // the order of the text, so that the ones that the document has together are near each other.
    bk_anchor *anchors;
    uint32_t *anchors_of;   // One for each cursor: which selection of `anchors` is its own.
    uint32_t anchors_count; // Two for each cursor while the app has the editor, else zero.
    uint64_t version;       // Of the document, when the anchors were placed.
    uint64_t content;       // Of the document, then.
    uint64_t others;        // How many versions were of others, then: `text/author.h`.
    bk_undo undo;
    const bk_languages *languages; // NULL, or the ones that `language` is one of.
    uint32_t language;             // `BK_INDEX_NONE` when the text has none.
    bk_pattern_room room;
    uint8_t *lines; // Three of `line_bytes_max`: copies of lines for the rules of the language.
    uint32_t line_bytes_max;
    bk_brackets brackets;
    bk_closed closed;
    bk_spot *closing_ends; // One for each cursor, while a command closes pairs.
    bk_compose compose;
    const bk_indent_view *indent_view; // NULL, or the view that the rules read now.
    uint32_t *sort_order;      // Two of `sort_lines_max`: lines in order, and room to merge them.
    uint32_t *sort_starts;     // Where each line that is sorted starts, and the one after them.
    uint32_t *cursor_order;    // Two for each cursor, the same for cursors.
    bk_selection *join_groups; // One for each cursor: the lines that joining lines joins.
    uint32_t sort_lines_max;
    bk_cursor_stack cursor_undo; // The selections before each move that edited nothing.
    bk_cursor_stack cursor_redo;
    bk_selection *cursor_before; // One for each cursor: the selections before the last call.
    uint32_t cursor_before_count;
    uint64_t cursor_version; // Of the document, when the stacks were last right.
    bk_tokens tokens;        // Where commands read the tokens of the text (D15).
    bk_tokens_ask ask;       // Of the command that runs.
    uint64_t need_version;   // Of the text that `need` is about, or UINT64_MAX if there is none.
    bk_tokens_need need;     // Of the last command that answered BK_NEEDS_TOKENS.
    bk_limit limit; // Which one refused the command that runs, if its answer does not say it.
    bk_edit_kind last_edit;
    // A sequence that waits for tokens: until it continues or cancels, the editor does nothing else
    // and its document is locked. Its range is what the paste wrote.
    bk_selection sequence;
    bk_anchor mark; // `SelectionAnchorController`, while `has_mark`.
    bk_links links;
    bool has_mark;
    bool is_in_sequence;
    bool has_focus; // Undo gives back the selections it saved, and not the ones of the anchors.
    bool has_text_focus; // `hasTextFocus`: find, and not the editor, has what occurrences search.
    bool has_column_select; // Since the last command of column selection.
    // Undo gave back selections that were not the ones it had: `onModelContentChanged` shows them.
    // Who shows them puts it back.
    bool is_restored;
} bk_editor;

/// What a command does. Each one is a command of Monaco, which the comment names.
/// Where a word command stops, as `WordNavigationType` of Monaco, or at parts of words.
typedef enum bk_word_way {
    BK_WORD_START,      // `WordStart`.
    BK_WORD_START_FAST, // `WordStartFast`: over a lone separator before a word.
    BK_WORD_END,        // `WordEnd`.
    BK_WORD_ACCESSIBLE, // `WordAccessibility`: only at words, with the usual separators.
    BK_WORD_PART, // `cursorWordPart*`, `deleteWordPart*`: also inside camelCase and snake_case.
} bk_word_way;

/// The ways of `editor.action.transformTo*`.
typedef enum bk_case_way {
    BK_CASE_UPPER,  // `transformToUppercase`.
    BK_CASE_LOWER,  // `transformToLowercase`.
    BK_CASE_TITLE,  // `transformToTitlecase`.
    BK_CASE_SNAKE,  // `transformToSnakecase`.
    BK_CASE_CAMEL,  // `transformToCamelcase`.
    BK_CASE_PASCAL, // `transformToPascalcase`.
    BK_CASE_KEBAB,  // `transformToKebabcase`.
} bk_case_way;

/// The ways of the actions of line comments.
typedef enum bk_comment_way {
    BK_COMMENT_TOGGLE, // `editor.action.commentLine`.
    BK_COMMENT_ADD,    // `editor.action.addCommentLine`.
    BK_COMMENT_REMOVE, // `editor.action.removeCommentLine`.
} bk_comment_way;

/// What a move counts: `CursorMove.Unit`. Without a view, a row is a line.
typedef enum bk_move_by {
    BK_BY_ROW,  // `wrappedLine`.
    BK_BY_LINE, // `line`, or `useLogicalLine`: a line of the text, also a hidden one.
    BK_BY_FOLD, // `foldedLine`: up and down, a line of the text that is seen.
} bk_move_by;

typedef enum bk_do_kind {
    BK_DO_MOVE_TO,          // `_moveTo`, `_moveToSelect`: the primary cursor goes to `spot`.
    BK_DO_LAST_MOVE_TO,     // `_lastCursorMoveToSelect`: the one added last selects up to `spot`.
    BK_DO_LEFT,             // `cursorMove` to the left, `count` units of UTF-16.
    BK_DO_RIGHT,            // `cursorMove` to the right.
    BK_DO_LEFT_HALF,        // `cursorMove` to the left, by half a line.
    BK_DO_RIGHT_HALF,       // `cursorMove` to the right, by half a line.
    BK_DO_UP,               // `cursorMove` up, `count` lines.
    BK_DO_DOWN,             // `cursorMove` down, `count` lines.
    BK_DO_BLANK_BEFORE,     // `cursorMove` to `prevBlankLine`.
    BK_DO_BLANK_AFTER,      // `cursorMove` to `nextBlankLine`.
    BK_DO_ROW_START,        // `cursorMove` to `wrappedLineStart`.
    BK_DO_ROW_FIRST_TEXT,   // `cursorMove` to `wrappedLineFirstNonWhitespaceCharacter`.
    BK_DO_ROW_CENTER,       // `cursorMove` to `wrappedLineColumnCenter`.
    BK_DO_ROW_END,          // `cursorMove` to `wrappedLineEnd`.
    BK_DO_ROW_LAST_TEXT,    // `cursorMove` to `wrappedLineLastNonWhitespaceCharacter`.
    BK_DO_HOME,             // `cursorHome`.
    BK_DO_END,              // `cursorEnd`. `is_sticky` keeps it at the end of the lines it goes to.
    BK_DO_LINE_START,       // `cursorLineStart`.
    BK_DO_LINE_END,         // `cursorLineEnd`.
    BK_DO_TOP,              // `cursorTop`.
    BK_DO_BOTTOM,           // `cursorBottom`.
    BK_DO_SELECT_ALL,       // `SelectAll`.
    BK_DO_LINE_SELECT,      // `_lineSelect`, `_lineSelectDrag` with `is_selecting`.
    BK_DO_LAST_LINE_SELECT, // `lastCursorLineSelect`, and its drag.
    BK_DO_EXPAND_LINE,      // `expandLineSelection`.
    BK_DO_COLUMN_SELECT,    // `columnSelect`: from `visible` of `spot.line`, or from the last one.
    BK_DO_COLUMN_LEFT,      // `cursorColumnSelectLeft`.
    BK_DO_COLUMN_RIGHT,     // `cursorColumnSelectRight`.
    BK_DO_COLUMN_UP,        // `cursorColumnSelectUp`, a page with `is_paged`.
    BK_DO_COLUMN_DOWN,      // `cursorColumnSelectDown`, a page with `is_paged`.
    BK_DO_ADD_UP,           // `editor.action.insertCursorAbove`.
    BK_DO_ADD_DOWN,         // `editor.action.insertCursorBelow`.
    BK_DO_CREATE_CURSOR,    // `createCursor`: one more at `spot`, or a line with `is_whole_line`.
    BK_DO_WORD_LEFT,        // `cursorWord*Left*`, by `word`.
    BK_DO_WORD_RIGHT,       // `cursorWord*Right*`, by `word`.
    BK_DO_WORD_SELECT,      // `_wordSelect`, `_wordSelectDrag` with `is_selecting`.
    BK_DO_LAST_WORD_SELECT, // `lastCursorWordSelect`.
    BK_DO_CANCEL,           // `cancelSelection`.
    BK_DO_ONE_CURSOR,       // `removeSecondaryCursors`.
    BK_DO_TYPE,             // `type`: `text`, a letter at a time if `is_keyboard`.
    BK_DO_DELETE_LEFT,      // `deleteLeft`.
    BK_DO_DELETE_RIGHT,     // `deleteRight`.
    BK_DO_PASTE,            // `paste`: `text`, or `texts` for the cursors, and how.
    BK_DO_CUT,              // `cut`: the text of the selections goes.
    BK_DO_TAB,              // `tab`.
    BK_DO_OUTDENT,          // `outdent`.
    BK_DO_INDENT,           // `editor.action.indentLines`.
    BK_DO_COMPOSE_START,    // `startComposition`.
    BK_DO_COMPOSE,          // `compositionType`: `text` in place of units before and after.
    BK_DO_COMPOSE_END,      // `endComposition`, from the keyboard if `is_keyboard`.
    BK_DO_WORD_DELETE_LEFT, // `deleteWord*Left`, by `word`, over blanks first if `is_spacing`.
    BK_DO_WORD_DELETE_RIGHT, // `deleteWord*Right`.
    BK_DO_DELETE_WORD,       // `deleteInsideWord`, and the blanks around it unless `is_word_only`.
    BK_DO_COPY_LINES,        // `editor.action.copyLines*Action`, down if `is_down`.
    BK_DO_DUPLICATE,         // `editor.action.duplicateSelection`.
    BK_DO_MOVE_LINES,        // `editor.action.moveLines*Action`, down if `is_down`.
    BK_DO_SORT_LINES,        // `editor.action.sortLines*`, descending if `is_down`.
    BK_DO_DELETE_DUPLICATES, // `editor.action.removeDuplicateLines`.
    BK_DO_REVERSE_LINES,     // `editor.action.reverseLines`.
    BK_DO_DELETE_LINES,      // `editor.action.deleteLines`.
    BK_DO_LINE_BEFORE,       // `editor.action.insertLineBefore`.
    BK_DO_LINE_AFTER,        // `editor.action.insertLineAfter`.
    BK_DO_DELETE_ALL_LEFT,   // `deleteAllLeft`.
    BK_DO_DELETE_ALL_RIGHT,  // `deleteAllRight`.
    BK_DO_JOIN_LINES,        // `editor.action.joinLines`.
    BK_DO_TRANSPOSE,         // `editor.action.transpose`.
    BK_DO_CARET_LEFT,        // `editor.action.moveCarretLeftAction`: the selected text goes left.
    BK_DO_CARET_RIGHT,       // `editor.action.moveCarretRightAction`.
    BK_DO_TRANSPOSE_LETTERS, // `editor.action.transposeLetters`.
    BK_DO_CASE,              // `editor.action.transformTo*`, by `case_way`.
    BK_DO_LINE_COMMENT,      // The actions of line comments, by `comment_way`.
    BK_DO_BLOCK_COMMENT,     // `editor.action.blockComment`.
    BK_DO_TRIM_WHITESPACE,   // `editor.action.trimTrailingWhitespace`.
    BK_DO_CURSOR_UNDO,       // `cursorUndo`: the selections before the last move.
    BK_DO_CURSOR_REDO,       // `cursorRedo`.
    BK_DO_UNDO,              // `undo`.
    BK_DO_REDO,              // `redo`.
    BK_DO_INDENTATION_TO_SPACES, // `editor.action.indentationToSpaces`.
    BK_DO_INDENTATION_TO_TABS,   // `editor.action.indentationToTabs`.
    BK_DO_REINDENT,              // `editor.action.reindentlines`.
    BK_DO_REINDENT_SELECTED,     // `editor.action.reindentselectedlines`.
    // The end of a sequence that answered BK_NEEDS_TOKENS (D15): what was left of it, now that the
    // tokens are ready or with `is_without_tokens`, or undo of all of it.
    BK_DO_SEQUENCE_CONTINUE,
    BK_DO_SEQUENCE_CANCEL,
    BK_DO_ADD_NEXT_MATCH,      // `editor.action.addSelectionToNextFindMatch`.
    BK_DO_ADD_PREVIOUS_MATCH,  // `editor.action.addSelectionToPreviousFindMatch`.
    BK_DO_MOVE_NEXT_MATCH,     // `editor.action.moveSelectionToNextFindMatch`.
    BK_DO_MOVE_PREVIOUS_MATCH, // `editor.action.moveSelectionToPreviousFindMatch`.
    BK_DO_SELECT_MATCHES,      // `editor.action.selectHighlights`.
    BK_DO_SNIPPET_NEXT,        // `next` of `SnippetController2`.
    BK_DO_SNIPPET_PREVIOUS,    // `prev`. At the first place, it is selected again.
    BK_DO_SNIPPET_FINISH,      // `finish`: next until the last one.
    BK_DO_SNIPPET_LEAVE,       // `cancel(true)`: it ends, and only the primary cursor stays.
    BK_DO_MARK_SET,            // `editor.action.setSelectionAnchor`: at the primary cursor.
    BK_DO_MARK_GO,             // `editor.action.goToSelectionAnchor`.
    BK_DO_MARK_SELECT,         // `editor.action.selectFromAnchorToCursor`.
    BK_DO_MARK_CANCEL,         // `editor.action.cancelSelectionAnchor`.
    BK_DO_DROP_NOTHING,        // The button went up at `spot`, on a selection, without a drag.
    BK_DO_DROP,                // `DragAndDropCommand`: the selection at `from` goes to `spot`.
    BK_DO_VALUE_PREVIOUS,      // `editor.action.inPlaceReplace.up`.
    BK_DO_VALUE_NEXT,          // `editor.action.inPlaceReplace.down`.
    BK_DO_FINAL_BREAK,         // `editor.action.insertFinalNewLine`.
    BK_DO_UNUSUAL_BREAKS,      // `removeUnusualLineTerminators`.
    // Without a view there is no screen, and nothing moves.
    BK_DO_SCREEN_TOP,    // `cursorMove` to `viewPortTop`: the first line on the screen, or `count`.
    BK_DO_SCREEN_CENTER, // `cursorMove` to `viewPortCenter`.
    BK_DO_SCREEN_BOTTOM, // `cursorMove` to `viewPortBottom`: the last one, or `count` from it.
    BK_DO_SCREEN_INSIDE, // `cursorMove` to `viewPortIfOutside`.
    BK_DO_ADD_LINE_ENDS, // `editor.action.insertCursorAtEndOfEachLineSelected`.
    BK_DO_ADD_TO_BOTTOM, // `editor.action.addCursorsToBottom`.
    BK_DO_ADD_TO_TOP,    // `editor.action.addCursorsToTop`.
    BK_DO_NEXT_CURSOR,   // `editor.action.focusNextCursor`: another one is the main one.
    BK_DO_PREVIOUS_CURSOR, // `editor.action.focusPreviousCursor`.
    BK_DO_LINE_BREAK,      // `lineBreakInsert`: Enter, and the cursors stay before it.
    BK_DO_SNIPPET,         // `insert` or `apply` of `SnippetController2`: `snippet`.
    BK_DO_INDENT_PASTED, // `AutoIndentOnPaste.trigger`: of the range in `selections`, which is one.
    BK_DO_EDITS,         // `executeEdits`: `edits` of the app, and then `selections` if any.
    // `replace` of find: the one of `edits`, and the first cursor goes after it.
    BK_DO_REPLACE_MATCH,
    // `replaceAll`: `edits`, and the first selection stays where it was. With `is_continuing`, they
    // are undone with the ones before. The group stays open, for the next ones.
    BK_DO_REPLACE_MATCHES,
} bk_do_kind;

typedef struct bk_snippet_insert bk_snippet_insert;

typedef struct bk_do {
    bk_do_kind kind;
    uint32_t count; // Of units or lines. Zero is one.
    bk_move_by by;
    bk_spot spot;     // Where the mouse is.
    uint32_t aside;   // On which side of a cut or a hint, as a view says it (`rows.h`).
    bk_spot from;     // Of BK_DO_DROP: where the drag started.
    uint32_t visible; // The visible column of the mouse, for column selection.
    bool is_selecting;
    bool is_sticky;
    bool is_paged; // Up and down, also of columns: `count` pages, or one.
    bool is_whole_line;
    bool is_continuing; // Column selection, or replacing all, goes on from the last one.
    bool is_in_rounds;  // Of replacing all: there was one before, or there will be another one.
    bool is_apart;      // Of BK_DO_EDITS: they start a group of undo.
    bool is_keyboard;   // The text was typed, so Enter, brackets and quotes do more.
    bool is_whole_line_text; // `pasteOnNewLine`: the text was a line copied without a selection.
    bool is_block;           // `isBlock`: the text was a column selection.
    const uint8_t *text;
    uint32_t text_bytes;
    const bk_name *texts; // `multicursorText`: one text for each selection, or NULL.
    uint32_t texts_count;
    uint32_t units_before; // `replacePrevCharCnt`, in units of UTF-16.
    uint32_t units_after;  // `replaceNextCharCnt`.
    int32_t units_moved;   // `positionDelta`: where the cursor ends, from the end of the text.
    bk_word_way word;
    bool is_spacing;   // `whitespaceHeuristics`: two blanks or more go before a word.
    bool is_word_only; // `onlyWord`.
    bool is_down;      // Lines go down, or sort in descending order.
    bk_case_way case_way;
    bk_comment_way comment_way;
    bool is_auto_save;       // `reason: 'auto-save'`: the cursors keep the blanks before them.
    bool is_copying;         // Of BK_DO_DROP: the text also stays where it was.
    bool is_keeping_strings; // Of BK_DO_TRIM_WHITESPACE: strings and regexes keep their blanks.
    // Instead of BK_NEEDS_TOKENS, what wanted tokens that are not ready is left out, as Monaco does
    // on a line that it would not colour (`docs/budgets/edit.md`).
    bool is_without_tokens;
    // Of BK_DO_EDITS and the ones that replace: places of the text before, in any order.
    const blk_edit *edits;
    uint32_t edits_count;
    const bk_selection *selections; // After them, or NULL to follow their anchors.
    uint32_t selections_count;
    const bk_snippet_insert *snippet;
} bk_do;

/// What a command did.
typedef struct bk_done {
    uint32_t cursors_left_out; // Over the limit of cursors.
    bk_result result;          // Of the edit: BK_NOTHING_TO_DO if there was none.
    bk_answer answer;          // Of the document, as `bk_document_edit` gives it.
    bk_tokens_need need;       // With BK_NEEDS_TOKENS: what is missing.
    // A text typed on the keyboard is a command for each letter. If one is refused, how many bytes
    // went in before it.
    uint32_t text_done;
    uint32_t transforms_left_out; // Of a snippet: what they had to write does not fit.
    // With BK_NEEDS_TOKENS, the command is a sequence that stays open: the text changed, and only
    // BK_DO_SEQUENCE_CONTINUE and BK_DO_SEQUENCE_CANCEL go on. With BK_BUSY, the sequence was
    // already open.
    bool is_open;
    // How far the other ranges that change together took the cursor, and with it what the command
    // wrote in its line: they got their text after it.
    int64_t lines_linked;
    int64_t columns_linked;
    bool is_showing_find_options; // `highlightFindOptions`: the find widget shows its options.
    bk_reveal reveal;             // What the view leaves on the screen.
} bk_done;

bk_editor bk_editor_create(bk_arena *arena, const bk_editor_options *options);

/// From now on the commands go by the rows of a view, which last as long as the editor uses them.
/// NULL when it has none: a line is a row.
void bk_editor_rows_set(bk_editor *editor, const bk_rows *rows);

/// The closest spot inside of the text: lines and columns past the end go to the end, and the
/// middle of a letter to its start.
bk_spot bk_editor_spot_valid(const bk_editor *editor, bk_spot spot);

/// The start of the letter that a spot of the text is in, as a person sees letters: one may have
/// several code points, as a flag. For a column that was counted, or that was of another line: a
/// cursor inside of a letter would break it with what is typed next. In a letter of more than
/// BK_GRAPHEME_NEAR_BYTES it is the same spot.
bk_spot bk_editor_spot_whole(const bk_editor *editor, bk_spot spot);

/// The same for a selection that a command carries to what may be another text, the one number
/// `index`. Before it edits, `bk_editor_letters_look` sees whether its ends are between two
/// letters, and after it `bk_editor_letters_keep` leaves them so. One that an app had put inside of
/// a letter stays as it is.
void bk_editor_letters_look(bk_editor *editor, uint32_t index, bk_selection selection);
bk_selection bk_editor_letters_keep(
    const bk_editor *editor, uint32_t index, bk_selection selection);

/// As `bk_editor_spot_valid`, for a spot whose column is in units of UTF-16, as Monaco keeps one of
/// a line that may be another one by then.
bk_spot bk_editor_spot_of_units(const bk_editor *editor, bk_spot spot);

/// Before the editor goes: it gives back to its document the anchors of its cursors and of the
/// pairs that it closed. A sequence that is open ends as it is, which unlocks the document.
void bk_editor_leave(bk_editor *editor);

/// Runs a command. A command that answers BK_NEEDS_TOKENS changed nothing, unless it is a sequence
/// that stays open (`bk_done.is_open`): then the editor answers BK_BUSY to all but
/// BK_DO_SEQUENCE_CONTINUE and BK_DO_SEQUENCE_CANCEL, and so does its document to whatever changes
/// it (D15).
bk_done bk_editor_do(bk_editor *editor, const bk_do *command);

/// If the document changed and the editor did not do it, the cursors go where their anchors went,
/// as `readSelectionFromMarkers` of Monaco. If the change was undo or redo of a group that this
/// editor made, and it has the focus, they go where they were before or after that group. Every
/// call to the editor does it first.
void bk_editor_follow(bk_editor *editor);

/// Where the anchors of cursor `index` took its selection, as `readSelectionFromMarkers`.
bk_selection bk_editor_followed(const bk_editor *editor, const bk_reader *reader, uint32_t index);

/// As `setHasFocus` of Monaco.
void bk_editor_focus(bk_editor *editor, bool has_focus);

/// As `hasTextFocus` of Monaco, which the find widget reads. An app gives it with the focus; the
/// tests of Monaco give it apart.
void bk_editor_text_focus(bk_editor *editor, bool has_text_focus);

/// New settings, as `updateOptions` of Monaco.
void bk_editor_settings_set(bk_editor *editor, const bk_editor_settings *settings);

/// The language of the text, for what Enter and typing do. `BK_INDEX_NONE` for none.
void bk_editor_language(bk_editor *editor, const bk_languages *languages, uint32_t language);

/// What the next letter looks at to go on with the last group of undo.
typedef struct bk_group_before {
    uint64_t content; // Of the document.
    bk_edit_kind last_edit;
    bool is_open;
} bk_group_before;

bk_group_before bk_editor_group_before(const bk_editor *editor);

/// Something was refused, and it is as if nobody had asked for it. If the text is another one than
/// before, because a part of it stays, the group stays as it is now. `bk_editor_do` does it for
/// each command; it is for who does more than one, or ends the group by itself.
void bk_editor_group_back(bk_editor *editor, const bk_group_before *before);

/// Where the cursors are, for who does several commands and takes all of them back if one is
/// refused: each command may leave fewer cursors, and undo only knows the ones of its group.
bk_undo_kept bk_editor_cursors_keep(bk_editor *editor);

/// The text is the one of then again, so the cursors go back. Also without the focus, as nobody
/// moved them. If they did not fit, they stay as they are.
void bk_editor_cursors_back(bk_editor *editor, const bk_undo_kept *kept);

/// Undo took out the last group, or redo did it again, and the caller knows that the text is the
/// one that the group had there. Its number may be another one, as others did something that is not
/// seen in it (`bk_author_others_unseen`), and then only the caller can say that the selections of
/// then are of this text. `content_after` is the number that the group ended with.
void bk_editor_group_undone(bk_editor *editor, uint64_t content_after);
void bk_editor_group_redone(bk_editor *editor, uint64_t content_after);

/// The new cursors of `editor->cursors` become the cursors, joined, as `setStates` of Monaco.
bk_done bk_editor_take(bk_editor *editor);

/// After something moved the cursors: the pairs that they left are forgotten, and the document
/// follows the new places. `bk_editor_do` does it at its end.
void bk_editor_settle(bk_editor *editor);

/// Puts the cursors on these selections, which have to be valid, as `setSelections` of Monaco.
bk_done bk_editor_select(bk_editor *editor, const bk_selection *selections, uint32_t count);

/// The selection of each cursor, the primary first.
uint32_t bk_editor_selections(bk_editor *editor, bk_selection *selections, uint32_t count_max);
