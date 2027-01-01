// Written by `tools/rust` from `include/blinky.h`. Do not edit it.

/// The commands of an editor. Each one is a command of Monaco, which its comment names.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
#[repr(u32)]
#[non_exhaustive]
pub enum Do {
    /// The commands. Each one is a command of Monaco, which the comment names. BLK_DO_MOVE_TO is a
    /// click: from a place that is hidden the cursor goes to one that is seen, so `blk_editor_select` is
    /// what goes to any line. BLK_DO_COLUMN_SELECT starts a rectangle, and with BLK_HOW_CONTINUING goes
    /// on with it, as each move of the mouse does.
    /// `_moveTo`: the main cursor goes to `place`.
    MoveTo = 0,
    /// `_lastCursorMoveToSelect`.
    LastMoveTo = 1,
    /// `cursorMove` left, `count` units of UTF-16.
    Left = 2,
    /// `cursorMove` right.
    Right = 3,
    /// `cursorMove` left by half a line.
    LeftHalf = 4,
    /// `cursorMove` right by half a line.
    RightHalf = 5,
    /// `cursorMove` up, `count` lines.
    Up = 6,
    /// `cursorMove` down.
    Down = 7,
    /// `cursorMove` to `prevBlankLine`.
    BlankBefore = 8,
    /// `cursorMove` to `nextBlankLine`.
    BlankAfter = 9,
    /// `cursorMove` to `wrappedLineStart`.
    RowStart = 10,
    /// `wrappedLineFirstNonWhitespaceCharacter`.
    RowFirstText = 11,
    /// `wrappedLineColumnCenter`.
    RowCenter = 12,
    /// `wrappedLineEnd`.
    RowEnd = 13,
    /// `wrappedLineLastNonWhitespaceCharacter`.
    RowLastText = 14,
    /// `cursorHome`.
    Home = 15,
    /// `cursorEnd`; with BLK_HOW_STICKY it stays at the ends.
    End = 16,
    /// `cursorLineStart`.
    LineStart = 17,
    /// `cursorLineEnd`.
    LineEnd = 18,
    /// `cursorTop`.
    Top = 19,
    /// `cursorBottom`.
    Bottom = 20,
    /// `SelectAll`.
    SelectAll = 21,
    /// `_lineSelect`, and `_lineSelectDrag` when selecting.
    LineSelect = 22,
    /// `lastCursorLineSelect`.
    LastLineSelect = 23,
    /// `expandLineSelection`.
    ExpandLine = 24,
    /// `columnSelect`: from `visible` of the line of `place`.
    ColumnSelect = 25,
    /// `cursorColumnSelectLeft`.
    ColumnLeft = 26,
    /// `cursorColumnSelectRight`.
    ColumnRight = 27,
    /// `cursorColumnSelectUp`, a page with BLK_HOW_PAGED.
    ColumnUp = 28,
    /// `cursorColumnSelectDown`.
    ColumnDown = 29,
    /// `editor.action.insertCursorAbove`.
    AddUp = 30,
    /// `editor.action.insertCursorBelow`.
    AddDown = 31,
    /// `createCursor` at `place`.
    CreateCursor = 32,
    /// `cursorWord*Left*`, by `way`: BLK_WORD_...
    WordLeft = 33,
    /// `cursorWord*Right*`.
    WordRight = 34,
    /// `_wordSelect`, and `_wordSelectDrag` when selecting.
    WordSelect = 35,
    /// `lastCursorWordSelect`.
    LastWordSelect = 36,
    /// `cancelSelection`. The Escape of Monaco is BLK_DO_ONE_CURSOR if there are several cursors, this
    /// if something is selected, and if not, nothing: both of them end the group of undo.
    Cancel = 37,
    /// `removeSecondaryCursors`.
    OneCursor = 38,
    /// `type`: `text`. Enter is `\n`: `blk_document_edit` says why.
    Type = 39,
    /// `deleteLeft`.
    DeleteLeft = 40,
    /// `deleteRight`.
    DeleteRight = 41,
    /// `paste`: `text`. And also `texts` if several selections copied it: they are used if there is one
    /// for each cursor, and if not, `text` has all of them, with a line break between each two.
    Paste = 42,
    /// `cut`.
    Cut = 43,
    /// `tab`.
    Tab = 44,
    /// `outdent`. Each line once, whatever cursors it has.
    Outdent = 45,
    /// `editor.action.indentLines`. The same.
    Indent = 46,
    /// What an input method writes letter by letter. The start and the end have BLK_HOW_KEYBOARD, or
    /// what is done when a word is typed, as closing a pair, is not done at the end. A cursor with a
    /// selection is left as it is by a BLK_DO_COMPOSE that edits: the first letters go over it with
    /// BLK_DO_TYPE. Without `text`, `units_before` and `units_after` it only moves the cursors by
    /// `units_moved`, and then every one of them loses its selection.
    /// `startComposition`.
    ComposeStart = 47,
    /// `compositionType`: `text` in place of units around.
    Compose = 48,
    /// `endComposition`.
    ComposeEnd = 49,
    /// `deleteWord*Left`, by `way`.
    WordDeleteLeft = 50,
    /// `deleteWord*Right`.
    WordDeleteRight = 51,
    /// `deleteInsideWord`.
    DeleteWord = 52,
    /// `editor.action.copyLines*Action`.
    CopyLines = 53,
    /// `editor.action.duplicateSelection`: a line once.
    Duplicate = 54,
    /// `editor.action.moveLines*Action`.
    MoveLines = 55,
    /// `editor.action.sortLines*`.
    SortLines = 56,
    /// `editor.action.removeDuplicateLines`.
    DeleteDuplicates = 57,
    /// `editor.action.reverseLines`.
    ReverseLines = 58,
    /// `editor.action.deleteLines`.
    DeleteLines = 59,
    /// `editor.action.insertLineBefore`.
    LineBefore = 60,
    /// `editor.action.insertLineAfter`.
    LineAfter = 61,
    /// `deleteAllLeft`.
    DeleteAllLeft = 62,
    /// `deleteAllRight`.
    DeleteAllRight = 63,
    /// `editor.action.joinLines`.
    JoinLines = 64,
    /// `editor.action.transpose`.
    Transpose = 65,
    /// `editor.action.moveCarretLeftAction`.
    CaretLeft = 66,
    /// `editor.action.moveCarretRightAction`.
    CaretRight = 67,
    /// `editor.action.transposeLetters`.
    TransposeLetters = 68,
    /// `editor.action.transformTo*`, by `way`: BLK_CASE_...
    Case = 69,
    /// The line comments, by `way`: BLK_COMMENT_...
    LineComment = 70,
    /// `editor.action.blockComment`.
    BlockComment = 71,
    /// `editor.action.trimTrailingWhitespace`.
    TrimWhitespace = 72,
    /// `cursorUndo`.
    CursorUndo = 73,
    /// `cursorRedo`.
    CursorRedo = 74,
    /// `undo`.
    Undo = 75,
    /// `redo`.
    Redo = 76,
    /// The indentation of the whole text, kept to the first selection. The app changes its setting.
    /// `editor.action.indentationToSpaces`.
    IndentationToSpaces = 77,
    /// `editor.action.indentationToTabs`.
    IndentationToTabs = 78,
    /// By the indentation rules of the language, in one group of undo. BLK_NEEDS_TOKENS as typing.
    /// `editor.action.reindentlines`: all the lines.
    Reindent = 79,
    /// `editor.action.reindentselectedlines`.
    ReindentSelected = 80,
    /// The end of a sequence that answered BLK_NEEDS_TOKENS with `is_open`: the rest of it, now
    /// that the tokens are ready or with BLK_HOW_WITHOUT_TOKENS, or undo of all of it. Until then the
    /// editor answers BLK_BUSY to any other command, and its document to whatever would change it. So
    /// does what works for that editor and has to read its cursors or to write: links, proposals,
    /// suggestions, arguments, folds, hints and formats. Both of these work also if the editor became
    /// read-only while the sequence waited.
    SequenceContinue = 81,
    SequenceCancel = 82,
    /// The occurrences of the selection, or of the word at the caret, or of what find searches when it
    /// has the focus. They select only; BLK_UNSUPPORTED for the regular expressions of find. For one
    /// without special letters, as `foo`, only selecting all of them says so.
    /// `editor.action.addSelectionToNextFindMatch` (Ctrl+D).
    AddNextMatch = 83,
    /// `editor.action.addSelectionToPreviousFindMatch`.
    AddPreviousMatch = 84,
    /// `editor.action.moveSelectionToNextFindMatch`.
    MoveNextMatch = 85,
    /// `editor.action.moveSelectionToPreviousFindMatch`.
    MovePreviousMatch = 86,
    /// `editor.action.selectHighlights`. BLK_UNSUPPORTED if it is for a find with a pattern: then the
    /// box of find does it, with BLK_FINDING_SELECT_ALL.
    SelectMatches = 87,
    /// The snippet that `blk_editor_snippet` left open. BLK_NOTHING_TO_DO if there is none.
    /// `jumpToNextSnippetPlaceholder`.
    SnippetNext = 88,
    /// `jumpToPrevSnippetPlaceholder`.
    SnippetPrevious = 89,
    /// `SnippetController2.finish`: to the last place.
    SnippetFinish = 90,
    /// `leaveSnippet`: only the main cursor stays.
    SnippetLeave = 91,
    /// The mark of a selection: a place that follows the text. BLK_NOTHING_TO_DO if there is none. It
    /// is one anchor of the document, and BLK_LIMIT_REACHED says that there was no room for it.
    /// `editor.action.setSelectionAnchor`: at the main cursor.
    MarkSet = 92,
    /// `editor.action.goToSelectionAnchor`.
    MarkGo = 93,
    /// `editor.action.selectFromAnchorToCursor`: the mark goes.
    MarkSelect = 94,
    /// `editor.action.cancelSelectionAnchor`.
    MarkCancel = 95,
    /// The mouse over text that is selected. With the button down there, the app waits: if it moves, it
    /// drags the text, and BLK_DO_DROP does the rest when the button goes up. If not, it was a click.
    /// The click, at `place`; with BLK_HOW_SELECTING if Shift is down.
    DropNothing = 96,
    /// `DragAndDropCommand`: the selection at `from` goes to `place`.
    Drop = 97,
    /// The next value of the main selection, or of the word there: a number, `true`, `public`...
    /// `editor.action.inPlaceReplace.up`.
    ValuePrevious = 98,
    /// `editor.action.inPlaceReplace.down`.
    ValueNext = 99,
    /// `editor.action.insertFinalNewLine`.
    FinalBreak = 100,
    /// `removeUnusualLineTerminators`: U+2028 and U+2029 go.
    UnusualBreaks = 101,
    /// These read the brackets of `blk_editor_brackets_set`, and without them there is nothing to do.
    /// Lines that nobody read yet are read first.
    /// `editor.action.jumpToBracket`: to the other one.
    BracketJump = 102,
    /// `editor.action.selectToBracket`.
    BracketSelect = 103,
    /// The same without the brackets.
    BracketSelectInside = 104,
    /// `editor.action.removeBrackets`: both of the pair.
    BracketRemove = 105,
    /// These need `blk_editor_growing_set`, and without it there is nothing to do.
    /// `editor.action.smartSelect.expand`.
    Grow = 106,
    /// `editor.action.smartSelect.shrink`.
    Shrink = 107,
    /// Cursors in other lines. As many as fit, from the closest line to the farthest one.
    /// `editor.action.insertCursorAtEndOfEachLineSelected`.
    AddLineEnds = 108,
    /// `editor.action.addCursorsToBottom`.
    AddToBottom = 109,
    /// `editor.action.addCursorsToTop`.
    AddToTop = 110,
    /// Another cursor is the main one, in the order in which they were made.
    /// `editor.action.focusNextCursor`.
    NextCursor = 111,
    /// `editor.action.focusPreviousCursor`.
    PreviousCursor = 112,
    /// `lineBreakInsert`: Enter, and the cursor stays before it.
    LineBreak = 113,
}

impl Do {
    /// The one of a `BLK_DO_...`, or `None` if there is none.
    pub fn from_number(number: u32) -> Option<Do> {
        const ALL: &[Do] = &[
            Do::MoveTo,
            Do::LastMoveTo,
            Do::Left,
            Do::Right,
            Do::LeftHalf,
            Do::RightHalf,
            Do::Up,
            Do::Down,
            Do::BlankBefore,
            Do::BlankAfter,
            Do::RowStart,
            Do::RowFirstText,
            Do::RowCenter,
            Do::RowEnd,
            Do::RowLastText,
            Do::Home,
            Do::End,
            Do::LineStart,
            Do::LineEnd,
            Do::Top,
            Do::Bottom,
            Do::SelectAll,
            Do::LineSelect,
            Do::LastLineSelect,
            Do::ExpandLine,
            Do::ColumnSelect,
            Do::ColumnLeft,
            Do::ColumnRight,
            Do::ColumnUp,
            Do::ColumnDown,
            Do::AddUp,
            Do::AddDown,
            Do::CreateCursor,
            Do::WordLeft,
            Do::WordRight,
            Do::WordSelect,
            Do::LastWordSelect,
            Do::Cancel,
            Do::OneCursor,
            Do::Type,
            Do::DeleteLeft,
            Do::DeleteRight,
            Do::Paste,
            Do::Cut,
            Do::Tab,
            Do::Outdent,
            Do::Indent,
            Do::ComposeStart,
            Do::Compose,
            Do::ComposeEnd,
            Do::WordDeleteLeft,
            Do::WordDeleteRight,
            Do::DeleteWord,
            Do::CopyLines,
            Do::Duplicate,
            Do::MoveLines,
            Do::SortLines,
            Do::DeleteDuplicates,
            Do::ReverseLines,
            Do::DeleteLines,
            Do::LineBefore,
            Do::LineAfter,
            Do::DeleteAllLeft,
            Do::DeleteAllRight,
            Do::JoinLines,
            Do::Transpose,
            Do::CaretLeft,
            Do::CaretRight,
            Do::TransposeLetters,
            Do::Case,
            Do::LineComment,
            Do::BlockComment,
            Do::TrimWhitespace,
            Do::CursorUndo,
            Do::CursorRedo,
            Do::Undo,
            Do::Redo,
            Do::IndentationToSpaces,
            Do::IndentationToTabs,
            Do::Reindent,
            Do::ReindentSelected,
            Do::SequenceContinue,
            Do::SequenceCancel,
            Do::AddNextMatch,
            Do::AddPreviousMatch,
            Do::MoveNextMatch,
            Do::MovePreviousMatch,
            Do::SelectMatches,
            Do::SnippetNext,
            Do::SnippetPrevious,
            Do::SnippetFinish,
            Do::SnippetLeave,
            Do::MarkSet,
            Do::MarkGo,
            Do::MarkSelect,
            Do::MarkCancel,
            Do::DropNothing,
            Do::Drop,
            Do::ValuePrevious,
            Do::ValueNext,
            Do::FinalBreak,
            Do::UnusualBreaks,
            Do::BracketJump,
            Do::BracketSelect,
            Do::BracketSelectInside,
            Do::BracketRemove,
            Do::Grow,
            Do::Shrink,
            Do::AddLineEnds,
            Do::AddToBottom,
            Do::AddToTop,
            Do::NextCursor,
            Do::PreviousCursor,
            Do::LineBreak,
        ];
        ALL.get(number as usize).copied().filter(|one| *one as u32 == number)
    }
}
