"""The cursors, the commands, the folds and the find of a document."""

from collections.abc import Iterable, Sequence
from dataclasses import dataclass, replace
from typing import Any, NamedTuple

from . import _native
from ._document import Document, sorted_edits
from ._names import Close, Do, Fold, How, Indent, Paste, Setting, Surround
from ._text import Range

_FINDING_NEXT, _FINDING_PREVIOUS, _FINDING_GO = 1, 2, 3
_FINDING_REPLACE, _FINDING_REPLACE_ALL, _FINDING_SELECT_ALL = 4, 5, 6
_FOLDS = (None, False, True)


class Selection(NamedTuple):
    """From where it started to where its cursor is, which may be before. If both are one, it is empty."""

    anchor: int
    cursor: int

    @property
    def range(self) -> Range:
        return Range(min(self), max(self))

    @property
    def is_empty(self) -> bool:
        return self.anchor == self.cursor


@dataclass(frozen=True)
class Settings:
    """How an editor edits. `Editor.configure` changes some of them."""

    tab_size: int = 4
    tabs: bool = False
    """Indentation is tabs, and not blanks."""
    read_only: bool = False
    overtype: bool = False
    auto_indent: Indent = Indent.FULL
    close_brackets: Close = Close.BY_LANGUAGE
    close_quotes: Close = Close.BY_LANGUAGE
    close_comments: Close = Close.BY_LANGUAGE
    surround: Surround = Surround.BY_LANGUAGE
    multi_paste: Paste = Paste.SPREAD
    cursors_limit: int = 10_000
    others: Setting = Setting(0)
    """The rest of what is on or off."""


_FLAGS = {
    "tabs": Setting.TABS,
    "read_only": Setting.READ_ONLY,
    "overtype": Setting.OVERTYPE,
}


class Copied(NamedTuple):
    """What goes to the clipboard. `Editor.paste` takes the three."""

    text: str
    texts: tuple[str, ...]
    """The one of each selection, if there are several."""
    whole_line: bool
    """Nothing was selected, so it is the line of the cursor."""


class Editor:
    """Who writes in a document. A document may have several, with other cursors."""

    def __init__(self, document: Document) -> None:
        self._native = _native.Editor(document._native)
        self.document = document
        """Where it writes."""

    def __repr__(self) -> str:
        return f"<blinky.Editor of {self.document!r}>"

    # Commands ------------------------------------------------------------------------------------

    def run(
        self,
        command: Do,
        text: str = "",
        *,
        count: int = 0,
        place: int = 0,
        origin: int = 0,
        way: int = 0,
        select: bool = False,
        how: How = How(0),
        texts: Sequence[str] = (),
        visible: int = 0,
        aside: int = 0,
    ) -> bool:
        """Runs a command. `False` if there was nothing to do, as undo at the start.

        `count` is how many times it moves. `way` is a `Word`, a `Case` or a `Comment`, for the ones
        that ask. `select` is Shift, and `how` has the rest. `place` is where the mouse is, `origin`
        where it went down for `Do.DROP`, and `visible` and `aside` are the ones of a `Hit`.
        """
        if select:
            how |= How.SELECTING
        return self._native.run(
            command, how, way, count, place, origin, visible, aside, text, list(texts)
        )

    def type(self, text: str) -> bool:
        """What a person types. Enter is `"\\n"`, which indents, and a bracket brings the other one."""
        return self.run(Do.TYPE, text, how=How.KEYBOARD)

    def paste(self, text: str, texts: Sequence[str] = (), whole_line: bool = False) -> bool:
        """What comes from the clipboard: `paste(*copied)`, or only a text of another app."""
        how = How.KEYBOARD | (How.WHOLE_LINE_TEXT if whole_line else How(0))
        return self.run(Do.PASTE, text, how=how, texts=texts)

    def copied(self) -> Copied:
        """What is selected, or the line of the cursor if nothing is."""
        parts = self._native.copied()
        texts = [text + "\n" if is_line else text for text, is_line in parts]
        whole_line = len(parts) == 1 and bool(parts[0][1])
        return Copied("\n".join(texts), tuple(texts) if len(texts) > 1 else (), whole_line)

    def cut(self) -> Copied:
        """The same, and takes it away."""
        copied = self.copied()
        self.run(Do.CUT)
        return copied

    def compose(self, text: str, *, before: int = 0, after: int = 0, moved: int = 0) -> bool:
        """What an input method writes, between `Do.COMPOSE_START` and `Do.COMPOSE_END`.

        It goes in place of what is `before` and `after` each cursor, and the cursor ends `moved` from
        its end. The three are units of UTF-16, as input methods say them.
        """
        return self._native.compose(Do.COMPOSE, text, before, after, moved)

    def edit_all(self, edits: Iterable[tuple[int, int, str]]) -> bool:
        """Changes of the app, as a rename, with the places of before all of them.

        They are one step of undo, and the cursors go with their text. `False` also if the editor is
        read-only: `Document.edit_all` is for that.
        """
        return self._native.edit(sorted_edits(edits))

    def undo(self) -> bool:
        """`False` if there is nothing to undo."""
        return self.run(Do.UNDO)

    def redo(self) -> bool:
        return self.run(Do.REDO)

    # Cursors -------------------------------------------------------------------------------------

    @property
    def selections(self) -> list[Selection]:
        """The main one is the first."""
        return [Selection(*selection) for selection in self._native.selections()]

    @property
    def selection(self) -> Selection:
        """The main one."""
        return Selection(*self._native.selections()[0])

    def select(self, *selections: int | tuple[int, int]) -> None:
        """Puts the cursors: a place, or from an anchor to a cursor, for each one. The first is the main."""
        if not selections:
            raise ValueError("an editor has one cursor at least")
        self._native.select([(one, one) if isinstance(one, int) else tuple(one) for one in selections])

    def word_at(self, place: int) -> Range | None:
        """The word that touches a place, or `None`."""
        word = self._native.word(place)
        return None if word is None else Range(*word)

    # Settings ------------------------------------------------------------------------------------

    @property
    def settings(self) -> Settings:
        """The ones of its text at the start: if it has tabs, they are tabs."""
        flags, tab_size, indent, brackets, quotes, comments, surround, paste, cursors = (
            self._native.settings()
        )
        named = {name: bool(flags & flag) for name, flag in _FLAGS.items()}
        others = Setting(flags)
        for flag in _FLAGS.values():
            others &= ~flag
        return Settings(
            tab_size,
            auto_indent=Indent(indent),
            close_brackets=Close(brackets),
            close_quotes=Close(quotes),
            close_comments=Close(comments),
            surround=Surround(surround),
            multi_paste=Paste(paste),
            cursors_limit=cursors,
            others=others,
            **named,
        )

    @settings.setter
    def settings(self, settings: Settings) -> None:
        flags = settings.others
        for name, flag in _FLAGS.items():
            if getattr(settings, name):
                flags |= flag
        self._native.settings_set(
            flags,
            settings.tab_size,
            settings.auto_indent,
            settings.close_brackets,
            settings.close_quotes,
            settings.close_comments,
            settings.surround,
            settings.multi_paste,
            settings.cursors_limit,
        )

    def configure(self, **changes: Any) -> None:
        """Changes some settings: `editor.configure(tab_size=2, read_only=True)`."""
        self.settings = replace(self.settings, **changes)

    def focus(self, has_focus: bool) -> None:
        """If a person writes here. It has the focus at the start."""
        self._native.focus(has_focus)

    def rest(self) -> bool:
        """Some milliseconds of what is left for when nobody types, as colours that are far away.

        `True` when there is nothing left. After it, there may be something new to paint.
        """
        return self._native.rest()

    # Folds ---------------------------------------------------------------------------------------

    def fold_at(self, line: int) -> bool | None:
        """`True` if the fold that starts there is closed, `False` if it is open, `None` if none does.

        They are looked for in `rest`, so before it there is none.
        """
        return _FOLDS[self._native.fold_at(line)]

    def fold(self, command: Fold, line: int | None = None) -> bool:
        """A command of folds, where the cursors are, or only for the one that starts in a line."""
        return self._native.fold(command, line)

    def toggle_fold(self, line: int) -> bool:
        return self.fold(Fold.TOGGLE, line)

    def fold_all(self) -> bool:
        return self.fold(Fold.FOLD_ALL)

    def unfold_all(self) -> bool:
        return self.fold(Fold.UNFOLD_ALL)

    # Find ----------------------------------------------------------------------------------------

    def find(
        self,
        text: str,
        replacement: str = "",
        *,
        regex: bool = False,
        whole_words: bool = False,
        match_case: bool = False,
        keep_case: bool = False,
        loop: bool = True,
    ) -> "Find":
        """The box of find of a person. A second call changes what the first one searches.

        `regex` is an expression of JavaScript. `keep_case` writes the replacement with the case of
        what was there. `loop` goes to the first one after the last one.
        """
        flags = regex | whole_words << 1 | match_case << 2 | keep_case << 3 | loop << 4
        self._native.find(flags, text, replacement)
        return Find(self)

    # Its end -------------------------------------------------------------------------------------

    @property
    def is_closed(self) -> bool:
        return self._native.is_closed()

    def close(self) -> None:
        """`Busy` if it has a view that is not closed."""
        self._native.close()

    def __enter__(self) -> "Editor":
        return self

    def __exit__(self, *_error: object) -> None:
        self.close()

    @property
    def raw(self) -> int:
        """The `blk_editor *`, for `blinky.raw`. It is good until this object is closed."""
        return self._native.raw()


class Find:
    """What an editor searches now. It follows the text: after a change there are other matches.

    The view paints them as marks, with `LOOK_FOUND` and `LOOK_FOUND_CURRENT`.
    """

    def __init__(self, editor: Editor) -> None:
        self._editor = editor

    def _state(self) -> tuple[int, int, int, int]:
        return self._editor._native.find_state() or (0, 0, 0, 0)

    def __len__(self) -> int:
        """How many there are."""
        return self._state()[0]

    def __bool__(self) -> bool:
        return True

    @property
    def at(self) -> int | None:
        """Which one is selected, from zero, or `None`."""
        at = self._state()[1]
        return at - 1 if at > 0 else None

    @property
    def is_valid(self) -> bool:
        """`False` if it is not an expression, or not all of it yet."""
        return self._state()[3] == 0

    @property
    def matches(self) -> list[Range]:
        """Where they are. If there are more than 19,999, the first ones."""
        return [Range(*match) for match in self._editor._native.find_matches()]

    def _do(self, command: int, index: int = 0) -> bool:
        return self._editor._native.find_do(command, index)

    def next(self) -> bool:
        """Selects the next one."""
        return self._do(_FINDING_NEXT)

    def previous(self) -> bool:
        return self._do(_FINDING_PREVIOUS)

    def go(self, index: int) -> bool:
        """Selects one by its number, from zero."""
        return self._do(_FINDING_GO, index)

    def replace(self) -> bool:
        """Replaces the one that is selected, and goes to the next one. If none is, it only goes."""
        return self._do(_FINDING_REPLACE)

    def replace_all(self) -> bool:
        """Replaces all, in one step of undo."""
        return self._do(_FINDING_REPLACE_ALL)

    def select_all(self) -> bool:
        """A cursor in each one."""
        return self._do(_FINDING_SELECT_ALL)

    def close(self) -> None:
        """Nothing is searched any more, by nobody that has it."""
        self._editor._native.find_end()

    def __enter__(self) -> "Find":
        return self

    def __exit__(self, *_error: object) -> None:
        self.close()
