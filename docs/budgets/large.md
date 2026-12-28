# Sketch: files larger than memory

Status: the window is written, in `modules/large/` (steps 1 to 8 of record 0017). The borrowed text is still a design.
"What came out" has the numbers of the code. The ones of "Measures" are of the experiment that was done before, on December
25, 2026, with a log of 10,000,000,020 bytes and 101,766,095 lines in a SATA disk (some 365 MiB/s that day), in a computer
that other programs were using, and with 4 GiB of memory for the program and the pages of the file that the system keeps
for it.

## How others do it

- **VS Code** reads all of the file. Above 20 MB or 300,000 lines it has no colours, above 50 MB its extensions do not
  get the text, and above 256 million letters it refuses some operations (`textModel.ts`, lines 188 to 191).
- **`less`** reads blocks into a few buffers, goes to the end without reading the middle, and counts lines when somebody
  asks, which can be interrupted. **Vim** reads all of the file and keeps it in blocks, which go to its swap file.
  **Sublime Text** loads all of it. These three are what is known of them: nobody read their code for this.

## What it is

Two things apart, because they solve two sizes:

| Size | What it is | What the app loses |
| --- | --- | --- |
| Up to 3.6 GiB | **A borrowed text**: an ordinary document whose blocks point to bytes of the app, and do not copy them | Nothing, if it is UTF-8 with only `\n`. If not, it is copied as today, because inside there is no `\r` |
| Any | **A window**: an object outside of the core, `blk_large`, that knows the whole file by pages and keeps an ordinary document with the part around the screen | What needs all of the text at once. The table below says it |

The core keeps its numbers of 32 bits. A normal document does not run one instruction more because of the window. The
borrowed text adds a mark to the blocks, and that has to be measured when it is written.

## Who owns the memory

| What | How much | Who |
| --- | --- | --- |
| The bytes of the file | Nothing. The app reads them when `blk_large` asks, with a function that it gives | The app |
| Pages: where each one is, its bytes, its lines, its sum | 24 bytes for each 64 KiB, and for each page of up to 1 MiB once there are 262,144: 6 MiB for 16 GiB, 24 MiB for 1 TiB | `blk_large` |
| The document of the window | With a window of 1 MiB, some 12 MiB. The window is 1 MiB up to 64 GiB, and up to 4 MiB with 256 GiB | `blk_large` |
| Room to read | Two pages, and their text, which may be three times as long if it is not UTF-8 | `blk_large` |
| Pages with edits, once the window goes away from them | Their text, in blocks: 16 MiB, or 64 pages if they are longer. An edit takes all of its page | `blk_large` |
| Undo of the whole file | 24 bytes for each edit, and the text that it took out and put, in two rings: 8 MiB of text and 131,072 edits | `blk_large` |
| Finding | 8 MiB, for a small document of its own, and 51 MiB with 1 TiB, whose pages are longer. Only for who finds | `blk_large_find` |

All is reserved when it is created. A page that was deleted whole takes nothing more: it stays in the table with a mark.

What is asked for and what is touched are two numbers. The allocator is asked for all of the first at once, so an app with a
fixed pool, or on the web, needs that one. A system that gives a page when somebody writes in it gives only the second, and
Linux gives them of 2 MiB or of 4 KiB. The test `large_memory_test` adds what the allocator is asked for, and fails if it is
more than what is written here, in the guide and in the header.

## How it goes

1. **Opening** reads the first pages, of 64 KiB, and paints. The rest of the window comes after.
2. **Moving** close to the end of the window slides it: some pages enter at one side and others leave at the other, as
   two edits of the document. The view stays where it was: its first row was the same in 160 of 160 slides.
   The window has 320 pages and four times its size at most, 384 with the usual options, as after deleting most of a file
   each page may have only a row. A screen with more rows than that, all in such pages, does not move past the last one.
3. **Jumping** changes all of the text of the window.
4. **An edit** is one of the ordinary document. Its page is marked, and `blk_large` writes down in its own undo what
   changed. When the window leaves, only the pages that are marked are copied.
   If the window has more than twice its size after it, pages that are far from the edit leave, the ones after it first. So
   an edit is refused only if what it touches is more than that, or if there are no blocks or pages left.
   To compare, `blk_large` has a snapshot of the text of before, and what a snapshot holds cannot be given back. So each
   time that it takes another one, in between, the document makes room for twice the window: what the user may write next. With
   that, a key costs 3.4 µs as before, and 12 instead of 3 while the app has a snapshot of its own in a document that is
   nearly full. A paste that has to be put back, and that does not fit beside the text of before, empties the document first.
5. **Undo** moves the window to where the edit was, if it is somewhere else, and does the opposite edit. The undo of the
   document cannot do it, because its places are the ones of the window of that moment.
6. **Saving** goes over the pages in order, always to another file: the old one is still where the pages are read from.
   After it the pages are of the new file, and their undo goes on.
7. **Counting lines** is a function that takes some bytes and answers their sums. Any thread may call it, several at the
   same time, and the app gives the answers back to the object.

**The function that reads may answer "not yet".** Only what moves the window, saving and find call it, so only they may
wait: a key and a frame never do. A browser needs it, because there a file is only read later, and so does a file that is
in another computer.

## Measures

**These are of the experiment**, that chose the design. The three ways, with the same file. "Mapped" and "read" are a
document of 64 bits over all of the file, with a cache of 64 MiB in the second, and **they have no view**: their first screen is finding 60 lines. "Window" has the real document,
editor and view of Blinky, of 1 MiB and 4 MiB, and its times have the frame inside. The first screen, and undo from the
other end, are one sample each: the four windows took from 3.3 to 5.2 ms to open. "As read" was not run: it is the same
work.

| What | Mapped | Read | Window of 1 MiB | Window of 4 MiB |
| --- | --- | --- | --- | --- |
| Until the first screen, nothing in memory | 1.9 ms | 1.0 ms | 4.1 ms | 3.3 ms |
| Memory of its own | 17 MiB | 82 MiB | 24 MiB | 37 MiB |
| Pages of the file that the system counts | 4.0 GiB, as many as it lets | 2 MiB | None | None |
| Jump to the end, p50 and maximum | 0.8 and 2.2 ms | 0.5 and 0.6 ms | 5.0 and 6.6 ms | 15 and 18 ms |
| Jump to any byte, p50 and maximum | 1.6 and 3.5 ms | 0.5 and 1.7 ms | 6.2 and 8.6 ms | 31 and 41 ms |
| The same, with the file in memory | Not measured | Not measured | 0.7 ms | 2.9 ms |
| Jump to line N, once the lines are counted | 2.3 ms | 0.5 ms | As any byte, and less than 0.1 ms to count its page | The same |
| Jump to line N before that | Reads up to there: 26 s for the last one | The same | The same | The same |
| Counting lines and looking at UTF-8, all of it | 25.9 s | 26.1 s | As "read" | As "read" |
| Searching from start to end | 28.8 s | 26.1 s | As "read" with a literal | The same |
| Key in the middle, p50 | 0.8 µs | 0.8 µs | 15 µs with its frame | 16 µs with its frame |
| Undo of that key, p50 | 0.3 µs | 0.3 µs | 16 µs with its frame | 17 µs with its frame |
| Undo from the other end of the file | Not measured | Not measured | 5.4 ms | 28 ms |
| Slide of an eighth, with its frame, p50 and maximum | Does not apply | Does not apply | 0.08 and 0.13 ms | 0.27 and 1.1 ms |

- **All that goes over the file waits for the disk.** With the bytes in memory, counting lines and looking at UTF-8
  takes 0.15 ms for each MiB, which is 1.5 s for 10 GB, and a literal 0.07 ms, 0.7 s. Through a document, for a pattern,
  0.65 ms.
- **With one step of 500 µs for each frame, counting 10 GB takes nearly a minute** with any disk. So it goes in another
  thread.
- **A page that is not there stops a mapped file where it is touched.** The longest step of 1 MiB took 0.9 s, and the
  one that reads 7 ms. Nobody can say "not yet" in the middle of an access to memory.
- The usual window is 1 MiB, and an app may ask for more: 16 MiB make a jump take 68 ms, and give nothing to a person
  who reads.

**A borrowed text**, with 1 GiB and 3 GiB of the same log, already in memory, three times each:

| | Copied, as today | Borrowed |
| --- | --- | --- |
| Opening 1 GiB | 510 to 522 ms | 240 to 276 ms |
| Memory of its own, 1 GiB | 1,052 MiB | 27 MiB |
| Key in the middle | 0.66 to 0.78 µs | 0.68 to 0.71 µs |
| Start of a line, and reading its number | 0.78 to 0.86 µs | 0.81 to 0.87 µs |
| Opening 3 GiB, and its memory | Not measured: 3.1 GiB | 850 ms and 77 MiB, once |

The recovery of memory has to leave those blocks alone, and the room of the edits must not count them: the experiment
raised the limit by hand. It went without changing `reader.c`, `tree.c` or `edit.c`: a block already had a pointer to
its text. The experiment did not run the recovery of memory, the snapshots nor `reserve` over borrowed blocks.

## Numbers of 32 bits

What a document of 64 bits would change, and what it costs to a **normal** file. Four builds of the text with the same
tests of speed (`text_bench`), 100 MiB of code, of Chinese and of short lines, five times each, in turns. The best of
the five is compared, because the computer was busy. The ranges are the ones of the three texts:

| | All the sums of 64 bits | Only the bytes | Nodes as today, and 64 bits when they are added |
| --- | --- | --- | --- |
| A node | 880 bytes, and not 496 | 592 bytes | 496 bytes |
| Memory reserved, 1.49× the text today | 1.61× | 1.52× | 1.49× |
| Key, typing, p50 | +37 to +43 % | +41 to +49 % | +31 to +34 % |
| Key, each in another place, p50 | +22 to +31 % | +19 to +39 % | +22 to +29 % |
| Undo, p50 | +31 to +41 % | +33 to +57 % | +23 to +34 % |
| Key after a snapshot, p50 | +61 to +63 % | +85 to +97 % | +56 to +64 % |
| Key while memory is recovered, p50 | +35 to +56 % | +40 to +51 % | +29 to +36 % |
| Instructions of the whole test, 10 MiB | +18 % | +15 % | +13 % |
| Looking for lines, and searching | From -31 to +29 % | From -36 to +19 % | From -36 to +11 % |

Looking for lines and searching go up and down without a pattern, so nothing can be said of them but that the noise is
large. The keys got slower in all of the texts, and the instructions, which do not depend on the noise, say the same.

Section 10 of the plan calls 15 % a regression, and its goal for the memory reserved is 1.5×. The three fail the first,
and the first two the second. They were written in an afternoon and somebody could make them faster, but the best one
would have to lose half of what it costs, or more.

| Number | Where | With 64 bits |
| --- | --- | --- |
| The four sums | `base/tree_nodes.h`, which the rows of the view use too | The table above |
| The address of a piece, a block and a place in it | `text/blocks.h`: 4 GiB in all | 4 bytes more for each item, 96 for each node. Not measured |
| A place: `bk_byte`, and `start` and `end` in many structs | 147 files of the core use one | Every layer |
| An edit that can be undone | `text/history.h`, 32 bytes | 48. 1 MiB more with 65,536 |
| A change that is told | `text/change.h`, 48 bytes | 96. 0.8 MiB more with 16,384 |
| An anchor | `text/anchors.h`, 12 bytes | 16. 0.5 MiB more with 131,072 |
| A mark: decorations, folds, hints, zones | `text/marks.h`, 40 bytes | 56 |
| Letters and units before a place | The same sums | They pass 32 bits as the bytes do |
| Lines | Everywhere | They may stay: up to 4,294,967,295. A file with more is refused |
| Rows | `view/spans.h` | The same. The height of all is a product of 64 bits already |
| `blk_given_token` of `blinky.h` | It has the only places of a whole text with 32 bits | The window does not need it, as its places are the ones of its document |

With the window none of them changes. Only `blk_large` has places of the file, of 64 bits, and it says where its
document starts: its byte, and its line once it is known.

## What is not known until all is read

| What | What the app sees meanwhile |
| --- | --- |
| How many lines there are | `lines` and `counted_bytes`. The app may paint a guess with both |
| The number of a line after a jump | That it is not known. The app may leave the margin empty, or count from the start of the window. After the end is read once, the lines that were not counted are only the ones of the middle |
| Whether it is UTF-8 | Each page says it when it is read. In the window a wrong byte is U+FFFD, and that page cannot be edited, because saving would write U+FFFD |
| How lines end | What the first window says. A page with edits is saved with the kind that it had, or with that one if it had several, and the others as they were |
| Whether there is a match | `blk_large_find_next` answers BLK_OK without one, and `next` says how far it is |
| The scroll bar | It goes by bytes from the start, and does not jump when lines are known |

## What such a file does not have

| What | Why | What there is in its place |
| --- | --- | --- |
| Exact colours far from the start | The state of a line comes from all the lines before | Colours from the first line of the window. A comment or a text that started before is wrong until it ends. In a log, a line does not depend on the one before |
| Folds, brackets and sticky lines of all the file | The same | The ones of the window. A pair with an end outside has none |
| An exact bar with lines that wrap | All of the lines have to be measured | The bar goes by bytes, and inside of the window rows are exact |
| Cursors, or a selection, in two places far from each other | They are places of one document | One selection from a byte to another of the file, to copy it to a function of the app, or to delete it. A step apart |
| Replacing in all the file, without a limit | What is written stays in memory | Page by page, until the room of the edits ends. Then it says how much is missing |
| Finding a pattern in all the file | A match may be of any length, and a search goes by parts. A pattern would find other things by where the cuts are | A text of up to 4 KiB, also over several lines. A pattern is for the window, with the box of the editor |
| A line longer than the window | It does not fit | It is seen in parts, and the object says that the first or the last line is cut |
| A diff, an outline, a language server, tree-sitter | They read everything | Nothing. VS Code does not send its extensions a file of more than 50 MB either |
| The undo of the editor | Its places are of the window | The one of `blk_large`. It puts one cursor back, and not all |

## If the file changes while it is open

The experiment changed a file that was open, in Linux:

| What happens to it | Mapped | Read |
| --- | --- | --- |
| It is cut, as `copytruncate` of logrotate does | **The program dies**: SIGBUS, in any line that reads the text | A read gives fewer bytes |
| Somebody writes over it | The text changes without an edit. The sums that the core keeps are wrong, and an assertion stops it later | A page that is read again has other bytes |
| It is removed, or another one takes its name | Nothing, as the old one is still open | Nothing |
| It grows, as a log does | Nothing until it is mapped again | Its new size is seen with `fstat` |

- **The window has a copy**, so what is on the screen and what was edited stays, whatever happens.
- Before each read the app looks at the size and the time of the file, and tells `blk_large` if it grew, or if it is
  another one. A page that is read again and does not have the lines that it had says so too.
- If it grew, the pages of the end are added. If it changed, the pages that nobody edited are forgotten and counted
  again, and undo is empty.
- **A borrowed text cannot be protected so.** Its bytes have to stay as they are while the document lives. The guide has
  to say that an app only maps a file that nobody else writes, and that for a log it is better to read it.

## Goals

With a file of 10 GB, on the computer of section 10 of the plan. The times without the disk are with the pages in
memory.

| What | Goal | What came out |
| --- | --- | --- |
| Every measure of section 10 with a normal file | No slower: less than 3 % in the instructions, and nothing out of the noise in the times | Met: the instructions of `text_bench` with 10 MiB of code went from 19,888,955,940 to 19,888,803,995. The only change of the core is `BLK_DOCUMENT_REFUSES_UNDO` |
| Memory of everything, with the usual limits and without edits | ≤ 64 MiB | **Met only by what is touched**: 32 MiB after the first frame, and 53 with 1 TiB. The allocator is asked for 81 MiB, and for 182 with 1 TiB |
| First screen, without the disk | ≤ 5 ms | Met: 0.4 ms, and 0.7 to create it |
| Jump to a byte, or to a line that is known, without the disk | ≤ 2 ms | Met: 0.4 ms p50 and 1.2 p99, with its frame |
| A slide with its frame, without the disk | ≤ 1 ms p99 | Met: 0.05 ms p99 of all the frames of a scroll, 3.1 the longest of 40,000 |
| Key plus frame | The goal of a normal file | Met: 0.06 ms p50 and 0.09 p99, with its slide |
| Counting lines, in one thread, without the disk | ≥ 4 GiB/s | **Not met: from 1.9 to 2.9 GiB/s**, with the copy that the app does. There are five passes over each page |
| Searching a literal, without the disk | ≥ 1 GiB/s | Met: from 1.7 to 2.0 GiB/s once the pages are known. The first time, which counts them too, 1.0 |
| Opening 1 GiB that is borrowed, already in memory | ≤ 400 ms, and ≤ 3 % of its size in memory | Not written |
| Allocations after creation | 0 | Met: the model looks at it after every run |

## What came out

The code of `modules/large/`, built with GCC and `-O2`, with a source that makes its bytes when they are asked or that has
them in memory. Other programs were using the computer, with a load from 11 to 50 for its 12 threads, so the times are not
the best ones.

| What | 10 GB, or less | 1 TiB |
| --- | --- | --- |
| Pages and window | 64 KiB and 1 MiB | 1 MiB and 4 MiB |
| Creating it, and first screen, with the bytes made | 5 and 7.5 ms | 12 and 19 ms |
| Asked of the allocator, with an editor and a view | 81 MiB: 43, 20 and 18 | 182 MiB: 143, 20 and 18 |
| Touched after the first frame, and after edits in 240 pages, or 60 with 1 TiB, in pages of 2 MiB | 32 and 50 MiB | 53 and 133 MiB |
| The same in pages of 4 KiB | 4 and 24 MiB | 29 and 105 MiB |
| Jump to a byte with its frame, p50 and p99, with the bytes made | 0.65 and 2.3 ms | 3.7 and 5.3 ms |
| Key, slide and frame, p50, p99 and maximum | 0.06, 0.09 and 0.5 ms | 0.07, 0.19 and 0.5 ms |
| A step of undo with its frame, p50 and p99 | 0.02 and 0.3 ms | p99 4 ms: it reads a page of 1 MiB |
| Deleting half of the file, and undoing it, p50 | 1.7 and 1.4 ms | 19 and 15 ms |
| Edits far from each other until there is no room | 242 | 64 |
| Copying all of it, as to save | From 690 to 1,230 MiB/s | |
| Counting 100,000,001 lines, with 1 thread and 3, with the bytes made | 13.5 and 5.3 s | |
| Replacing 130,416 matches in 1.5 GB, and undoing it | 0.21 and 0.23 s | |

- After undoing 958 steps, and after doing them again, all the bytes were the same as before.
- 131,072 edits is all that undo takes in one step with the usual limits. Replacing more stops with
  `BLK_LIMIT_REACHED`, and goes on after saving, in another step.
- An edit that is undone still takes room: its page is of the file again only after saving.

## How it is checked

- A slow model has the whole file in an array, of some KiB, with pages and windows of a few bytes. Edits, jumps, slides,
  undo, saving, finding, replacing and deleting are compared with it (`tests/large/model.c`), and it feeds a fuzzer.
- The function that reads, in the tests, answers "not yet" by chance, and has fewer bytes when the file is cut.
- The file of the tests changes, grows and is cut between two calls.
- A source that makes its bytes when they are asked, with 1 TiB and with a place after 2^32 in each operation.
- `examples/large.c` runs with keys from a file, and what it saves is compared.
- A borrowed text goes through every test of the text, as another way to open the same document.
