# Phase 2a: how fast Monarch colours

Measured on December 20, 2026, with the protocol of section 10 of `PLAN.md`: a Ryzen 5 5600X, Linux 7.3, gcc with
`-O2 -g`, assertions on. Five rounds, one process for each run, pinned to one core. A run only counts if the computer was
less than 20% busy before and after. Each figure is the median of the five rounds. `bench/colour.c` is the program.

The texts are real code that was already on this computer: about 10 MiB of each language, from the sources of Linux, Go,
Zig, Rust crates, Python, VS Code and its packages, repeated up to 100 MiB. They are not in the repository. The whole
file is coloured from its first line, keeping the state before each line, as a document does. Then each line is
coloured again from its state, as after a key.

## Against the goals

| What | Goal | The worst of the 11 languages | Passes |
| --- | --- | --- | --- |
| Speed, a whole file | ≥ 10 MiB/s | 32.8 MiB/s, Markdown | Yes |
| A line of up to 1,000 letters | ≤ 100 µs p99 | 8.1 µs, HTML | Yes |
| A file of 100 MiB | ≤ 10 s | 3.1 s, Markdown | Yes |
| The states of the lines | ≤ 0.25 × the text | 0.132 ×, Go | Yes |
| Allocations while colouring | 0 | 0 | Yes |

## Each language

| Language | MiB per second, first time | Again | Seconds, first time | A line, p50 / p99 | Longest line | States / text | Lines without colours |
| --- | --- | --- | --- | --- | --- | --- | --- |
| C | 52.1 (51.6 to 52.4) | 51.7 | 1.92 | 0.46 / 3.26 µs | 178 µs | 0.105 | 0 |
| C++ | 34.4 (32.4 to 35.1) | 34.5 | 2.91 | 0.77 / 7.25 µs | 145 µs | 0.106 | 0 |
| Zig | 48.2 (47.4 to 48.4) | 48.0 | 2.08 | 0.55 / 3.05 µs | 160 µs | 0.103 | 0 |
| Rust | 39.5 (38.5 to 39.7) | 39.1 | 2.53 | 0.76 / 5.02 µs | 164 µs | 0.098 | 0 |
| Go | 36.1 (35.6 to 36.9) | 35.8 | 2.77 | 0.51 / 3.83 µs | 197 µs | 0.132 | 0 |
| JavaScript | 59.6 (58.7 to 59.9) | 58.9 | 1.68 | 0.72 / 5.23 µs | 174 µs | 0.058 | 516 |
| TypeScript | 40.9 (40.0 to 42.2) | 40.6 | 2.45 | 0.69 / 5.53 µs | 185 µs | 0.088 | 0 |
| Python | 71.7 (70.6 to 72.7) | 71.4 | 1.40 | 0.32 / 2.26 µs | 160 µs | 0.108 | 0 |
| HTML | 44.1 (41.3 to 44.4) | 44.1 | 2.27 | 0.77 / 8.14 µs | 212 µs | 0.062 | 0 |
| Markdown | 32.8 (32.4 to 33.2) | 32.4 | 3.05 | 0.52 / 5.10 µs | 4160 µs | 0.099 | 0 |
| JSON | 132.3 (129.8 to 134.0) | 133.3 | 0.76 | 0.31 / 1.02 µs | 159 µs | 0.088 | 50 |

**Lines without colours.** In JavaScript, files of a minified library have lines of more than 20,000 letters, which Monaco
does not colour either. One line of a string in base64, of 10,440 letters, needed more room for the ways of a pattern
than there was. The room went from 32,768 to 65,536 ways after this measure, and that line has colours now; the hostile
lines of `hostile_test` say the same in the 11 languages. In JSON they are lines of more than 20,000 letters.

**The longest lines.** The maximum of each language is about 160 to 210 µs, also for lines of a few letters, so it is the
computer and not the line. Markdown is different: a table row of 752 letters, or a paragraph of 882, takes 400,000 to
830,000 steps and up to 4 ms. Its patterns try again from each space, and V8 does the same work.

## What it does not say

The measure is of the lexer alone. A document that keeps its states while somebody types comes in phase 2b, and its time
is measured there.
