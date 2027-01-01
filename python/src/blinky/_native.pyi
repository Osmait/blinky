"""The extension in C. An app uses the classes of `blinky`, and not these."""

from collections.abc import Callable
from typing import Any, final

NO_LANGUAGE: int
__file__: str

def language_find(name: str, /) -> int: ...
def language_of_file(path: str, first_line: str, /) -> int: ...
def language_name(number: int, /) -> str: ...
def languages_count() -> int: ...
def memory_taken() -> int: ...
def memory_limit(bytes: int, /) -> None: ...

class Document:
    def __new__(cls, text: str | bytes, language: int, cursors: int, marks: int, lines: int, room: int, /) -> Document: ...
    def __getattr__(self, name: str) -> Callable[..., Any]: ...

class Snapshot:
    def __new__(cls, document: Document, /) -> Snapshot: ...
    def __getattr__(self, name: str) -> Callable[..., Any]: ...

class Editor:
    def __new__(cls, document: Document, /) -> Editor: ...
    def __getattr__(self, name: str) -> Callable[..., Any]: ...

class View:
    def __new__(cls, editor: Editor, look: tuple[object, ...], measure: Callable[[str, int], float] | None, /) -> View: ...
    def __getattr__(self, name: str) -> Callable[..., Any]: ...

@final
class Cursor(tuple[Any, ...]):
    """A cursor on the screen."""
    @property
    def row(self) -> int:
        """Its place in the rows of the frame."""
    @property
    def at(self) -> int:
        """Its place in the text of that row."""
    @property
    def is_main(self) -> bool: ...

@final
class Piece(tuple[Any, ...]):
    """Letters that are painted in one way."""
    @property
    def text(self) -> str: ...
    @property
    def start(self) -> int:
        """Where it starts in the text of its row."""
    @property
    def colour(self) -> str:
        """What it is, as `keyword.python`, or nothing. A theme looks for its longest start."""
    @property
    def looks(self) -> tuple[int, ...]:
        """The ones of the marks that change its letters."""
    @property
    def level(self) -> int | None:
        """How many pairs are around it, up to 5 and then again, if it is a bracket."""
    @property
    def is_alone(self) -> bool:
        """It is a bracket without its pair."""

@final
class RowMark(tuple[Any, ...]):
    """The part of a mark that is in a row."""
    @property
    def start(self) -> int: ...
    @property
    def end(self) -> int: ...
    @property
    def look(self) -> int:
        """The number of the app, or one of the `LOOK_...`."""
    @property
    def is_whole_line(self) -> bool: ...
    @property
    def starts(self) -> bool:
        """It starts in this row, and not in one before."""
    @property
    def ends(self) -> bool: ...

@final
class RowSelection(tuple[Any, ...]):
    """The part of a selection that is in a row."""
    @property
    def start(self) -> int: ...
    @property
    def end(self) -> int: ...
    @property
    def is_main(self) -> bool: ...
    @property
    def goes_on(self) -> bool:
        """It goes on in the next row, so the line break is selected too."""

@final
class Row(tuple[Any, ...]):
    """A row of the screen."""
    @property
    def text(self) -> str: ...
    @property
    def line(self) -> int:
        """The number of its line, from zero."""
    @property
    def is_first(self) -> bool:
        """It is the first row of its line: the one that shows the number."""
    @property
    def y(self) -> int:
        """Where it goes on the screen. The first one may start above it."""
    @property
    def height(self) -> int: ...
    @property
    def left(self) -> float:
        """The blanks before it, if its line goes on from the row before."""
    @property
    def width(self) -> float:
        """Where its text ends."""
    @property
    def pieces(self) -> tuple[Piece, ...]: ...
    @property
    def marks(self) -> tuple[RowMark, ...]:
        """What is painted behind its letters, the first one first."""
    @property
    def selections(self) -> tuple[RowSelection, ...]: ...
    @property
    def stamp(self) -> int:
        """Another number only if something that is painted in it changed."""

@final
class Frame(tuple[Any, ...]):
    """What is on the screen."""
    @property
    def rows(self) -> tuple[Row, ...]: ...
    @property
    def cursors(self) -> tuple[Cursor, ...]: ...
    @property
    def is_late(self) -> bool:
        """Some colours are not the right ones yet: the next frames go on."""
    @property
    def scroll_top(self) -> int: ...
    @property
    def scroll_left(self) -> int: ...
