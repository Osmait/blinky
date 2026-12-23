# Phase 4: how long the brackets take

The first table follows the protocol of section 10 of `PLAN.md`: December 23, 2026, commit `60d305a`, five rounds, one pinned
core of a Ryzen 5 5600X that did nothing else, Linux 7.3, gcc with `-O2 -g`, assertions on. `bench/brackets.c` is the
program. Microseconds, p50 / p99.

| What | TypeScript, 1 MiB | TypeScript, 100 MiB | C, 100 MiB |
| --- | --- | --- | --- |
| a letter | 3.6 / 4.2 | 4.6 / 5.5 | 4.6 / 5.4 |
| `(` after a word, without the tree | 49,972 / 50,883 | 9.1 / 15 | 7.6 / 14 |
| `(` after a word | 20 / 43 | 9.6 / 19 | 8.6 / 13 |
| `}` alone in a line, without the tree | 25,894 / 49,104 | 2,083,849 / over 4,290,000 | 2,165,772 / over 4,290,000 |
| `}` alone in a line | 14 / 17 | 24 / 31 | 21 / 38 |
| the colours and the brackets after a letter | 6.9 / 23 | 7.4 / 27 | 4.8 / 15 |
| the colours alone after a letter | 2.0 / 14 | 2.3 / 7.9 | 1.3 / 4.8 |
| The brackets to show at a cursor | 3.4 / 7.8 | 8.9 / 14 | 7.4 / 52 |
| The brackets of 60 lines, with their levels | 6.1 / 13 | 9.1 / 17 | 6.1 / 58 |
| The guides of 60 lines, of every pair | 85 / 164 | 111 / 301 | 126 / 308 |

Since `9b1119a`, measured the same way that day, the guides read less of the text: 78 / 152 in 1 MiB of TypeScript.

The worst `}` in 100 MiB took 10 ms in TypeScript and 5 ms in C. Opening 100 MiB takes 3.6 s
of colours alone and 5.0 s with the brackets in TypeScript, and 3.2 and 4.5 s in C. It is done in small steps, and not
before the first frame. The tree uses 24.6 and 12.0 MiB, and reserves 134.7. Nothing is allocated after the creation.

## The first measures

**The rest of this page is provisional.** It was measured on December 22, 2026, while other work used the same computer, with
one run: the worst sample of each row is mostly the other work. It has the sizes and the text that were not repeated.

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
