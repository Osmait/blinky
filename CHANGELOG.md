# Changes

Versions 0.x may break the API. Each one says how to move to it.

## 0.3: editing

Everything new is under `BLK_UNSTABLE`: define it before `blinky.h` to use it. It may change until 1.0.

- `blk_editor`: up to 10,000 cursors over a document, with the behaviour of Monaco. One call, `blk_editor_do`, has all
  of its commands: moving and selecting, by letters, words, lines and columns; typing with brackets and quotes that
  close, and indentation; deleting, copying and pasting; lines, comments and cases; and undo, which gives the cursors
  back.
- `blk_editor_snippet`: the templates of VS Code, with places, choices, variables and transforms.
- `blk_editor_link`: ranges that change together, as the two names of an HTML tag.
- `blk_document_colours`: the colours that commands read. A command that needs a line without colours answers
  `BLK_NEEDS_TOKENS`: the app colours more lines and does it again.
- `examples/terminal.c`: an editor for the terminal in one file.

Nothing of 0.2 changed.

## 0.2: rules and Monarch

- `blk_languages`: the languages of an app, made once from their grammars and shared by every document and thread.
- `blk_lexer`: the colours of code, line by line, the same as Monaco gives, and the language of a file by its name or
  its first line.
- `blinky_grammars.h`: the 89 languages of monaco-editor 0.57.0, plus JSON, Zig, TOML, Make, CMake and plain text.
  `blk_grammars_all` gives all of them. `build.zig` has them in the module `blinky_grammars`.

Nothing of 0.1 changed.

## 0.1: text

The document: its text with undo, snapshots, positions, anchors, literal search and saving.
