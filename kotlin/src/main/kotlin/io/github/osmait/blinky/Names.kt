// Written by `tools/bindings` from `include/blinky.h`. Do not edit it.
package io.github.osmait.blinky

/** The commands of an editor. The comment names the one of Monaco. */
public enum class Do(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * The commands. Each one is a command of Monaco, which the comment names. BLK_DO_MOVE_TO is a
     * click: from a place that is hidden the cursor goes to one that is seen, so `blk_editor_select` is
     * what goes to any line. BLK_DO_COLUMN_SELECT starts a rectangle, and with BLK_HOW_CONTINUING goes
     * on with it, as each move of the mouse does.
     * `_moveTo`: the main cursor goes to `place`.
     */
    MOVE_TO(0),
    /**
     * `_lastCursorMoveToSelect`.
     */
    LAST_MOVE_TO(1),
    /**
     * `cursorMove` left, `count` units of UTF-16.
     */
    LEFT(2),
    /**
     * `cursorMove` right.
     */
    RIGHT(3),
    /**
     * `cursorMove` left by half a line.
     */
    LEFT_HALF(4),
    /**
     * `cursorMove` right by half a line.
     */
    RIGHT_HALF(5),
    /**
     * `cursorMove` up, `count` lines.
     */
    UP(6),
    /**
     * `cursorMove` down.
     */
    DOWN(7),
    /**
     * `cursorMove` to `prevBlankLine`.
     */
    BLANK_BEFORE(8),
    /**
     * `cursorMove` to `nextBlankLine`.
     */
    BLANK_AFTER(9),
    /**
     * `cursorMove` to `wrappedLineStart`.
     */
    ROW_START(10),
    /**
     * `wrappedLineFirstNonWhitespaceCharacter`.
     */
    ROW_FIRST_TEXT(11),
    /**
     * `wrappedLineColumnCenter`.
     */
    ROW_CENTER(12),
    /**
     * `wrappedLineEnd`.
     */
    ROW_END(13),
    /**
     * `wrappedLineLastNonWhitespaceCharacter`.
     */
    ROW_LAST_TEXT(14),
    /**
     * `cursorHome`.
     */
    HOME(15),
    /**
     * `cursorEnd`; with BLK_HOW_STICKY it stays at the ends.
     */
    END(16),
    /**
     * `cursorLineStart`.
     */
    LINE_START(17),
    /**
     * `cursorLineEnd`.
     */
    LINE_END(18),
    /**
     * `cursorTop`.
     */
    TOP(19),
    /**
     * `cursorBottom`.
     */
    BOTTOM(20),
    /**
     * `SelectAll`.
     */
    SELECT_ALL(21),
    /**
     * `_lineSelect`, and `_lineSelectDrag` when selecting.
     */
    LINE_SELECT(22),
    /**
     * `lastCursorLineSelect`.
     */
    LAST_LINE_SELECT(23),
    /**
     * `expandLineSelection`.
     */
    EXPAND_LINE(24),
    /**
     * `columnSelect`: from `visible` of the line of `place`.
     */
    COLUMN_SELECT(25),
    /**
     * `cursorColumnSelectLeft`.
     */
    COLUMN_LEFT(26),
    /**
     * `cursorColumnSelectRight`.
     */
    COLUMN_RIGHT(27),
    /**
     * `cursorColumnSelectUp`, a page with BLK_HOW_PAGED.
     */
    COLUMN_UP(28),
    /**
     * `cursorColumnSelectDown`.
     */
    COLUMN_DOWN(29),
    /**
     * `editor.action.insertCursorAbove`.
     */
    ADD_UP(30),
    /**
     * `editor.action.insertCursorBelow`.
     */
    ADD_DOWN(31),
    /**
     * `createCursor` at `place`.
     */
    CREATE_CURSOR(32),
    /**
     * `cursorWord*Left*`, by `way`: BLK_WORD_...
     */
    WORD_LEFT(33),
    /**
     * `cursorWord*Right*`.
     */
    WORD_RIGHT(34),
    /**
     * `_wordSelect`, and `_wordSelectDrag` when selecting.
     */
    WORD_SELECT(35),
    /**
     * `lastCursorWordSelect`.
     */
    LAST_WORD_SELECT(36),
    /**
     * `cancelSelection`. The Escape of Monaco is BLK_DO_ONE_CURSOR if there are several cursors, this
     * if something is selected, and if not, nothing: both of them end the group of undo.
     */
    CANCEL(37),
    /**
     * `removeSecondaryCursors`.
     */
    ONE_CURSOR(38),
    /**
     * `type`: `text`. Enter is `\n`: `blk_document_edit` says why.
     */
    TYPE(39),
    /**
     * `deleteLeft`.
     */
    DELETE_LEFT(40),
    /**
     * `deleteRight`.
     */
    DELETE_RIGHT(41),
    /**
     * `paste`: `text`. And also `texts` if several selections copied it: they are used if there is one
     * for each cursor, and if not, `text` has all of them, with a line break between each two.
     */
    PASTE(42),
    /**
     * `cut`.
     */
    CUT(43),
    /**
     * `tab`.
     */
    TAB(44),
    /**
     * `outdent`. Each line once, whatever cursors it has.
     */
    OUTDENT(45),
    /**
     * `editor.action.indentLines`. The same.
     */
    INDENT(46),
    /**
     * What an input method writes letter by letter. The start and the end have BLK_HOW_KEYBOARD, or
     * what is done when a word is typed, as closing a pair, is not done at the end. A cursor with a
     * selection is left as it is by a BLK_DO_COMPOSE that edits: the first letters go over it with
     * BLK_DO_TYPE. Without `text`, `units_before` and `units_after` it only moves the cursors by
     * `units_moved`, and then every one of them loses its selection.
     * `startComposition`.
     */
    COMPOSE_START(47),
    /**
     * `compositionType`: `text` in place of units around.
     */
    COMPOSE(48),
    /**
     * `endComposition`.
     */
    COMPOSE_END(49),
    /**
     * `deleteWord*Left`, by `way`.
     */
    WORD_DELETE_LEFT(50),
    /**
     * `deleteWord*Right`.
     */
    WORD_DELETE_RIGHT(51),
    /**
     * `deleteInsideWord`.
     */
    DELETE_WORD(52),
    /**
     * `editor.action.copyLines*Action`.
     */
    COPY_LINES(53),
    /**
     * `editor.action.duplicateSelection`: a line once.
     */
    DUPLICATE(54),
    /**
     * `editor.action.moveLines*Action`.
     */
    MOVE_LINES(55),
    /**
     * `editor.action.sortLines*`.
     */
    SORT_LINES(56),
    /**
     * `editor.action.removeDuplicateLines`.
     */
    DELETE_DUPLICATES(57),
    /**
     * `editor.action.reverseLines`.
     */
    REVERSE_LINES(58),
    /**
     * `editor.action.deleteLines`.
     */
    DELETE_LINES(59),
    /**
     * `editor.action.insertLineBefore`.
     */
    LINE_BEFORE(60),
    /**
     * `editor.action.insertLineAfter`.
     */
    LINE_AFTER(61),
    /**
     * `deleteAllLeft`.
     */
    DELETE_ALL_LEFT(62),
    /**
     * `deleteAllRight`.
     */
    DELETE_ALL_RIGHT(63),
    /**
     * `editor.action.joinLines`.
     */
    JOIN_LINES(64),
    /**
     * `editor.action.transpose`.
     */
    TRANSPOSE(65),
    /**
     * `editor.action.moveCarretLeftAction`.
     */
    CARET_LEFT(66),
    /**
     * `editor.action.moveCarretRightAction`.
     */
    CARET_RIGHT(67),
    /**
     * `editor.action.transposeLetters`.
     */
    TRANSPOSE_LETTERS(68),
    /**
     * `editor.action.transformTo*`, by `way`: BLK_CASE_...
     */
    CASE(69),
    /**
     * The line comments, by `way`: BLK_COMMENT_...
     */
    LINE_COMMENT(70),
    /**
     * `editor.action.blockComment`.
     */
    BLOCK_COMMENT(71),
    /**
     * `editor.action.trimTrailingWhitespace`.
     */
    TRIM_WHITESPACE(72),
    /**
     * `cursorUndo`.
     */
    CURSOR_UNDO(73),
    /**
     * `cursorRedo`.
     */
    CURSOR_REDO(74),
    /**
     * `undo`.
     */
    UNDO(75),
    /**
     * `redo`.
     */
    REDO(76),
    /**
     * The indentation of the whole text, kept to the first selection. The app changes its setting.
     * `editor.action.indentationToSpaces`.
     */
    INDENTATION_TO_SPACES(77),
    /**
     * `editor.action.indentationToTabs`.
     */
    INDENTATION_TO_TABS(78),
    /**
     * By the indentation rules of the language, in one group of undo. BLK_NEEDS_TOKENS as typing.
     * `editor.action.reindentlines`: all the lines.
     */
    REINDENT(79),
    /**
     * `editor.action.reindentselectedlines`.
     */
    REINDENT_SELECTED(80),
    /**
     * The end of a sequence that answered BLK_NEEDS_TOKENS with `is_open`: the rest of it, now
     * that the tokens are ready or with BLK_HOW_WITHOUT_TOKENS, or undo of all of it. Until then the
     * editor answers BLK_BUSY to any other command, and its document to whatever would change it. So
     * does what works for that editor and has to read its cursors or to write: links, proposals,
     * suggestions, arguments, folds, hints and formats. Both of these work also if the editor became
     * read-only while the sequence waited.
     */
    SEQUENCE_CONTINUE(81),
    SEQUENCE_CANCEL(82),
    /**
     * The occurrences of the selection, or of the word at the caret, or of what find searches when it
     * has the focus. They select only; BLK_UNSUPPORTED for the regular expressions of find. For one
     * without special letters, as `foo`, only selecting all of them says so.
     * `editor.action.addSelectionToNextFindMatch` (Ctrl+D).
     */
    ADD_NEXT_MATCH(83),
    /**
     * `editor.action.addSelectionToPreviousFindMatch`.
     */
    ADD_PREVIOUS_MATCH(84),
    /**
     * `editor.action.moveSelectionToNextFindMatch`.
     */
    MOVE_NEXT_MATCH(85),
    /**
     * `editor.action.moveSelectionToPreviousFindMatch`.
     */
    MOVE_PREVIOUS_MATCH(86),
    /**
     * `editor.action.selectHighlights`. BLK_UNSUPPORTED if it is for a find with a pattern: then the
     * box of find does it, with BLK_FINDING_SELECT_ALL.
     */
    SELECT_MATCHES(87),
    /**
     * The snippet that `blk_editor_snippet` left open. BLK_NOTHING_TO_DO if there is none.
     * `jumpToNextSnippetPlaceholder`.
     */
    SNIPPET_NEXT(88),
    /**
     * `jumpToPrevSnippetPlaceholder`.
     */
    SNIPPET_PREVIOUS(89),
    /**
     * `SnippetController2.finish`: to the last place.
     */
    SNIPPET_FINISH(90),
    /**
     * `leaveSnippet`: only the main cursor stays.
     */
    SNIPPET_LEAVE(91),
    /**
     * The mark of a selection: a place that follows the text. BLK_NOTHING_TO_DO if there is none. It
     * is one anchor of the document, and BLK_LIMIT_REACHED says that there was no room for it.
     * `editor.action.setSelectionAnchor`: at the main cursor.
     */
    MARK_SET(92),
    /**
     * `editor.action.goToSelectionAnchor`.
     */
    MARK_GO(93),
    /**
     * `editor.action.selectFromAnchorToCursor`: the mark goes.
     */
    MARK_SELECT(94),
    /**
     * `editor.action.cancelSelectionAnchor`.
     */
    MARK_CANCEL(95),
    /**
     * The mouse over text that is selected. With the button down there, the app waits: if it moves, it
     * drags the text, and BLK_DO_DROP does the rest when the button goes up. If not, it was a click.
     * The click, at `place`; with BLK_HOW_SELECTING if Shift is down.
     */
    DROP_NOTHING(96),
    /**
     * `DragAndDropCommand`: the selection at `from` goes to `place`.
     */
    DROP(97),
    /**
     * The next value of the main selection, or of the word there: a number, `true`, `public`...
     * `editor.action.inPlaceReplace.up`.
     */
    VALUE_PREVIOUS(98),
    /**
     * `editor.action.inPlaceReplace.down`.
     */
    VALUE_NEXT(99),
    /**
     * `editor.action.insertFinalNewLine`.
     */
    FINAL_BREAK(100),
    /**
     * `removeUnusualLineTerminators`: U+2028 and U+2029 go.
     */
    UNUSUAL_BREAKS(101),
    /**
     * These read the brackets of `blk_editor_brackets_set`, and without them there is nothing to do.
     * Lines that nobody read yet are read first.
     * `editor.action.jumpToBracket`: to the other one.
     */
    BRACKET_JUMP(102),
    /**
     * `editor.action.selectToBracket`.
     */
    BRACKET_SELECT(103),
    /**
     * The same without the brackets.
     */
    BRACKET_SELECT_INSIDE(104),
    /**
     * `editor.action.removeBrackets`: both of the pair.
     */
    BRACKET_REMOVE(105),
    /**
     * These need `blk_editor_growing_set`, and without it there is nothing to do.
     * `editor.action.smartSelect.expand`.
     */
    GROW(106),
    /**
     * `editor.action.smartSelect.shrink`.
     */
    SHRINK(107),
    /**
     * Cursors in other lines. As many as fit, from the closest line to the farthest one.
     * `editor.action.insertCursorAtEndOfEachLineSelected`.
     */
    ADD_LINE_ENDS(108),
    /**
     * `editor.action.addCursorsToBottom`.
     */
    ADD_TO_BOTTOM(109),
    /**
     * `editor.action.addCursorsToTop`.
     */
    ADD_TO_TOP(110),
    /**
     * Another cursor is the main one, in the order in which they were made.
     * `editor.action.focusNextCursor`.
     */
    NEXT_CURSOR(111),
    /**
     * `editor.action.focusPreviousCursor`.
     */
    PREVIOUS_CURSOR(112),
    /**
     * `lineBreakInsert`: Enter, and the cursor stays before it.
     */
    LINE_BREAK(113),
}

/** What changes in a command. */
public enum class How(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * How a command goes.
     * It selects as it moves.
     */
    SELECTING(1),
    /**
     * BLK_DO_END keeps the cursor at the ends of the lines.
     */
    STICKY(2),
    /**
     * Up and down go by pages.
     */
    PAGED(4),
    /**
     * BLK_DO_CREATE_CURSOR selects a line.
     */
    WHOLE_LINE(8),
    /**
     * Column selection goes on from the last one.
     */
    CONTINUING(16),
    /**
     * Typed, so Enter, brackets and quotes do more.
     */
    KEYBOARD(32),
    /**
     * `pasteOnNewLine`: a line copied without a selection.
     */
    WHOLE_LINE_TEXT(64),
    /**
     * The pasted text was a column selection.
     */
    BLOCK(128),
    /**
     * `whitespaceHeuristics` of deleting words.
     */
    SPACING(256),
    /**
     * `onlyWord` of `deleteInsideWord`.
     */
    WORD_ONLY(512),
    /**
     * Lines go down, or sort descending.
     */
    DOWN(1024),
    /**
     * `reason: 'auto-save'` of trimming.
     */
    AUTO_SAVE(2048),
    /**
     * After BLK_NEEDS_TOKENS: it goes on as Monaco does with a line that is too far to colour. Enter
     * keeps the indentation, and pairs do not close.
     */
    WITHOUT_TOKENS(4096),
    /**
     * BLK_DO_DROP leaves the text also where it was.
     */
    COPYING(8192),
    /**
     * `files.trimTrailingWhitespaceInRegexAndStrings` when it is false: trimming leaves the blanks at
     * the end of a line in a string or a regex. It needs the tokens of the lines that end in blanks.
     */
    KEEPING_STRINGS(16384),
}

/** What a command of words takes as one. */
public enum class Word(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * The ways of words.
     */
    START(0),
    START_FAST(1),
    END(2),
    ACCESSIBLE(3),
    PART(4),
}

/** What `Do.CASE` writes. */
public enum class Case(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * The ways of cases.
     */
    UPPER(0),
    LOWER(1),
    TITLE(2),
    SNAKE(3),
    CAMEL(4),
    PASCAL(5),
    KEBAB(6),
}

/** What `Do.LINE_COMMENT` does. */
public enum class Comment(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * The ways of line comments.
     */
    TOGGLE(0),
    ADD(1),
    REMOVE(2),
}

/** Where a place is left on the screen. */
public enum class Reveal(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * Where something is left. The ones that say OUTSIDE do nothing if it is already seen.
     */
    NEAREST(0),
    CENTER(1),
    CENTER_OUTSIDE(2),
    TOP(3),
    BOTTOM(4),
    NEAR_TOP(5),
    NEAR_TOP_OUTSIDE(6),
}

/** What a column counts. */
public enum class Encoding(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * The units of a column. Monaco uses UTF-16, and a server of the LSP says which one it wants.
     */
    UTF8(0),
    UTF16(1),
    UTF32(2),
}

/** Where a line that wraps goes on. */
public enum class WrapIndent(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * `wrappingIndent`: how far the rows after the first one start.
     */
    NONE(0),
    /**
     * As the line.
     */
    SAME(1),
    /**
     * One tab more.
     */
    ONE(2),
    /**
     * Two tabs more.
     */
    DEEP(3),
}

/** The settings of an editor that are on or off. */
public enum class Setting(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * What differs from Monaco. Zero is what Monaco does.
     * `insertSpaces` off: indentation is tabs.
     */
    TABS(1),
    /**
     * `stickyTabStops`.
     */
    STICKY_TAB_STOPS(2),
    /**
     * `multiCursorMergeOverlapping` off.
     */
    KEEPS_OVERLAPS(4),
    /**
     * `useTabStops` off.
     */
    IGNORES_TAB_STOPS(8),
    /**
     * The input mode `overtype`.
     */
    OVERTYPE(16),
    /**
     * `trimAutoWhitespace` off.
     */
    KEEPS_AUTO_SPACES(32),
    /**
     * `overtypeOnPaste` off.
     */
    PASTE_INSERTS(64),
    /**
     * `emptySelectionClipboard` off.
     */
    EMPTY_CUTS_NOTHING(128),
    /**
     * `comments.insertSpace` off.
     */
    COMMENT_NO_SPACE(256),
    /**
     * `comments.ignoreEmptyLines` off.
     */
    COMMENT_BLANKS(512),
    /**
     * `readOnly`: commands that edit do nothing.
     */
    READ_ONLY(1024),
    /**
     * `autoIndentOnPaste`: a paste with BLK_HOW_KEYBOARD is a sequence, the paste and then the
     * indentation of what it wrote, as two groups of undo.
     */
    PASTE_INDENTS(2048),
    /**
     * `autoIndentOnPasteWithinString` off.
     */
    PASTE_STRINGS_KEPT(4096),
    /**
     * `trimWhitespaceOnDelete`.
     */
    TRIMS_ON_DELETE(8192),
}

/** How much an editor indents by itself. */
public enum class Indent(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * `autoIndent`.
     */
    FULL(0),
    ADVANCED(1),
    BRACKETS(2),
    KEEP(3),
    NONE(4),
}

/** When an editor closes what a person opens. */
public enum class Close(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * `autoClosingBrackets`, `autoClosingQuotes` and `autoClosingComments`.
     */
    BY_LANGUAGE(0),
    ALWAYS(1),
    BEFORE_WHITESPACE(2),
    NEVER(3),
}

/** What goes around a selection. */
public enum class Surround(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * `autoSurround`.
     */
    BY_LANGUAGE(0),
    QUOTES(1),
    BRACKETS(2),
    NEVER(3),
}

/** How a text of several lines goes to several cursors. */
public enum class Paste(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * `multiCursorPaste`.
     */
    SPREAD(0),
    FULL(1),
}

/** What a view does in another way. */
public enum class ViewFlag(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * The app gives the width of each letter (`blk_view_widths_set`). Without it all of them are
     * `narrow`, `wide` or `control`, as with `wrappingStrategy: simple`.
     */
    MEASURES_LETTERS(1),
    /**
     * `wordBreak: keepAll`: Han and Kana are not cut.
     */
    KEEPS_WORDS(2),
    /**
     * `wrapOnEscapedLineFeeds`.
     */
    CUTS_ESCAPED(4),
    /**
     * `wordWrapIndicator`: the last column is for it.
     */
    WRAP_INDICATOR(8),
    /**
     * `scrollBeyondLastLine`.
     */
    PAST_LAST_LINE(16),
    /**
     * `cursorSurroundingLinesStyle: all`.
     */
    ROWS_AROUND_ALWAYS(32),
    /**
     * `renderControlCharacters`.
     */
    SHOWS_CONTROL(64),
    /**
     * `renderValidationDecorations` off.
     */
    HIDES_PROBLEMS(128),
    /**
     * Decorations with BLK_DECORATION_IS_FONT.
     */
    HIDES_FONTS(256),
    /**
     * The letters of `break_before` and `break_after` stay as they are in the view, and the two are
     * NULL. Not when it is made.
     */
    KEEPS_BREAKS(1024),
}

/** What a mark paints. */
public enum class Paint(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * What a decoration paints. In Monaco each of these is the name of a class.
     * The letters: `inlineClassName`.
     */
    TEXT(1),
    /**
     * A box behind or over them: `className`.
     */
    BACK(2),
    /**
     * One box for all its rows: `blockClassName`.
     */
    BLOCK(4),
    /**
     * Something before it: `beforeContentClassName`.
     */
    BEFORE(8),
    /**
     * `afterContentClassName`.
     */
    AFTER(16),
    /**
     * `glyphMarginClassName`.
     */
    GLYPH(32),
    /**
     * Between the numbers and the text: `linesDecorations...`.
     */
    LINES(64),
    /**
     * The same, only in its first line.
     */
    FIRST_LINE(128),
    /**
     * `marginClassName`.
     */
    MARGIN(256),
    /**
     * `lineNumberClassName`.
     */
    NUMBER(512),
    /**
     * `overviewRuler`.
     */
    RULER(1024),
    MINIMAP(2048),
}

/** How a mark is painted. */
public enum class Decoration(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    WHOLE_LINE(1),
    /**
     * `showIfCollapsed`.
     */
    SHOW_EMPTY(2),
    /**
     * Its letters may be wider or narrower than the others, so only the app knows where they are.
     */
    MOVES_LETTERS(4),
    HIDE_IN_COMMENT(8),
    HIDE_IN_STRING(16),
    /**
     * Every line has the lane of its glyph.
     */
    KEEPS_LANE(128),
    /**
     * The lines that it touches go to one side, whatever it paints, in a view that has `bidi_bytes_max`
     * and only if it is of `blk_decorations`: `textDirection`. With several, the most of them win.
     */
    FROM_LEFT(256),
    FROM_RIGHT(512),
}

/** The commands of folds. */
public enum class Fold(
    /** The one of `blinky.h`. */
    @JvmField public val number: Int,
) {
    /**
     * The commands of `folding.ts`. `levels` is only of the ones that say it, and zero is the usual.
     * With `levels`, that many inside. Without them, the closest
     * one that is open.
     */
    FOLD(0),
    /**
     * `levels`: 1.
     */
    UNFOLD(1),
    /**
     * `levels` of the ones around: 1.
     */
    FOLD_UP(2),
    /**
     * The same.
     */
    UNFOLD_UP(3),
    /**
     * `levels`: 1.
     */
    TOGGLE(4),
    /**
     * The ones of one level, `levels`: 1. Not around the lines.
     */
    FOLD_LEVEL(5),
    FOLD_ALL(6),
    UNFOLD_ALL(7),
    /**
     * `foldAllExcept`.
     */
    FOLD_REST(8),
    /**
     * `unfoldAllExcept`.
     */
    UNFOLD_REST(9),
    FOLD_COMMENTS(10),
    FOLD_REGIONS(11),
    UNFOLD_REGIONS(12),
    TOGGLE_IMPORTS(13),
    /**
     * From what is selected: `createFoldingRangeFromSelection`.
     */
    MAKE(14),
    /**
     * `removeManualFoldingRanges`. After it there are steps left.
     */
    REMOVE_MADE(15),
    /**
     * The cursor goes where another one starts, and what hides that line opens.
     */
    GO_PARENT(16),
    GO_PREVIOUS(17),
    GO_NEXT(18),
}
