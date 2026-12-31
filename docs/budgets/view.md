# The view: from lines to rows

Phase 3. A line is one of the text, and a row is one of the screen. The view says which rows there are, where each one
starts, what is painted in it, and which ones changed since the last time. ADR 0003 chose the structure that finds
them: one tree of spans of lines. This page grows with each part.

## Parts

Each one only knows the ones before it, and each one is checked against the tests of Monaco for the same thing.

| Part | What it answers | In Monaco |
| --- | --- | --- |
| Wrapping (`wrapping.c`) | Where a line is cut into rows | `monospaceLineBreaksComputer.ts` |
| Hints (`hints.c`) | Text that is seen and is not in the document, over marks that follow it | `LineInjectedText` |
| One walk (`line_walk.c`) | Reads a line of the document with its hints, and cuts it with the wrapping | `ILineBreaksComputer` |
| Heights (`heights.c`) | Zones between rows, and rows with a height of their own, over marks that follow the text | `ViewZones`, `LineHeightsManager` |
| Vertical (`vertical.c`) | How high everything is: from a row or a zone to its top, and from a height to what is there | `linesLayout.ts` |
| Widths (`widths.c`) | How wide the app says that each letter is, and which ones it did not say | The browser |
| Projection (`projection.c`) | Joins them: from a place of the text to a row and back, with hidden lines | `ViewModelLinesFromProjectedModel` |
| Rows for the cursor (`cursor_rows.c`) | The rows of the projection as the commands of the editor ask for them (`edit.md`, "The projection"). It keeps nothing: the projection remembers the last line that it found by its row, 40 bytes, because the next row that somebody asks for is close to it | `coordinatesConverter`, `ICursorSimpleModel` |
| Scroll (`scroll.c`) | Which rows are on the screen, and how to move it until something is seen | `viewLayout.ts`, `viewLines.ts` |
| One line (`line_rows.c`) | From a place of the text to a row of its line and back, with the text of the hints in the middle | `modelLineProjectionData.ts` |
| Spans (`spans.c`) | How many rows each line has, from a line to its first row and back, and heights. It only counts | `viewModelLines.ts`, `linesLayout.ts` |
| Decorations | What marks a part of the text, over the marks that follow it (`marks.md`) | `intervalTree.ts` |
| The wrapping column (`wrap_column.c`) | At which column lines wrap, from the options and the width of the screen | `EditorWrappingInfoComputer` |
| Showing (`showing.c`) | What the screen has to move to show, in both directions: it joins the scroll and the letters of the row | `viewLines.ts` |
| Rows (`row_pieces.c`) | Cuts the letters of a row into the pieces that it is painted with | `viewLineRenderer.ts` |
| Letters of a row (`row_text.c`) | The letters of a row with its hints, and the colour of each one | `modelLineProjection.ts` |
| Marks of a row (`row_marks.c`) | Which decorations and selections a row has, and where | `viewModelDecorations.ts` |
| Ruler (`ruler.c`) | Where the decorations are in the ruler next to the scroll bar, joined in the fewest marks | `decorationsOverviewRuler.ts`, `overviewZoneManager.ts` |
| Lines at the top (`sticky.c`) | Which lines stay at the top, and where each one goes | `stickyScrollController.ts` |
| Lanes (`lanes.c`) | How many glyphs are side by side in the margin | `glyphLanesModel.ts` |
| Frame (`frame.c`) | Everything that is on the screen, and which rows changed since the last time | `viewModelImpl.ts`, `viewLines.ts` |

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

## Widths of the app

D8. Without them, a letter is narrow, wide or a control one. With them, the app says how wide each **grapheme** is in each
kind of font, and a grapheme is never cut in two. A tab, a space and the control letters stay as they are.

| What | How much |
| --- | --- |
| A letter in a kind of font | 40 bytes, with its text in it: up to 32 bytes. A longer one, as a letter with many accents, is as wide as its start |
| Where to find it | 4 bytes × 2 to 4, in a table that is at most half full |
| The letters of ASCII | 4 KiB: straight to their place and to their width, as almost all of a program is that |
| The letters of Han | 2.6 KiB: one bit for each one from U+4E00 to U+9FFF that is as wide as the first one that was known. In most fonts that is all of them |

With the 16,384 of the default, 775 KiB. Who asks for a width that is not there gets the one of a letter without fonts, and
the letter goes to the list of the ones that are missing. So one operation finds many of them, and not one each time.

**The projection remembers which lines were measured like that**, from the first to the last. While there are some, it is
*rough*: who made the operation throws the result away and answers `BLK_NEEDS_WIDTHS`. When the widths come, those lines
are guesses again. When the text changes, too.

If there is no room for another letter, it stays with the width of a letter without fonts and is counted in `left_out`. It
is not missing, or the app and the core would ask each other for ever.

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

## Hints

The text of all of them is in one block, one after the other, with 8 bytes before each one that say whose it is. When
it is full, what was removed is squeezed out, which costs as much as copying all of it.

| What | How much |
| --- | --- |
| A hint | 40 bytes of its mark, 24 of its own, and 8 to find the ones of a line in order |
| Its text | Its bytes, up to a multiple of 8, and 8 more |

In one place, the ones that go before a mark are seen first, and then the one that came first, as in Monaco. One that is
as wide as the app says is never cut, also without letters.

## One walk

The state of a walk is 80 bytes and owns nothing, so it can be copied to go on from there. Most lines fit in one row,
and that is known without walking them: a letter never takes more than a narrow one for each of its bytes, except a tab
and the other control letters, which are counted.

## Spans of lines

`spans.c` is the tree of ADR 0003, over the shared one (`tree.md`). An item is a span of lines that say the same about
their rows, and it never looks at the text.

| Kind | What is known |
| --- | --- |
| Hidden | Its lines have no rows. It says who hides them, the app, the folds or both, in the bits of its slot that the others use for the width |
| Even | Every line has the same rows. One span may have 65,535 lines |
| Total | The rows of all its lines together. Up to 32 lines and 64 rows, unless it was joined to make room |
| Guess | Nobody measured it, or it was with another width. It keeps the rows that it had as the guess |

A span has four sums: its lines, its rows, how many of its rows have a height of their own, and the height of those and
of its zones. So the height before any line is `(rows - own) × height of a row + own height`, and changing the height of
a row touches nothing. A line with zones or with rows of its own height is alone in its span.

**The tree of the text cuts and joins its items by their slots.** Here a slot has the kind and the epoch in its high
bits, and the lines of a span fit in the low ones. So two spans are never taken for one text after the other, and the
spans are always replaced whole, by whoever knows how to cut them.

| What | How much |
| --- | --- |
| A span | 20 bytes, and up to 71 with the nodes at their emptiest |
| 65,536 spans | 4.5 MiB reserved, for two million lines that wrap in their own way, or for any number of even ones |

**What is over the limit forgets how each line wraps, and not its rows.** The spans that are far from the screen are
joined, up to 128 in one step, in one that only has the rows of all. The scroll bar does not move, and whoever goes
there measures those lines again. So 21 million short lines need 4.5 MiB, and not the 85.5 MiB that E1 reserved for the
worst text. The app chooses the limit; it cannot be less than twice its hidden ranges and its lines with zones.

A new width adds one to the epoch. The number has 14 bits, and after 16,383 widths the tree is walked once.

It is checked against an array of lines, with so few nodes that it has to make room all the time, in a test and in a
fuzzer.

## Projection

It owns the spans, the hints and the rows of one line: the last one that somebody looked at.

| What | How much |
| --- | --- |
| The rows of a line | 256 of them, of 16 bytes each |
| The hints of a line | 16 bytes for each hint that there may be in the document |
| The rows of the last lines that were counted | 7 KiB: 128 lines of 56 bytes, with how many rows each one has and where they end if they are 4 or less |

A key changes one line, but its frame asks for all of the ones on the screen. So the lines that did not change are not
read again to know their rows. A line is kept in the place of its number modulo 128, and it is forgotten when its text,
its hints or the rules change, and when it gets another number.

A line may have more than 256 rows. Then only the ones around what was asked are kept, and the next section says where
the walk to others starts.

**A command over many lines** makes one guess for all of them, when it ends. Until then the projection only keeps the
first and the last line that changed inside, 8 bytes. The ones that are 4 lines apart or less go together, with the ones
between them, and the rows of all of them stay as the guess, so nothing below moves. An edit that changes the numbers of
the lines comes after what waits, and with zones or tall rows each edit goes alone, because those may move too.

Lines are measured when somebody looks at them, or by steps of 8 KiB of text. Until then their rows are a guess, so a
number of row may change without an edit. What the view keeps is a place of the text.

## Long lines

`long_lines.c` cuts a line of 8 KiB or more in **parts** of about 4 KiB. Each one starts where a row starts, with a copy
of the walk there, and knows how many rows it has. It belongs to the projection, which has the last four long lines that
somebody looked at.

| What | How much |
| --- | --- |
| A part | 117 bytes: its walk, where it starts, its rows, and what is known of it |
| A line | 4,096 parts. With more than 8 MiB, each part is longer |
| The four of them | 1.8 MiB |

Two things may be known of a part. It is **counted** if its rows are right for where it starts and where the next one
does. It is **linked** if it starts where the walk of the one before ends, in the same state. A line is **exact** when
all its parts are both.

- **After an edit** the part with the edit is not counted, and the next one is not linked. The others only move. The walk
  goes on from the part of the edit, and when it gets to the start of the next one in the same state, the rest of the
  line is right without reading it. In code that is almost always the next part.
- **A hint that comes or goes** is an edit without letters, at its place. The parts after it move by its bytes.
- **Where it never meets**, as in Chinese without spaces, each letter moves every cut after it. The walk stops after some
  rows, and the rest goes on in the steps of the projection. Until then, the rows of the rest start where they did.
- **A line that nobody walked**, or with another width, starts with parts that are a guess: every 4 KiB, wherever that is.
  Who looks at one of them sees its rows as if one started there.

So in a line of more than 64 KiB the cuts on the screen may move once, when the right ones come. E1 saw it too, and it is
in ADR 0003. Shorter ones are always walked whole, so what is seen of them is exact at once. In both, the number of a row
may change without an edit, as with lines that nobody measured.

When there are more than four, the ones of up to 64 KiB leave first, because they come back exact. If one screen has more
than four longer ones, some of them always start again with a guess. That takes rows of some 3,000 columns, or a screen
with many rows. Then the rows may never settle, so everybody that looks for them stops after 32 turns, and asks only for
rows that there are: looking at one may leave fewer of them. A line that leaves keeps its rows as a guess of its own, which
is never joined with the lines beside it: they are shared by lines, so what it had would stay with the others each time that
it comes back. With letters of one pixel in a screen of 960 by 270, going
to a place and its frame take 60 ms, and some times 250.

Who looks for a place of the text needs the hints of its line, and any row has them. The first one is loaded for that
only if the place is close to it, or if its part is not counted yet. So in a line of code that is exact, a key and the
next frame read the part of the edit and the ones on the screen, and nothing else.

Tabs are as wide as what is left to the next stop, so an edit before them moves what comes after until the next tab. If a
line has tabs after the edit and what changed is not a number of stops, the walk goes on until it is.

A line with rows of their own height is always walked whole, however long it is: how many of its rows are tall is kept.

It is checked against a walk of the whole line, with parts of a few letters, in a test and in a fuzzer.

## Heights

| What | How much |
| --- | --- |
| A zone | 40 bytes of its mark, 24 of its own, and 12 for when somebody looks at its line |
| A range of tall rows | 40 bytes of its mark, and 40 for when somebody looks at one of its lines |
| A line with any of them | It is alone in its span, so it costs up to two of them |

A height is a whole number of pixels, up to 65,535, and all of them together fit in 32 bits. Zones always have theirs.
Tall rows take spans, and a range may have any number of lines: when the spans end, the rest of its lines are as the
others. Hiding lines says `BK_LIMIT_REACHED` before that, because the spans that the zones may need are kept for them.

## Scroll

One mark and a few numbers. The mark is the start of the first row on the screen, with the pixels from it to the top of
the screen. So nothing moves when the lines above are measured, change, or wrap in another way. Monaco keeps the
height, and corrects it in the cases that it knows.

Asking what is on the screen measures those rows. Measuring may move what is there, and then it looks again: each turn
measures at least one line, and there are no more of them than pixels on the screen.

**No question needs a frame before it.** A call that asks a view for something first follows the text, shows what waits to be
seen, and measures the rows on the screen, as a frame does. So it answers the same with a frame just before it as without
one, and only the lines above the screen may still be a guess. The scroll remembers how many times the spans had changed and
how high everything was when those rows were measured, in 16 bytes. While both are the same and nobody moved the screen, there is
nothing to measure: `blk_view_letters` takes 0.20 µs, as before, and it would take 1.2 to 1.5 with 57 rows if it looked at all
of them. `api_frame_before_test` asks each call of `blinky.h` in two apps, and only one of them paints.

The number of a row is only good until something else is measured. Who needs two of them asks for both by their places, and
again while some line changes its rows (`bk_settling`).

Before something is revealed, as many lines as rows fit on the screen are measured to each side of it. If not, a place
with a guess above it could look so close to the start that the screen stays there, and be far below.

## Decorations

| What | How much |
| --- | --- |
| A decoration | 40 bytes of its mark, and 16 of its own. The one of the app has 24, for what comes later |

The app says how many there may be. One more is `BK_LIMIT_REACHED`, and changes nothing. How a decoration looks is a
number of the app: the core knows where it is, what it paints, and which one goes over another.

## The pieces of a row

| What | How much |
| --- | --- |
| A piece | 24 bytes |
| A look of a piece | 4 bytes |
| A mark over the row that somebody is adding | 20 bytes, and 4 more while its row is cut |

They belong to the view, which cuts again only the rows that change. When there is no room for more pieces, the last one
goes to the end of its row, so no letter is lost. If that one has no letters, as what goes before a place, the first ones
that are left take its room. What did not fit is counted.

## The frame

What the app paints, and it does not change until the app asks for the next one, whatever happens to the text. So there
are two of them, and each one has room for:

| What | How much |
| --- | --- |
| A row | 88 bytes, and 20 more to know whether it changed |
| The letters of the rows | What the app says, for all the rows together |
| A decoration in a row | 36 bytes |
| The part of a selection that is in a row | 20 bytes |
| A cursor | 12 bytes |
| A zone | 24 bytes |

The pieces are as above. The colours and the selections of the row that is being made have room once: one colour for each
byte that a row may have (10,000), so a line of a minified file has all of them.

The next frame looks at each row on the screen. It copies the row from the last frame if its line did not change, and it
has the same decorations and the same state of the colours. Or else it makes the row, and compares it with the one that
was there. A row has a **stamp**, which is another number only when what is painted in it is something else. Where it is
does not count, nor the cursors and the selections. The app may keep what it drew for each stamp.

A row of a long line that was a guess may be cut at another place without an edit, when the right cuts come. Then it is
made again as if its line had changed.

Most rows are **taken as they were**, without looking at their line. Each row keeps which line it is of, which one of
its rows, and where the line starts and ends, and an edit moves those numbers. The line of the next row is known from
the row before it and the span that both are in, so nothing is read from the text. A row is looked at if its line
changed, has a selection or some mark, or is cut in parts; or if its colours or its brackets may be others. After a jump
of the screen no old row is near, and nobody looks for them.

**No row takes the room of the ones below it.** When the letters or the pieces of all the rows do not fit, there is a
share: the most that one row may have. The rows that want less take what they want, and the others the rest in equal parts.
So with lines of 15,000 bytes in 60 rows each one has 8,192 letters. The row of the main cursor has all of its letters, as a
person writes there, and the others share the rest. The decorations are shared in the same way. Each row remembers what it
wanted, so the share is known when the frame is made, and then the rows are made again, twice at most in the measures
below. It stays for the next frame while everything fits and nobody would have an eighth more with another one, and a
sixteenth of it is left free, so a key does not change it. A row that was cut by its share is kept as any other one, if the
share is the same.

**What a row loses is not on the screen.** Of the letters it loses the ones at its right end: a frame has them from the start of
the row, so without wrapping a row that is not the one of the cursor ends there. Of the pieces and of the decorations it first
loses the ones that are before the screen. Their letters are there in one piece without colours, and what has a width of
its own stays, so nothing on the screen moves. That is counted in halves of a screen, so a little scroll to the side
makes no row again. The row is cut in pieces twice, and only if it does not fit. Going to another half makes the rows that
do not fit again, as the first time: 8 to 15 ms with 40 rows of 5,000 bytes of JSON, and 28 to 53 with 100 of 9,000. Most of
it is finding the colours of the lines.

| JSON without wrapping, 60 rows, 24th of December of 2026 | Before | Now |
| --- | --- | --- |
| Rows without pieces, or without letters, with lines of 5,000 bytes | 41 | 0 |
| The same, with lines of 15,000 | 50 | 0 |
| A frame with nothing changed, with lines of 5,000 bytes | 8.2 ms | 0.09 ms |
| The same, with lines of 15,000 | 23 ms | 0.09 ms |
| Three rows down, with lines of 15,000 | 12 to 46 ms | 1.4 ms |
| The first frame, with lines of 15,000 | 24 ms | 70 ms |

In the same way, who goes down the screen keeps the span where it is, and who goes over the lines keeps the leaf of the
tree: from one span to the next there is no search from the root.

Finding a cursor in one of those lines may count some of it while the frame is made, and then all the rows are made
again, at most four times.

A frame colours a number of lines that the app chooses. If that is not enough, the rows below have the colours of the
state that they had before the edit, or none if they never had one, and the frame says that it is **late**: the next
ones go on. What does not fit is counted in `left_out`, and a row that lost letters says so.

A line that needs a state when the lexer has no room for more has no colours, and only that one. It is counted in
`left_out`, and it is not late: no other frame would have them.

## The lines that stay at the top

While what a line starts is under the top of the screen, the line stays there: `StickyScrollController`. `sticky.c` finds
them for one position of the screen, from the outside in, by asking the list of folds which one is around the line that
is just under the ones that it has. Monaco goes over all the candidates. Nothing is kept between two frames.

They are painted by another `bk_frames`, which is told which lines and how far from the top of the screen, so they have
the same pieces, colours and stamps as any other row. It finds the row of each one just before it paints it: with more
long lines than are kept, looking at one line gives other numbers to the rows of the others. An app that wants them makes a `blk_sticky`, and who does not pays nothing.

| What | How much | Why |
| --- | --- | --- |
| Rows | 20, twice | `maxLineCount` is at most 20 |
| Letters, pieces and decorations | An eighth of what the view has, twice | The view has room for 512 rows |
| Tokens of a row | As the view | One row may be as long as any other |

## Ruler and lanes

Neither keeps anything. The app asks when the version of the decorations or the height of everything changed, and gives
the list where the marks go.

**The ruler** goes over its decorations in the order of the text. A search may leave 100,000 of them, and a ruler has a
thousand pixels, so almost all of them are painted over another one. After each mark it finds the place of the text
where its last pixel ends, and every decoration of the same look before it is left out by comparing two numbers. Only the
others ask where their rows are: about two for each pixel and look. In a line of one row, among others of one row, the
answer is a subtraction. Only a line that wraps, or that has a zone or a row with its own height, is read for it.

| What | How much |
| --- | --- |
| A mark | 20 bytes, in the list of the app |
| The last mark of each look and lane | 16 bytes × 16, on the stack. With more looks at the same time some marks are not joined |

Nothing is measured for it. In a line that nobody measured, a mark is where the line would be if it was as the ones
around it, as the scroll bar has it. When the lines are measured the height of everything changes, and the app asks again.

**The lanes** come from one walk by where each decoration starts. The most lanes together are always at the start of one
of them, so the end of the last one of each lane is all that it has to know: 8 numbers. Monaco keeps 3 bits for each line.

## The view of an app

`blk_view` (`src/api/view.c`) is one block of the allocator of the app, and it owns everything of this page but the
decorations. It belongs to one editor, and an editor has one view: the editor asks it for its rows, and tells it what
each command wants to show. It is destroyed before its editor.

| What | How much |
| --- | --- |
| A view with the usual limits | 17.3 MB. Every limit is an option |
| The selections of a frame | 20 bytes for each cursor that there may be |
| The letters of the row that somebody asks about | The most of a row that is painted |
| `blk_decorations` | 96 bytes, and 56 for each decoration that there may be |

`blk_decorations` is another object because it belongs to the document. Whoever makes it destroys it, after the views
that show it.

A frame has no copies: the lists of the app are the ones of the core, and they are valid until the next frame. When a
width is missing the call says so and nothing moves, so the app gives the widths and asks again. What a command wanted
to show waits for them, and only the last one counts.

### What a screen reader hears

`blk_view_reader_page` keeps nothing. It says which parts of the text are the page around the main cursor, and the app
reads them. It counts rows, so with lines that nobody measured a page may start at another place later. The selection is
always inside, and one answer agrees with itself: it is made again while looking for the page measures lines, which took 3
turns at most in the tests. Only a page between more long lines than are kept may need more, and it stops after 32.

What each command adds or removes is in `blk_document_changes`. A command of the editor may make many edits, as typing
several letters or pasting and then indenting, and the document keeps the changes of them all until the next command:
one more change of memory than before, for the edits that no longer fit, which are told as one that covers them.
