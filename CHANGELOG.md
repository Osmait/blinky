# Changes

Versions 0.x may break the API. Each one says how to move to it.

## 0.2: rules and Monarch

- `blk_languages`: the languages of an app, made once from their grammars and shared by every document and thread.
- `blk_lexer`: the colours of code, line by line, the same as Monaco gives, and the language of a file by its name or
  its first line.
- `blinky_grammars.h`: the 89 languages of monaco-editor 0.57.0, plus JSON, Zig, TOML, Make, CMake and plain text.
  `blk_grammars_all` gives all of them. `build.zig` has them in the module `blinky_grammars`.

Nothing of 0.1 changed.

## 0.1: text

The document: its text with undo, snapshots, positions, anchors, literal search and saving.
