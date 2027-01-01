# Architecture

Section 4 of `PLAN.md` has the decisions and their reasons. This page is what is needed every day.

## Layers

From the bottom to the top. A file includes its own layer and the ones before it, always with the name of the
layer, as in `#include "base/arena.h"`. `tidy` checks it (`layer_include`), and a new folder in `src/` must enter
the list in `tools/tidy/rules.c` (`unknown_layer`).

| Layer | What it knows |
| --- | --- |
| `base` | Memory, trees, Unicode, assertions, and the versions of the structs of an app |
| `text` | Piece tree, snapshots, positions, undo, anchors, marks |
| `rules` | Regex, Monarch, and what each language says about pairs, comments and indentation |
| `edit` | Cursors, typing, commands, snippets |
| `language` | Tokens of the file, brackets, folds, guides |
| `view` | Projection, decorations, rows, scroll |
| `features` | Find, completion, diff, hints, outline |

When a lower layer needs something from a higher one, it defines an interface and the higher one fills it. `edit`
does that with the projection and the tokens (D15).

## Beside the core

`modules/` has what an app may leave out, each one a library with its own header in `include/`. A module uses
`blinky.h` as an app does. Of the core it includes only what the list `modules_includes` of `tools/tidy/rules.c` says,
and `tidy` refuses the rest (`layer_include`): `base` for all of them, and for `treesitter` also the engine of patterns
and `api/convert.h`, which gives it a text to read. `treesitter` has finer colours for small files (`docs/budgets/tree-sitter.md`), and is
built with `BLK_TREE_SITTER`, from the sources that are compressed in `modules/treesitter/sources`. `lsp` speaks with a language server
(`docs/budgets/lsp.md`), `vim` turns keys into the commands of Vim (`docs/budgets/vim.md`), `together` joins what
several people write in one document (`docs/budgets/together.md`, ADR 0018), and `large` opens files larger than memory,
with an ordinary document over a window of them (`docs/budgets/large.md`, ADR 0017).

## For the web

`web/` is not a layer: it is an app over `blinky.h`, which includes nothing of `src/`. It becomes a module of WebAssembly
with some files of JavaScript beside it, one of which is an editor for a page (`docs/budgets/web.md`, ADR 0015 and ADR 0021).

## For other languages

`bridge/` is not a layer either: it is an app in C over `blinky.h` that the packages of other languages share. It gives memory, answers what
the core asks for in the middle, and takes what a collector leaves in any order. Each package has over it a thin layer that turns its own
objects into the ones of the bridge, as `swift/`, `go/`, `python/` and `kotlin/` (ADR 0023 to ADR 0026).

- **Its places** count what a string of the language counts: bytes, code points, or units of UTF-16.
- **Who may call** is said when a document opens: one thread, as in Python, or any thread but one call at a time, for a goroutine and an
  actor go from one to another. Whoever is not one of them is refused, and never waits.
- **An old frame** is asked by the numbers of its rows, which no other view has. A row whose letters are not on the screen any more is refused.

`rust/` is not over it: its crates are over the headers, and compile the sources by themselves (ADR 0022).

## A module

- One pair of files, `name.h` and `name.c`, and one test, `tests/<layer>/name_test.c`.
- The header says what it does, who owns the memory, how long a pointer is valid, and when it fails.
- Public names start with `bk_` and the module: `bk_arena_take`. Private ones are `static` and start with the
  module: `arena_align_up`. All the files are joined in one to look for recursion, so two private names cannot be equal.
- Options go in a struct when two arguments of the same type could be swapped.

## What the library may touch

After each build, `cmake/check_symbols.cmake` looks inside the library. It may only need `memcpy`, `memmove`, `memset`
and `memcmp`, everything it shows starts with `blk_` and is in `blinky.h`, or with `bk_`, and its only state shared by
the process is the handler of assertions. The preset `check` looks at what an optimizing clang makes of all the files as
one, because it writes some calls of C as others.
