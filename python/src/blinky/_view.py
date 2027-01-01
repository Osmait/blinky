"""The rows of an editor that are on the screen."""

from collections.abc import Callable
from dataclasses import dataclass, replace
from typing import NamedTuple

from . import _native
from ._editor import Editor
from ._names import Reveal, ViewFlag, WrapIndent
from ._native import Frame, Row

LOOK_BRACKET_MATCH = 0xFFFFFF00
"""The two brackets of the cursor, in `RowMark.look`."""
LOOK_FOUND = 0xFFFFFF08
"""What `Editor.find` found."""
LOOK_FOUND_CURRENT = 0xFFFFFF09
"""The one of them that is selected."""

Measure = Callable[[str, int], float]
"""The width in pixels of a letter, which may have several code points, with the font of a mark."""


@dataclass(frozen=True)
class Look:
    """How large the screen and the letters are. `Look.cells` and `Look.pixels` make one."""

    width: int
    height: int
    row_height: int = 1
    letter_width: float = 0
    """Zero is a terminal: a letter takes one cell, or two if it is wide."""
    wrap: bool | int = False
    """`True` wraps at the width of the screen, and a number at that column if it comes before. A
    terminal keeps its last column for the cursor."""
    wrap_indent: WrapIndent = WrapIndent.SAME
    rows_around: int = 0
    """How many stay between the cursor and the ends of the screen."""
    flags: ViewFlag = ViewFlag.PAST_LAST_LINE

    def __post_init__(self) -> None:
        sizes = {"width": self.width, "height": self.height, "row_height": self.row_height}
        if self.wrap is not False:
            sizes["wrap"] = self.wrap
        for name, size in sizes.items():
            if not 0 < size < 65_536:
                raise ValueError(f"{name} is from 1 to 65,535, and not {size}")

    @classmethod
    def cells(cls, columns: int, rows: int, **others: object) -> "Look":
        """A terminal: all is counted in cells."""
        return cls(columns, rows, **others)  # type: ignore[arg-type]

    @classmethod
    def pixels(
        cls, width: int, height: int, row_height: int, letter_width: float, **others: object
    ) -> "Look":
        """A window. `letter_width` is the one of a letter of a font where all have the same one."""
        if not letter_width > 0:
            raise ValueError("a letter has some width")
        return cls(width, height, row_height, letter_width, **others)  # type: ignore[arg-type]

    def _tuple(self) -> tuple[object, ...]:
        column = 0 if isinstance(self.wrap, bool) else self.wrap
        return (
            self.width, self.height, self.row_height, self.letter_width, self.wrap is not False, column,
            self.wrap_indent, self.rows_around, self.flags,
        )  # fmt: skip


class Hit(NamedTuple):
    """What is under the mouse. `Editor.run` takes `place`, `visible` and `aside`."""

    place: int
    line: int
    visible: int
    """The column on the screen, which may be after the end of the line."""
    aside: int
    is_past_row: bool
    """After the last letter of its row."""
    is_past_end: bool
    """Under the last line."""


class Spot(NamedTuple):
    """Where a place is: from the left of the text, and from the top of the screen."""

    left: float
    y: int
    height: int


class Extent(NamedTuple):
    """How large everything is, for the bars."""

    scroll_top: int
    scroll_left: int
    height: int
    width: int
    rows: int
    page: int
    rows_seen: int


class Letter(NamedTuple):
    """One letter of a row, as a person sees it, and where it goes."""

    text: str
    left: float
    right: float


class View:
    """What is seen of an editor. Each editor has one.

    `measure` is for a font where letters have several widths: it is called once for each letter,
    until `font_changed`.
    """

    def __init__(self, editor: Editor, look: Look, measure: Measure | None = None) -> None:
        if measure is not None and look.letter_width == 0:
            raise ValueError("a terminal does not measure: its letters have cells")
        flags = look.flags | (ViewFlag.MEASURES_LETTERS if measure is not None else ViewFlag(0))
        self._look = replace(look, flags=flags)
        self._is_measured = measure is not None
        self._native = _native.View(editor._native, self._look._tuple(), measure)
        self.editor = editor
        """The one that it shows."""

    def __repr__(self) -> str:
        return f"<blinky.View of {self.editor!r}>"

    def frame(self) -> Frame:
        """What has to be painted now. It is a copy, so it is good for ever."""
        return self._native.frame()

    @property
    def look(self) -> Look:
        return self._look

    @look.setter
    def look(self, look: Look) -> None:
        if self._is_measured:
            look = replace(look, flags=look.flags | ViewFlag.MEASURES_LETTERS)
        if (look.letter_width == 0) != (self._look.letter_width == 0):
            raise ValueError("a view of cells does not become one of pixels: make another one")
        self._native.look_set(look._tuple())
        self._look = look

    def font_changed(self) -> None:
        """Forgets every width that `measure` gave."""
        self._native.font_changed()

    # Moving --------------------------------------------------------------------------------------

    @property
    def extent(self) -> Extent:
        return Extent(*self._native.info())

    def scroll_to(self, top: int, left: int = 0) -> None:
        """Pixels, or rows and columns of a terminal. More than there is goes to the end."""
        self._native.scroll(max(top, 0), max(left, 0))

    def scroll_by(self, down: int, right: int = 0) -> None:
        extent = self.extent
        self.scroll_to(extent.scroll_top + down, extent.scroll_left + right)

    def reveal(self, start: int, end: int | None = None, where: Reveal = Reveal.NEAREST) -> None:
        """Moves until a place, or a part of the text, is seen."""
        self._native.reveal(start, start if end is None else end, where)

    # Places --------------------------------------------------------------------------------------

    def hit(self, x: int, y: int) -> Hit:
        """What is at a point of the screen. Outside of it, the nearest."""
        place, line, visible, aside, is_past_row, is_past_end = self._native.hit(x, y)
        return Hit(place, line, visible, aside, bool(is_past_row), bool(is_past_end))

    def spot(self, place: int) -> Spot:
        """Where a place of the text is, as for a list next to the cursor. It may be out of the screen."""
        left, top, height = self._native.box(place)
        return Spot(left, top - self.extent.scroll_top, height)

    def letters(self, row: Row) -> list[Letter]:
        """Where each letter of a row goes. `Stale` if the row is not on the screen now."""
        return [Letter(*letter) for letter in self._native.letters(row.stamp, row.text)]

    def left_of(self, row: Row, at: int) -> float:
        """Where a place of the text of a row is, as `Cursor.at`. `Stale` as `letters`."""
        return self._native.left_of(row.stamp, row.text, at)

    # Its end -------------------------------------------------------------------------------------

    @property
    def is_closed(self) -> bool:
        return self._native.is_closed()

    def close(self) -> None:
        self._native.close()

    def __enter__(self) -> "View":
        return self

    def __exit__(self, *_error: object) -> None:
        self.close()

    @property
    def raw(self) -> int:
        """The `blk_view *`, for `blinky.raw`. It is good until this object is closed."""
        return self._native.raw()
