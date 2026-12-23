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
- **An edit that brings more than 1,000 lines**, as undoing that everything was deleted, does not read them: what is
  known ends there, and the steps go on. So an edit never waits for the text.

## The ranges

- **They are found from the last line to the first one**, as in Monaco, with a stack of the depths that are open. A step
  goes over 16,384 lines. An edit that changes how a line starts begins again.
- **The limit** (`foldingMaximumRegions`) keeps the ones that are less deep, and of the last depth the first ones of the
  text. Monaco keeps all of them until the end. Here there is room for twice the limit, and when it is full the ones
  that cannot be chosen any more go away.
- **Then the new ranges take the place of the old ones**, and keep what was folded or made by hand. This is one step,
  because it only depends on the limit.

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
| The depths that are open | 12 KiB | The same |
| What a view hides | 8 bytes for each range | `bk_folding`, one for each view |

With lines of 36 bytes, as the ones of code, and the limit of Monaco (5,000 ranges) with room for 1,000 made by hand:

| | 1 MiB | 10 MiB | 100 MiB |
| --- | --- | --- | --- |
| Lines | 29,000 | 290,000 | 2,900,000 |
| How they start, reserved | 0.15 MiB | 1.2 MiB | 12 MiB |
| How they start, touched | 0.08 MiB | 0.6 MiB | 6 MiB |
| Ranges | 0.4 MiB | 0.4 MiB | 0.4 MiB |

Everything is reserved when each object is created. The app chooses how many lines and how many ranges.

## When it does not fit

The text never notices, and the answers say what is missing:

| What ends | What happens |
| --- | --- |
| The lines | Only the first ones are known. There are folds in them, but for the ones that would reach the last one, whose end nobody knows. When the text gets shorter, it goes on |
| The limit of ranges | The deepest ones are left out, as in Monaco, and the answer says how many there were |
| The ranges made by hand, or that stay folded without a range of their own | The last ones are left out, and are counted |
| The depths, 1,024 | What is deeper has no folds |

## Time

A key that does not change how its line starts: a search in the tree and the blanks of one line. Enter: the same, half a
page moved, and the numbers of the ranges below. The rest are steps of the app. `bench/folds.c` measures all of them.

## How it is checked

- `indents`: against a list that reads every line of the text again, with random edits, in a test and in a fuzzer.
- `folds`: against a model that keeps places of the text and finds the ranges as Monaco writes it, with all the ranges in
  a list, in a test and in a fuzzer.
- `oracle/folds.mjs` runs the controller, the model and the actions of Monaco with random texts, languages, edits,
  commands and selections. Some sessions are in `parity/recorded/folds.jsonl`, with the tests of Monaco, and any other
  number of them can be played and thrown away.
