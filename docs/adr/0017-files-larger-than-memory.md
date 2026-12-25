# 0017: A large file is an ordinary document over a window

- Status: accepted on December 25, 2026
- Plan: `docs/FUTURE.md`, D2, D3, D16, section 10
- Sketch and measures: `docs/budgets/large.md`

## Context

All the text of a document is in memory, and its places have 32 bits: it grows to some 3.6 GiB. Somebody wants to open a
log of many GB. A normal file cannot get slower because of it, and cannot take more memory than some bytes.

An experiment compared the ways with a file of 10 GB. Its code is thrown away.

## Decision

1. **`blk_large` is a module outside of the core**, as `lsp` and `vim`, over `blinky.h` and `base`. It knows the file by
   pages, with 64 bits, and keeps an ordinary document with a window of 1 MiB around the screen. The app makes its
   editor, its view and its colours for that document, as for any other.
2. **The app reads.** It gives a function that copies some bytes of the file, and that may answer "not yet". Only what
   moves the window, saving and find call it: a key and a frame never wait.
3. **Edits stay in memory** by pages, up to a limit, and `blk_large` has its own undo, with places of the file.
4. **Lines are counted apart**, by a function that any thread can call. Until then the app sees how many are known.
5. **A document may borrow its text**, up to the same 3.6 GiB: its blocks point to bytes of the app. It is another step,
   and it does not need the first one. It is only for bytes that nobody changes while the document lives.
6. **The numbers of the core stay in 32 bits.**

## What was left out

- **A document of 64 bits over a mapped file.** It has the simplest code for who reads, and the fastest jumps. But a key
  in a normal file takes from 31 to 49 % more while typing in the three forms that were tried, when 15 % is a
  regression, and 147 files of the core have places of 32 bits. And the app dies with SIGBUS if the file is cut, which
  is what `copytruncate` does to a log. There is no `mmap` in a browser.
- **A document of 64 bits that reads pages into a cache.** The same numbers, and worse for the code: a pointer to the
  text is valid until the next change, in all of the core and in the apps. With a cache it would be valid until another
  page is read, and any function that reads could have to wait or to fail.
- **Two builds of the core**, one of 64 bits. An app that opens both kinds of file would link both, with two names for
  everything, and each test would run twice.
- **Tokens and folds of all of the file, kept by pages.** They need the whole file read in order before they are right.
  A state for each page may come later, without changing what is here.

## Plan of the code

Each step is one commit or a few, with its model and its tests first. After each one that touches the core, `text_bench`
runs before and after with the instructions counted.

| Step | What | What it may break |
| --- | --- | --- |
| 1 | `bk_sums_of`: the lines of some bytes as the document counts them, `\r\n` and `\r` too, and whether they are UTF-8. A letter or a `\r\n` that a page cuts is of the first one | Nothing: it is new |
| 2 | The table of pages: from a byte to a page, from a line to a page, what is known, and changing the size of one | Nothing: it is new |
| 3 | The window without edits: open, jump, slide, "not yet". The guide, with an app that only reads | The anchors, the scroll and the colours when the start of a document goes away. The view did not move in the experiment, but it had no decorations, no folds and lines that did not wrap |
| 4 | Edits: which pages changed, their text when the window leaves, and the limit | A command that crosses two pages, or that takes a whole page out |
| 5 | Undo and redo of the file | Commands with several cursors, and `tag`. The undo of the document has to be off for the app: it would undo a slide. **Here the app must not call `blk_document_undo`, and nothing stops it yet** |
| 6 | Saving, and a file that grows, changes or goes away | Edited pages over a file that is not the same one. It refuses, and asks |
| 7 | Find in all of the file, by parts, with a second small document. Replacing until the room ends | A match in the cut of two parts, and `^` and `$` there |
| 8 | A selection from a byte to another of the file: copying and deleting | Deleting pages that nobody read |
| 9 | Apart: the borrowed text. `bk_blocks` gets blocks without room of their own | **The core.** The recovery must not leave those blocks, the room of the edits must not count them, and `text_is_own` has to know their bytes. Nothing may read one byte after the end of the text. It is measured alone |

Steps 1 to 6 are what a person needs to read a log and to change something in it. The rest can wait.

### What was written

Steps 1 to 8, on December 25, 2026. Step 9 waits. What is not as the table says:

- `BLK_DOCUMENT_REFUSES_UNDO` is the option of a document that turns its undo off. It is all that changed in the core.
- Finding is of a text and not of a pattern: by parts, what a pattern matches would depend on where the cuts are.
- A page that ends with a `\r` alone, before one that was edited or deleted, is saved with a `\n` more. Without it both
  lines would be one.
- Bytes that come at the end of a file whose end was edited, or deleted, start a line break of their own: a `\n` there does
  not join the `\r` that was before.
- If the file is another one while something is edited, a page that is left may start inside of a letter of the new file.
  That letter is seen as wrong until the file is opened again, and its page cannot be edited. Its bytes are saved as they
  are.

## Consequences

- Who does not use it does not link it. Steps 1 to 8 change nothing of the core, if step 5 needs no more than it says.
- An app that opens large files writes more: a function that reads, a scroll bar by bytes, and a margin whose numbers
  start at the line that `blk_large` says. Its undo and its save are the ones of `blk_large`.
- The limits of `docs/budgets/large.md`, "What such a file does not have", are for the person who uses the app too.
- `blk_given_token` does not need 64 bits for this. `docs/api-1.0.md` proposes it because of large files.

## When this is looked at again

If people need folds, brackets or many cursors over all of a file of more than 3.6 GiB, a window is not enough. Then the
first thing is a tree of 64 bits that does not cost a normal key more than 15 %.
