# The package for the web

Phase 8, ADR 0007, ADR 0015 and ADR 0021. A module of WebAssembly with the core, the grammars and a small layer in C, and
some files of JavaScript that a page loads as they are. The layer is an app of the core like any other: it only includes
`blinky.h` and `blinky_grammars.h`.

## Parts

Each one only knows the ones before it.

| Part | What it does |
| --- | --- |
| Heap (`web/heap.c`) | Gives and takes back blocks of the memory of the module |
| Bytes (`web/bytes.c`) | `memcpy` and the other three that a compiler calls by itself. Only in the module |
| Module (`web/module.c`) | What there is once: the heap, the languages, a buffer to pass texts, and failures |
| Document (`web/document.c`) | A document with what all its editors share: colours, brackets, indentation and marks |
| Editor (`web/editor.c`) | An editor with its view, its folds and its box of find |
| Drawing (`web/drawing.c`) | The frame, the guides, the mouse and the scroll of an editor |
| Text (`web/text.c`) | Reads the text of a document or of a snapshot |
| `web/memory.js` | Numbers, texts and structs of the memory of the module |
| `web/blinky.js` | The same calls with the types of JavaScript, for a page |
| `web/look.js`, `web/keys.js`, `web/find.js` | The colours and the styles, which key does what, and the box of find |
| `web/editor.js` | An editor in an element of a page, over all of them |

The loops that every app needs are in C and not in JavaScript: the widths that are missing, the colours that a command
waits for, and the room that a document lacks. So a call from JavaScript is one command, whatever it needs.

## What crosses

- **Numbers.** A place is a `double`: a document has less than 4 GiB, so it is always exact and there is no `BigInt`.
- **Texts** go in UTF-8 through a buffer of 64 KiB, or through a block of the heap if they are longer.
- **Structs** are read where they are, with the places that `blk_layout_json` says. Nobody writes them by hand twice.
- **Names** come from there too: `BLK_DO_WORD_LEFT` is the command `wordLeft`. A new command needs no new JavaScript.
- **Two calls go out**, and neither may call the module: `measure`, for the width of some letters, and `fail`, when
  something is used wrong. Everything else goes in.

A block of the heap may make the memory grow, and then every array of JavaScript over it is dead. The wrapper looks
again at `memory.buffer` before each use, and gives copies, never arrays over the memory.

## The editor of a page

`web/editor.js` keeps, besides what the core has, one element for each row of the screen and nothing for the rows that are not on it. What
an event asks is done at once, and painted once in the next frame of the browser. While all is replaced the commands wait in a list,
in their order. While an input method writes a word, it also keeps where that word is: two numbers for each cursor, which go with the text
after the edits of others. Its scripts are 33 KB with gzip, `blinky.js` and `memory.js` among them. All the editors of a page have one module, and so
one memory of 4 GiB. An editor that nobody destroys keeps its document until the page ends.

## Memory

Everything is in the memory of the module, which only grows. What is given back serves for the next one.

| What | How much | Who owns it |
| --- | --- | --- |
| Stack | 1 MiB, before everything: going over it stops the module, and writes over nothing | The module |
| Buffer, widths and numbers | 64 KiB and 3 KiB | The module |
| Languages, with all the grammars | What `blk_languages_create` asks for, once | The module |
| Holes of the heap | Nothing: each one keeps its size and the next one inside of itself, 16 bytes of 64 | The heap |
| A document | Its text and undo, 2.3 MiB of colours, 14 bytes for each bracket, 4 bytes for each line | Who opened it |
| An editor | Its cursors, its undo of selections, its view and its folds | Who opened it, and its document longer |
| The order of the letters | 342 KB, only with `bidi: true` | Its editor |
| The box of find | Only from the first search on | Its editor |

With the usual limits, 10,000 cursors, the core reserves 30 MiB for a document and 39 MiB for an editor with its view. Some
23 MiB of them have been written after a letter and a frame: the rest are pages that the system never gave. What ends is
the 4 GiB of the module, after some 55 documents with an editor, and opening the next one answers `outOfMemory`.

**The heap** gives blocks of 64 bytes, in the first hole where they fit, by address. Giving one back joins it with the
holes at its sides. There is no header, as the core says the size again when it gives back. An app has some ten
blocks for each editor, so walking the holes costs nothing.

The limits follow the text: `edits_max` of an editor is 5/4 of the lines, and `undo_steps_max` four times that. What one
command may write is all of the text again, and 128 blanks for each edit: indenting writes all the blanks of a line, not
only the new ones. An editor takes them when it is made, and never fewer than the usual ones. A document that lacks room asks for the double each time. What was made for fewer lines is made again when nobody is
writing, and only if the lines do not fit any more.

## Size of the module

The grammars of the 95 languages are data, and most of it. `BLK_WEB_LANGUAGES` of CMake names the ones that go in, as
`html;css;json`, and the others are not linked. `docs/guide/web.md` has what each choice takes.

## Checks

- The heap against a slow model, which knows who has each block of 64 bytes, with random actions and with a fuzzer.
- The heap tells ASan which bytes nobody has: a sample reads a closed editor and another one writes after a block, and
  both have to be caught.
- The layer in this computer with ASan and UBSan, as any other test, with an app that measures letters.
- The module and its JavaScript with node, in both builds: a text, commands by name, frames, find and snapshots.
- The page of `examples/web/` in Chromium, with the keyboard and the mouse of the browser.
- Every name of a command that the module has is in `blinky.d.ts`, and no other one.
