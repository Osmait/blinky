"""A code editor for an app that paints it.

    from blinky import Document, Editor, Look, View

    document = Document("def greet():\\n    pass\\n", "python")
    editor = Editor(document)
    view = View(editor, Look.cells(80, 24))
    editor.type("# Hello\\n")
    for row in view.frame().rows:
        print(row.text)

https://github.com/Osmait/blinky has the guide.
"""

from ._document import Change, Document, Edit, Mark, Snapshot
from ._editor import Copied, Editor, Find, Selection, Settings
from ._errors import (
    Busy,
    Closed,
    Error,
    LimitReached,
    SnapshotHoldsMemory,
    Stale,
    Unsupported,
    WrongThread,
)
from ._language import language_of, languages
from ._names import (
    Case,
    Close,
    Comment,
    Decoration,
    Do,
    Encoding,
    Fold,
    How,
    Indent,
    Paint,
    Paste,
    Reveal,
    Setting,
    Surround,
    ViewFlag,
    Word,
    WrapIndent,
)
from ._native import Cursor, Frame, Piece, Row, RowMark, RowSelection
from ._text import Position, Range
from ._view import (
    LOOK_BRACKET_MATCH,
    LOOK_FOUND,
    LOOK_FOUND_CURRENT,
    Extent,
    Hit,
    Letter,
    Look,
    Spot,
    View,
)

__all__ = [
    "LOOK_BRACKET_MATCH",
    "LOOK_FOUND",
    "LOOK_FOUND_CURRENT",
    "Busy",
    "Case",
    "Change",
    "Close",
    "Closed",
    "Comment",
    "Copied",
    "Cursor",
    "Decoration",
    "Do",
    "Document",
    "Edit",
    "Editor",
    "Encoding",
    "Error",
    "Extent",
    "Find",
    "Fold",
    "Frame",
    "Hit",
    "How",
    "Indent",
    "Letter",
    "LimitReached",
    "Look",
    "Mark",
    "Paint",
    "Paste",
    "Piece",
    "Position",
    "Range",
    "Reveal",
    "Row",
    "RowMark",
    "RowSelection",
    "Selection",
    "Setting",
    "Settings",
    "Snapshot",
    "SnapshotHoldsMemory",
    "Spot",
    "Stale",
    "Surround",
    "Unsupported",
    "View",
    "ViewFlag",
    "Word",
    "WrapIndent",
    "WrongThread",
    "language_of",
    "languages",
]
