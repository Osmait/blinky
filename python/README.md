# Blinky for Python

The core of a code editor. It has the text, the cursors, undo, the colours of 95 languages, find and folds, and gives what is on the
screen, row by row. Your app paints it, in a window, a terminal or a web page.

```sh
pip install "blinky-editor @ git+https://github.com/Osmait/blinky#subdirectory=python"
```

It needs Python 3.11 or later, and a C compiler, `clang` or `gcc`. Nothing else is installed.

```python
from blinky import Document, Editor, Look, View

document = Document("def greet():\n    pass\n", "python")
editor = Editor(document)
view = View(editor, Look.cells(80, 24))
editor.type("# Hello\n")
for row in view.frame().rows:
    print(row.text)
```

[The guide](https://github.com/Osmait/blinky/blob/main/docs/guide/python.md) goes on from here.
