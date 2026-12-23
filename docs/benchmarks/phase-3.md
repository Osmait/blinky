# Phase 3: how long the view takes

Measured on December 23, 2026, with the protocol of section 10 of `PLAN.md`: a Ryzen 5 5600X, Linux 7.3, gcc with
`-O2 -g`, assertions on. Five rounds in alternating order, one process for each run, pinned to one core. A run only counts
if the computer was less than 20% busy before, during and after. Each figure is the median of the five rounds.
`bench/view.c` is the program, at the commit `60d305a`.

The view has 120 columns and 60 rows, and it wraps. With "plain" widths a letter takes one column or two. With "app"
widths the app gives the width of each letter. "Mixed" is code with some lines in Chinese and with emoji. "Folds, hints,
zones" has a hidden range and a hint for each 10 lines, and a zone for each 100.

## A key, the cursor and the mouse

Microseconds, p50 / p99.

| Text | Widths | A key and its frame | Cursor up and down | A click | Anywhere, and its frame |
| --- | --- | --- | --- | --- | --- |
| mixed, 52,000 lines | plain | 17.6 / 23.8 | 7.4 / 10.6 | 1.8 / 3.0 | 37.8 / 48.9 |
| mixed, 52,000 lines | app | 18.9 / 26.1 | 7.7 / 10.6 | 2.2 / 4.2 | 69.8 / 91.7 |
| mixed, 100,000 lines | app | 18.4 / 26.8 | 7.7 / 10.8 | 2.2 / 4.2 | 69.6 / 91.5 |
| mixed, 100,000 lines, folds, hints, zones | app | 29.2 / 42.7 | 7.8 / 11.6 | 2.5 / 4.8 | 91.5 / 115.2 |
| mixed, 100,000 lines, folds, hints, zones | plain | 28.7 / 40.5 | 7.7 / 10.8 | 2.0 / 3.8 | 57.9 / 71.8 |
| mixed, 1,000,000 lines | app | 18.9 / 27.4 | 7.2 / 10.3 | 2.2 / 4.3 | 69.4 / 90.4 |
| code, 1 MiB | plain | 18.8 / 27.6 | 7.8 / 11.7 | 1.9 / 2.8 | 41.6 / 50.6 |
| code, 10 MiB | plain | 19.6 / 29.4 | 8.0 / 12.4 | 2.0 / 2.9 | 42.3 / 50.8 |
| code, 100 MiB | plain | 20.5 / 29.8 | 8.1 / 12.7 | 2.0 / 3.0 | 44.1 / 53.3 |
| code, 100 MiB | app | 20.9 / 34.6 | 7.8 / 13.1 | 2.6 / 4.6 | 59.8 / 71.0 |
| cjk, 10 MiB | app | 18.8 / 25.0 | 7.4 / 10.7 | 2.1 / 3.9 | 144.0 / 186.3 |
| emoji, 10 MiB | app | 15.9 / 20.4 | 6.9 / 9.5 | 1.9 / 3.1 | 107.0 / 121.3 |
| crlf, 10 MiB | plain | 19.8 / 28.9 | 8.1 / 12.3 | 2.0 / 2.9 | 42.0 / 50.2 |
| short_lines, 100 MiB | plain | 18.5 / 23.1 | 7.1 / 9.6 | 1.4 / 1.7 | 27.6 / 31.6 |
| huge_line, 10 MiB | plain | 38.4 / 46.5 | 5.1 / 7.2 | 1.2 / 1.8 | 24.3 / 28.1 |
| huge_line, 10 MiB | app | 82.0 / 104.3 | 5.1 / 8.6 | 2.1 / 3.6 | 59.7 / 65.6 |
| han_line, 10 MiB | plain | 94.7 / 103.8 | 5.7 / 11.3 | 1.3 / 2.0 | 75.3 / 83.0 |
| han_line, 10 MiB | app | 113.5 / 130.8 | 5.7 / 9.3 | 2.0 / 3.4 | 60.3 / 78.9 |

## The first frame

Microseconds, p50 / p99. After another width, font or tab, only what is seen is measured before the first frame. The rest is
done later, in steps.

| Text | Widths | After opening | Another width | Another font | Another tab | One step of the rest | All of it, ms |
| --- | --- | --- | --- | --- | --- | --- | --- |
| mixed, 52,000 lines | plain | 43 / 53 | 46 / 66 | 51 / 65 | 50 / 61 | 8 / 26 | 13.2 |
| mixed, 52,000 lines | app | 380 / 404 | 80 / 139 | 469 / 576 | 80 / 104 | 19 / 72 | 30.8 |
| mixed, 100,000 lines | app | 375 / 392 | 78 / 151 | 477 / 592 | 80 / 123 | 19 / 69 | 58.3 |
| mixed, 100,000 lines, folds, hints, zones | app | – | – | – | – | 6 / 11 | 67.6 |
| mixed, 100,000 lines, folds, hints, zones | plain | – | – | – | – | 3 / 6 | 39.2 |
| mixed, 1,000,000 lines | app | 371 / 393 | 77 / 101 | 464 / 554 | 77 / 92 | 19 / 69 | 567.0 |
| code, 1 MiB | plain | 43 / 49 | 41 / 51 | 47 / 56 | 46 / 55 | 7 / 10 | 4.6 |
| code, 10 MiB | plain | 38 / 53 | 40 / 48 | 47 / 54 | 45 / 53 | 8 / 10 | 42.0 |
| code, 100 MiB | plain | 45 / 56 | 42 / 51 | 46 / 54 | 45 / 54 | 8 / 10 | 422.2 |
| code, 100 MiB | app | 480 / 506 | 56 / 65 | 450 / 490 | 57 / 65 | 12 / 15 | 662.9 |
| cjk, 10 MiB | app | 581 / 602 | 159 / 203 | 568 / 627 | 155 / 168 | 43 / 79 | 182.8 |
| emoji, 10 MiB | app | 548 / 565 | 224 / 251 | 542 / 581 | 225 / 255 | 141 / 150 | 180.2 |
| crlf, 10 MiB | plain | 39 / 51 | 40 / 47 | 47 / 55 | 46 / 54 | 8 / 9 | 41.0 |
| short_lines, 100 MiB | plain | 338 / 359 | 267 / 317 | 274 / 321 | 269 / 315 | 245 / 284 | 3143.8 |
| huge_line, 10 MiB | plain | 32 / 42 | 72 / 78 | 80 / 89 | 76 / 83 | 13 / 15 | 7.8 |
| huge_line, 10 MiB | app | 640 / 664 | 184 / 190 | 2086 / 2139 | 188 / 199 | 37 / 41 | 23.3 |
| han_line, 10 MiB | plain | 97 / 110 | 100 / 118 | 102 / 111 | 99 / 106 | 15 / 19 | 6.5 |
| han_line, 10 MiB | app | 967 / 1017 | 152 / 266 | 1221 / 1264 | 156 / 168 | 47 / 51 | 19.8 |

Nothing is allocated after the view is created: 0 allocations in every run.

## Against the goals

What E1 measured is in `docs/adr/0003-view-as-spans-of-lines.md`. Its p99 of a key was between 19 and 35 µs, so with 15% more
the goal is 40 µs. In a line of 10 MiB it was 40 µs with code and 162 µs with Chinese, so the goals are 46 and 186 µs. The
record does not say which widths that line had, so both are compared here.

| Goal, p99 | Limit | The worst here | |
| --- | --- | --- | --- |
| A key and its frame, any text | 100 µs | 42.7 µs, without the lines of 10 MiB | met |
| The same, against E1 plus 15% | 40 µs | 42.7 µs with app widths and 40.5 µs plain, with folds, hints and zones | **lost** |
| The same, against a text with nothing in it | 2× | 1.6× | met |
| Cursor up and down | 20 µs | 13.1 µs | met |
| A click | 20 µs | 4.8 µs | met |
| First frame after opening | 1 ms | 1.02 ms, in a line of 10 MiB of Chinese with app widths | **lost** |
| First frame after another width | 1 ms | 0.32 ms | met |
| First frame after another font | 1 ms | 2.14 ms and 1.28 ms, in lines of 10 MiB with app widths | **lost** |
| One step of the rest | 500 µs | 283 µs | met |
| A key in a line of 10 MiB of code | 46 µs | 46.7 µs plain, and 104.7 µs with app widths | **lost** |
| A key in a line of 10 MiB of Chinese | 186 µs | 131.1 µs | met |
| Another width in that line, against E1 plus 15% | 69 µs code, 104 µs Chinese | 80 and 118 µs plain, 212 and 265 µs with app widths | **lost** |
| Allocations after creation | 0 | 0 | met |

With folds, hints and zones a key is 7% over what E1 allows. The rest of what is lost is in one line of 10 MiB, and it is the
most with app widths: 2.3 times the goal of a key, and about 3 times the one of another width.

**In a line of 10 MiB the screen moves later.** After another width, the first frame guesses where the rows start. When the
rest is measured, the screen was painted again in every change, and it moved in 77 to 99 of 100. In every other text it never
moved.

## The commands of phase 2b, again

A phase does not close with something more than 15% slower at p50 than before, or 25% at p99. This is the same program as in
`docs/benchmarks/phase-2b.md`, on the same day and at the same commit as the view. Microseconds, p50 / p99.

| Command | C | TypeScript | Python | HTML | C, 10 MiB |
| --- | --- | --- | --- | --- | --- |
| a letter | 4.0 / 4.9 | 4.1 / 5.0 | 4.0 / 4.9 | 4.0 / 5.0 | 4.5 / 5.4 |
| a bracket that closes | 5.4 / 43,383 | 5.6 / 50,292 | 6.2 / 44,918 | 5.3 / 48,108 | 7.5 / 143 |
| an electric bracket | 5.0 / 39,842 | 4.9 / 39,659 | 5.2 / 41,357 | 5.0 / 44,392 | 5.5 / 329,310 |
| a quote | 5.6 / 16.6 | 5.5 / 22.1 | 5.6 / 16.1 | 5.5 / 13.6 | 6.3 / 21.2 |
| Enter | 24.1 / 41.8 | 28.3 / 72.6 | 26.0 / 41.0 | 28.2 / 273 | 79.4 / 142 |
| Backspace | 5.2 / 8.8 | 5.1 / 8.0 | 5.2 / 8.9 | 5.1 / 8.2 | 6.0 / 52.7 |
| Tab | 5.5 / 8.2 | 5.5 / 8.0 | 5.5 / 7.9 | 5.7 / 24.6 | 6.2 / 8.8 |
| a paste of ten lines | 10.1 / 15.9 | 8.6 / 13.1 | 10.0 / 15.6 | 8.2 / 12.3 | 60.6 / 123 |
| a word to the right | 2.5 / 3.3 | 2.5 / 3.3 | 2.5 / 3.0 | 2.5 / 3.2 | 2.9 / 3.7 |
| a line down | 5.3 / 7.5 | 5.4 / 8.6 | 5.3 / 7.2 | 5.6 / 24.3 | 6.0 / 8.8 |
| a comment of the line | 12.6 / 20.6 | 15.4 / 29.6 | 13.2 / 19.8 | 19.2 / 174 | 14.8 / 24.2 |
| a line that moves | 17.5 / 26.6 | 15.1 / 22.1 | 17.3 / 26.2 | 14.6 / 21.0 | 104 / 197 |
| a letter with 1,000 cursors | 5,056 / 5,137 | 5,009 / 5,099 | 5,041 / 5,218 | 5,006 / 5,069 | 5,284 / 5,353 |
| Enter with 1,000 cursors | 20,832 / 21,279 | 27,938 / 28,527 | 22,346 / 23,041 | 38,393 / 41,056 | 32,424 / 32,629 |
| a line down with 1,000 cursors | 5,532 / 5,608 | 5,717 / 5,789 | 5,516 / 5,577 | 6,736 / 6,953 | 6,186 / 6,260 |
| a key while typing, and the colours of 100 lines | 5.1 / 23.2 | 5.9 / 27.8 | 4.7 / 46,826 | 5.5 / 26.7 | 5.4 / 42.8 |

Most commands take between 12 and 42% less than in phase 2b, at p50. Going a line down took 7 to 14% more, and **with 1,000
cursors 14 to 21% more, which was over the 15% allowed**.

That was mended in `9b1119a`. Both commits were measured again on the same day, five rounds each in alternating order, and
nothing in this table got slower. Python was not repeated. These are the ones that changed the most, now:

| Command | C | TypeScript | HTML | C, 10 MiB |
| --- | --- | --- | --- | --- |
| a line down | 2.3 / 4.2 | 2.5 / 5.4 | 2.6 / 21.7 | 2.6 / 5.4 |
| a line down with 1,000 cursors | 2,536 / 2,625 | 2,755 / 2,891 | 3,823 / 4,058 | 2,797 / 2,825 |
| a word to the right | 1.9 / 2.5 | 1.9 / 2.6 | 1.9 / 2.8 | 2.1 / 3.0 |
| a comment of the line | 10.0 / 18.1 | 12.7 / 26.4 | 16.0 / 174 | 11.9 / 20.5 |

A line down takes about half of what it did at `60d305a`, so no command is over the limit against phase 2b.

The brackets that read the whole file still do it here, as this program does not keep the tree of brackets, which is of
phase 4.

## The text of phase 1, again

The same day and commit, 100 MiB, five rounds of four kinds of text. Milliseconds or microseconds, p50 / p99, the worst
kind of each row.

| What | Goal | Here | |
| --- | --- | --- | --- |
| A key while typing | 1 / 5 µs | 0.64 / 0.87 µs | met |
| A key, each one in another place | 1 / 5 µs | 0.95 / 1.37 µs | met |
| Undo | 1 / 5 µs | 0.91 / 2.78 µs | met |
| A key while memory is recovered | 4 / 10 µs | 1.88 / 4.98 µs | met |
| Open | 200 ms | 65.9 ms | met |
| Search without a match | 50 ms | 25.2 ms, and 29.1 ms ignoring the case | met |
| Memory in use after opening | 1.05 times the text | 1.040 | met |
| Allocations after creation | 0 | 0 | met |

The kinds with emoji and with `\r\n` were not measured again.

## What it does not say

The time to paint is of the app, and it is not here. Neither are the colours, the brackets and the guides, which are of
phase 4.
