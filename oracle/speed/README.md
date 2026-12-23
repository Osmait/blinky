# E6: how fast Monaco is, and how much memory it takes

This is the harness of E6 in `PLAN.md`: section 7 asks the question, section 10 has the protocol, and G4.4 has the goals.

**It ran with the file of 52,000 lines** on December 23, 2026: `docs/benchmarks/phase-4-monaco.md`. The other 2,520 runs have not.
The owner confirmed the goal the day before (O8), before seeing any figure. `--confirmed` says so,
and `--small` only shows that it works: its table says that it is not a result.

`PLAN.md` does not say where E6 goes. It is here because `tidy` accepts JavaScript only in `oracle/`, and because the rest of
what runs Monaco is here too. The part in C is in `bench/`, with the one of Blinky.

| File | What it does |
| --- | --- |
| `run.mjs` | Runs it all and writes one JSON file, with every sample, the versions and the settings |
| `table.mjs` | Makes the tables from that file |
| `against.mjs` | Puts them beside the ones of `bench/scenarios.c`, with how many times faster each one is |
| `check.mjs` | Proves that each time is the time of what it says. It measures nothing |
| `settings.mjs` | What is measured: texts, sizes, functions, limits, and how many samples |
| `page.js` | The scenarios, inside of the page |
| `clock.js` | Times everything that Monaco leaves for later |
| `browser.mjs` | One Chromium, with its limit of memory, its core and its memory figures |
| `find.mjs` | Apart from the rest: how fast V8 finds a pattern, for `bench/find.c` |
| `server.mjs` | Gives the page Monaco as it was compiled, the grammar and the data |
| `../../bench/monaco.c` | Writes the texts, the edits and the places that Blinky is measured with |
| `../../bench/scenarios.c` | The same scenarios with Blinky, through its public API |

```sh
export CHROMIUM=$(ls ~/.cache/ms-playwright/chromium_headless_shell-1255/*/chrome-headless-shell)
limit="systemd-run --user --scope -q -p MemoryMax=6G"
$limit node oracle/speed/run.mjs VSCODE DEFINITIONS e6.json --confirmed   # Everything.
node oracle/speed/table.mjs e6.json                                       # Its tables.
$limit node oracle/speed/check.mjs VSCODE DEFINITIONS                     # After any change here.
```

VSCODE and DEFINITIONS are the ones of `../README.md`. Each Chromium gets a limit of 6 GiB of its own, without swap.
`--list` shows the runs without doing them: with nothing else they are 2,660. `--kinds code --sizes 52000l` leaves the 140 of
the file of G4.4. If it stops in the middle, the same command goes on from there.
A page that never started is a fault of the harness and not of Monaco: it is tried again, and there is no JSON until it runs.

## What a sample is

Every step of every scenario is one sample, with these times in microseconds:

| Time | From | To |
| --- | --- | --- |
| `call` | The command | It returns, and the promises that it resolved have run |
| `frame` | There | Monaco has written the page in the next frame. Only what Monaco runs, and not the wait for the frame |
| `paint` | There | Chromium has done the style, the layout, the paint and the commit of that frame |
| `shown` | The command | The same end as `paint`, by the clock, with every wait. What a person sees |
| **`work`** | The command | The colours of the rows on the screen are right and painted. Only what Monaco runs: `call`, `frame`, and what comes after |
| `ready` | The command | The same end as `work`, by the clock |

**`work` is the one to compare.** Section 10 says that only the model and the view are counted and that painting is measured
apart. `table.mjs` shows it if nothing else is asked for, and shows another one with its name.

### When a key ends

Not when the call returns: Monaco changes its model there, and writes the page later, in a frame. After the command, the
harness asks for a frame too. Monaco asked first, so its callback runs first. From inside of that frame the harness sends itself
a message. The style, the layout, the paint and the commit are part of the task of the frame, so the message arrives after all of
them.

A key may need a second frame. Monaco paints the letter at once with the colours that it guesses, and gives the line its
real ones in idle time. `shown` is the first frame, and `work` and `ready` go on until the right colours are painted.

`check.mjs` proves both: a trace of Chromium says that in each sample the frame, its layout, its paint and its commit are inside,
and that none ends after it. While measuring, one sample in 20 is compared with the page, out of its time: the rows that are there
have to be the ones of the view model. A key that writes nothing, or a step without a frame, ends the run with an error.

What is not there: the threads that turn the paint into pixels, and the way of a real key through Chromium until Monaco
hears it. Blinky has neither.

### What Monaco leaves for later

Monaco works in timers, idle time, frames, messages to its own window, and a worker. `clock.js` wraps all of them before Monaco
loads, so each callback is timed, and it is known when nothing is waiting.

- What runs before the end of a sample is in its `work`.
- What runs between two samples, or after the last one, is `outside`. It has a table of its own. Leaving work for later makes a
  step faster, and it is seen there. A key in another place is undone at once, so a part of what it left runs with its undo: `apart`,
  in the JSON, has the undo and going from one place to another.
- An opening also has the time until the whole file has its colours (`wholeWork`, `whole`), and until nothing is waiting, with
  folds, brackets and links (`settledWork`, `settled`).
- Wrapping is not left for later: Monaco wraps the whole file while it opens it, so it is in `call`.
- Before each scenario the whole file has its colours and the page is quiet.
- What the worker does is not in `work`, because it is another thread. Its answers are.
- As a check from outside, `thread` is how much of the processor Chromium says that its main thread used in the whole step.

## So that it is fair

- **Warm-up.** Blocks of steps run until the middle of one is within 5% of the one before, twice in a row, and 12 blocks at most.
  The middles are saved, and the table says when it was still getting faster. An opening has two before the first sample.
- **The clock.** `performance.now` goes in steps of 100 µs in a common page. This one is isolated (COOP and COEP), so they are
  of 5 µs. It is measured in each run and saved, and a run with more than 10 stops. Blinky uses a clock of nanoseconds, and a sample
  of Monaco is rarely under 200 µs.
- **Frames.** Chromium paints as soon as it can, and not 60 times each second. Otherwise the processor would rest before each key, and
  Monaco would start each one slower than Blinky, which is measured without a pause.
- **Garbage.** Nobody collects it while samples are taken, and nobody avoids it: if it falls in a key, it is in that key, as it is for
  a person. Before each opening it is collected, out of the time, so that one does not pay for another. Collecting on purpose is
  saved apart, as point 7 of the protocol asks for memory that is recovered.
- **One process for each run**, so the order of the scenarios does not matter. Each round goes through all the variants, and the next
  one goes backwards.
- **The computer.** A run counts if everything else used less than 20% of the computer before, during and after. Otherwise it is
  repeated, three times at most, and the table says how many did not count.
- **The core of point 2.** All of Chromium is pinned to one, as the protocol says. The threads that collect garbage, paint and
  compile compete there with the one of the page. `--cores apart` gives that one a core of its own and two to the rest. See the questions.
- **The network.** When any network of the computer changes, Chromium drops its requests, even the ones to the computer itself, and
  Monaco loses a file. Nothing is asked for inside of a sample, so the page is opened again, five times at most, and the JSON says how
  many it took. Otherwise it would be written as something that Monaco could not do.
- **The same functions**, in the table below, and `saw` keeps what was really there: folds, brackets, colours, rows. A function
  that Monaco turned off by itself is named beside each figure.
- **The compiled Monaco** is the one of the pinned commit, as separate files and without making its names shorter. The files that
  phase 0 changed are served from their originals. The JSON has the hash of all that was served.

## The data

`bench/monaco.c` writes it with the code that the measurements of Blinky use, so nothing is made twice:

- The six kinds of text of `bench/corpus.c`, with its seed, at 1, 10 and 100 MiB.
- The start of the text of code with 52,000 lines, about 3 MiB, for the file of G4.4.
- The 50,000 edits of `bench/session.c` for the state `edited`. Monaco makes them in its model, with undo, before the editor shows it.
- 2,000 places by chance, for keys and scrolls, and two lists of 10,000 pieces of a line, for decorations.

**The text of Monaco is compared with the one of Blinky**, by its hash, before the first key. A run with another text stops.

## The scenarios

| Scenario | One step in Monaco | What Blinky has to do in the same step |
| --- | --- | --- |
| Open | The bytes become a text of JavaScript (`decode`, apart). Then `createModel` and `setModel`. The garbage of the one before was collected | Create the document from the bytes, its editor and its view, and give the first frame, with the colours of its rows. Then all the colours, folds and brackets, in steps |
| Typing | One letter after another of `value = other(1);` and Enter, 180 in one place, and then another place. The commands of typing, with what closes brackets and indents | `blk_editor_do` with the same letters in the same places, the colours of the rows on the screen, and the frame: which rows changed, and their pieces |
| Key in another place | The letter `a` where the cursor was put, with its row in the middle of the screen, and then undo, out of the time | The same |
| Scroll of 3 rows, scroll of a page, scroll to any place | `setScrollTop` by 3 rows, by 60, or to a row by chance | Move the scroll and give the frame |
| 10,000 decorations | Put them all, change them all for others, and take them all out. Half change the text, and half are behind it. Then typing and the scroll of 3 rows with them there | The same with its decorations, and the frame |
| Collect | Collecting the garbage of everything, 10 times | Recovering its memory on purpose |
| Memory | See below | The same moments |

The screen is of 120 columns and 60 rows, as the frame of section 10. Percentiles are the ones of `bench/report.c`: of 1,000
samples in order, p99 is number 990. Each figure is the median of the five rounds, as in `docs/benchmarks/`.

| Samples in each round | Open | Typing | Key | Each scroll | Each one of decorations |
| --- | --- | --- | --- | --- | --- |
| 1 MiB and 52,000 lines | 25 | 900 | 300 | 500 | 40 |
| 10 MiB | 10 | 900 | 300 | 500 | 40 |
| 100 MiB | 3 | 900 | 300 | 500 | 40 |

**With fewer than 100 samples p99 is the worst one**, and the table says so. That is the case of every opening.

## The functions that are on

Blinky has them at the end of phase 4, which is when G4.4 closes. `settings.mjs` has the options.

| On in both | Off in both, and why |
| --- | --- |
| Closing brackets and quotes, indentation, surrounding | Completion, parameter hints, hints, code lens, ghost text, code actions, hover: phase 5 or later |
| Monarch colours of the whole file, with the grammar of C | Minimap, drag and drop, menus: work of the app |
| Tree of brackets, their colours, matching, and guides | Cursor that blinks and smooth scroll: they move by themselves, and would be counted in a key |
| Folds, sticky scroll, guides of indentation | Guessing the indentation: Tab would do another thing in each text |
| Links, marks of Unicode, colour boxes, words like this one, the same selection | Semantic tokens are on, but nobody gives any: that is a server |
| Glyph margin, line numbers, lanes of the ruler, current line | |

## What Monaco turns off by itself

| What | From | With `limits off` |
| --- | --- | --- |
| Colours, folds, sticky scroll, words like this one, **and wrapping** | 20 Mi letters or 300,000 lines | On: `largeFileOptimizations` |
| Drawing a line | 10,000 letters | Whole: `stopRenderingLineAfter` |
| Colours of a line | 20,000 letters | On: `maxTokenizationLineLength` |
| Folds | 5,000 | 65,000, the most that `foldingMaximumRegions` accepts |
| Tree of brackets, their colours and guides | 5,000,000 letters | **Still off: it has no option** |
| Links and marks of Unicode, which are of the worker | 50 Mi letters | **Still off: it has no option** |

So from 10 MiB on Monaco does less than Blinky in both variants, in every kind with more than 5,000,000 letters. The table says
it in each row, from what was seen and not from the options.

## Memory

First a small text is opened, decorated and closed, so the code of Monaco is ready and counted apart. Then the garbage is collected
and the memory is read. After that the file is opened, with all its colours, folds and brackets, and it is read again. Then with
10,000 decorations, and after closing it. In the state `edited`, the undo of the 50,000 edits is there.

| Figure | What it has |
| --- | --- |
| In use | After collecting: the objects of JavaScript, what Chromium keeps for the page, and the arrays out of the heap, in the page and in the worker. **Less the empty editor** |
| Reserved | The same with the parts of the heap that are free |
| Process | The memory of the process of the page (PSS), less the empty editor. Also code that was compiled, and what is painted |
| Peak | The most that the process had (`VmHWM`) from the moment before the file arrived until it was open with everything, less the empty editor. It has the bytes of the file and the garbage. The one with decorations is only in the JSON: this harness puts them many times |
| Chromium | All its processes, from the group of the system. It is only in the JSON |

Monaco has no old versions (snapshots) to hold, so that figure of point 4 does not exist for it. What Blinky has to count is what
it reserved and what it uses, for document, undo, editor, view, colours, folds and decorations, but not the text of the app.

## How it is known that each time works

`check.mjs` runs each scenario twice and compares them, by the processor that the page used and by the clock. In a busy computer
the clock says nothing, so that comparison is not judged there, and the program ends with 3 instead of 0. Then it makes something slower on purpose, by a known time, in half of the
samples of a run: Monaco changing its text, writing its rows, colouring a line, moving the scroll, changing decorations or reading
the file, Chromium between the layout and the paint, the collection of garbage, and work left for later. The time that has to notice
it must be that much longer in that half, and the ones that have nothing to do with it must not. For the memory, it keeps 40 MiB more.

## Questions for the owner

Each one has what the harness does until it is answered.

1. **O8.** Is it 2× at p99 for opening, a key and a scroll step? **Yes**, on December 22, 2026.
2. **Which file is the one of 52,000 lines?** No document says it. *Now: the first 52,000 lines of the text of code.*
3. **Which time is compared?** `work` leaves out the painting of Chromium, but Monaco writes its page inside of `frame`, and Blinky
   writes none: it gives pieces. That part cannot be taken out without changing Monaco. *Now: `work`.*
4. **When is a file open?** In the first frame, with the right colours on the screen, or with the whole file ready? *Now: with the
   colours of the screen, and the others are saved.*
5. **Does turning UTF-8 into a text count in the opening of Monaco?** Blinky checks the bytes as part of its own. *Now: apart,
   in `decode`.*
6. **One core, or one for the page and two for the rest?** The protocol says one, and it makes Monaco pay for the threads of
   Chromium. *Now: one, and `--cores apart` is there.*
7. **Wrapping, on or off?** The plan does not say it. Monaco comes with it off. *Now: both, which doubles the runs.*
8. **What are the functions of "everything on"?** *Now: the ones of phases 2b to 4, in the table above.*
9. **What to do with the two limits that have no option?** The harness could change Monaco to lift them, but then it is not Monaco as
   it comes. *Now: they stay, and the table says it.*
10. **Which language?** The kinds of text are not of any. *Now: C for the six.*
11. **Which figure of 10,000 decorations is the one of the goal?** *Now: putting, changing and taking them out, and a key and a
    scroll with them.*
12. **Which scroll is the step of the goal?** *Now: of 3 rows, of a page, and to any place.*
13. **Are 3 openings of 100 MiB in each round enough?** Their p99 is the worst of each round. *Now: yes.*
14. **What should a run of 20 minutes, or of more than 6 GiB, be?** With `limits off` it may happen at 100 MiB. *Now: it is
    written as something that Monaco could not finish, and it is no figure.*

## What it does not say

- What Blinky takes. That is `bench/scenarios.c`, with the same texts, places and steps. Of the functions above it does not have
  yet the links, the marks of Unicode, the colour boxes, and the words and selections like this one, and the sticky scroll is only
  in a scenario of its own. Its figures have to say so while they are missing. It gives a frame and paints nothing.
- Nothing about the Monaco that people install, which is joined in one file with shorter names. It should run the same once it is
  loaded, and loading it is not measured. Nobody has checked it.
- Nothing about a screen: this Chromium has no window, and it paints with the processor.
