# Phase 4: how long the brackets take

**Provisional.** Measured on December 22, 2026, while other work used the same computer: a Ryzen 5 5600X, Linux 7.3, gcc
with `-O2 -g`, assertions on, one run pinned to one core. The protocol of section 10 of `PLAN.md` asks for five rounds in
a computer that does nothing else, and this is not that: the worst sample of each row is mostly the other work.
`bench/brackets.c` is the program.

The TypeScript is the one of Monaco (17 MiB, cut or repeated), and the C is the one of this repository, repeated. There
are 20,000 samples of each one in 1 MiB, 4,000 in 10 MiB and 1,000 in 100 MiB, at places by chance. Without the tree
there are 100, 20 and 5. A key is typed at the end of a line, in an editor with the colours up to date.

## Typing

Microseconds, p50 / p99, before and with the tree.

| What | TypeScript, 1 MiB | 10 MiB | 100 MiB | C, 100 MiB |
| --- | --- | --- | --- | --- |
| `(` after a word, before | 99,464 / 136,927 | 15 / 24 | 8 / 14 | 18 / 30 |
| `(` after a word | 31 / 61 | 16 / 30 | 17 / 173 | 10 / 16 |
| `}` alone in a line, before | 51,391 / 172,410 | 703,929 / 1,286,275 | over 4,290,000 | over 4,290,000 |
| `}` alone in a line | 24 / 34 | 37 / 68 | 57 / 1,700 | 31 / 90 |
| a letter | 7.7 / 9.9 | 8.2 / 14.5 | 8.1 / 26.9 | 4.9 / 7.7 |
| the colours and the brackets after `(` | 12 / 34 | 14 / 60 | 14 / 75 | 9 / 17 |
| the colours alone after `(` | 4.7 / 16 | 3.8 / 12 | 1.7 / 4.3 | 3.1 / 5.7 |

With more than 5 million letters `(` asks nothing, as in Monaco, so it was already fast there.

## Questions

Microseconds, p50 / p99, with the tree.

| What | TypeScript, 1 MiB | 10 MiB | 100 MiB | C, 100 MiB |
| --- | --- | --- | --- | --- |
| The brackets to show at a cursor | 4.4 / 12 | 9.7 / 20 | 14 / 34 | 5.2 / 9.2 |
| The brackets of 60 lines, with their levels | 9.0 / 17 | 13 / 29 | 16 / 36 | 6.6 / 13 |
| The guides of 60 lines, of every pair | 106 / 272 | 154 / 356 | 253 / 2,923 | 66 / 115 |

**The guides are not good enough for each frame** if all of them are shown: a key and its frame have 100 µs. Monaco shows
none unless somebody asks for them (`guides.bracketPairs`). Each pair reads the indentation of the lines at both of its
ends. Its worst cases in 100 MiB are the first time that somebody asks for a pair as long as the file, after the colours
changed brackets all over it.

## Opening

Seconds, and MiB that the tree uses.

| What | TypeScript, 1 MiB | 10 MiB | 100 MiB | C, 100 MiB |
| --- | --- | --- | --- | --- |
| The colours alone | 0.061 | 0.88 | 7.3 | 6.4 |
| The brackets of the text without colours | 0.016 | 0.18 | 2.0 | 1.4 |
| The colours and their brackets | 0.093 | 0.94 | 12.2 | 8.3 |
| MiB, just opened | 0.23 | 2.5 | 25 | 24 |
| MiB, after the keys above | 0.34 | 3.1 | 25 | 24 |
| MiB reserved | 1.2 | 11.3 | 112 | 112 |

Nothing is allocated after the creation.

## The worst text that we found

`[0, 1)` and `(a]` in turns: a bracket for each three letters, and most of them close nothing or are never closed. No
rest is short there, so a question reads the items one by one. Milliseconds, p50 / p99.

| What | 1 MiB | 10 MiB |
| --- | --- | --- |
| `}` alone in a line, before | 401 / 422 | 3,829 (one sample) |
| `}` alone in a line | 2.6 / 8.3 | 28 / 73 |
| The brackets to show at a cursor | 4.5 / 27 | 43 / 113 |
| The brackets of 60 lines | 5.1 / 17 | 30 / 58 |

It is about 150 times faster than to read the text, and **it is not a logarithm**.
