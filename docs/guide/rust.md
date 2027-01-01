# In Rust

From nothing to an editor in an app of Rust. It needs a compiler of C, `clang` or `gcc`, and cargo. Nothing else is installed: the
crate compiles the library by itself.

```sh
cargo new editor
cd editor
```

In `Cargo.toml`, a language is a feature, and `all-languages` is all of them:

```toml
[dependencies]
blinky = { git = "https://github.com/Osmait/blinky", features = ["lang-rust"] }
```

This is the whole of `src/main.rs`. It opens a text, types in it, draws it and saves it:

```rust
use blinky::{Command, Do, Document, Editor, Language, Look, View};

fn main() -> blinky::Result<()> {
    let text = "fn main() {\n    greet();\n}\n"; // Or the bytes of a file.
    let language = Language::of_file("main.rs", text).unwrap_or_default();
    let document = Document::open(text, language)?;
    let mut editor = Editor::new(&document)?;
    let mut view = View::new(&editor, Look::cells(40, 5))?; // Columns and rows.

    // What a person does: each key is a command, or a text that is typed.
    editor.run(Do::Down)?;
    editor.run(Do::LineEnd)?;
    editor.type_text("\nif ready {")?; // Enter indents, and the bracket brings the other one.
    editor.type_text("\nstart();")?;
    editor.run(Command::new(Do::Up).selecting())?; // With Shift.

    // What goes on the screen, row by row.
    let frame = view.frame()?;
    for row in frame.rows() {
        print!("{:2} ", row.line() + 1);
        for piece in row.pieces() {
            match piece.colour {
                "keyword.rust" => print!("*{}*", piece.text),
                _ => print!("{}", piece.text),
            }
        }
        println!();
    }
    for cursor in frame.cursors() {
        println!("a cursor at {}, {}", cursor.row.line() + 1, cursor.row.left_of(cursor.byte)? + 1);
    }

    // What goes in the file, with the line endings that it had.
    let file = document.to_bytes()?;
    println!("{} bytes", file.len());
    Ok(())
}
```

`cargo run` compiles it, the first time in less than a minute, and it prints:

```output
 1 *fn* main() {
 2     greet();
 3     *if* ready {
 4         start();
 5     }
a cursor at 3, 15
65 bytes
```

## A whole editor

`rust/blinky/examples/terminal.rs` is one for a terminal, with the keys, the mouse and the colours, in one file and without other
crates. In a copy of the repository:

```sh
cd rust
cargo run --release --example terminal --features all-languages -- ../README.md
```

What may lose a text is in three places of it, for who starts from there. `save` writes another file beside the old one and then changes
its name, so a disk without room leaves the file as it was. `Keys` cuts in keys what the terminal sends, as a read may end inside of a
letter. `App::press` says each error and goes on, and asks before it leaves with something that is not saved.

An app that paints pixels takes `Look::pixels`, and `View::measured` if its font has letters of several widths. It draws a frame when
something changed, and calls `rest` of the editor when it has nothing to do, until it answers `true`: colours of far lines, folds, and
how high the text is.

## What the compiler looks after

- A `Frame` borrows its view, so there is one at a time. The text may change while it is there.
- An editor keeps its document alive, and a view its editor: they are dropped in any order. `Document::close` gives the memory back at that
  moment, or the document again, if something still uses it.
- A `Snapshot` goes to another thread, to save or to search there. The rest stays in the one where it was made.
- `false` is that there was nothing to do, as undo at the start. An `Error` is a limit, or a place that is not one.

## What it has

| It is safe | Where |
| --- | --- |
| Opening, reading, changing, undo, searching, saving, places and positions of LSP, what changed, marks | `Document` |
| Every command of the editor, selections, copying, folds, settings, several editors of one document | `Editor`, `Do` |
| Rows, colours, brackets, selections, marks, cursors, wrapping, scroll, the mouse, any font | `View`, `Frame` |
| The text in another thread | `Snapshot` |

The rest is raw, in `blinky::sys`, with the names and the comments of `blinky.h`: the box to find, proposals, snippets, hints, zones,
the ruler, text from right to left, comparing two texts, and the modules, each one with its feature: `vim`, `lsp`, `together` and `large`.
`as_ptr` of each type gives the pointer that those functions take, in an `unsafe` block. What each one asks for is in its comment.
tree-sitter is only in the build of CMake.
