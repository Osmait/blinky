"""Written by `tools/bindings` from `include/blinky.h`. Do not edit it."""

from enum import IntEnum, IntFlag


class Do(IntEnum):
    """The commands of an editor. The comment names the one of Monaco."""

    MOVE_TO = 0
    """The commands. Each one is a command of Monaco, which the comment names. BLK_DO_MOVE_TO is a
    click: from a place that is hidden the cursor goes to one that is seen, so `blk_editor_select` is
    what goes to any line. BLK_DO_COLUMN_SELECT starts a rectangle, and with BLK_HOW_CONTINUING goes
    on with it, as each move of the mouse does.
    `_moveTo`: the main cursor goes to `place`."""
    LAST_MOVE_TO = 1
    """`_lastCursorMoveToSelect`."""
    LEFT = 2
    """`cursorMove` left, `count` units of UTF-16."""
    RIGHT = 3
    """`cursorMove` right."""
    LEFT_HALF = 4
    """`cursorMove` left by half a line."""
    RIGHT_HALF = 5
    """`cursorMove` right by half a line."""
    UP = 6
    """`cursorMove` up, `count` lines."""
    DOWN = 7
    """`cursorMove` down."""
    BLANK_BEFORE = 8
    """`cursorMove` to `prevBlankLine`."""
    BLANK_AFTER = 9
    """`cursorMove` to `nextBlankLine`."""
    ROW_START = 10
    """`cursorMove` to `wrappedLineStart`."""
    ROW_FIRST_TEXT = 11
    """`wrappedLineFirstNonWhitespaceCharacter`."""
    ROW_CENTER = 12
    """`wrappedLineColumnCenter`."""
    ROW_END = 13
    """`wrappedLineEnd`."""
    ROW_LAST_TEXT = 14
    """`wrappedLineLastNonWhitespaceCharacter`."""
    HOME = 15
    """`cursorHome`."""
    END = 16
    """`cursorEnd`; with BLK_HOW_STICKY it stays at the ends."""
    LINE_START = 17
    """`cursorLineStart`."""
    LINE_END = 18
    """`cursorLineEnd`."""
    TOP = 19
    """`cursorTop`."""
    BOTTOM = 20
    """`cursorBottom`."""
    SELECT_ALL = 21
    """`SelectAll`."""
    LINE_SELECT = 22
    """`_lineSelect`, and `_lineSelectDrag` when selecting."""
    LAST_LINE_SELECT = 23
    """`lastCursorLineSelect`."""
    EXPAND_LINE = 24
    """`expandLineSelection`."""
    COLUMN_SELECT = 25
    """`columnSelect`: from `visible` of the line of `place`."""
    COLUMN_LEFT = 26
    """`cursorColumnSelectLeft`."""
    COLUMN_RIGHT = 27
    """`cursorColumnSelectRight`."""
    COLUMN_UP = 28
    """`cursorColumnSelectUp`, a page with BLK_HOW_PAGED."""
    COLUMN_DOWN = 29
    """`cursorColumnSelectDown`."""
    ADD_UP = 30
    """`editor.action.insertCursorAbove`."""
    ADD_DOWN = 31
    """`editor.action.insertCursorBelow`."""
    CREATE_CURSOR = 32
    """`createCursor` at `place`."""
    WORD_LEFT = 33
    """`cursorWord*Left*`, by `way`: BLK_WORD_..."""
    WORD_RIGHT = 34
    """`cursorWord*Right*`."""
    WORD_SELECT = 35
    """`_wordSelect`, and `_wordSelectDrag` when selecting."""
    LAST_WORD_SELECT = 36
    """`lastCursorWordSelect`."""
    CANCEL = 37
    """`cancelSelection`. The Escape of Monaco is BLK_DO_ONE_CURSOR if there are several cursors, this
    if something is selected, and if not, nothing: both of them end the group of undo."""
    ONE_CURSOR = 38
    """`removeSecondaryCursors`."""
    TYPE = 39
    """`type`: `text`. Enter is `\\n`: `blk_document_edit` says why."""
    DELETE_LEFT = 40
    """`deleteLeft`."""
    DELETE_RIGHT = 41
    """`deleteRight`."""
    PASTE = 42
    """`paste`: `text`. And also `texts` if several selections copied it: they are used if there is one
    for each cursor, and if not, `text` has all of them, with a line break between each two."""
    CUT = 43
    """`cut`."""
    TAB = 44
    """`tab`."""
    OUTDENT = 45
    """`outdent`. Each line once, whatever cursors it has."""
    INDENT = 46
    """`editor.action.indentLines`. The same."""
    COMPOSE_START = 47
    """What an input method writes letter by letter. The start and the end have BLK_HOW_KEYBOARD, or
    what is done when a word is typed, as closing a pair, is not done at the end. A cursor with a
    selection is left as it is by a BLK_DO_COMPOSE that edits: the first letters go over it with
    BLK_DO_TYPE. Without `text`, `units_before` and `units_after` it only moves the cursors by
    `units_moved`, and then every one of them loses its selection.
    `startComposition`."""
    COMPOSE = 48
    """`compositionType`: `text` in place of units around."""
    COMPOSE_END = 49
    """`endComposition`."""
    WORD_DELETE_LEFT = 50
    """`deleteWord*Left`, by `way`."""
    WORD_DELETE_RIGHT = 51
    """`deleteWord*Right`."""
    DELETE_WORD = 52
    """`deleteInsideWord`."""
    COPY_LINES = 53
    """`editor.action.copyLines*Action`."""
    DUPLICATE = 54
    """`editor.action.duplicateSelection`: a line once."""
    MOVE_LINES = 55
    """`editor.action.moveLines*Action`."""
    SORT_LINES = 56
    """`editor.action.sortLines*`."""
    DELETE_DUPLICATES = 57
    """`editor.action.removeDuplicateLines`."""
    REVERSE_LINES = 58
    """`editor.action.reverseLines`."""
    DELETE_LINES = 59
    """`editor.action.deleteLines`."""
    LINE_BEFORE = 60
    """`editor.action.insertLineBefore`."""
    LINE_AFTER = 61
    """`editor.action.insertLineAfter`."""
    DELETE_ALL_LEFT = 62
    """`deleteAllLeft`."""
    DELETE_ALL_RIGHT = 63
    """`deleteAllRight`."""
    JOIN_LINES = 64
    """`editor.action.joinLines`."""
    TRANSPOSE = 65
    """`editor.action.transpose`."""
    CARET_LEFT = 66
    """`editor.action.moveCarretLeftAction`."""
    CARET_RIGHT = 67
    """`editor.action.moveCarretRightAction`."""
    TRANSPOSE_LETTERS = 68
    """`editor.action.transposeLetters`."""
    CASE = 69
    """`editor.action.transformTo*`, by `way`: BLK_CASE_..."""
    LINE_COMMENT = 70
    """The line comments, by `way`: BLK_COMMENT_..."""
    BLOCK_COMMENT = 71
    """`editor.action.blockComment`."""
    TRIM_WHITESPACE = 72
    """`editor.action.trimTrailingWhitespace`."""
    CURSOR_UNDO = 73
    """`cursorUndo`."""
    CURSOR_REDO = 74
    """`cursorRedo`."""
    UNDO = 75
    """`undo`."""
    REDO = 76
    """`redo`."""
    INDENTATION_TO_SPACES = 77
    """The indentation of the whole text, kept to the first selection. The app changes its setting.
    `editor.action.indentationToSpaces`."""
    INDENTATION_TO_TABS = 78
    """`editor.action.indentationToTabs`."""
    REINDENT = 79
    """By the indentation rules of the language, in one group of undo. BLK_NEEDS_TOKENS as typing.
    `editor.action.reindentlines`: all the lines."""
    REINDENT_SELECTED = 80
    """`editor.action.reindentselectedlines`."""
    SEQUENCE_CONTINUE = 81
    """The end of a sequence that answered BLK_NEEDS_TOKENS with `is_open`: the rest of it, now
    that the tokens are ready or with BLK_HOW_WITHOUT_TOKENS, or undo of all of it. Until then the
    editor answers BLK_BUSY to any other command, and its document to whatever would change it. So
    does what works for that editor and has to read its cursors or to write: links, proposals,
    suggestions, arguments, folds, hints and formats. Both of these work also if the editor became
    read-only while the sequence waited."""
    SEQUENCE_CANCEL = 82
    ADD_NEXT_MATCH = 83
    """The occurrences of the selection, or of the word at the caret, or of what find searches when it
    has the focus. They select only; BLK_UNSUPPORTED for the regular expressions of find. For one
    without special letters, as `foo`, only selecting all of them says so.
    `editor.action.addSelectionToNextFindMatch` (Ctrl+D)."""
    ADD_PREVIOUS_MATCH = 84
    """`editor.action.addSelectionToPreviousFindMatch`."""
    MOVE_NEXT_MATCH = 85
    """`editor.action.moveSelectionToNextFindMatch`."""
    MOVE_PREVIOUS_MATCH = 86
    """`editor.action.moveSelectionToPreviousFindMatch`."""
    SELECT_MATCHES = 87
    """`editor.action.selectHighlights`. BLK_UNSUPPORTED if it is for a find with a pattern: then the
    box of find does it, with BLK_FINDING_SELECT_ALL."""
    SNIPPET_NEXT = 88
    """The snippet that `blk_editor_snippet` left open. BLK_NOTHING_TO_DO if there is none.
    `jumpToNextSnippetPlaceholder`."""
    SNIPPET_PREVIOUS = 89
    """`jumpToPrevSnippetPlaceholder`."""
    SNIPPET_FINISH = 90
    """`SnippetController2.finish`: to the last place."""
    SNIPPET_LEAVE = 91
    """`leaveSnippet`: only the main cursor stays."""
    MARK_SET = 92
    """The mark of a selection: a place that follows the text. BLK_NOTHING_TO_DO if there is none. It
    is one anchor of the document, and BLK_LIMIT_REACHED says that there was no room for it.
    `editor.action.setSelectionAnchor`: at the main cursor."""
    MARK_GO = 93
    """`editor.action.goToSelectionAnchor`."""
    MARK_SELECT = 94
    """`editor.action.selectFromAnchorToCursor`: the mark goes."""
    MARK_CANCEL = 95
    """`editor.action.cancelSelectionAnchor`."""
    DROP_NOTHING = 96
    """The mouse over text that is selected. With the button down there, the app waits: if it moves, it
    drags the text, and BLK_DO_DROP does the rest when the button goes up. If not, it was a click.
    The click, at `place`; with BLK_HOW_SELECTING if Shift is down."""
    DROP = 97
    """`DragAndDropCommand`: the selection at `from` goes to `place`."""
    VALUE_PREVIOUS = 98
    """The next value of the main selection, or of the word there: a number, `true`, `public`...
    `editor.action.inPlaceReplace.up`."""
    VALUE_NEXT = 99
    """`editor.action.inPlaceReplace.down`."""
    FINAL_BREAK = 100
    """`editor.action.insertFinalNewLine`."""
    UNUSUAL_BREAKS = 101
    """`removeUnusualLineTerminators`: U+2028 and U+2029 go."""
    BRACKET_JUMP = 102
    """These read the brackets of `blk_editor_brackets_set`, and without them there is nothing to do.
    Lines that nobody read yet are read first.
    `editor.action.jumpToBracket`: to the other one."""
    BRACKET_SELECT = 103
    """`editor.action.selectToBracket`."""
    BRACKET_SELECT_INSIDE = 104
    """The same without the brackets."""
    BRACKET_REMOVE = 105
    """`editor.action.removeBrackets`: both of the pair."""
    GROW = 106
    """These need `blk_editor_growing_set`, and without it there is nothing to do.
    `editor.action.smartSelect.expand`."""
    SHRINK = 107
    """`editor.action.smartSelect.shrink`."""
    ADD_LINE_ENDS = 108
    """Cursors in other lines. As many as fit, from the closest line to the farthest one.
    `editor.action.insertCursorAtEndOfEachLineSelected`."""
    ADD_TO_BOTTOM = 109
    """`editor.action.addCursorsToBottom`."""
    ADD_TO_TOP = 110
    """`editor.action.addCursorsToTop`."""
    NEXT_CURSOR = 111
    """Another cursor is the main one, in the order in which they were made.
    `editor.action.focusNextCursor`."""
    PREVIOUS_CURSOR = 112
    """`editor.action.focusPreviousCursor`."""
    LINE_BREAK = 113
    """`lineBreakInsert`: Enter, and the cursor stays before it."""


class How(IntFlag):
    """What changes in a command."""

    SELECTING = 1
    """How a command goes.
    It selects as it moves."""
    STICKY = 2
    """BLK_DO_END keeps the cursor at the ends of the lines."""
    PAGED = 4
    """Up and down go by pages."""
    WHOLE_LINE = 8
    """BLK_DO_CREATE_CURSOR selects a line."""
    CONTINUING = 16
    """Column selection goes on from the last one."""
    KEYBOARD = 32
    """Typed, so Enter, brackets and quotes do more."""
    WHOLE_LINE_TEXT = 64
    """`pasteOnNewLine`: a line copied without a selection."""
    BLOCK = 128
    """The pasted text was a column selection."""
    SPACING = 256
    """`whitespaceHeuristics` of deleting words."""
    WORD_ONLY = 512
    """`onlyWord` of `deleteInsideWord`."""
    DOWN = 1024
    """Lines go down, or sort descending."""
    AUTO_SAVE = 2048
    """`reason: 'auto-save'` of trimming."""
    WITHOUT_TOKENS = 4096
    """After BLK_NEEDS_TOKENS: it goes on as Monaco does with a line that is too far to colour. Enter
    keeps the indentation, and pairs do not close."""
    COPYING = 8192
    """BLK_DO_DROP leaves the text also where it was."""
    KEEPING_STRINGS = 16384
    """`files.trimTrailingWhitespaceInRegexAndStrings` when it is false: trimming leaves the blanks at
    the end of a line in a string or a regex. It needs the tokens of the lines that end in blanks."""


class Word(IntEnum):
    """What a command of words takes as one."""

    START = 0
    """The ways of words."""
    START_FAST = 1
    END = 2
    ACCESSIBLE = 3
    PART = 4


class Case(IntEnum):
    """What `Do.CASE` writes."""

    UPPER = 0
    """The ways of cases."""
    LOWER = 1
    TITLE = 2
    SNAKE = 3
    CAMEL = 4
    PASCAL = 5
    KEBAB = 6


class Comment(IntEnum):
    """What `Do.LINE_COMMENT` does."""

    TOGGLE = 0
    """The ways of line comments."""
    ADD = 1
    REMOVE = 2


class Reveal(IntEnum):
    """Where a place is left on the screen."""

    NEAREST = 0
    """Where something is left. The ones that say OUTSIDE do nothing if it is already seen."""
    CENTER = 1
    CENTER_OUTSIDE = 2
    TOP = 3
    BOTTOM = 4
    NEAR_TOP = 5
    NEAR_TOP_OUTSIDE = 6


class Encoding(IntEnum):
    """What a column counts."""

    UTF8 = 0
    """The units of a column. Monaco uses UTF-16, and a server of the LSP says which one it wants."""
    UTF16 = 1
    UTF32 = 2


class WrapIndent(IntEnum):
    """Where a line that wraps goes on."""

    NONE = 0
    """`wrappingIndent`: how far the rows after the first one start."""
    SAME = 1
    """As the line."""
    ONE = 2
    """One tab more."""
    DEEP = 3
    """Two tabs more."""


class Setting(IntFlag):
    """The settings of an editor that are on or off."""

    TABS = 1
    """What differs from Monaco. Zero is what Monaco does.
    `insertSpaces` off: indentation is tabs."""
    STICKY_TAB_STOPS = 2
    """`stickyTabStops`."""
    KEEPS_OVERLAPS = 4
    """`multiCursorMergeOverlapping` off."""
    IGNORES_TAB_STOPS = 8
    """`useTabStops` off."""
    OVERTYPE = 16
    """The input mode `overtype`."""
    KEEPS_AUTO_SPACES = 32
    """`trimAutoWhitespace` off."""
    PASTE_INSERTS = 64
    """`overtypeOnPaste` off."""
    EMPTY_CUTS_NOTHING = 128
    """`emptySelectionClipboard` off."""
    COMMENT_NO_SPACE = 256
    """`comments.insertSpace` off."""
    COMMENT_BLANKS = 512
    """`comments.ignoreEmptyLines` off."""
    READ_ONLY = 1024
    """`readOnly`: commands that edit do nothing."""
    PASTE_INDENTS = 2048
    """`autoIndentOnPaste`: a paste with BLK_HOW_KEYBOARD is a sequence, the paste and then the
    indentation of what it wrote, as two groups of undo."""
    PASTE_STRINGS_KEPT = 4096
    """`autoIndentOnPasteWithinString` off."""
    TRIMS_ON_DELETE = 8192
    """`trimWhitespaceOnDelete`."""


class Indent(IntEnum):
    """How much an editor indents by itself."""

    FULL = 0
    """`autoIndent`."""
    ADVANCED = 1
    BRACKETS = 2
    KEEP = 3
    NONE = 4


class Close(IntEnum):
    """When an editor closes what a person opens."""

    BY_LANGUAGE = 0
    """`autoClosingBrackets`, `autoClosingQuotes` and `autoClosingComments`."""
    ALWAYS = 1
    BEFORE_WHITESPACE = 2
    NEVER = 3


class Surround(IntEnum):
    """What goes around a selection."""

    BY_LANGUAGE = 0
    """`autoSurround`."""
    QUOTES = 1
    BRACKETS = 2
    NEVER = 3


class Paste(IntEnum):
    """How a text of several lines goes to several cursors."""

    SPREAD = 0
    """`multiCursorPaste`."""
    FULL = 1


class ViewFlag(IntFlag):
    """What a view does in another way."""

    MEASURES_LETTERS = 1
    """The app gives the width of each letter (`blk_view_widths_set`). Without it all of them are
    `narrow`, `wide` or `control`, as with `wrappingStrategy: simple`."""
    KEEPS_WORDS = 2
    """`wordBreak: keepAll`: Han and Kana are not cut."""
    CUTS_ESCAPED = 4
    """`wrapOnEscapedLineFeeds`."""
    WRAP_INDICATOR = 8
    """`wordWrapIndicator`: the last column is for it."""
    PAST_LAST_LINE = 16
    """`scrollBeyondLastLine`."""
    ROWS_AROUND_ALWAYS = 32
    """`cursorSurroundingLinesStyle: all`."""
    SHOWS_CONTROL = 64
    """`renderControlCharacters`."""
    HIDES_PROBLEMS = 128
    """`renderValidationDecorations` off."""
    HIDES_FONTS = 256
    """Decorations with BLK_DECORATION_IS_FONT."""
    KEEPS_BREAKS = 1024
    """The letters of `break_before` and `break_after` stay as they are in the view, and the two are
    NULL. Not when it is made."""


class Paint(IntFlag):
    """What a mark paints."""

    TEXT = 1
    """What a decoration paints. In Monaco each of these is the name of a class.
    The letters: `inlineClassName`."""
    BACK = 2
    """A box behind or over them: `className`."""
    BLOCK = 4
    """One box for all its rows: `blockClassName`."""
    BEFORE = 8
    """Something before it: `beforeContentClassName`."""
    AFTER = 16
    """`afterContentClassName`."""
    GLYPH = 32
    """`glyphMarginClassName`."""
    LINES = 64
    """Between the numbers and the text: `linesDecorations...`."""
    FIRST_LINE = 128
    """The same, only in its first line."""
    MARGIN = 256
    """`marginClassName`."""
    NUMBER = 512
    """`lineNumberClassName`."""
    RULER = 1024
    """`overviewRuler`."""
    MINIMAP = 2048


class Decoration(IntFlag):
    """How a mark is painted."""

    WHOLE_LINE = 1
    SHOW_EMPTY = 2
    """`showIfCollapsed`."""
    MOVES_LETTERS = 4
    """Its letters may be wider or narrower than the others, so only the app knows where they are."""
    HIDE_IN_COMMENT = 8
    HIDE_IN_STRING = 16
    KEEPS_LANE = 128
    """Every line has the lane of its glyph."""
    FROM_LEFT = 256
    """The lines that it touches go to one side, whatever it paints, in a view that has `bidi_bytes_max`
    and only if it is of `blk_decorations`: `textDirection`. With several, the most of them win."""
    FROM_RIGHT = 512


class Fold(IntEnum):
    """The commands of folds."""

    FOLD = 0
    """The commands of `folding.ts`. `levels` is only of the ones that say it, and zero is the usual.
    With `levels`, that many inside. Without them, the closest
    one that is open."""
    UNFOLD = 1
    """`levels`: 1."""
    FOLD_UP = 2
    """`levels` of the ones around: 1."""
    UNFOLD_UP = 3
    """The same."""
    TOGGLE = 4
    """`levels`: 1."""
    FOLD_LEVEL = 5
    """The ones of one level, `levels`: 1. Not around the lines."""
    FOLD_ALL = 6
    UNFOLD_ALL = 7
    FOLD_REST = 8
    """`foldAllExcept`."""
    UNFOLD_REST = 9
    """`unfoldAllExcept`."""
    FOLD_COMMENTS = 10
    FOLD_REGIONS = 11
    UNFOLD_REGIONS = 12
    TOGGLE_IMPORTS = 13
    MAKE = 14
    """From what is selected: `createFoldingRangeFromSelection`."""
    REMOVE_MADE = 15
    """`removeManualFoldingRanges`. After it there are steps left."""
    GO_PARENT = 16
    """The cursor goes where another one starts, and what hides that line opens."""
    GO_PREVIOUS = 17
    GO_NEXT = 18


__all__ = [
    "Do",
    "How",
    "Word",
    "Case",
    "Comment",
    "Reveal",
    "Encoding",
    "WrapIndent",
    "Setting",
    "Indent",
    "Close",
    "Surround",
    "Paste",
    "ViewFlag",
    "Paint",
    "Decoration",
    "Fold",
]
