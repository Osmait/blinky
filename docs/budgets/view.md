# The view: from lines to rows

Phase 3. A line is one of the text, and a row is one of the screen. The view says which rows there are, where each one
starts, what is painted in it, and which ones changed since the last time. ADR 0003 chose the structure that finds
them: one tree of spans of lines. This page grows with each part.

## Parts

Each one only knows the ones before it, and each one is checked against the tests of Monaco for the same thing.

| Part | What it answers | In Monaco |
| --- | --- | --- |
| Wrapping (`wrapping.c`) | Where a line is cut into rows | `monospaceLineBreaksComputer.ts` |
| One line (`line_rows.c`) | From a place of the text to a row of its line and back, with the text of the hints in the middle | `modelLineProjectionData.ts` |
| Projection | From a line to its first row and back, with folds and lines that nobody measured yet | `viewModelLines.ts` |
| Heights | Zones between lines, and rows of another height | `linesLayout.ts`, `lineHeights.ts` |
| Decorations | What marks a part of the text, over the marks that follow it (`marks.md`) | `intervalTree.ts` |
| Rows | The parts of each row with their colours and marks, and which rows changed | `viewLineRenderer.ts` |

## Wrapping

It is a machine that receives the letters of a line one by one, with their widths, and says where a row ends. **It keeps
no text and has no loop over the line**, so a long line can be cut in steps, and a hint in the middle is just more
letters. Monaco builds a new string with the hints inside instead.

| What | How much |
| --- | --- |
| Where a line is | 64 bytes, which are copied to go on later from there |
| The classes of the letters (`wordWrapBreakBeforeCharacters` and `...After...`) | 2.3 KiB for each view: a table for the first 256 letters, and a sorted list of up to 512 more |

**Widths are whole numbers** in units that the app chooses, as 1/64 of a pixel. Monaco adds fractions, where 0.1 + 0.2
is not 0.3. The letters come with their width, so the same machine serves `wrappingStrategy: simple`, where a letter is
narrow or wide, and `advanced`, where the app measured each one (D8).

Two things are as in Monaco, and look strange:

- A tab goes to the next stop counted **from the start of the line, not of its row**.
- Han and Kana may be cut on both sides **whatever the options say**, so `。` keeps to the end of its row, but `ー` may
  start one.

Monaco has a second way, that starts from the cuts of another width and moves them. Its tests ask that both give the
same, and it is only for speed. Here there is one.

## One line

`line_rows.c` owns nothing. It reads two sorted lists, the hints of the line and the ends of its rows, and finds every
answer by halves. Monaco goes over all the hints of the line each time, which a line with 10,000 of them would feel at
each cursor.

| What | How much |
| --- | --- |
| A hint of a line | 16 bytes: where it is, the bytes of the ones before it, its own, and where the cursor stops |
| The end of a row | 16 bytes: its byte, and the visible width there |

A cut is in two places at once, the end of a row and the start of the next one, and so is a hint. An **affinity** says
which one: the cursor goes left of it when it moves left. Monaco counts the blanks at the start of a wrapped row as
columns where the cursor cannot be; here they are not places, only a width.
