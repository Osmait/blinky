"""Types, undoes, and prints what is on the screen with its colours. It needs `blinky`: docs/guide/python.md."""

from blinky import Do, Document, Editor, Frame, Look, View

# A theme says some starts of the names, as `keyword`, and the longest one is the good one.
THEME = {"keyword": 35, "identifier": 39, "string": 32, "number": 33, "comment": 90, "delimiter": 36}


def paint(frame: Frame) -> None:
    for row in frame.rows:
        print(f"\x1b[90m{row.line + 1:3}\x1b[0m ", end="")
        for piece in row.pieces:
            starts = [start for start in THEME if piece.colour.startswith(start)]
            print(f"\x1b[{THEME[max(starts, key=len)] if starts else 39}m{piece.text}", end="")
        print("\x1b[0m")
    for cursor in frame.cursors:
        print(f"a cursor in row {cursor.row + 1}, after {cursor.at} letters\n")


def main() -> None:
    document = Document("def greet(name):\n    print(name)\n", path="greet.py")
    editor = Editor(document)
    view = View(editor, Look.cells(60, 10))

    # Each key is a command, or a text that is typed.
    editor.run(Do.DOWN)
    editor.run(Do.END)
    editor.type('\nif name == "Zoë 🎈":')
    editor.type("\nreturn len(name)  # Enter indents")
    paint(view.frame())

    while editor.undo():
        pass
    paint(view.frame())


if __name__ == "__main__":
    main()
