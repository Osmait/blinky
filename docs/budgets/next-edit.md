# An edit away from the cursor

A source suggests an edit anywhere in the text (`blk_next_edit`). `suggestions.md` has how it is cut in pieces and how they
follow what is typed. Here is the rest of what Monaco does with it: how it is shown, how a person goes to it, and what its
source is told. The record is `docs/adr/0019-an-edit-away-from-the-cursor.md`.

## What Monaco does

In `src/vs/editor/contrib/inlineCompletions/browser/`. **Here** was in the core before this work, **core** is this work, and
**app** is work of the app, with the reason.

| What | Where in Monaco | Whose |
| --- | --- | --- |
| Ghost text at the cursor, its accepting by words and lines, and behind a list | `computeGhostText.ts`, `inlineCompletionsModel.ts` | Here |
| An edit in pieces that follow what is typed, and that goes after 20 commands without it | `inlineSuggestionItem.ts` | Here |
| Accepting it, in one step of undo | `inlineCompletionsModel.ts` | Here |
| Whether it is a rename | `renameSymbolProcessor.ts` | Here |
| Which way of showing it is right | `inlineEditsView.ts` | Core: `edit_look.c` |
| The new lines, with the letters that change | `inlineEditWithChanges.ts` | Core: `edit_lines.c` |
| Where each part is painted | `inlineEditsViews/*.ts` | Core: `edit_boxes.c` |
| The colours of the code in the new lines | `tokenizeLinesAt` | Core: `colours.c` |
| The small window at the cursor that shows an edit out of the screen | `longDistanceHint/*.ts` | Core: `far_place.c` |
| The arrow in the margin, and its direction | `gutterIndicatorView.ts` | Core says the row and the direction. The app paints it |
| Whether Tab goes there, accepts or indents | `inlineCompletionsModel.ts` | Core: `edit_life.c` |
| Going to it, and what is revealed | `jump` | Core |
| A suggestion that is only a place to go to | `jumpTo` | Core |
| A label in another place until the person goes to it | `displayLocation` | Core follows the place. The label is of the app |
| Shown, accepted, rejected or ignored, and what took its place | `provideInlineCompletions.ts` | Core: `edit_life.c`. How long it was seen is of the app, which has the clock |
| The same about ghost text | `provideInlineCompletions.ts` | App: it knows the number of the one that is seen, and accepting and clearing are calls of its own |
| Next, previous and asking again | `commands.ts` | App: it has the answers of its sources, and gives one |
| Hiding it without the focus, in a snippet, with a list, or while a box of rename is open | `inlineCompletionsController.ts` | App: it does not ask for what is painted. Escape is `blk_next_edit_reject` |
| An edit of another file | `textModelValueReference.ts` | App: the other editor has an object of its own |
| The kind of an edit for the statistics | `editKind.ts` | App: only telemetry reads it, and the pieces say all of it |
| Delays, typing speed, menus, colours, fading, the first times that somebody uses it | Several | App |
| The edits of the diff editor | `isInDiffEditor` | App: there is no diff editor here |

## Which way is right

The first line that is true. *One piece* is that the edit changes one place.

| When | Way |
| --- | --- |
| It is hidden behind a mark: the app wants so, or the text changed after it came and not by typing it, and nobody went to it | Mark |
| It is only a place | Place |
| It has a label somewhere else, and nobody went to it. After that it has no label, also if its source offers it again | Label |
| It is a rename | Words |
| One piece that goes in inside of a line, at the main cursor, after it, or in a line before it | Insertion |
| The same before the cursor in its line | Lines |
| Every piece leaves only blanks, and takes something out | Deletion |
| One piece of several lines that only goes in, and rows may move | Insertion of lines |
| One piece in one line, shorter than 100 columns, without tabs, and that is a word when it grows up to the blanks | Words |
| One line for another one | Lines |
| Both sides fit in the width of the view, and the app lets them | Beside |
| Anything else with lines on both sides | Lines |
| Anything else | Beside |

If rows may not move, and *words* or *lines* would cover a cursor under it, it is *beside*. The way stays the same while it
is the same edit, but for *beside* and *lines* when the width of the view changes.

## What is painted

`blk_next_edit_show` answers a list of boxes in pixels from the start of everything, as `blk_view_box`. Each one has a kind,
and the app has a colour for each kind. A box with letters says which ones, and which colours of the language they have. What
is painted never needs a second question, and nothing of it is in the view. When rows have to move, the answer says how much
room to add and where, and the app adds a zone or a hint, as with ghost text.

- A place in a row that wraps is in that row, so letters that change have a box in each row that they touch.
- A line inside of a fold has no box. If all of the edit is folded, Tab goes there, and the app opens the
  fold with `blk_folds_reveal`, as after any move of the cursor.
- Only the rows of the screen have boxes for what goes out.

## Rows in two directions

Only in a view with `bidi_bytes_max`. Without it `bk_edit_measure` has no `order`, and nothing below is asked.

- **Letters of the document** may be in several parts of a row, and each part has its box.
- **New letters** are ordered as a line of the view would be (`bk_row_order_open_text`), with the same memory. There is a box
  for each run and for each part between tabs, and its kind says to which side it goes.
- **A line from right to left is a mirror.** The rules of Monaco are only written from the left, so there the pixels are counted
  from an `axis` at the right side, and the boxes are turned around at the end. The axis is the right side of the screen, or
  of the old letters if they are wider. The direction is the one of the first line that changes.
- **Nothing can be at the left of everything**, as nobody can go there. A new line without room there loses its end, and what
  would start too far moves to the right if all of it fits.
- **Letters in a row** go where the view puts a hint with only their width: with the letter after it, or with the last one. The
  row does not move at the side of its line, so the room opens to the other side.
- **More rows** paint again all of the first row, as new letters may change the order of the ones before them.

The tests compare it with two answers that need no geometry. An edit in Hebrew is the mirror of the same one in Greek. And
the new letters are as they are in a view of the text after it is accepted.

## Memory

One block, when the object is created. With `boxes_max` at zero nothing of the table is there, but for the last row.

| Part | Bytes with the usual limits |
| --- | --- |
| Boxes: 40 for each of 1,024 | 40 KiB |
| The new lines: `lines_bytes_max` | 64 KiB |
| Their colours: 8 for each 8 bytes of them, and for each line | 80 KiB |
| Where each new line starts, and its first colour | 8 for each of `lines_max`: 16 KiB |
| What changes in the new lines, and room for the words | 24 for each piece: 6 KiB |
| Who has Tab, and the last 8 that ended | Less than 600 bytes, always |

The object has it, and what it answers is valid until the next call about it or about its document.

## Limits, and what is refused

- **New lines that do not fit** are not painted: the way is *mark*. The edit can still be accepted.
- **Boxes that do not fit** are counted in `left_out`. The frames go first and the letters that change last.
- **More than 8 ends** that nobody asked for: the oldest ones are lost, and the next one says how many.
- **A width that is missing** is `BLK_NEEDS_WIDTHS`, as in `blk_view_frame`, and then it does not count as shown.
- `blk_next_edit_show` without `boxes_max`, or without a view, is `BLK_UNSUPPORTED`. A flag that is not known is too.

## Goals

Measured in an optimized build, three times, before and after.

| Measure | Goal |
| --- | --- |
| `view_bench` and `edit_bench`, which do not use it | Inside of the noise of the runs before |
| `blk_next_edit` without `boxes_max` | 1 KiB more at most |
| `blk_next_edit_show` of a change of one line | 50 µs at p99 |
| The same with the largest edit of the usual limits | 2 ms at p99 |
| A model in the tests agrees with the way, the lines and the end of every edit made by chance | All of them |
| What Monaco answers about the way, the lines and the place of the small window | No difference in the recorded ones |

What was measured on December 25, 2026, in a computer that others were using:

| Measure | Result |
| --- | --- |
| `edit_bench`, ten times each | 1.5% more in the middle of its 21 measures, and 9% in the worst. One binary alone changes 30% to 100% from one run to another |
| `view_bench`, three times each | From 3% less to 7% more |
| `blk_next_edit` without `boxes_max` | 256 bytes more: 4,414,632 |
| With 1,024 boxes | 211,204 bytes more |
| `blk_next_edit_show` of a change of one line, at p99 | 10 to 17 µs |
| The largest edits that fit: 60 lines that change, 402 boxes. 1,400 new lines, 121 boxes | 0.65 ms and 0.07 ms at p99 |
