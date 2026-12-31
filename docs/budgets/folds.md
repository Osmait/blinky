# Sketch: folds and the guides of indentation

Plan: phase 4, D7, P5 and [G4.5]. Which lines can be folded, which ones are, and how deep each line is.

## The problem

Monaco reads every line again after each edit, 200 ms or more after the last key, and turns folds off above 20 MB or
300,000 lines. Here an edit cannot read the text, and folds work up to 100 MiB. Three facts make that possible:

- A fold depends on very little of each line: how many blanks it starts with, whether it has anything else, and whether
  it is the mark of a region. That fits in two bytes.
- Most keys do not change those two bytes, and then the ranges that can be folded are the same.
- Going over two bytes for each line is fast: the text is read once, and the ranges are found again without it.

## The parts

| Part | What it does | In Monaco |
| --- | --- | --- |
| `language/indents` | How each line starts. It follows the document | `computeIndentLevel`, read again each time |
| `language/fold_scan` | From those starts to ranges, with the limit | `computeRanges` and its `RangesCollector` |
| `language/fold_given` | From what the app gives to ranges, with the limit | `sanitizeRanges` and its `RangesCollector` |
| `language/fold_ranges` | A list of ranges, and how a new one keeps what was folded | `FoldingRegions`, `sanitizeAndMerge` |
| `language/folds` | The ranges of one editor, which follow the text | `FoldingModel`, `FoldingController` |
| `language/fold_commands` | Folding, opening and going from one to another | The actions of `folding.ts` |
| `language/guides` | The guides of some lines, and the one of the cursor | `getLinesIndentGuides`, `getActiveIndentGuide` |
| `view/folding` | Hides in a projection what the folds hide | `HiddenRangeModel`, `setHiddenAreas` |

`language` is below `view`, so folds only say which lines to hide. `view/folding` compares that with what it hid before,
and changes only what is different.

## How each line starts

Two bytes for each line, in pages of 1,024 lines, and the tree of `base/tree.h` over the pages. It adds up the lines and
the ones with text, so the closest line with text above or below another one costs a logarithm, and not a walk over
blank lines.

- **Opening** reads nothing. Each step reads up to 1,024 lines, from the first one on: what is known is always the
  start of the text.
- **An edit** reads the lines that it touches. If they start as before, nothing else happens. If there are more lines or
  less, they enter in their page, which is cut in two when it is full and joined with its neighbour when it is small.
- **A command over many lines** reads them once, when it ends: a letter inside of a line only says that it is to be
  read again. The ones that wait are always a run, and it is read before if an edit goes to another place or changes
  the numbers of the lines. An indent of 20,000 lines looks for 20 pages, and not for 20,000 lines.
- **An edit that brings more than 1,000 lines**, as undoing that everything was deleted, does not read them: what is
  known ends there, and the steps go on. So an edit never waits for the text.

## The ranges

- **They are found from the last line to the first one**, as in Monaco, with a stack of the depths that are open. A step
  goes over 16,384 lines. An edit that changes how a line starts begins again.
- **The limit** (`foldingMaximumRegions`) keeps the ones that are less deep, and of the last depth the first ones of the
  text. Monaco keeps all of them until the end. Here there is room for twice the limit, and when it is full the ones
  that cannot be chosen any more go away.
- **Then the new ranges take the place of the old ones**, and keep what was folded or made by hand. This is one step,
  because it only depends on the limit. It is also the only one that looks at the cursors: in 64 MiB of C, with 10,000 of
  them, all the steps after an edit take 46 ms, and not a second, and a step with nothing to do less than a microsecond.

## What moves with the edits

Until the new ranges are ready, the old ones move with the text. Each end is a place after the last letter of its line,
and moves as the decoration that Monaco has there: a folded one grows with what is written at its ends, and one that is
open does not. An end is a line, and how many bytes there are from there to the end of that line, which is nearly always
zero. So a letter only looks at the ranges that start or end in its line, and one more line only adds one to the numbers
of the ranges after it.

## Memory

| What | How much | Owner |
| --- | --- | --- |
| How each line starts | 2 bytes for each line. 4 are reserved, because a page may be half empty | `bk_indents`, one for each document |
| The tree over the pages | 500 bytes for each 8 pages at most | The same |
| The ranges | 45 bytes for each one that there may be, and 31 more for each one of the limit | `bk_folds`, one for each editor |
| The lines of the cursors | 44 bytes for each cursor of the editor: 0.42 MiB with the usual 10,000 | The same |
| The depths that are open | 12 KiB | The same |
| What a view hides | 16 bytes for each range: what it hid before, and what it hides now | `bk_folding`, one for each view |

With the code of `src/`, which has lines of 44 bytes, and the limit of Monaco (5,000 ranges) with room for 1,000 made by
hand, `bench/folds.c` counts:

| | 1 MiB | 10 MiB | 100 MiB |
| --- | --- | --- | --- |
| Lines | 23,800 | 238,000 | 2,378,000 |
| How they start, reserved, with room for 10,000 lines more | 0.22 MiB | 1.06 MiB | 9.5 MiB |
| Of that, the pages in use after reading everything | 0.05 MiB | 0.46 MiB | 4.5 MiB |
| Ranges, without the lines of the cursors | 0.44 MiB | 0.44 MiB | 0.44 MiB |
| What a view hides | 0.09 MiB | 0.09 MiB | 0.09 MiB |

Everything is reserved when each object is created. The app chooses how many lines and how many ranges.

## When it does not fit

The text never notices, and the answers say what is missing:

| What ends | What happens |
| --- | --- |
| The lines | Only the first ones are known. There are folds in them, but for the ones that would reach the last one, whose end nobody knows. When the text gets shorter, it goes on |
| The limit of ranges | The deepest ones are left out, as in Monaco, and the answer says how many there were |
| The ranges made by hand, or that stay folded without a range of their own | The last ones are left out, and are counted |
| The depths, 1,024 | What is deeper has no folds |
| The room of the view, `spans_max` | The lines of the ranges without room are seen, and `hidden_left_out` counts them. They are tried again when the folds change, or when a step comes after lines or zones gave some room back. Showing lines may need room too, in the middle of what the app hides: then all the lines of the folds are shown at once, which never does |
| The lines that a guide may read, 1,024, while the text is not known | It is as far as is known, and the answer says so |

## For an app

`src/api/indents.c` has the lines of a document, which all its editors share, and `src/api/folds.c` the folds of an
editor. They look for the view of the editor by themselves, and hide its lines. A line that is not in the text, or a
command before the steps end, is refused and changes nothing. `folds_api_fuzz` is an app that folds, edits, gives ranges
as a server would, and has a view that comes and goes. After each command it compares what the view hides with what is
folded, and no cursor that was seen can be hidden.

`src/api/view_guides.c` gives the guides of some rows, over `src/view/row_guides.h`: the ones of the indentation and the
ones of the pairs of brackets, in the order of their columns, and only one in each column. It writes them where the app
says. A view reserves what it needs to find them when it is created: a level for each row, and `guides_max` guides of
pairs. If there are more, the answer says so.

`oracle/guides.mjs` runs the overlay of Monaco with random texts, with lines that wrap, hints and hidden lines, and
`guides_replay` compares every guide: its row, its column, its width, its colour and if it is active.

## Time

An edit that joins or moves lines may look at every range that touches them, and one command of Vim may be thousands of
edits. So all the edits between two merges look at 262,144 ranges at most, some milliseconds. After that the ones that are
open and were found go, as the next merge finds them again, and only what is folded or made by hand goes on moving.

A key that does not change how its line starts: a search in the tree and the blanks of one line. Enter: the same, half a
page moved, and the numbers of the ranges below. The rest are steps of the app. A mark that starts with `^`, as nearly
all of them, is only looked for at the start of the line.

`bench/folds.c` measures all of them. These figures are provisional: the median of five runs, the 22nd of December of
2026, while other work was using the computer.

| p99 | 1 MiB | 10 MiB | 100 MiB |
| --- | --- | --- | --- |
| A letter in the text alone | 1.4 us | 1.4 us | 1.6 us |
| A letter, with the folds and what a view hides | 5.2 us | 5.7 us | 6.6 us |
| A blank before a line | 6.1 us | 6.6 us | 8.0 us |
| Enter | 12 us | 12 us | 13 us |
| Enter, with everything folded | 17 us | 23 us | 20 us |
| The guides of 100 lines, and the active one | 3.1 us | 3.1 us | 4.2 us |
| A step that reads 1,024 lines | 0.21 ms | 0.20 ms | 0.20 ms |
| A step that finds ranges in 16,384 lines | 0.09 ms | 0.10 ms | 0.10 ms |
| All the steps that read, once | 4.6 ms | 40 ms | 425 ms |
| All the steps that find ranges, after each change | 0.2 ms | 1.2 ms | 13 ms |
| Folding all of them, and hiding it (p50) | 3.1 ms | 12 ms | 12 ms |

The last one is 5,000 changes of the projection, one for each range. If it has to be faster, the projection needs a way to
hide many ranges at once.

## How it is checked

- `indents`: against a list that reads every line of the text again, with random edits, in a test and in a fuzzer.
- `folds`: against a model that keeps places of the text and finds the ranges as Monaco writes it, with all the ranges in
  a list, in a test and in a fuzzer.
- `guides`: against the loops of Monaco, over all the lines.
- `view/folding`: against the lines that a fold hides, one by one, with random edits. And with little room, or with an app
  that hides lines and has taller rows: what the folds hide is always in one that is folded, and without them nothing is.
- `oracle/folds.mjs` runs the controller, the model and the actions of Monaco with random texts, languages, edits,
  commands and selections. Some sessions are in `parity/recorded/folds.jsonl`, with the tests of Monaco, and any other
  number of them can be played and thrown away.
