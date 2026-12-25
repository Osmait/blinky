# Sketch: files larger than memory

Status: a design with its experiment. Nothing of this is in the code yet. Record 0017 says what was chosen and what was
not. The numbers are of December 25, 2026, with a log of 10,000,000,020 bytes and 101,766,095 lines in a SATA disk (some
365 MiB/s that day), in a computer that other programs were using, and with 4 GiB of memory for the program and the
pages of the file that the system keeps for it.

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
| Pages: where each one is, its bytes, its lines | 24 bytes for each 256 KiB: 0.9 MiB with 10 GB. With 1 TiB, pages of 1 MiB: 24 MiB | `blk_large` |
| The document of the window | With a window of 1 MiB, 12 MiB reserved. The program with its editor and its view, 24 MiB. With 4 MiB, 21 and 37 | `blk_large` |
| Room to read | One page | `blk_large` |
| Pages with edits, once the window goes away from them | Their text, up to a limit of the app | `blk_large` |
| Undo of the whole file | 32 bytes for each edit and the text that it took out and put, in a ring with a limit | `blk_large` |

All is reserved when it is created. The numbers of the window were measured, for the whole program. The ones of the pages, of
the edits and of the undo are only what their structs would take.

## How it goes

1. **Opening** reads the first 256 KiB and paints. The rest of the window comes after.
2. **Moving** close to the end of the window slides it: some pages enter at one side and others leave at the other, as
   two edits of the document. The view stays where it was: its first row was the same in 160 of 160 slides.
3. **Jumping** changes all of the text of the window.
4. **An edit** is one of the ordinary document. Its page is marked, and `blk_large` writes down in its own undo what
   changed. When the window leaves, only the pages that are marked are copied.
5. **Undo** moves the window to where the edit was, if it is somewhere else, and does the opposite edit. The undo of the
   document cannot do it, because its places are the ones of the window of that moment.
6. **Saving** goes over the pages in order, always to another file: the old one is still where the pages are read from.
7. **Counting lines** is a function that takes some bytes and answers their sums. Any thread may call it, several at the
   same time, and the app gives the answers back to the object.

**The function that reads may answer "not yet".** Only what moves the window, saving and find call it, so only they may
wait: a key and a frame never do. A browser needs it, because there a file is only read later, and so does a file that is
in another computer.

## Measures

The three ways, with the same file. "Mapped" and "read" are a document of 64 bits over all of the file, with a cache of
64 MiB in the second, and **they have no view**: their first screen is finding 60 lines. "Window" has the real document,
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
| How many lines there are | `lines_known`, and up to which byte. The app may paint a guess, from the bytes and the lines that were counted |
| The number of a line after a jump | That it is not known. The app may leave the margin empty, or count from the start of the window. After the end is read once, the lines that were not counted are only the ones of the middle |
| Whether it is UTF-8 | Each page says it when it is read. In the window a wrong byte is U+FFFD, and that page cannot be edited unless the app says so, because saving would write U+FFFD |
| How lines end | What the first window says. A page with edits is saved with that kind, and the others as they were |
| The end of a match | Find answers `BLK_SEARCH_MORE`, as today, with how far it is. Its count is "at least" until the end |
| The scroll bar | It goes by bytes from the start, and does not jump when lines are known |

## What such a file does not have

| What | Why | What there is in its place |
| --- | --- | --- |
| Exact colours far from the start | The state of a line comes from all the lines before | Colours from the first line of the window. A comment or a text that started before is wrong until it ends. In a log, a line does not depend on the one before |
| Folds, brackets and sticky lines of all the file | The same | The ones of the window. A pair with an end outside has none |
| An exact bar with lines that wrap | All of the lines have to be measured | The bar goes by bytes, and inside of the window rows are exact |
| Cursors, or a selection, in two places far from each other | They are places of one document | One selection from a byte to another of the file, to copy it to a function of the app, or to delete it. A step apart |
| Replacing in all the file, without a limit | What is written stays in memory | Page by page, until the room of the edits ends. Then it says how much is missing |
| A pattern that matches over many lines | A search goes by parts that overlap | A match of up to 64 KiB. A longer one is not found, and it is said in the guide |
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
  again. The undo that needs one of them goes away, and the answer says it. Saving asks the app first.
- **A borrowed text cannot be protected so.** Its bytes have to stay as they are while the document lives. The guide has
  to say that an app only maps a file that nobody else writes, and that for a log it is better to read it.

## Goals

With a file of 10 GB, on the computer of section 10 of the plan. The times without the disk are with the pages in
memory.

| What | Goal |
| --- | --- |
| Every measure of section 10 with a normal file | No slower: less than 3 % in the instructions, and nothing out of the noise in the times |
| Memory of everything, with the usual limits and without edits | ≤ 64 MiB |
| First screen, without the disk | ≤ 5 ms |
| Jump to a byte, or to a line that is known, without the disk | ≤ 2 ms |
| A slide with its frame, without the disk | ≤ 1 ms p99 |
| Key plus frame | The goal of a normal file |
| Counting lines, in one thread, without the disk | ≥ 4 GiB/s |
| Searching a literal, without the disk | ≥ 1 GiB/s |
| Opening 1 GiB that is borrowed, already in memory | ≤ 400 ms, and ≤ 3 % of its size in memory |
| Allocations after creation | 0 |

## How it will be checked

- A slow model has the whole file in an array, of some KiB, with pages and windows of a few bytes. Edits, jumps, slides,
  undo and saving are compared with it, and it feeds a fuzzer.
- The function that reads, in the tests, answers "not yet", or fewer bytes, or an error, by chance.
- The file of the tests changes, grows and is cut between two calls.
- A source that makes its bytes when they are asked, with 1 TiB and with a place after 2^32 in each operation, also in
  32 bits.
- A borrowed text goes through every test of the text, as another way to open the same document.
