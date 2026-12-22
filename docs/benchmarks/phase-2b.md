# Phase 2b: how long a command takes

Measured on December 21 and 22, 2026, with the protocol of section 10 of `PLAN.md`: a Ryzen 5 5600X, Linux 7.3, gcc with
`-O2 -g`, assertions on. Five rounds, one process for each run, pinned to one core. A run only counts if the computer was
less than 20% busy before, during and after. Each figure is the median of the five rounds. `bench/edit.c` is the program.

The texts are real code that was already on this computer, repeated up to 1 MiB, and C also up to 10 MiB. Each command
goes to a place by chance, with the colours of the whole file ready, and then it is undone. The time is of the command
alone: what it does to the text, the cursors, the undo and the colours that it needs. There are 5,000 samples of each
one, 500 of `}`, and 50 of `(` and of the ones with many cursors. At 10 MiB there are ten times fewer, so the p99 of the
rare ones there is just their worst sample.

Section 10 has no goal for this alone. The nearest is a key plus its frame, never above 100 µs p99, which phase 3
measures with the view.

## One cursor

Microseconds, p50 / p99.

| Command | C | TypeScript | Python | HTML | C, 10 MiB |
| --- | --- | --- | --- | --- | --- |
| a letter | 6.3 / 8.3 | 6.5 / 8.6 | 6.3 / 8.3 | 6.4 / 8.9 | 6.9 / 8.9 |
| a quote | 9.2 / 21.1 | 9.3 / 26.1 | 9.4 / 21.4 | 9.2 / 18.3 | 10.0 / 25.4 |
| Enter | 27.9 / 46.2 | 32.4 / 76.5 | 29.5 / 46.0 | 32.9 / 268 | 83.5 / 147 |
| Backspace | 8.1 / 12.2 | 8.2 / 11.4 | 8.2 / 12.1 | 8.2 / 11.4 | 8.9 / 54.9 |
| Tab | 8.4 / 11.9 | 8.7 / 12.1 | 8.5 / 11.5 | 8.9 / 28.0 | 9.1 / 12.8 |
| a paste of ten lines | 11.5 / 17.8 | 9.9 / 14.9 | 11.3 / 17.3 | 9.7 / 14.9 | 62.4 / 124 |
| a word to the right | 4.2 / 5.7 | 4.3 / 5.6 | 4.1 / 5.4 | 4.2 / 6.3 | 4.6 / 6.0 |
| a line down | 4.7 / 7.0 | 5.0 / 8.1 | 4.7 / 6.7 | 5.1 / 23.3 | 5.2 / 8.2 |
| a comment of the line | 19.8 / 29.3 | 22.7 / 37.5 | 20.6 / 29.1 | 28.7 / 171 | 22.0 / 32.3 |
| a line that moves | 21.7 / 32.3 | 19.6 / 27.9 | 21.7 / 31.8 | 19.1 / 27.0 | 109 / 205 |

Nothing is allocated after the editor is created: 0 allocations in every run.

Enter and moving a line cost more in a large file because the state before each line is in one array, and the ones below
move.

## The bad cases

Microseconds, p50 / p99.

| Command | C | TypeScript | Python | HTML | C, 10 MiB |
| --- | --- | --- | --- | --- | --- |
| a bracket that closes | 8.9 / 68,044 | 9.6 / 73,036 | 9.7 / 69,468 | 8.8 / 82,343 | 10.8 / 149 |
| an electric bracket | 8.2 / 61,280 | 8.2 / 57,600 | 8.7 / 64,054 | 8.3 / 75,898 | 9.1 / 515,298 |
| a key while typing, and the colours of 100 lines | 7.3 / 28.7 | 8.1 / 33.0 | 6.2 / 73,205 | 8.0 / 34.5 | 7.5 / 47.4 |

**`(` and `}` may read the whole file.** Before it closes a bracket, Monaco looks for one that is left alone after it,
and an electric `}` looks for the one that it closes. Without a tree of brackets that is a walk over the text: 60 to 80
ms for each MiB that it reads. The walk of `(` ends after 5 million letters, and the one of `}` has no limit: the worst
one of 10 MiB took 515 ms. The typed text has a `(` too, one in 18 keys, and in Python its walk was one of these. This
is far from good enough. The tree of brackets of phase 4 is what ends it.

## A thousand cursors

Microseconds, p50 / p99.

| Command | C | TypeScript | Python | HTML | C, 10 MiB |
| --- | --- | --- | --- | --- | --- |
| a letter with 1,000 cursors | 7,342 / 8,174 | 7,387 / 7,506 | 7,308 / 7,460 | 7,377 / 7,579 | 7,606 / 8,114 |
| Enter with 1,000 cursors | 24,782 / 25,371 | 31,902 / 32,841 | 25,997 / 26,441 | 41,725 / 44,589 | 36,408 / 36,641 |
| a line down with 1,000 cursors | 4,746 / 4,819 | 4,976 / 5,110 | 4,734 / 4,850 | 5,917 / 6,168 | 5,110 / 5,163 |

The time grows with the cursors, about 7 µs for a letter in each one.

## What it does not say

There is no frame here: wrapping, rows and what has to be painted again come in phase 3. There is no comparison with
Monaco yet: G4.4 has it.
