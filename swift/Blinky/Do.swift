// Written by `tools/names` from `include/blinky.h`. Do not edit it.

/// What an editor can do. Each one is a command of Monaco, which its comment names.
public enum Do: UInt32, CaseIterable, Sendable {
    /// `_moveTo`: the main cursor goes to `place`.
    case moveTo = 0

    /// `_lastCursorMoveToSelect`.
    case lastMoveTo = 1

    /// `cursorMove` left, `count` units of UTF-16.
    case left = 2

    /// `cursorMove` right.
    case right = 3

    /// `cursorMove` left by half a line.
    case leftHalf = 4

    /// `cursorMove` right by half a line.
    case rightHalf = 5

    /// `cursorMove` up, `count` lines.
    case up = 6

    /// `cursorMove` down.
    case down = 7

    /// `cursorMove` to `prevBlankLine`.
    case blankBefore = 8

    /// `cursorMove` to `nextBlankLine`.
    case blankAfter = 9

    /// `cursorMove` to `wrappedLineStart`.
    case rowStart = 10

    /// `wrappedLineFirstNonWhitespaceCharacter`.
    case rowFirstText = 11

    /// `wrappedLineColumnCenter`.
    case rowCenter = 12

    /// `wrappedLineEnd`.
    case rowEnd = 13

    /// `wrappedLineLastNonWhitespaceCharacter`.
    case rowLastText = 14

    /// `cursorHome`.
    case home = 15

    /// `cursorEnd`; with BLK_HOW_STICKY it stays at the ends.
    case end = 16

    /// `cursorLineStart`.
    case lineStart = 17

    /// `cursorLineEnd`.
    case lineEnd = 18

    /// `cursorTop`.
    case top = 19

    /// `cursorBottom`.
    case bottom = 20

    /// `SelectAll`.
    case selectAll = 21

    /// `_lineSelect`, and `_lineSelectDrag` when selecting.
    case lineSelect = 22

    /// `lastCursorLineSelect`.
    case lastLineSelect = 23

    /// `expandLineSelection`.
    case expandLine = 24

    /// `columnSelect`: from `visible` of the line of `place`.
    case columnSelect = 25

    /// `cursorColumnSelectLeft`.
    case columnLeft = 26

    /// `cursorColumnSelectRight`.
    case columnRight = 27

    /// `cursorColumnSelectUp`, a page with BLK_HOW_PAGED.
    case columnUp = 28

    /// `cursorColumnSelectDown`.
    case columnDown = 29

    /// `editor.action.insertCursorAbove`.
    case addUp = 30

    /// `editor.action.insertCursorBelow`.
    case addDown = 31

    /// `createCursor` at `place`.
    case createCursor = 32

    /// `cursorWord*Left*`, by `way`: BLK_WORD_...
    case wordLeft = 33

    /// `cursorWord*Right*`.
    case wordRight = 34

    /// `_wordSelect`, and `_wordSelectDrag` when selecting.
    case wordSelect = 35

    /// `lastCursorWordSelect`.
    case lastWordSelect = 36

    /// `cancelSelection`. The Escape of Monaco is BLK_DO_ONE_CURSOR if there are several cursors, this
    /// if something is selected, and if not, nothing: both of them end the group of undo.
    case cancel = 37

    /// `removeSecondaryCursors`.
    case oneCursor = 38

    /// `type`: `text`. Enter is `\n`: `blk_document_edit` says why.
    case type = 39

    /// `deleteLeft`.
    case deleteLeft = 40

    /// `deleteRight`.
    case deleteRight = 41

    /// `paste`: `text`. And also `texts` if several selections copied it: they are used if there is one
    /// for each cursor, and if not, `text` has all of them, with a line break between each two.
    case paste = 42

    /// `cut`.
    case cut = 43

    /// `tab`.
    case tab = 44

    /// `outdent`. Each line once, whatever cursors it has.
    case outdent = 45

    /// `editor.action.indentLines`. The same.
    case indent = 46

    /// `startComposition`.
    case composeStart = 47

    /// `compositionType`: `text` in place of units around.
    case compose = 48

    /// `endComposition`.
    case composeEnd = 49

    /// `deleteWord*Left`, by `way`.
    case wordDeleteLeft = 50

    /// `deleteWord*Right`.
    case wordDeleteRight = 51

    /// `deleteInsideWord`.
    case deleteWord = 52

    /// `editor.action.copyLines*Action`.
    case copyLines = 53

    /// `editor.action.duplicateSelection`: a line once.
    case duplicate = 54

    /// `editor.action.moveLines*Action`.
    case moveLines = 55

    /// `editor.action.sortLines*`.
    case sortLines = 56

    /// `editor.action.removeDuplicateLines`.
    case deleteDuplicates = 57

    /// `editor.action.reverseLines`.
    case reverseLines = 58

    /// `editor.action.deleteLines`.
    case deleteLines = 59

    /// `editor.action.insertLineBefore`.
    case lineBefore = 60

    /// `editor.action.insertLineAfter`.
    case lineAfter = 61

    /// `deleteAllLeft`.
    case deleteAllLeft = 62

    /// `deleteAllRight`.
    case deleteAllRight = 63

    /// `editor.action.joinLines`.
    case joinLines = 64

    /// `editor.action.transpose`.
    case transpose = 65

    /// `editor.action.moveCarretLeftAction`.
    case caretLeft = 66

    /// `editor.action.moveCarretRightAction`.
    case caretRight = 67

    /// `editor.action.transposeLetters`.
    case transposeLetters = 68

    /// `editor.action.transformTo*`, by `way`: BLK_CASE_...
    case `case` = 69

    /// The line comments, by `way`: BLK_COMMENT_...
    case lineComment = 70

    /// `editor.action.blockComment`.
    case blockComment = 71

    /// `editor.action.trimTrailingWhitespace`.
    case trimWhitespace = 72

    /// `cursorUndo`.
    case cursorUndo = 73

    /// `cursorRedo`.
    case cursorRedo = 74

    /// `undo`.
    case undo = 75

    /// `redo`.
    case redo = 76

    /// `editor.action.indentationToSpaces`.
    case indentationToSpaces = 77

    /// `editor.action.indentationToTabs`.
    case indentationToTabs = 78

    /// `editor.action.reindentlines`: all the lines.
    case reindent = 79

    /// `editor.action.reindentselectedlines`.
    case reindentSelected = 80

    /// The end of a sequence that answered BLK_NEEDS_TOKENS with `is_open`: the rest of it, now
    /// that the tokens are ready or with BLK_HOW_WITHOUT_TOKENS, or undo of all of it. Until then the
    /// editor answers BLK_BUSY to any other command, and its document to whatever would change it. So
    /// does what works for that editor and has to read its cursors or to write: links, proposals,
    /// suggestions, arguments, folds, hints and formats. Both of these work also if the editor became
    /// read-only while the sequence waited.
    case sequenceContinue = 81

    /// `BLK_DO_SEQUENCE_CANCEL`.
    case sequenceCancel = 82

    /// `editor.action.addSelectionToNextFindMatch` (Ctrl+D).
    case addNextMatch = 83

    /// `editor.action.addSelectionToPreviousFindMatch`.
    case addPreviousMatch = 84

    /// `editor.action.moveSelectionToNextFindMatch`.
    case moveNextMatch = 85

    /// `editor.action.moveSelectionToPreviousFindMatch`.
    case movePreviousMatch = 86

    /// `editor.action.selectHighlights`. BLK_UNSUPPORTED if it is for a find with a pattern: then the
    /// box of find does it, with BLK_FINDING_SELECT_ALL.
    case selectMatches = 87

    /// `jumpToNextSnippetPlaceholder`.
    case snippetNext = 88

    /// `jumpToPrevSnippetPlaceholder`.
    case snippetPrevious = 89

    /// `SnippetController2.finish`: to the last place.
    case snippetFinish = 90

    /// `leaveSnippet`: only the main cursor stays.
    case snippetLeave = 91

    /// `editor.action.setSelectionAnchor`: at the main cursor.
    case markSet = 92

    /// `editor.action.goToSelectionAnchor`.
    case markGo = 93

    /// `editor.action.selectFromAnchorToCursor`: the mark goes.
    case markSelect = 94

    /// `editor.action.cancelSelectionAnchor`.
    case markCancel = 95

    /// The click, at `place`; with BLK_HOW_SELECTING if Shift is down.
    case dropNothing = 96

    /// `DragAndDropCommand`: the selection at `from` goes to `place`.
    case drop = 97

    /// `editor.action.inPlaceReplace.up`.
    case valuePrevious = 98

    /// `editor.action.inPlaceReplace.down`.
    case valueNext = 99

    /// `editor.action.insertFinalNewLine`.
    case finalBreak = 100

    /// `removeUnusualLineTerminators`: U+2028 and U+2029 go.
    case unusualBreaks = 101

    /// `editor.action.jumpToBracket`: to the other one.
    case bracketJump = 102

    /// `editor.action.selectToBracket`.
    case bracketSelect = 103

    /// The same without the brackets.
    case bracketSelectInside = 104

    /// `editor.action.removeBrackets`: both of the pair.
    case bracketRemove = 105

    /// `editor.action.smartSelect.expand`.
    case grow = 106

    /// `editor.action.smartSelect.shrink`.
    case shrink = 107

    /// `editor.action.insertCursorAtEndOfEachLineSelected`.
    case addLineEnds = 108

    /// `editor.action.addCursorsToBottom`.
    case addToBottom = 109

    /// `editor.action.addCursorsToTop`.
    case addToTop = 110

    /// `editor.action.focusNextCursor`.
    case nextCursor = 111

    /// `editor.action.focusPreviousCursor`.
    case previousCursor = 112

    /// `lineBreakInsert`: Enter, and the cursor stays before it.
    case lineBreak = 113
}
