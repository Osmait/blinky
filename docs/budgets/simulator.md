# The simulator

A whole app over the public API, driven by one number. The tests, the models and the fuzzers of each part passed while
people reported 460 errors, and the ones that got past them were of parts that work together: a question of `:s///c` that
is open while another window deletes lines, a paste that waits while the file is changed for another one, an answer that
comes late. Here anything may happen between two other things. It is what `VOPR` is for TigerBeetle.

## What it has

- One or two documents, with colours, brackets, indentation, tokens of a server, decorations and anchors. Sometimes with
  little room, and with few steps of undo.
- Up to three editors: some with a view, some with the keys of Vim, and each one with proposals, arguments, format,
  suggestions, a proposed change and folds, or without some of them.
- Find with its replace, the marks of a word, and snapshots that are saved by parts while the text changes.
- A client of LSP, and a server that is made up. The server keeps the text that it was told, which has to be the one of
  the document. It answers late, out of order, with an error, with places out of the text, with something that nobody can
  read, or never. A rename changes another file than the one where it was asked. The app stops it, or its process ends by
  itself. One of each four does not ask for what changes, and has the text of the last save.
- An app that shows another window when Vim asks for it, while keys, the rest of a line or an insert wait. Nothing of that writes in
  the text that was left.
- A clipboard that answers later, an app that gives room, refuses it, or changes its mind, and a system without memory.
- Two windows of Vim that share the registers, the macro and the last change: one waits for the last key of a command
  while something is typed in the other one.

A window that changes its size may have something else to do before anybody paints it: most of its lines have other rows then,
and only a guess says how many. What it answers meanwhile is compared with an app that did paint in
`tests/api/frame_before_model.h`.

What an app does later is an event in a queue. An action adds it, and the seed chooses after how many actions it happens.
There is no clock, no thread and nothing random but the seed, so the same seed is the same run in every computer.

## Runs, steps and choices

A run (`run.h`) is a number for how everything is made and a list of up to 400 steps. A step is an action and 64 bits of
choices, and it does not depend on the others: any of them can be taken away, and the rest is still a run. Small choices
are the simple ones, so `0` is always the plainest case. An action that takes more than 64 bits gets new ones that come from
those, inside of `sim_choose`: a number that has ended is zero for ever, and what is chosen last would always be the first of
everything. One step of each twelve needs them. In each run some actions come six times more than usual and
others never do: with all of them always, what needs several of one kind would hardly happen.

The fuzzer gives the same steps with its bytes: 8 for how it is made, and 6 for each step, where the bits that lack come from
the others.

## What is always so

After each call, in a model that knows what the header says and shares no code with the core:

- The answer is one that the header allows for that call.
- The text is the one of before with the changes that `blk_document_changes` tells, and it is UTF-8. The same `content` is
  the same text, always.
- What was refused changed neither the text nor the cursors, unless the header says so.
- Every place that the core gives is in the text and between two letters: cursors, links, tab stops, anchors, decorations,
  folds, what was found, what is asked to a server.
- A letter that is typed is before the cursor.
- What `blk_document_edit_room` promised fits, and undo of several edits of one step gives back the text of before them.
- Replacing all with the box is one step of undo, whatever came between its parts.
- A text that was given to a call is the one that `--say` printed: each step has its own place for the ones that it makes.
- What is done in the background ends in a number of parts that depends on the size of the text.

After some of the calls, as it takes longer: each view has a frame, whose rows are in order, whose pieces have the text of
the document, and whose letters have the token that a server gave for them. At the end nothing waits any more, undoing
everything gives the first text, redoing gives the last one, and closing everything leaves no memory nor any anchor taken.
An action that needs more than 5 seconds of processor does not end.

## Limits

| What | At most |
| --- | --- |
| Documents, editors and snapshots at the same time | 2, 3 and 4 |
| Cursors of an editor | 12 |
| A text | 256 KiB. A longer one ends the run, and is no error |
| Different texts in a run | 4,096. The next ones are not compared |
| Events that wait | 64. Another one is lost, as an answer that never comes |
| Memory | Some 5 MiB, static. What the core takes is what an app would give it |

## How it is used

```
simulator 7                          # One seed. If it fails, the shortest list of actions that still does.
simulator --say 7                    # Each action and each call. Here, and not in another process.
simulator --seconds 60 1000          # From that seed on.
simulator --say "x0 edit:e undo:0"   # What a failure printed.
simulator --bytes FILE               # What the fuzzer left.
simulator --pairs 40 1               # Every pair of actions, forty times each.
```

Each run goes in a process of its own, so one that stops the program ends only that one. When it fails, halves of the list
are taken away while the rest fails in the same way, then smaller parts, then one by one, and then the choices get
smaller. It takes 20 seconds at most (`--shrink`). Most of them end with two to ten actions.

`simulator_test` runs fixed seeds in every preset, and what was found before. `simulator_fuzz` is the same with libFuzzer.
To look for more, an optimized build runs five times more seeds than one with sanitizers: `--preset gcc`.

## What was found before

Each run of the list `found` of `simulator_test.c` failed once, and passes since its correction. But it has numbers, and what a
number does changes when an action learns something or a list of keys grows. Then the run does something else, passes, and
nobody sees that it is of no use any more: four of 24 were so. So each one says the situation of `src/base/seen.h` that is at the
place of its correction, and `simulator_found` fails if the run ends without getting there. Only the builds with
AddressSanitizer know it. In the others the run only has to pass.

- A run that does not get there needs another one in its place, and not another situation. Take the correction away by hand, look
  for one that fails, and see that it passes with the correction.
- A situation says little if any run gets to it. `BLINKY_SEEN=FILE simulator --pairs 1 1` writes the ones of each pair: one
  that more than some of each hundred get to is of a place that is too wide.
- It does not prove that the run fails without its correction, as two corrections may see the same error. That is only known by
  taking them away.
- One of an error that was of the simulator has no place in the code, and says why in the same column.

## Every pair

By chance, an action of weight 1 is hardly ever just after another one. `--pairs` goes over all of them: some steps before,
one action, the other one, and some steps after, with the memory of the app failing in some of them. `simulator_pairs_0` to
`_3` do each pair once for a change, and `cmake/night.cmake` forty times with the seed of the day. `--part N --parts N` does
some of them.

## How to add an action

1. Write a function `sim_do_…` in the file `do_….c` of its part. It takes what it needs with `sim_choose`, `sim_place`,
   `sim_words` and the others of `words.c`, and does nothing if there is nothing to do it with. It says each answer with
   `sim_did`, which has the results that the header allows, and everything is looked at there.
2. Something that comes later is `sim_later`, with a function that finds its editor again by its number: it may be closed.
3. Add its row to the table of `actions.c`: its name, how often it comes, and the function.
4. Take the correction away by hand and see that it finds the error: `simulator --seconds 120 1`. Then put what it prints
   in the list `found` of `simulator_test.c`, together with the correction, and a `BK_SEEN(NAME)` where that is.

A new row changes what every seed does. The lists of `found` have names of actions, and stay as they are. If an action chooses
something else with the same number, `simulator_found` says which ones have to be looked for again.

## What it does not see

- An answer that is allowed and wrong: that `dw` deletes a word is of the cases that were recorded from Vim, and where a
  piece is painted is of the model of the view. Here only what is so for any key is seen.
- What needs a large text: time is in `tests/growth/`, and files larger than memory in the tests of `blinky_large`.
- The examples, the package for the web, `blinky_together`, and tree-sitter.
- Two threads. A snapshot is read here by the same one.
