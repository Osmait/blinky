# blinky

The core of a code editor that behaves like Monaco, the one of VS Code, for an app in Rust: cursors, undo, colours of
95 languages, folds, lines that wrap. It draws nothing and reads no keys, so it goes in a terminal, in a window or in a game.

```toml
[dependencies]
blinky = { git = "https://github.com/Osmait/blinky", features = ["lang-rust"] }
```

```rust
use blinky::{Document, Editor, Language, Look, View};

let document = Document::open("fn main() {}\n", Language::find("rust").unwrap_or_default())?;
let mut editor = Editor::new(&document)?;
let mut view = View::new(&editor, Look::cells(80, 24))?;

editor.type_text("// Hello\n")?;
for row in view.frame()?.rows() {
    for piece in row.pieces() {
        print!("{}[{}]", piece.text, piece.colour);
    }
    println!();
}
# Ok::<(), blinky::Error>(())
```

It needs a compiler of C, `clang` or `gcc`, and no other crate when it runs. A language is a feature, `lang-` and its name, and
`all-languages` is all of them; without any, it has the text and no colours. The modules in C of the same names are `vim`, `lsp`,
`together` and `large`, for now with their raw functions only, in `blinky::sys`.

`cargo run --release --example terminal --features all-languages -- FILE` is a small editor.

The [guide](https://github.com/Osmait/blinky/blob/main/docs/guide/rust.md) goes from nothing to a program. The license is MIT, and
`THIRD_PARTY_NOTICES.md` says what an app that carries it has to say.
