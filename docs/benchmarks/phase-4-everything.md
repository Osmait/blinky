# Phase 4: a key with everything on

G4.2 of `PLAN.md` asks for a key in a file of 52,000 lines, with everything of phase 4 on, in at most 1 ms p99.
**It is not measured yet.** The table has the colours, the brackets, the guides and the folds, and with them it takes
0.82 ms. The scope lines that stay above and the tokens of others came to the program later, as `typing with everything`.

Measured on December 23, 2026, with the protocol of section 10 of `PLAN.md`: a Ryzen 5 5600X, Linux 7.3, gcc with
`-O2 -g`, assertions on. Five rounds in alternating order, one process for each run, pinned to one core. A run only counts
if the computer was less than 20% busy before, during and after. Each figure is the median of the five rounds.
`scenarios code 52000l new on 100` is the program (`bench/scenarios.c`, which says what is on), with the lines wrapped.

A step is what the app does before it paints: the command, the frame, and the guides. Microseconds, p50 / p99:

| What | `9b1119a` | `b8f34f5` | p99 |
| --- | --- | --- | --- |
| **A key while typing** | 669 / 1,022 | **548 / 815** | −20% |
| A key while typing, the first time | 547 / 706 | 479 / 611 | −13% |
| A key in another place | 611 / 848 | 513 / 659 | −22% |
| A scroll of 3 rows | 712 / 914 | 550 / 674 | −26% |
| A scroll of a page | 1,048 / 1,415 | 861 / 1,096 | −23% |
| A scroll anywhere | 1,038 / 1,494 | 874 / 1,146 | −23% |
| The first frame after opening, and what it needs | 3,596 / 3,699 | 3,383 / 3,471 | −6% |
| A key while typing, with 10,000 decorations more | 614 / 1,794 | 497 / 1,263 | −30% |
| A scroll of 3 rows, with 10,000 decorations more | 667 / 796 | 535 / 616 | −23% |

What changed between the two: a closing bracket without its pair does not look at all the open ones again, and the visible
column of a place after letters of ASCII is counted without looking for graphemes.

With 10,000 decorations a key still goes over 1 ms in the worst 1 of 100. The goal does not speak of them, and they are not
the reason: those are the new lines and the brackets typed in one of the five places. The text is made of words by chance,
with more brackets that open than brackets that close. So there are often 150 of them open, which is the most that count,
and then no part of the tree can be played at once: finding where a pair closes goes over its brackets one by one.
