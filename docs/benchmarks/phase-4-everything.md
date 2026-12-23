# Phase 4: a key with everything on

G4.2 of `PLAN.md` asks for a key in a file of 52,000 lines, with everything of phase 4 on, in at most 1 ms p99.
**It takes 0.70 ms.**

Measured on December 23, 2026, with the protocol of section 10 of `PLAN.md`: a Ryzen 5 5600X, Linux 7.3, gcc with
`-O2 -g`, assertions on. Five rounds in alternating order, one process for each run, pinned to one core. A run only counts
if the computer was less than 20% busy before, during and after. Each figure is the median of the five rounds.
`scenarios code 52000l new on 100` is the program (`bench/scenarios.c`), with the lines wrapped.

A step is what the app does before it paints: the command, the frame, and the guides, with the colours, the brackets, the
guides and the folds. "With everything" has besides the lines of the scopes above, and two layers of 331,406 tokens
of others: a server over a parser. Those tokens come from another thread, and putting them is not a part of the key.
Microseconds, p50 / p99, at three commits. The first column was measured two hours before the others:

| What | `9b1119a` | `b8f34f5` | `550aa22` |
| --- | --- | --- | --- |
| **A key while typing, with everything** | | | **518 / 703** |
| A key while typing | 669 / 1,022 | 548 / 818 | 542 / 818 |
| A key while typing, the first time | 547 / 706 | 479 / 612 | 475 / 586 |
| A key in another place | 611 / 848 | 514 / 655 | 509 / 652 |
| A scroll of 3 rows | 712 / 914 | 548 / 672 | 545 / 672 |
| A scroll of a page | 1,048 / 1,415 | 858 / 1,086 | 861 / 1,093 |
| A scroll anywhere | 1,038 / 1,494 | 876 / 1,135 | 875 / 1,138 |
| The first frame after opening, and what it needs | 3,596 / 3,699 | 3,606 / 3,742 | 3,505 / 3,818 |
| A key while typing, with 10,000 decorations more | 614 / 1,794 | 499 / 1,259 | 497 / 1,193 |
| A scroll of 3 rows, with 10,000 decorations more | 667 / 796 | 533 / 622 | 535 / 614 |

Each row of typing goes to five other places of the text, and the place matters more than what is on. So the first row
being less than the second one does not mean that more is faster.

What changed between the commits: a closing bracket without its pair does not look at all the open ones again; the visible
column of a place after letters of ASCII is counted without looking for graphemes; and if some bracket changed, a frame
asks for the ones of the screen at once.

## After 50,000 edits

The same key with everything on, at `9c0adac`, in a file that is new or has 50,000 edits. Medians of five rounds, with the
others using 12% of the computer at the most:

| File | Lines | p50 | p95 | p99 | p99 of each round |
| --- | --- | --- | --- | --- | --- |
| New | Wrapped | 522 | 654 | 705 | 705, 696, 989, 706, 701 |
| 50,000 edits | As they are | 645 | 761 | 943 | 935, 943, 1,101, 932, 945 |
| 50,000 edits | Wrapped | 673 | 803 | **993** | 991, 1,001, 995, 993, 983 |

So the goal is met there too, by 7 µs. One round in five went over it.

## What still goes over

With 10,000 decorations a key still goes over 1 ms in the worst 1 of 100. The goal does not speak of them, and they are not
the reason: those are the new lines and the brackets typed in one of the five places. The text is made of words by chance,
with more brackets that open than brackets that close. So there are often 150 of them open, which is the most that count,
and then no part of the tree can be played at once: finding where a pair closes goes over its brackets one by one.
