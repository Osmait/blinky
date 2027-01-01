"""The text, its undo, its colours and its marks."""

from collections.abc import Iterable
from os import PathLike
from typing import NamedTuple

from . import _native
from ._language import language_of, name_of, number_of
from ._names import Decoration, Paint
from ._text import Range, Text

_NEWLINES = ("\n", "\r\n")
_GROWS = 2


class Edit(NamedTuple):
    """`text` in place of what is from `start` to `end`."""

    start: int
    end: int
    text: str


class Change(NamedTuple):
    """What a command changed: from `start` to `end_old`, before, is from `start` to `end_new` now."""

    start: int
    end_old: int
    end_new: int


class Mark:
    """Something painted over a part of a text, which moves with it. `Document.mark` makes them."""

    __slots__ = ("_age", "_document", "_index")

    def __init__(self, document: "Document", index: int, age: int) -> None:
        self._document = document
        self._index = index
        self._age = age

    @property
    def range(self) -> Range | None:
        """Where it is now, or `None` if it was removed."""
        places = self._document._native.mark_get(self._index, self._age)
        return None if places is None else Range(*places)

    def remove(self) -> bool:
        """`False` if it was not there any more."""
        return self._document._native.mark_remove(self._index, self._age)


class Snapshot(Text):
    """A text as it was in some moment, for any thread. Close it: it keeps memory that others need."""

    def __init__(self, document: "Document") -> None:
        self._native = _native.Snapshot(document._native)


def sorted_edits(edits: Iterable[tuple[int, int, str]]) -> list[tuple[int, int, str]]:
    """In their order in the text. Two in the same place stay as they came."""
    return sorted((tuple(edit) for edit in edits), key=lambda edit: edit[:2])


class Document(Text):
    """A text that is edited, in this thread.

    `text` is a `str`, or the `bytes` of a file, where what is not UTF-8 becomes `U+FFFD`. `language`
    is one of `languages()`, and `path` finds it by the name of a file, which nobody opens.

    The limits are for something that is not usual. `cursors` and `marks` are 10,000 of each. `lines`
    is how many one command changes, if they will be many more than now. `room` is the bytes that are
    written before it asks the system for more memory.
    """

    def __init__(
        self,
        text: str | bytes = "",
        language: str | None = None,
        *,
        path: str | PathLike[str] | None = None,
        cursors: int = 0,
        marks: int = 0,
        lines: int = 0,
        room: int = 0,
    ) -> None:
        if language is None and path is not None:
            start = text[:1000]
            letters = start if isinstance(start, str) else start.decode("utf-8", "replace")
            language = language_of(path, letters)
        self._native = _native.Document(text, number_of(language), cursors, marks, lines, room)

    def __repr__(self) -> str:
        if self.is_closed:
            return "<blinky.Document closed>"
        return f"<blinky.Document {self.language or 'plaintext'}, {self.lines} lines>"

    def close(self) -> None:
        """`Busy` if one of its editors or snapshots is not closed."""
        self._native.close()

    def adopt(self) -> None:
        """From now on it is of this thread, with its editors and their views."""
        self._native.adopt()

    def snapshot(self) -> Snapshot:
        """The text as it is now, for another thread. It copies nothing."""
        return Snapshot(self)

    # What it is ----------------------------------------------------------------------------------

    @property
    def version(self) -> int:
        """Another number after each change, also after undo."""
        return self._native.info()[0]

    @property
    def content(self) -> int:
        """The same number when undo comes back to the same text, so it says if a file is saved."""
        return self._native.info()[1]

    @property
    def newline(self) -> str:
        """The line break of its file: `"\\n"` or `"\\r\\n"`. In `text` it is always `"\\n"`."""
        return _NEWLINES[self._native.info()[2]]

    @newline.setter
    def newline(self, newline: str) -> None:
        if newline not in _NEWLINES:
            raise ValueError('a line break is "\\n" or "\\r\\n"')
        self._native.newline_set(_NEWLINES.index(newline))

    @property
    def can_undo(self) -> bool:
        return bool(self._native.info()[5])

    @property
    def can_redo(self) -> bool:
        return bool(self._native.info()[6])

    @property
    def replaced_invalid(self) -> bool:
        """Its bytes were not UTF-8, so saving it writes other ones."""
        return bool(self._native.info()[7])

    @property
    def language(self) -> str | None:
        return name_of(self._native.info()[8])

    @language.setter
    def language(self, language: str | None) -> None:
        self._native.language_set(number_of(language))

    # Changes -------------------------------------------------------------------------------------

    def edit(self, start: int, end: int, text: str) -> bool:
        """Writes `text` in place of a part. `False` if there was nothing to do."""
        return self._native.edit([(start, end, text)])

    def edit_all(self, edits: Iterable[tuple[int, int, str]]) -> bool:
        """Several, with the places of before all of them, in one step of undo."""
        return self._native.edit(sorted_edits(edits))

    def undo(self) -> bool:
        """`False` if there is nothing to undo. `Editor.undo` also moves the cursors."""
        return self._native.undo(False)

    def redo(self) -> bool:
        return self._native.undo(True)

    def changes(self) -> list[Change]:
        """What the last command changed, as a language server wants to know."""
        return [Change(*change) for change in self._native.changes()]

    # Marks ---------------------------------------------------------------------------------------

    def mark(
        self,
        start: int,
        end: int,
        look: int,
        *,
        owner: int = 0,
        order: int = 0,
        paint: Paint = Paint.BACK,
        whole_lines: bool = False,
        grows: bool = False,
        flags: Decoration = Decoration(0),
    ) -> Mark:
        """Paints a part of the text, as an error or the line of a debugger.

        `look` is a number of the app, which comes back in `RowMark.look`, or in `Piece.looks` if
        `paint` is `Paint.TEXT`. `grows` takes in what is written at its ends.
        """
        if whole_lines:
            flags |= Decoration.WHOLE_LINE
        ends = _GROWS if grows else 0
        added = self._native.mark_add(start, end, look, owner, order, paint, flags, ends)
        return Mark(self, *added)

    def clear_marks(self, owner: int = 0) -> None:
        """Removes the ones of an owner, as the errors before the new ones."""
        self._native.marks_clear(owner)

    @property
    def raw(self) -> int:
        """The `blk_document *`, for `blinky.raw`. It is good until this object is closed."""
        return self._native.raw()
