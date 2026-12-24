# The difference of two texts

Phase 5a. What changed from one text to another: lines, the parts of them, and lines that went to another place. It is
the default diff of Monaco (`defaultLinesDiffComputer`), and G5.1 asks for the same answer in its 58 fixtures.

## Parts

Each one only knows the ones before it.

| Part | What it does | In Monaco |
| --- | --- | --- |
| Sides (`diff_side.c`) | What the others share: a list of lines or of letters, the changes between two of them, and how much work is left | `diffAlgorithm.ts`, `lineSequence.ts` |
| Lines (`diff_lines.c`) | Reads both texts once, and gives equal lines the same number | `perfectHashes` |
| Slice (`diff_slice.c`) | The letters of some lines, in units of UTF-16 | `linesSliceCharSequence.ts` |
| Table (`diff_table.c`) | The changes of two short sides: less than 1,700 lines together, or 500 letters | `dynamicProgrammingDiffing.ts` |
| Walk (`diff_walk.c`) | The changes of two long ones | `myersDiffAlgorithm.ts` |
| Align (`diff_align.c`) | Chooses one of those two, in memory that is used again | |
| Shift (`diff_shift.c`), join (`diff_join.c`) and words (`diff_words.c`) | Move and join the changes until a person can read them | `heuristicSequenceOptimizations.ts` |
| Refine (`diff_refine.c`) | The changes of letters in some lines | `refineDiff` |
| Moves (`diff_moves.c`) | Lines that went to another place | `computeMovedLines.ts` |
| Diff (`diff.c`) | All of it, step by step | `defaultLinesDiffComputer.ts` |

## Memory

**The app gives it once**, with its limits, and the same object serves for any number of pairs of texts. Nothing is asked
for later. The texts are not copied: they are read from two snapshots, so somebody can write in the documents meanwhile.

What the usual limits take (`bk_diff_usual_limits`), for lines of 40 bytes. `diff_test.c` checks it.

| Lines of each text | Memory |
| --- | --- |
| 1,000 | 1.5 MiB |
| 10,000 | 9.3 MiB |
| 100,000 | 22.6 MiB |

| What | How much |
| --- | --- |
| Each line of each text | 32 bytes: its number with and without the blanks at its ends, where it starts, and its sizes |
| The desk | One piece that each work uses after the one before: the table of equal lines, the table of all against all (212 KiB), the walk, and the moves. It is as large as the largest one |
| The letters of the change that is being compared | 2 bytes for each unit of UTF-16, and one bit |
| The answer | 24 bytes for each change and 16 for each part |

Monaco keeps an object for each group of equal letters that it finds, and all that it ever had. Here a group goes back
when no way uses it any more. How many are alive depends on what is compared:

- **Lines**: about one for each group of the answer, as few lines are equal by chance. 9,120 with two texts of 100,000
  lines and 9,071 changes.
- **Letters**: many more, because many ways find equal letters by chance. In lines of 40 bytes that are together, with
  another word in each, twice as many lines have three times as many groups. `diff_long_test.c` checks the
first two:

| Lines together | Groups alive | Room with the usual limits |
| --- | --- | --- |
| 100 | 10,591 | 16,384 at least |
| 200 | 33,048 | 65,536 for 10,000 lines |
| 400 | 101,097 | 100,000 for 100,000 lines |

A group is 20 bytes, so memory for all of them is not the way out. When they do not fit, the walk writes the changes of
the way that got farthest, and starts again after its last group. The answer may be a little longer than the shortest
one. In the blocks that were measured, from 400 to 6,000 lines, it had as many parts as with memory for all, and it took
less time: 2 s and not 13 for 3,000 lines.

Two texts that share little are the worst case, because it starts again many times: 260,000 letters took up to 18 s
without a limit of steps, and 7 to 8 s with 500 million. Before, they were one part after half a second.

## When something does not fit

**There is always an answer, and the answer is always right**: with its changes, the first text is the second one. What it
loses is detail, and it says so.

| What does not fit | What happens |
| --- | --- |
| The lines of a text (`lines_max`) | `BK_LIMIT_REACHED` when it opens. It is the only error |
| The letters of a change (`units_max`: 262,144 at most with the usual limits) | Those lines are one change, whole: `is_coarse`, unless one text has none of them, as then there is nothing to compare |
| The groups of the walk (`snakes_max`) | The changes that it has are written, and it starts again after them: `is_coarse`, as there may be a shorter answer |
| The changes of the walk (`pairs_max`) | The last one goes up to the end of those lines: `is_coarse` |
| The parts of the answer (`parts_max`) | The last part goes up to the end of both texts: `is_coarse` |
| The changes of the answer (`changes_max`) | The last change has all the parts that are left: `is_coarse` |
| The moves, their changes, or the lines that are the same (`moves_max`, `mappings_max`) | Some moves are not there: `lacks_moves` |

## Time

Monaco stops by the clock, after 5 seconds in its editor. The core has no clock, so the app gives **a number of steps**
(`steps_max`). A step is a cell of the table, a diagonal of the walk or a comparison, so the same texts always have the
same answer. When they end, the answer is the one that Monaco has when its time ends, and `is_late` says it: what was
being compared is one change. If the walk had started again for want of memory, what it wrote before stays. If it was
looking for moves, some are not there, and `lacks_moves` says that; Monaco says nothing.

**A good number is 500 million.** V8 does 420 to 560 million of these steps in 5 seconds, with the same loop, and the
core does 60 to 110 million in a second, with other programs running. That was measured in one computer, in December
2026.

The walk leaves out what cannot change the answer. When a diagonal gets to the end of a side, the one next to it does in
the next round, and so on up to the last one, so nobody looks again at it or at the ones farther away. Monaco goes over
all of them in every round. The first 4,096 rounds do it here too: in them the steps are the same, and so is an answer
that is late. A line that changed next to many new ones, in a file of 1,000 lines:

| New lines | All the diagonals | Without the ones that ended |
| --- | --- | --- |
| 1,000 | 0.8 s | 0.07 s |
| 2,000 | 3.1 s | 0.09 s |
| 3,000 | 6.9 s | 0.12 s |
| 10,000 | more than 60 s | 0.21 s |

A long difference does not stop the app: `bk_diff_run` does some work and says whether there is more. The work is
counted in letters or lines. What cannot be cut is one pass over the changes of some lines after they are compared, and
putting the moves in order.

## How it decides

| Case | Answer | Where it comes from |
| --- | --- | --- |
| Lines that only differ in the blanks at their ends | They are the same line, and then their letters are compared, unless the option ignores them | `scanForWhitespaceChanges` |
| Which letters are compared | Units of UTF-16, as in Monaco: its limits (500, 100, 20...) count them. The parts grow at the end until no letter is cut | `docs/DIVERGENCES.md` |
| The score of an equal line in the table | `1 + log(1 + length)`, in numbers of 64 bits. The logarithm is the one of FDLIBM, as in V8: the last bit decides which of two ways is better | `defaultLinesDiffComputer.ts` |
| Diagonals that the walk of Monaco never wrote | It reads something that is not a number, and that diagonal starts again. It is the same here, because the answer depends on it | `FastInt32Array` |

## How it is checked

- `oracle/diff.mjs` records the answers of Monaco: its 58 fixtures with up to ten groups of options each, the texts of its
  unit tests, and 874 pairs made by chance. `diff_replay` plays them, and any other file that the oracle writes.
- The steps of Monaco are counted in the same places, so an answer that is late is the same one too, but for a walk of
  more than 4,096 rounds.
- `tests/features/walk_model.c` is the walk with all its diagonals, and any two sides have the same changes with it.
- Whatever the texts are, `diff_fuzz` checks that the changes make the second text, that they are in order, that no letter
  is cut, and that the answer does not depend on how the work is divided or how the text is stored.
