"""An editor for a terminal: `python examples/python/terminal.py FILE`. It needs `blinky`: docs/guide/python.md.

Ctrl-S saves, Ctrl-Q leaves, and the rest are the usual keys: Ctrl-Z, Ctrl-Y, Ctrl-X, Ctrl-C, Ctrl-V, and Shift to select.
"""

import curses
import sys
from pathlib import Path

from blinky import Copied, Do, Document, Editor, Look, View

COLOURS = {"keyword": 5, "string": 2, "number": 3, "comment": 8, "delimiter": 6, "type": 4}
KEYS = {
    curses.KEY_LEFT: (Do.LEFT, False),
    curses.KEY_RIGHT: (Do.RIGHT, False),
    curses.KEY_UP: (Do.UP, False),
    curses.KEY_DOWN: (Do.DOWN, False),
    curses.KEY_HOME: (Do.HOME, False),
    curses.KEY_END: (Do.END, False),
    curses.KEY_SLEFT: (Do.LEFT, True),
    curses.KEY_SRIGHT: (Do.RIGHT, True),
    curses.KEY_SR: (Do.UP, True),
    curses.KEY_SF: (Do.DOWN, True),
    curses.KEY_BACKSPACE: (Do.DELETE_LEFT, False),
    curses.KEY_DC: (Do.DELETE_RIGHT, False),
    "\x7f": (Do.DELETE_LEFT, False),
    "\t": (Do.TAB, False),
    "\x01": (Do.SELECT_ALL, False),
    "\x1a": (Do.UNDO, False),
    "\x19": (Do.REDO, False),
}


def paint(screen: curses.window, view: View) -> None:
    frame = view.frame()
    screen.erase()
    for row in frame.rows:
        selected = [range(one.start, one.end + one.goes_on) for one in row.selections]
        letters = view.letters(row)
        colours = [piece.colour.split(".")[0] for piece in row.pieces for _ in piece.text]
        at = 0
        for letter in letters:
            left = int(letter.left) - frame.scroll_left
            style = curses.color_pair(COLOURS.get(colours[at], 0) + 1)
            if any(at in one for one in selected):
                style |= curses.A_REVERSE
            text = letter.text if letter.text.isprintable() else " " * int(letter.right - letter.left)
            if 0 <= left < view.look.width:
                try:
                    screen.addstr(row.y, left, text, style)
                except curses.error:
                    pass  # The last cell of the screen.
            at += len(letter.text)
    for cursor in frame.cursors:
        row = frame.rows[cursor.row]
        screen.move(row.y, int(view.left_of(row, cursor.at)) - frame.scroll_left)
    screen.refresh()


def edit(screen: curses.window, path: Path) -> None:
    curses.raw()
    curses.use_default_colors()
    for colour in range(16 if curses.COLORS >= 16 else 8):
        curses.init_pair(colour + 1, colour or -1, -1)
    document = Document(path.read_bytes() if path.exists() else b"", path=path)
    editor = Editor(document)
    height, width = screen.getmaxyx()
    view = View(editor, Look.cells(width, height))
    copied = Copied("", (), False)
    while True:
        paint(screen, view)
        screen.timeout(0 if not editor.rest() else -1)  # What is far away, while nobody types.
        try:
            key = screen.get_wch()
        except curses.error:
            continue
        if key == "\x11":
            return
        if key == "\x13":
            path.write_bytes(document.to_bytes())
        elif key == "\x03":
            copied = editor.copied()
        elif key == "\x18":
            copied = editor.cut()
        elif key == "\x16":
            editor.paste(*copied)
        elif key == curses.KEY_RESIZE:
            height, width = screen.getmaxyx()
            view.look = Look.cells(width, height)
        elif key in KEYS:
            command, select = KEYS[key]
            editor.run(command, select=select)
        elif isinstance(key, str) and (key.isprintable() or key in "\r\n"):
            editor.type("\n" if key == "\r" else key)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: terminal.py FILE")
    curses.wrapper(edit, Path(sys.argv[1]))
