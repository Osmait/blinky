"""What a document and a snapshot read in the same way."""

from typing import Any, NamedTuple

from ._names import Encoding

_IGNORES_CASE = 1
_WHOLE_WORDS = 2


class Range(NamedTuple):
    """From a place to another one, which is out of it. `text[start:end]` is what it has."""

    start: int
    end: int


class Position(NamedTuple):
    """A line and a column, from zero."""

    line: int
    column: int


class Text:
    """A text to read.

    A place counts what `str` counts, so it is the index of `text`. One that is not in the text is a
    `ValueError`, also if it is negative: here it does not count from the end.
    """

    _native: Any

    @property
    def text(self) -> str:
        """All of it, with `\\n` in each line break."""
        return self._native.read(0, len(self))

    def text_in(self, start: int, end: int) -> str:
        """The same as `text[start:end]`, without a copy of the rest."""
        return self._native.read(start, end)

    def __len__(self) -> int:
        return self._native.size()[0]

    def __bool__(self) -> bool:
        """An empty one is something too."""
        return True

    @property
    def lines(self) -> int:
        """How many there are. An empty text has one."""
        return self._native.size()[1]

    def line(self, line: int) -> str:
        """The text of a line, from zero and without its line break."""
        return self._native.read(*self._native.line(line))

    def line_range(self, line: int) -> Range:
        """Where a line is, without its line break."""
        return Range(*self._native.line(line))

    def position(self, place: int, encoding: Encoding = Encoding.UTF32) -> Position:
        """Where a place is. A language server counts with `Encoding.UTF16`."""
        return Position(*self._native.position(place, encoding))

    def place(self, line: int, column: int, encoding: Encoding = Encoding.UTF32) -> int:
        """The place of a line and a column. A column after the end of its line is a `ValueError`."""
        return self._native.place(line, column, encoding)

    def byte_of(self, place: int) -> int:
        """How many bytes of UTF-8 are before a place."""
        return self._native.byte_of(place)

    def place_of_byte(self, byte: int) -> int:
        """The place after so many bytes. One in the middle of a letter is a `ValueError`."""
        return self._native.place_of_byte(byte)

    def search(
        self, pattern: str, *, ignore_case: bool = False, whole_words: bool = False
    ) -> list[Range]:
        """Where a text is, all the times. `Editor.find` is for a person, and has expressions."""
        flags = _IGNORES_CASE * ignore_case | _WHOLE_WORDS * whole_words
        return [Range(*match) for match in self._native.search(pattern, flags)]

    def to_bytes(self) -> bytes:
        """What goes in the file: with the line breaks, and the mark at the start, that it had."""
        return self._native.save()

    # Its end -------------------------------------------------------------------------------------

    @property
    def is_closed(self) -> bool:
        return self._native.is_closed()

    def __enter__(self):
        return self

    def __exit__(self, *_error: object) -> None:
        self.close()

    def close(self) -> None:
        self._native.close()
