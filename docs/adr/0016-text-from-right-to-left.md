# 0016: Text from right to left is ordered by row, and only where it is

- Status: accepted on December 25, 2026, by the owner
- Plan: it was out of scope until 1.0, and the owner wants it before
- Sketch: [`docs/budgets/bidi.md`](../budgets/bidi.md)

## Context

A row was always laid out from left to right, so Hebrew and Arabic were seen backwards. Unicode says in which order the
letters of a line go (UAX #9). Monaco leaves that to the browser, and only decides what it gives to it. Here nobody
else does it, so the core has to.

## What Monaco does

Read in its sources, and measured in Chromium where the browser decides.

| What | Monaco |
| --- | --- |
| Direction of a line | From left to right, unless the decorations of the line say something else: `textDirection` adds one for each `RTL` and takes one for each `LTR`, and more than zero is from right to left. It is never automatic |
| Order of the letters | Of the browser. Each token that has a letter of `containsRTL` is an isolate (`unicode-bidi: isolate`), so `["א", "ב"]` keeps its order |
| Side | A line from right to left is against the right side of the text |
| Left and right | They go by the text, to the letter before and after. **In a line from right to left they are swapped**, and nothing else is: not half a line, nor words, nor what deletes |
| Home and End | The start and the end of the row in the text |
| Up and down, and columns | Visible columns of the text, as if all of it went from left to right |
| The cursor | The browser gives one or two places, and Monaco takes the one most at the left. There are two where directions meet: the end of the letter before and the start of the one after. A place at the start of a token only looks at that token |
| A click | The closest side of the letter under it. At the empty side of a line from right to left, its end |
| Selections and decorations | Several boxes in a row, in order and joined when they touch. What is painted for the line break goes at the left in a line from right to left |
| Moving the screen sideways | From the first box to the last one |

## Decision

1. **The order is the one of UAX #9**, whole: explicit letters, isolates, brackets and numbers. A line is cut first and
   then each row is ordered (L1 and L2). The wrapping does not change.
2. **A token with letters from right to left is an isolate**, as in Monaco. UAX #9 allows it in HL4 for the source of a
   program. A hint is one too.
3. **Widths stay as they were**: how far a place is, going by the text. A row that has two directions also has its *runs*,
   and each run says where it starts on the screen and to which side it goes. So the wrapping, the tabs, the visible
   columns and the measured letters have one rule, and a place of the screen is one step more.
4. **The direction of a line** is what its decorations say, as in Monaco, with two new flags. If they say nothing, it is a
   setting of the view: from left to right, which is the one of Monaco, from right to left, or automatic, which looks for
   the first strong letter (P2 and P3).
5. **What the cursor does is what Monaco does**, all of the table above.
6. **It is off until an app gives it memory**, with a new field of `blk_view_options`. Zero has to mean what there was
   before (ADR 0013), and who does not use it pays nothing.
7. **Nothing public changes.** `blk_row_letter` already had a left and a right. Two functions are new: the runs of a row, and
   the boxes of a part of a row.
8. **The app shapes the letters.** The core says which bytes go together, to which side, and where. It knows no font.
9. A control letter that is shown (`BLK_VIEW_SHOWS_CONTROL`) does not change the order, as in Monaco, where it is written
   as `[U+202E]`. So a text that hides something with them is seen as it is.

## What was not chosen

- **To order the whole line without looking at the tokens.** It needs no colours, and `x = "א" + "ב"` would show `"ב"`
  first. It is what editors did before, and people reported it as a mistake.
- **Arrows that go by the screen.** Some editors do it. Monaco does not, and a selection would have holes.
- **To keep the places of each letter in the frame.** It is memory for each row, also without a letter from right to left.
- **New lists in `blk_frame`.** They would be copied from one frame to the next. An app that paints with a font asks for
  the letters of a row that changed anyway, and asks for its runs at the same time.
- **Automatic direction by default.** Monaco does not have it, and a comment in Hebrew would move a line of code.
- **To order a line of any length.** A line longer than the memory is ordered row by row, each one as if it were a line.

## Where it differs from Monaco

- Monaco puts a line from right to left that does not fit against the right side, and nobody can see its end. Here it
  starts at the left of everything, and the screen can move to all of it.
- Monaco asks the decorations of each row for its direction. Here they are the ones of its line, because all of the rows
  of a line are one paragraph.
- Monaco also cuts a token where a decoration changes the letters, and each part is an isolate: a word with an error in its
  middle is broken in three. Here only the colours cut.
- Unicode goes 125 levels deep. A token that is deeper goes whole to one side, and its letters are not ordered.

## What it costs

- Two files of Unicode more, and tables of 21 KB.
- The files of the tests of UAX #9 are 15 MB, so they are compressed in the repository.
