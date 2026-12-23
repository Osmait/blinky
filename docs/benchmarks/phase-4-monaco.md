# Phase 4: Blinky against Monaco

G4.4 of `PLAN.md` asks for opening, a key and a scroll step at least 2 times faster than Monaco at p99, in the file of 52,000
lines, and for no scenario slower. The owner confirmed it on December 22, 2026, before anything ran (O8).

**In that file Blinky is at least 8 times faster at p99 in all three, and no scenario is slower.** The rest of the texts of E6 have
not run, so G4.4 is only met for this one.

Measured on December 23, 2026, in one computer: a Ryzen 5 5600X, Linux 7.3. VS Code 1.152.0 at the pinned commit, in Chrome for
Testing 159 without a window, and Blinky at `49a37bd`, with gcc, `-O2 -g` and assertions on. Five rounds in alternating
order, one process for each run, all of it pinned to one core. A run only counts if the rest of the computer was less than 20% busy.
Monaco had 140 runs, from 6:06 to 16:36, and Blinky 20, after them. `oracle/speed/README.md` says what each time has.

## The least that Blinky wins

Each figure is the worst of eight: wrapped or not, a new file or one with 50,000 edits, and Monaco with its limits or without them.
How many times faster, at p50 / p95 / p99:

| Scenario | Times faster |
| --- | --- |
| Open | 82.8 / 68.5 / 70.7 |
| Typing | 2.8 / 6.9 / **8.1** |
| A key in another place | 8.8 / 10.9 / 23.1 |
| A scroll of 3 rows | 2.5 / 7.4 / 9.9 |
| A scroll of a page | 7.8 / 11.9 / 24.7 |
| A scroll to any place | 7.9 / 12.0 / 28.2 |
| Putting 10,000 decorations | 8.8 / 9.1 / 17.6 |
| Changing 10,000 decorations | 5.2 / 6.8 / 6.4 |
| Taking out 10,000 decorations | 3.6 / 7.1 / 7.5 |
| Typing with 10,000 decorations | 3.8 / 9.8 / 9.3 |
| A scroll of 3 rows with 10,000 decorations | 2.3 / 5.8 / 9.0 |

p99 is where a person feels a stop, and there Monaco also pays for collecting its garbage. At p50 the difference is smaller.

## What has to be known to read it

- **Monaco writes its page and Blinky paints nothing.** The time of Monaco is `work`: its command, and writing the rows in the
  page, without what Chromium paints. Blinky ends when the app has the rows, and the app still has to paint them. The part of
  Monaco that writes cannot be taken out without changing it. Its command alone, which makes no frame, takes from 0.2 to 0.7
  times what Blinky takes for a command with its frame at p50 in keys and scrolls, and from 1.3 to 4.5 times at p99.
- **Some functions are only on in Monaco:** links, marks of Unicode, colour boxes, and the words and selections like this one. Links
  and marks of Unicode are of its worker, which is not in `work`. The lines of the scopes above are not in the tables of below: with
  them and two layers of tokens of others, typing takes from 517 / 707 µs (p50 / p99) in a new file to 681 / 1,217 µs in one
  that is wrapped and has 50,000 edits.
- **Those 1,217 µs were over the 1 ms of G4.2,** with another program using up to 19% of the computer. Measured again the same day
  with the others at 12% at the most, they are 673 / 993 µs: `phase-4-everything.md`.
- **Monaco was still getting faster** in most rows of keys and small scrolls when its samples began, after the 12 blocks of the
  warm-up. `table.mjs` says in which ones.
- With its limits, Monaco keeps 5,000 folds of this file and Blinky all of them.
- p99 of opening and of the changes of decorations has fewer than 100 samples in each round, so it is the worst one.

## Memory

MiB, with everything on and without the text of the app. The rows of Monaco are the ones with its limits:

| File | Monaco, in use | Blinky, in use | Monaco, reserved | Blinky, reserved |
| --- | --- | --- | --- | --- |
| New | 29.2 | 29.2 | 33.5 | **160.1** |
| New, wrapped | 30.0 | 31.2 | 34.2 | **160.1** |
| 50,000 edits | 42.5 | 32.4 | 48.1 | **160.1** |
| 50,000 edits, wrapped | 43.3 | 32.4 | 48.7 | **160.1** |

In a new file both use the same. After many edits Blinky uses less. **What Blinky reserves is more than 3 times the memory of
Monaco**: everything is reserved when an object is created, for the most that it accepts, and nothing grows later. The system only
gives the pages that are written, but an app that counts what it asked for sees 160 MiB. The limits of each object lower it.

## All the figures

Milliseconds, p50 / p95 / p99. Each one is the median of the five rounds.

### Open

| Text | Monaco, ms | Blinky, ms | Times faster |
| --- | --- | --- | --- |
| code 52000l wrap off, new, limits on | 300 / 329 / 340 | 3.55 / 4.80 / 4.81 | 84.5× / 68.5× / 70.7× |
| code 52000l wrap off, new, limits off | 294 / 333 / 358 | 3.55 / 4.80 / 4.81 | 82.8× / 69.3× / 74.3× |
| code 52000l wrap on, new, limits on | 351 / 370 / 370 | 3.56 / 4.01 / 4.51 | 98.6× / 92.2× / 82.1× |
| code 52000l wrap on, new, limits off | 337 / 368 / 373 | 3.56 / 4.01 / 4.51 | 94.6× / 91.8× / 82.8× |

### Typing

| Text | Monaco, ms | Blinky, ms | Times faster |
| --- | --- | --- | --- |
| code 52000l wrap off, new, limits on | 1.93 / 6.70 / 11.29 | 0.51 / 0.74 / 0.89 | 3.8× / 9.0× / 12.7× |
| code 52000l wrap off, new, limits off | 2.70 / 9.19 / 12.48 | 0.51 / 0.74 / 0.89 | 5.3× / 12.3× / 14.0× |
| code 52000l wrap on, new, limits on | 1.53 / 4.97 / 7.85 | 0.55 / 0.72 / 0.88 | 2.8× / 6.9× / 8.9× |
| code 52000l wrap on, new, limits off | 2.04 / 7.29 / 12.20 | 0.55 / 0.72 / 0.88 | 3.7× / 10.1× / 13.8× |
| code 52000l wrap off, edited, limits on | 2.17 / 7.76 / 12.09 | 0.58 / 0.70 / 0.78 | 3.7× / 11.0× / 15.5× |
| code 52000l wrap off, edited, limits off | 2.75 / 8.82 / 12.44 | 0.58 / 0.70 / 0.78 | 4.7× / 12.5× / 16.0× |
| code 52000l wrap on, edited, limits on | 1.95 / 6.17 / 8.90 | 0.63 / 0.80 / 1.09 | 3.1× / 7.7× / 8.1× |
| code 52000l wrap on, edited, limits off | 3.41 / 10.54 / 14.14 | 0.63 / 0.80 / 1.09 | 5.4× / 13.1× / 12.9× |

### Key in another place

| Text | Monaco, ms | Blinky, ms | Times faster |
| --- | --- | --- | --- |
| code 52000l wrap off, new, limits on | 5.07 / 8.96 / 35.05 | 0.48 / 0.61 / 0.78 | 10.5× / 14.6× / 44.9× |
| code 52000l wrap off, new, limits off | 7.39 / 13.42 / 42.97 | 0.48 / 0.61 / 0.78 | 15.4× / 21.9× / 55.0× |
| code 52000l wrap on, new, limits on | 5.28 / 9.97 / 31.95 | 0.52 / 0.63 / 0.75 | 10.1× / 15.7× / 42.5× |
| code 52000l wrap on, new, limits off | 6.57 / 11.73 / 48.88 | 0.52 / 0.63 / 0.75 | 12.6× / 18.5× / 65.0× |
| code 52000l wrap off, edited, limits on | 5.52 / 10.31 / 30.57 | 0.55 / 0.74 / 0.87 | 9.9× / 14.0× / 35.1× |
| code 52000l wrap off, edited, limits off | 7.46 / 12.97 / 49.23 | 0.55 / 0.74 / 0.87 | 13.5× / 17.6× / 56.6× |
| code 52000l wrap on, edited, limits on | 5.34 / 9.76 / 26.70 | 0.61 / 0.90 / 1.16 | 8.8× / 10.9× / 23.1× |
| code 52000l wrap on, edited, limits off | 8.26 / 15.01 / 46.87 | 0.61 / 0.90 / 1.16 | 13.6× / 16.7× / 40.5× |

### Scroll of 3 rows

| Text | Monaco, ms | Blinky, ms | Times faster |
| --- | --- | --- | --- |
| code 52000l wrap off, new, limits on | 1.55 / 5.34 / 9.55 | 0.52 / 0.65 / 0.85 | 3.0× / 8.3× / 11.3× |
| code 52000l wrap off, new, limits off | 1.95 / 6.59 / 15.98 | 0.52 / 0.65 / 0.85 | 3.7× / 10.2× / 18.9× |
| code 52000l wrap on, new, limits on | 1.60 / 6.11 / 8.80 | 0.55 / 0.66 / 0.69 | 2.9× / 9.2× / 12.8× |
| code 52000l wrap on, new, limits off | 2.02 / 6.51 / 12.56 | 0.55 / 0.66 / 0.69 | 3.7× / 9.8× / 18.3× |
| code 52000l wrap off, edited, limits on | 1.56 / 5.89 / 12.21 | 0.63 / 0.77 / 0.79 | 2.5× / 7.7× / 15.5× |
| code 52000l wrap off, edited, limits off | 1.96 / 7.21 / 19.05 | 0.63 / 0.77 / 0.79 | 3.1× / 9.4× / 24.2× |
| code 52000l wrap on, edited, limits on | 1.75 / 6.03 / 9.53 | 0.67 / 0.82 / 0.96 | 2.6× / 7.4× / 9.9× |
| code 52000l wrap on, edited, limits off | 3.30 / 7.38 / 11.27 | 0.67 / 0.82 / 0.96 | 4.9× / 9.0× / 11.7× |

### Scroll of a page

| Text | Monaco, ms | Blinky, ms | Times faster |
| --- | --- | --- | --- |
| code 52000l wrap off, new, limits on | 8.06 / 14.46 / 47.05 | 0.82 / 0.99 / 1.10 | 9.8× / 14.6× / 42.8× |
| code 52000l wrap off, new, limits off | 8.13 / 16.04 / 48.27 | 0.82 / 0.99 / 1.10 | 9.9× / 16.2× / 43.9× |
| code 52000l wrap on, new, limits on | 7.88 / 15.18 / 44.03 | 0.87 / 1.08 / 1.44 | 9.1× / 14.0× / 30.6× |
| code 52000l wrap on, new, limits off | 7.92 / 14.54 / 51.72 | 0.87 / 1.08 / 1.44 | 9.1× / 13.4× / 35.9× |
| code 52000l wrap off, edited, limits on | 8.16 / 14.79 / 52.34 | 0.90 / 1.11 / 1.19 | 9.1× / 13.3× / 44.0× |
| code 52000l wrap off, edited, limits off | 7.93 / 15.16 / 42.06 | 0.90 / 1.11 / 1.19 | 8.8× / 13.6× / 35.3× |
| code 52000l wrap on, edited, limits on | 7.34 / 14.46 / 42.32 | 0.94 / 1.21 / 1.71 | 7.8× / 11.9× / 24.7× |
| code 52000l wrap on, edited, limits off | 7.55 / 16.33 / 47.30 | 0.94 / 1.21 / 1.71 | 8.0× / 13.4× / 27.6× |

### Scroll to any place

| Text | Monaco, ms | Blinky, ms | Times faster |
| --- | --- | --- | --- |
| code 52000l wrap off, new, limits on | 8.41 / 14.78 / 45.44 | 0.84 / 1.20 / 1.61 | 10.0× / 12.3× / 28.2× |
| code 52000l wrap off, new, limits off | 8.62 / 16.17 / 46.09 | 0.84 / 1.20 / 1.61 | 10.2× / 13.5× / 28.6× |
| code 52000l wrap on, new, limits on | 7.97 / 16.83 / 47.37 | 0.88 / 1.13 / 1.41 | 9.0× / 14.9× / 33.7× |
| code 52000l wrap on, new, limits off | 8.02 / 15.58 / 46.66 | 0.88 / 1.13 / 1.41 | 9.1× / 13.8× / 33.2× |
| code 52000l wrap off, edited, limits on | 7.79 / 14.38 / 48.75 | 0.90 / 1.08 / 1.18 | 8.7× / 13.3× / 41.5× |
| code 52000l wrap off, edited, limits off | 8.63 / 16.04 / 49.41 | 0.90 / 1.08 / 1.18 | 9.6× / 14.8× / 42.0× |
| code 52000l wrap on, edited, limits on | 7.50 / 13.70 / 39.85 | 0.95 / 1.14 / 1.24 | 7.9× / 12.0× / 32.1× |
| code 52000l wrap on, edited, limits off | 7.57 / 13.98 / 43.08 | 0.95 / 1.14 / 1.24 | 7.9× / 12.3× / 34.7× |

### Add 10,000 decorations

| Text | Monaco, ms | Blinky, ms | Times faster |
| --- | --- | --- | --- |
| code 52000l wrap off, new, limits on | 30.07 / 48.13 / 78.30 | 2.57 / 2.81 / 2.93 | 11.7× / 17.1× / 26.7× |
| code 52000l wrap off, new, limits off | 25.59 / 36.47 / 95.41 | 2.57 / 2.81 / 2.93 | 9.9× / 13.0× / 32.6× |
| code 52000l wrap on, new, limits on | 30.77 / 48.67 / 90.55 | 2.68 / 4.31 / 4.67 | 11.5× / 11.3× / 19.4× |
| code 52000l wrap on, new, limits off | 25.63 / 39.15 / 86.64 | 2.68 / 4.31 / 4.67 | 9.6× / 9.1× / 18.5× |
| code 52000l wrap off, edited, limits on | 29.75 / 43.63 / 99.97 | 3.36 / 3.74 / 3.92 | 8.8× / 11.7× / 25.5× |
| code 52000l wrap off, edited, limits off | 33.15 / 44.78 / 123 | 3.36 / 3.74 / 3.92 | 9.9× / 12.0× / 31.4× |
| code 52000l wrap on, edited, limits on | 29.58 / 49.99 / 76.95 | 3.34 / 3.54 / 3.62 | 8.9× / 14.1× / 21.2× |
| code 52000l wrap on, edited, limits off | 36.80 / 52.08 / 63.84 | 3.34 / 3.54 / 3.62 | 11.0× / 14.7× / 17.6× |

### Replace 10,000 decorations

| Text | Monaco, ms | Blinky, ms | Times faster |
| --- | --- | --- | --- |
| code 52000l wrap off, new, limits on | 23.78 / 41.77 / 42.79 | 4.06 / 4.51 / 4.62 | 5.9× / 9.3× / 9.3× |
| code 52000l wrap off, new, limits off | 29.59 / 44.19 / 45.58 | 4.06 / 4.51 / 4.62 | 7.3× / 9.8× / 9.9× |
| code 52000l wrap on, new, limits on | 25.00 / 43.61 / 45.70 | 4.06 / 4.55 / 6.75 | 6.2× / 9.6× / 6.8× |
| code 52000l wrap on, new, limits off | 29.70 / 42.12 / 43.31 | 4.06 / 4.55 / 6.75 | 7.3× / 9.3× / 6.4× |
| code 52000l wrap off, edited, limits on | 27.14 / 44.13 / 46.52 | 4.85 / 5.44 / 5.63 | 5.6× / 8.1× / 8.3× |
| code 52000l wrap off, edited, limits off | 30.15 / 37.16 / 38.11 | 4.85 / 5.44 / 5.63 | 6.2× / 6.8× / 6.8× |
| code 52000l wrap on, edited, limits on | 25.50 / 44.99 / 65.44 | 4.87 / 5.38 / 5.63 | 5.2× / 8.4× / 11.6× |
| code 52000l wrap on, edited, limits off | 36.52 / 49.74 / 53.36 | 4.87 / 5.38 / 5.63 | 7.5× / 9.2× / 9.5× |

### Remove 10,000 decorations

| Text | Monaco, ms | Blinky, ms | Times faster |
| --- | --- | --- | --- |
| code 52000l wrap off, new, limits on | 10.19 / 20.90 / 26.75 | 1.93 / 2.23 / 2.28 | 5.3× / 9.4× / 11.7× |
| code 52000l wrap off, new, limits off | 9.82 / 18.75 / 26.98 | 1.93 / 2.23 / 2.28 | 5.1× / 8.4× / 11.8× |
| code 52000l wrap on, new, limits on | 11.70 / 19.68 / 28.34 | 1.95 / 2.42 / 3.35 | 6.0× / 8.1× / 8.5× |
| code 52000l wrap on, new, limits off | 9.22 / 17.05 / 24.97 | 1.95 / 2.42 / 3.35 | 4.7× / 7.1× / 7.5× |
| code 52000l wrap off, edited, limits on | 7.13 / 15.56 / 28.04 | 1.97 / 2.04 / 2.06 | 3.6× / 7.6× / 13.6× |
| code 52000l wrap off, edited, limits off | 9.14 / 15.54 / 23.63 | 1.97 / 2.04 / 2.06 | 4.6× / 7.6× / 11.5× |
| code 52000l wrap on, edited, limits on | 8.04 / 14.71 / 30.91 | 2.00 / 2.05 / 2.08 | 4.0× / 7.2× / 14.8× |
| code 52000l wrap on, edited, limits off | 9.48 / 20.20 / 22.27 | 2.00 / 2.05 / 2.08 | 4.7× / 9.8× / 10.7× |

### Typing with 10,000 decorations

| Text | Monaco, ms | Blinky, ms | Times faster |
| --- | --- | --- | --- |
| code 52000l wrap off, new, limits on | 1.91 / 6.91 / 11.05 | 0.47 / 0.70 / 1.18 | 4.1× / 9.8× / 9.3× |
| code 52000l wrap off, new, limits off | 2.56 / 8.78 / 12.70 | 0.47 / 0.70 / 1.18 | 5.5× / 12.5× / 10.7× |
| code 52000l wrap on, new, limits on | 2.52 / 8.79 / 13.60 | 0.56 / 0.84 / 1.20 | 4.5× / 10.5× / 11.3× |
| code 52000l wrap on, new, limits off | 2.59 / 9.47 / 14.36 | 0.56 / 0.84 / 1.20 | 4.7× / 11.3× / 11.9× |
| code 52000l wrap off, edited, limits on | 2.88 / 9.09 / 13.04 | 0.70 / 0.81 / 0.95 | 4.1× / 11.2× / 13.7× |
| code 52000l wrap off, edited, limits off | 3.32 / 10.19 / 15.29 | 0.70 / 0.81 / 0.95 | 4.8× / 12.6× / 16.1× |
| code 52000l wrap on, edited, limits on | 2.79 / 8.64 / 13.64 | 0.73 / 0.84 / 1.00 | 3.8× / 10.3× / 13.7× |
| code 52000l wrap on, edited, limits off | 4.04 / 12.04 / 16.20 | 0.73 / 0.84 / 1.00 | 5.5× / 14.3× / 16.3× |

### Scroll of 3 rows with 10,000 decorations

| Text | Monaco, ms | Blinky, ms | Times faster |
| --- | --- | --- | --- |
| code 52000l wrap off, new, limits on | 1.32 / 4.46 / 8.34 | 0.52 / 0.58 / 0.66 | 2.6× / 7.7× / 12.5× |
| code 52000l wrap off, new, limits off | 1.77 / 5.92 / 14.69 | 0.52 / 0.58 / 0.66 | 3.4× / 10.2× / 22.1× |
| code 52000l wrap on, new, limits on | 1.25 / 4.14 / 7.67 | 0.55 / 0.64 / 0.82 | 2.3× / 6.5× / 9.3× |
| code 52000l wrap on, new, limits off | 1.68 / 6.39 / 10.36 | 0.55 / 0.64 / 0.82 | 3.0× / 10.0× / 12.6× |
| code 52000l wrap off, edited, limits on | 1.39 / 4.47 / 8.08 | 0.49 / 0.64 / 0.75 | 2.8× / 7.0× / 10.8× |
| code 52000l wrap off, edited, limits off | 1.75 / 6.07 / 10.52 | 0.49 / 0.64 / 0.75 | 3.5× / 9.5× / 14.1× |
| code 52000l wrap on, edited, limits on | 1.31 / 3.97 / 7.19 | 0.54 / 0.68 / 0.80 | 2.4× / 5.8× / 9.0× |
| code 52000l wrap on, edited, limits off | 1.85 / 6.17 / 11.25 | 0.54 / 0.68 / 0.80 | 3.5× / 9.0× / 14.0× |
