# What is stable

`blinky.h` has two parts.

- **Up to `BLK_UNSTABLE`**: memory, documents, edits, anchors, reading, saving, searching, grammars and colours. A
  function of this part does not go away, and does not change what it does, without a line in
  [CHANGELOG.md](../../CHANGELOG.md) that says how to move.
- **After it**: editors, views, frames, decorations, find, folds, completion and all the rest. Any version may change it. It
  is there only if the app says `#define BLK_UNSTABLE` before it includes the header, so nobody uses it without knowing. All
  of `blinky_large.h`, `blinky_lsp.h`, `blinky_together.h`, `blinky_treesitter.h`, `blinky_vim.h` and the package for the web
  are of this part.

"Unstable" is about the names and the structs. What a command does is what Monaco does, with thousands of recorded tests,
and what differs is in [DIVERGENCES.md](../DIVERGENCES.md).

Until version 1.0 the first number is 0, and the first part may change too, with its line in the changelog.

## A library that is newer than the app

Structs grow at their end. An app fills `size` with the `sizeof` of its own header, so one that was built with an older
version works with a newer library: what its struct does not have counts as zero, and nothing is written after its end. The
other way is refused: an app that is newer than the library gets `BLK_UNSUPPORTED`. A command, a flag or a value that
the library does not know gets the same. `BLK_INVALID` is a mistake of the app: a wrong place, text or limit.

That is why each struct starts with its `size`, also when it is for an answer, and why what is not said has to be zero.
`blk_x value = {.size = sizeof(value)}` does both things.

- A field `reserved` is zero. It may mean something in another version.
- `BLK_VERSION_MAJOR`, `BLK_VERSION_MINOR` and `BLK_VERSION_PATCH` are the version of the header, and `BLK_VERSION` is the
  three in one number. `blk_version` is the same number of the library that is running, for an app that loads it.
- A number that an app keeps in a file, as a saved fold, is its own business: the library keeps nothing.

## Misuse

A program that breaks a rule that the header says, as closing an editor before its view, stops where it is found. What is
used by something else cannot go before it: a document answers `BLK_BUSY` and nothing happens, and the rest stop the
program. Not everything can be found: whoever uses an object after destroying it reads memory that is not there. The library
checks itself in every build, and `blk_failure_handler_set` gives the app the condition, the file and the line
before the program ends. Install it first, and write them in the log, with `blk_version`: they are what a report needs. For
a call that was refused, `blk_result_name` gives the name of what it answered.
