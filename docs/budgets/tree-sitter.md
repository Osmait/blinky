# tree-sitter: finer colours for small files

What E7 found is in [0010](../adr/0010-tree-sitter-in-a-block.md). This is a library of its own, `blinky_treesitter`, with its header `include/blinky_treesitter.h`. An app that does not link it pays nothing.

It uses `blinky.h` as any app does: snapshots and their text, the changes of a command, and `blk_given` for what it
answers. So another parser can do the same from outside. Of the core it takes three things, and `tidy` refuses any other:

- `base`: arenas, assertions, and which letters are letters for the scanners of the grammars.
- The engine of patterns, `rules/pattern*.h`, for `#match?`.
- `api/convert.h`, only in `conditions.c`: that engine reads the text of a document as the core does.

They are not in `blinky.h`, so for now it goes with the static library.

`cmake --install` does not leave it, and `build.zig` does not have it: an app gets it with this repository inside of its
own. Each language is one more library, and the app links the ones that it uses:

```cmake
set(BLK_TREE_SITTER ON)
add_subdirectory(blinky)
target_link_libraries(app PRIVATE blinky::blinky_treesitter blinky_ts_c blinky_ts_json)
```

## Who has what

| Object | What it has | Who uses it |
| --- | --- | --- |
| `blk_ts_language` | A block with one compiled query, its patterns, and the number of the app for each name of a colour | Nobody changes it once it is made, so all the documents of that language share it, in any thread |
| `blk_ts_parse` | A block of the size that the app gives, 64 MiB for the limits of 0010, with the parser and the tree. The edits that the tree has not seen, and room for the tokens of one answer | One document. The writer calls `edited`, `begin` and `publish`, and one thread at a time calls `run` |

Everything is reserved when they are created. The block is the only place where tree-sitter allocates. What it gives is
always at a multiple of 16, as what `malloc` gives, because the scanners of the grammars believe that they have that one:
1 MiB of C takes 29.0 MiB of the block, and with multiples of 8 it took 28.4.

The writer may call `edited`, `begin` and `publish` while another thread is inside of `run`. One atomic number says whose
turn it is, and it is the last thing that each one writes: until then nobody else touches the tree, the snapshot or the
answer. So `BLK_BUSY` is an answer, and not something that the app has to know before it asks.

## A key

1. Before the command, the app takes a snapshot. After it, `edited` writes down each change, 36 bytes. It needs the text of
   before for one number: the column in bytes of the old end. It does not call tree-sitter.
   A command with several changes has one of those for each piece of the text that is different, from the last one to the
   first: then every place is one of the text of before, and nobody needs the texts in between, which are gone. So what is
   between two cursors is not read again. In 1 MiB of C the colours are there 2.8 ms after a key with one cursor, 2.8 with
   two and 3.6 with ten, and `edited` takes 1, 2 and 6 µs. With one change for all, two took 105 ms. That is still so with
   more than 32 pieces since the last text: the other half of the list is for the commands that come meanwhile. The pieces
   are joined on the stack, 512 bytes, with `src/base/pieces.h`, as for the servers of languages. An editor adds one to
   the version for each letter of a text that comes at once, so what says that no command is missing is the version from
   before all of them, `blk_document_changes_since`. If one is missing, or the text of before does not add up, the next
   text starts from zero.
2. `begin` takes the snapshot of now and the list of edits. If there were more than 64, the tree is dropped and the next one
   starts from zero.
3. `run` goes on for the steps that the app gives, in any thread, and says if there is more. First it parses. Then it
   looks at the parts that may have other colours: the ones of the edits, and the ones that tree-sitter says are different
   between both trees, up to whole lines. In a very long line it is 1 KiB at each side, and all of a word, string or comment
   that was edited, because a condition may look at all of it. After opening it is the whole text, 64 KiB at a time.
   A condition over several nodes may change the colour of the ones that were not edited. So with a query that has one, each
   part first grows up to the end of the matches that touch it or what is beside it. The query runs once more for that, over
   the part, or only over its two ends if it has more than 4 KiB. Of our queries only the one of Zig has one, and a key takes
   the same there: 0.88 ms in a file of 1 MiB.
   Finding their colours goes in steps too, and they count for the same limit: a text with 48,000 open brackets kept a
   thread for 1.4 s in one call before, and now for 6 ms at the most.
4. `publish` gives one part of them to `blk_given`, with the version of the snapshot. What was written meanwhile moves it
   there. The colours of the other parts stay.

## Which colour a letter has

A query may say several things of the same letters: the last pattern that matches wins. Most files of the grammars expect
that and a few the contrary, as the one of Go, so the module brings its own copies in one order. What is inside of
something longer covers it. The answer has them flat, in order and none over another, so that a letter has one
number. A name such as `function.method` that the app does not know is asked again as `function`.

`#match?`, `#not-match?`, `#eq?`, `#not-eq?` and `#any-of?` are looked at here. `#is-not? local` needs the
file of locals, which no query of ours brings, so it is always true. Any other one makes `blk_ts_language_create` fail,
and does not pass in silence. One over a capture that repeats holds only if it does for each one of its nodes. A pattern
has 100,000 steps for each node, and one that needs more holds neither with `#match?` nor with `#not-match?`.

tree-sitter gives a match once for each one of its nodes, and each node is looked at once: 24 KiB say how far each one of
the 1,024 matches that may be open was looked at. That work counts for the steps of a call, 100 of a pattern for each one,
and a call may end between two nodes of the same match. It does not count for the steps of the text: every node has a limit,
so it always ends. Before, 2,000 comments in a row with one `#match?` did 1,063 million units of work in one call, and now
all of the calls do 0.9 million.

## When it does not fit

| What ends | What happens |
| --- | --- |
| The block | It is dropped whole. If there was an old tree, it is tried once more from zero. If not, it gives up: the colours of before stay and move with the text, until the app asks or the text has half the size |
| The steps of one text | The same, without trying again. A text has 500, and 500 more for each KiB, up to the `steps_max` of the app |
| Any of them, and not for the size of the text | The next change is tried. See below |
| The stack of the thread | As a full block. The app says how much `run` may use. If that is more than all that there is under it, the last 32 KiB of the addresses are the end |
| The room of the tokens | The part is cut in two, where a token starts |
| The size of the text | Over the limit of its language, `begin` says so and does nothing. The app may choose another limit |

Some wrong texts never end, as `return(<a /b} c={d}>e ` in TSX: tree-sitter asks for more memory with each step and does not
advance. The original does the same. With the steps of the largest text of the app, those 22 bytes took seconds. Now they
take 510 steps, some 40 to 80 ms of the other thread for each key until they are corrected. Files take up to 26 steps for
each KiB, tokens of one letter some 50, and 48,000 open brackets take 821. In 3,600 files of nine languages none took a
twentieth of what it has.

The size is only the reason if the app gives less than 100 steps for each KiB, or less than 512 bytes of the block for each
byte. Only then the text waits until it has half the size. With any other reason, as brackets that are too deep for the
stack, the next change is tried, because it may correct the text.

## What our copy changes

- The files of `modules/treesitter/private.patch`: to go on exactly after a pause, and to look at the stack. A query keeps
  the depth of a match in 32 bits: with 16, one that started deeper than 65,535 levels never ended when it failed, and
  each node looked at all of them. 80,000 operators in one expression took 77 s, and now 0.6 s. And what changed between
  two trees is looked for inside of every node that is not the same one in both: the original goes past the ones with the
  same kind, size and state, and in C++ a word inside may have gone from a type to a value. It costs 5% more instructions
  in 1 MiB of C and 3% in C++, and some 1.3 ms more after a letter, which took 10.
- A match whose pattern has a condition is given when it ends. The original gives the first nodes of one that still grows,
  so a condition over a list or a group was asked with a part of it, and a word had a colour that it does not have.
- All its names have a prefix, and so do `malloc`, `calloc`, `realloc` and `free` in every grammar. A check of the objects
  refuses one that asks libc for memory.
- `iswalpha` and the like are ours, with the tables of `base`, so the locale of the app changes nothing.
- `setjmp` is in one file, `block.c`. `STYLE.md` has to allow it there and nowhere else.

## Goals

They are the ones of section 10 of the plan, and do not change after measuring: after a key in C, up to date in another
thread in 5 ms p95 at 1 MiB. `edited` takes less than 5 µs. Nothing of it runs inside of a key.

## Still open

- **The goal is not met in C**: 13 to 53 ms with real code, in `docs/benchmarks/phase-4-tree-sitter.md`. The original of
  tree-sitter takes the same.
- HTML and Markdown, whose grammars are not on this computer.
