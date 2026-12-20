# 0003: The view is one tree of spans of lines

- Status: accepted on December 19, 2026
- Plan: E1, D4, D7, D8, sections 6 and 7
- Code: `e1/` in the branch `phase-0`

## Context

Folds, hidden lines, injected text, zones and wrapping all change where a row is. E1 asked whether they fit in one
structure that is fast enough, and the plan asked to try two: one projection with sums, and one layer for each
feature, as in Zed.

## What was done

Both designs are behind the same interface, with the same code to place letters, and the same naive model checks them.

**Design 1, the projection.** One B+ tree, the one of E2 with other sums. An item is not a line but a **span of lines**,
with its lines, its rows and the height of its zones. There are four kinds:

| Span | What is known |
| --- | --- |
| Hidden | Its lines have no rows |
| Even | Every line has the same rows. One span may be the whole file |
| Mixed | The rows of at most 32 lines together. Finding one inside means wrapping those lines again |
| Guess | Nobody measured it yet, or it was measured with another width |

A span says with which width it was measured. Changing the width, the font or the tab adds one to a number, and every
span becomes a guess without being touched. The height is not saved: it is rows × height of a row + zones.

**Design 2, the layers.** Four trees: folds, wraps, blocks, and the zones of every line.

Injected text lives in another tree in both, by its distance to the one before.

## Results

100,000 lines with letters of different widths, 10,000 folds, 10,000 hints and 1,000 zones. The computer was busy with
other work, so these figures are worse than they would be alone. Each range has the rounds that were made.

| p99 | Limit | Projection | Layers |
| --- | --- | --- | --- |
| A key and 60 rows | 100 µs | 19 to 35 µs | 29 to 31 µs |
| The same against a text with nothing | 2× | 0.72× to 1.08× | 1.05× to 1.10× |
| Cursor up and down | 20 µs | 6 to 11 µs | 6 to 11 µs |
| A click | 20 µs | 12 to 19 µs | **19 to 22 µs** |

With 100 MiB, only for the projection:

| p99 | Limit | Code, 1 million lines | 21 million short lines |
| --- | --- | --- | --- |
| First frame after opening | 1 ms | 0.04 ms | 0.08 ms |
| First frame after another width, font or tab | 1 ms | 0.08 ms | 0.02 ms |
| One step of the rest | | 17 µs | 2 µs |
| All the steps together | | 302 ms | 879 ms |
| Reserved | | 4.1 MiB | 85.5 MiB |

- What was on the screen did not move in 800 changes while the rest was measured.
- The projection equals the naive model in 741 seeds of 2,000 steps: more than a million random edits, and 1,482,000
  screens, each with a click, a move up and a move down. The layers equal it in 160 seeds of 800 steps.
- Nothing is allocated after creation.

**One wrapped line of 10 MiB**, apart, with its own list of where a row starts in each 4 KiB:

| | Code | Chinese without spaces |
| --- | --- | --- |
| A key and 60 rows, p99 | 40 µs | 162 µs |
| First frame after another width, p99 | 0.06 ms | 0.09 ms |
| Everything after another width | 14 to 22 ms | 26 to 55 ms |

## Decision

1. The view is **design 1**. It is faster with folds and zones, it has one tree to keep right and not four, and the
   layers went over the limit of a click in one round.
2. The tree of E2 is shared, as D4 supposed: the same code with other sums holds the rows and the hints. The view does
   not need old versions, and pays nothing for them.
3. The first row of the screen is kept as a **place in the text**, never as a height. That is why nothing moves.
4. A long line gets the list of rows. Without spaces, one letter moves every cut after it, so the rest of the line is a
   guess that goes on in steps. That is the 162 µs.

## What it does not say

- **Inside a line of 10 MiB the screen can move once.** After another width, the exact cuts depend on all the text
  before them. The text stays in its place, but the cuts of its rows changed when the exact ones arrived: in 15 of 100
  changes with code, and in 95 of 100 with Chinese. The criterion was about normal lines, and they do not do it.
- A line is cut only after spaces and around wide letters. The rules of Monaco are more, and come in phase 3.
- A letter here is one code point. Graphemes, ligatures and text from right to left come in phase 3.
- A line has one zone, which is the sum of all of them. Rows of different height were not measured: the tree would
  carry one more sum.
- The room for the worst text is reserved from the start. 85.5 MiB is too much for a file of short lines, and phase 3
  has to find less: spans that are far from the screen may go back to being a guess.
- The figures of one range were taken with the computer in use. Phase 3 measures its goals again with it free.
