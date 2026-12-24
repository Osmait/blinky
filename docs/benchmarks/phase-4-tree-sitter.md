# Phase 4: tree-sitter and Monarch

Where the colours of `blinky_treesitter` and the ones of Monarch, which are the ones of Monaco, do not agree about what is a
comment and what is a string: the table that G4.1 of `PLAN.md` asks for. How long tree-sitter takes after a key is at the
end.

`treesitter_bench LANGUAGE 0 FILE 0` compares them letter by letter, without the blanks. Each text is the first MiB of real
code of many projects, one file after another. The queries are the ones of `modules/treesitter/queries`.

| Language | Letters | They differ in | Of them |
| --- | --- | --- | --- |
| JSON | 874,992 | 0 | |
| Go | 801,149 | 0 | |
| Rust | 863,310 | 122 | 0.014% |
| TypeScript | 912,313 | 154 | 0.017% |
| C++ | 781,263 | 1,448 | 0.19% |
| C | 817,540 | 3,571 | 0.44% |
| Python | 729,914 | 8,338 | 1.1% |
| Zig | 751,461 | 11,474 | 1.5% |
| JavaScript | 935,452 | 190,948 | 20% |

Why, from the most to the least:

| Where | tree-sitter | Monarch |
| --- | --- | --- |
| JavaScript: lines of more than 20,000 letters, as a source map in a comment. They are nearly all of the 20% | Has their colours | Leaves them without colours, as Monaco |
| Zig: a name as `@"const"` | The part in quotes is a string | It is a name |
| Python: after an `f'''` of several lines, which the grammar of Monaco does not close well | Right | Takes the code for a string, and the strings for code. In this text, for 190 lines |
| Python: what is inside of `{}` in an `f'...'` | Code | Partly a string |
| Python, Rust: the letter before the quote in `r'...'`, `b"..."` | Part of the string | Code |
| C and C++: the quotes or the `<>` of an `#include` | A string | Code. What is inside is a string for both |
| C and C++: strings and comments in a `#define`, a `#pragma` or an `#error` | Code: its tree has nothing inside of them | Strings and comments |
| C and C++: `'a'` | A character is not a string for its query, but a number | A string |
| JavaScript and TypeScript: the `/` and the flags of a regular expression | Code | A string |
| TypeScript: a `$` in a template without `{` | A string | Code |
| Rust: `' '` and `'\u{301}'` | A string | Code |

So neither of them is always right. In C, a file with many macros keeps better colours with Monarch, and in Python with
long `f'''`, with tree-sitter.

## What this table found

The first time JSON and Zig did not agree either, and it was our fault:

- The colours of a text come in answers of 64 KiB, and a token that ended or went on where one answer ends was lost. Now an
  answer for tokens with `BLK_GIVEN_KEEPS_LINES` changes only the letters of its part.
- The query of Zig did not load, because of a word of Neovim that was left in it. Now a test loads the ten queries.

## After a key

**The goal is not met, and the owner closed phase 4 without it on December 23, 2026.** Section 10 of `PLAN.md` asks for 5
ms at p95 in C, with 1 MiB of text. Real C takes from 13 to 53 ms. The key itself does not wait for it: it takes less than
4 µs at p99, moves the colours that there are, and another thread brings the new ones.

Measured on December 23, 2026 with `9c0adac` and gcc: five rounds in alternating order, on one core, with the rest of the
computer at 10% at the most. Each figure is the median of the five rounds. A round writes 200 letters in places at random,
one by one, and waits each time until every colour is right again. Then it does the same with 20 `/*`, which turn what
follows into a comment. Each text is the first MiB of real code of many projects, one file after another.

| Text | A letter: p50, ms | p95 | p99 | The slowest `/*` | First colours, ms | MiB of memory |
| --- | --- | --- | --- | --- | --- | --- |
| C, text 1 | 6.5 | 29.0 | 33.6 | 122.5 | 253 | 34 |
| C, text 2 | 23.5 | 24.1 | 26.3 | 50.2 | 225 | 22 |
| C, text 3 | 12.2 | 13.1 | 14.8 | 28.4 | 200 | 19 |
| C, text 4 | 16.3 | 18.6 | 21.3 | 24.0 | 196 | 20 |
| C, text 5 | 25.8 | 53.4 | 56.4 | 73.1 | 250 | 31 |
| C++ | 42.3 | 46.7 | 53.6 | 123.6 | 297 | 27 |
| Go | 2.4 | 3.0 | 3.4 | 264.5 | 147 | 27 |
| JavaScript | 99.2 | 106.4 | 113.9 | 157.3 | 212 | 24 |
| JSON | 0.45 | 0.95 | 0.97 | 1.6 | 54 | 10 |
| Python | 20.9 | 22.8 | 25.4 | 24.1 | 104 | 17 |
| Rust | 4.5 | 4.9 | 5.5 | 120.5 | 138 | 26 |
| TypeScript | 1.1 | 1.4 | 2.6 | 10.8 | 154 | 24 |
| Zig | 1.1 | 2.9 | 3.9 | 265.0 | 236 | 42 |

- **Where the time goes in C is in tree-sitter itself.** In an earlier run with the second text, its original without our
  changes took the same: 25.0 ms at p95 against 25.1.
- **What a person sees:** in C the new colours come one to four frames later at 60 frames per second. After a `/*` in Go or
  Zig, up to a quarter of a second later.
- With 20 `/*` in each round there is no p99 of them, so the table has the slowest one.
- Monarch does not have this wait: it colours the rows of the screen in the same frame. So it is still the one by default.

The runs are `treesitter_bench LANGUAGE 1 FILE 20`.

### The longest call

`blk_ts_parse_run` stops after some steps, but tree-sitter cannot pause where it ends a tree, compares it with the one
before and gives that one back, nor inside of one token. So one call after each key takes much longer than the others.
The benchmark writes it as `the longest call after a letter`.

Measured on December 24, 2026 with clang, 100 steps in each call, on one core of a computer that did other things too. Each
figure is the least of three runs. C is the core of this repository, C++ the headers of a standard library, Zig its own one,
and the code of Rust and the JSON were made by a program.

| Text, 1 MiB | After a letter: p50, ms | The slowest | The slowest after `/*` |
| --- | --- | --- | --- |
| C | 3.1 | 3.5 | 15.0 |
| C++ | 5.4 | 6.8 | 5.0 |
| JSON | 6.2 | 6.4 | 12.9 |
| Rust | 10.1 | 12.2 | 20.0 |
| Zig | 1.5 | 1.8 | 1.8 |

The runs are `treesitter_bench LANGUAGE 1 FILE 2`, which writes 20 letters and 2 `/*`.
