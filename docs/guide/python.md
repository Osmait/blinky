# In Python

From nothing to an editor in an app of Python. It needs Python 3.11 or later with its headers, and a compiler of C, `gcc` or `clang`: the
package compiles the library by itself, and asks for nothing else.

```sh
python3 -m venv editor
editor/bin/pip install "blinky-editor @ git+https://github.com/Osmait/blinky#subdirectory=python"
```

It takes a minute, once. With `uv` it is `uv add "blinky-editor @ git+https://github.com/Osmait/blinky#subdirectory=python"`. In Debian and
Ubuntu the headers are `python3-dev`, and in Fedora `python3-devel`.

This is the whole of `app.py`. It opens a text, types in it, draws it and saves it:

```python
from blinky import Do, Document, Editor, Look, View

text = "def greet():\n    print('hi')\n"  # Or the bytes of a file.
document = Document(text, path="greet.py")  # The name says the language. Nobody opens it.
editor = Editor(document)
view = View(editor, Look.cells(40, 5))  # Columns and rows.

# What a person does: each key is a command, or a text that is typed.
editor.run(Do.DOWN)
editor.run(Do.END)
editor.type("\nif ready(")  # Enter indents, and the bracket brings the other one.
editor.run(Do.LEFT, count=5, select=True)  # With Shift.

# What goes on the screen, row by row.
frame = view.frame()
for row in frame.rows:
    print(f"{row.line + 1:2} ", end="")
    for piece in row.pieces:
        is_keyword = piece.colour.startswith("keyword")
        print(f"*{piece.text}*" if is_keyword else piece.text, end="")
    print()
for cursor in frame.cursors:
    row = frame.rows[cursor.row]
    print(f"a cursor at {row.line + 1}, {view.left_of(row, cursor.at) + 1}")

# What goes in the file, with the line endings that it had.
print(len(document.to_bytes()), "bytes")
```

`editor/bin/python app.py` prints:

```output
 1 *def* greet():
 2     *print*('hi')
 3     *if* ready()
 4 
a cursor at 3, 9
44 bytes
```

## A whole editor

[`examples/python/terminal.py`](../../examples/python/terminal.py) is one for a terminal, in a hundred lines: the keys, the clipboard, the
colours and the selections. It only needs `curses`, which comes with Python. In a copy of the repository:

```sh
editor/bin/python examples/python/terminal.py README.md
```

An app with a window takes `Look.pixels(width, height, row_height, letter_width)`. If the letters of its font have several widths, it also gives
`View` a function that measures one, which is called once for each letter. It draws a frame when something changed, and when it has nothing
to do it calls `editor.rest()` until that is `True`: far colours, the pairs of brackets, folds, and how high the text is.

```python
measured = View(Editor(Document("wide 漢")), Look.pixels(600, 400, 20, 8), lambda letter, font: 16 if letter == "漢" else 8)
row = measured.frame().rows[0]
print([letter.left for letter in measured.letters(row)], row.width)
```

## Places

**A place counts what `str` counts**, so it is an index of `document.text`. What the text has does not matter:

```python
from blinky import Encoding

notes = Document("Zoë 🎈 flies\n")
at = notes.text.index("flies")
notes.edit(at, at + 5, "lands")
print(notes.text_in(at, at + 5), at)

# Others count in another way, and they say it: a language server counts UTF-16, and a file bytes.
print(notes.position(at, Encoding.UTF16), notes.byte_of(at))
```

A place that is not one is a `ValueError`: after the end, negative, or a byte in the middle of a letter. A file with `\r\n` has `\n` in its
`text`, as one that `open` reads, and `to_bytes` writes them back.

## What an app cannot do wrong

- **A frame is a copy**, made of tuples. It is good after any change, and for ever. Asking a view about a row that is not on its screen any
  more is `Stale`.
- **Nobody has to keep anything alive**: a view keeps its editor, and an editor its document. `close`, or `with`, gives the memory back at
  that moment. After it, everything is `Closed`. Before its editors and snapshots are closed, a document is `Busy`.
- **A document is of the thread that opened it**, with its editors and views, or it is `WrongThread`. `document.adopt()` takes it to another
  one. To save or to search somewhere else, a `Snapshot` is for any thread:

```python
from threading import Thread

with notes.snapshot() as snapshot:
    saving = Thread(target=lambda: print(snapshot.to_bytes()))
    saving.start()
    notes.edit(0, 3, "Ana")  # It goes on.
    saving.join()
```

- **`False` is that there was nothing to do**, as undo at the start. What fails is an exception, and nothing changed.

Close what you open many times: what is only forgotten goes when Python collects it, and a document has at most 32 objects at once.

<!-- output
[0.0, 8.0, 16.0, 24.0, 32.0, 40.0] 56.0
lands 6
Position(line=0, column=7) 10
b'Zo\xc3\xab \xf0\x9f\x8e\x88 lands\n'
-->

## What it has

| It is comfortable | Where |
| --- | --- |
| Opening, reading, changing, undo, searching, saving, places, what changed, marks | `Document` |
| Every command, selections, the clipboard, input methods, folds, find and replace, settings | `Editor`, `Do`, `Find` |
| Rows, colours, brackets, selections, marks, cursors, wrapping, scroll, the mouse, any font | `View`, `Frame` |
| The text in another thread | `Snapshot` |

The rest is raw, in `blinky.raw`, with the names of `blinky.h` and `ctypes`: proposals, snippets, hints, zones, the ruler, text from right to
left, comparing two texts, and the modules for Vim, language servers, several people and large files. `raw` of each object is the pointer that
they take. There a mistake is as in C.

```python
from blinky import raw

print(raw.blk_text_end(raw.blk_document_text(notes.raw)).byte)
```

<!-- output
15
-->

`BLINKY_LANGUAGES=python,json` and `BLINKY_MODULES=vim`, in the environment of `pip`, put only those in the package, which is smaller.
